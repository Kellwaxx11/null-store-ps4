// Host test for the store-to-worker compatibility check (service_protocol.h).
// The check runs the same checkPeer() flow the store uses. Each scripted peer
// records every command it is sent, and a peer that does not speak VERSION
// counts any command from 14 upward as a handler hit: such a hit is a failure.
#include "../src/service_protocol.h"
#include <cassert>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

using namespace PortalIPC;

static_assert(VERSION == 9, "protocol version for this port");
static_assert(PORT == 17941, "TCP port is unrelated to the protocol version");
static_assert(ENQUEUE_METHOD == 14 && VERIFY == 15 && SET_METHOD == 16, "upstream v1.2.0 IDs 14-16 are kept");
static_assert(CLEANUP_INSTALLED == 17 && WORKER_PAUSE == 18 && WORKER_RESUME == 19 && WORKER_EXIT == 20,
              "custom worker IDs 17-20");
static_assert(LAST_COMMAND == 20, "last command ID");

static std::string pingReply(unsigned protocol, const std::string& build, unsigned pid) {
    Writer w;
    w.u32(protocol);
    w.string(build);
    w.u32(pid);
    return w.bytes;
}

static std::string buildReply(unsigned protocol, const std::string& build) {
    Writer w;
    w.u32(protocol);
    w.string(build);
    return w.bytes;
}

// A scripted worker. Replies are per command; a command with no reply is not
// supported. Any command from 14 upward is recorded as a handler hit.
struct Peer {
    std::vector<unsigned> sent;     // every command the store sent
    std::set<unsigned> handled;     // custom commands the peer executed
    std::string pingBytes, buildBytes;
    bool pingOk = true, buildOk = true;

    Exchange exchange() {
        return [this](const std::string& bytes, std::string& reply, std::string& error) {
            Reader r(bytes);
            const unsigned command = r.u32();
            sent.push_back(command);
            if (command >= ENQUEUE_METHOD) handled.insert(command);
            if (command == PING) {
                if (!pingOk) { error = "Background service connection was interrupted"; return false; }
                reply = pingBytes;
                return true;
            }
            if (command == BUILD_ID) {
                if (!buildOk) { error = "Background service connection was interrupted"; return false; }
                reply = buildBytes;
                return true;
            }
            error = "Unsupported service command";
            return false;
        };
    }
};

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static const std::string kBuild(64, 'a');
static const std::function<bool(unsigned)> always = [](unsigned) { return true; };

// The store sends custom commands only when commandsKnown(state) holds.
static void trySend(Peer& peer, Handshake state, unsigned command) {
    if (!commandsKnown(state)) return;
    Writer w;
    w.u32(command);
    std::string reply, error;
    peer.exchange()(w.bytes, reply, error);
}

static void matchingProtocol9() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 42);
    peer.buildBytes = buildReply(VERSION, kBuild);
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), always, who, error);
    CHECK(state == Handshake::Compatible);
    CHECK(who.answered && who.pid == 42 && who.runningBuild == "1.1" && who.build == kBuild);
    CHECK((peer.sent == std::vector<unsigned>{PING, BUILD_ID}));
    CHECK(commandsKnown(state));
    trySend(peer, state, ENQUEUE_METHOD);
    CHECK(peer.handled.count(ENQUEUE_METHOD) == 1); // sent to a matching peer, and meant for it
}

static void sameOwnerSkipsBuild() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 42);
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), [](unsigned) { return false; }, who, error);
    CHECK(state == Handshake::Compatible && who.build.empty());
    CHECK((peer.sent == std::vector<unsigned>{PING}));
}

static void upstreamProtocol8() {
    Peer peer;
    peer.pingBytes = pingReply(8, "1.1", 42);
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), always, who, error);
    CHECK(state == Handshake::Incompatible);
    CHECK(who.answered && who.pid == 0);
    CHECK((peer.sent == std::vector<unsigned>{PING})); // BUILD_ID never sent
    CHECK(!commandsKnown(state));
    for (unsigned command = ENQUEUE_METHOD; command <= LAST_COMMAND; ++command) trySend(peer, state, command);
    CHECK(peer.handled.empty());
}

static void oldCustomProtocol11() {
    // Protocol 11 from builds 162-165 has IDs 14-17 meaning cleanup and worker control.
    Peer peer;
    peer.pingBytes = pingReply(11, "1.1", 7);
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), always, who, error);
    CHECK(state == Handshake::Incompatible);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
    CHECK(!commandsKnown(state));
    for (unsigned command = ENQUEUE_METHOD; command <= LAST_COMMAND; ++command) trySend(peer, state, command);
    CHECK(peer.handled.empty());
}

static void oldCustomProtocol11TruncatedReply() {
    // Protocol is read first: a reply that does not match this layout is still incompatible, not parsed further.
    Peer peer;
    Writer w;
    w.u32(11);
    peer.pingBytes = w.bytes;
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Incompatible);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
}

static void higherProtocolIsNotAccepted() {
    // No ">= required" rule: a newer protocol is incompatible too.
    Peer peer;
    peer.pingBytes = pingReply(VERSION + 1, "1.1", 42);
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Incompatible);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
}

static void malformedPing() {
    Peer peer;
    Writer w;
    w.u32(VERSION);
    w.u32(999); // string length larger than the frame
    peer.pingBytes = w.bytes;
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), always, who, error);
    CHECK(state == Handshake::Malformed);
    CHECK(who.answered && who.pid == 0);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
    CHECK(!commandsKnown(state));
}

static void shortPing() {
    Peer peer;
    peer.pingBytes = std::string("\x00\x00", 2);
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Malformed);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
}

static void pingWithTrailingBytes() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 42) + "x";
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Malformed);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
}

static void pingWithZeroPid() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 0);
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Malformed);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
}

static void noResponseToPing() {
    Peer peer;
    peer.pingOk = false;
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), always, who, error);
    CHECK(state == Handshake::NoResponse);
    CHECK(!who.answered);
    CHECK((peer.sent == std::vector<unsigned>{PING}));
    CHECK(!commandsKnown(state));
}

static void noResponseToBuild() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 42);
    peer.buildOk = false;
    PeerIdentity who;
    std::string error;
    const auto state = checkPeer(peer.exchange(), always, who, error);
    CHECK(state == Handshake::NoResponse);
    CHECK((peer.sent == std::vector<unsigned>{PING, BUILD_ID}));
    CHECK(!commandsKnown(state));
    trySend(peer, state, ENQUEUE_METHOD);
    CHECK(peer.handled.empty());
}

static void buildReplyProtocolMismatch() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 42);
    peer.buildBytes = buildReply(8, kBuild);
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Incompatible);
    CHECK(!commandsKnown(Handshake::Incompatible));
}

static void buildReplyMalformed() {
    Peer peer;
    peer.pingBytes = pingReply(VERSION, "1.1", 42);
    peer.buildBytes = buildReply(VERSION, "");
    PeerIdentity who;
    std::string error;
    CHECK(checkPeer(peer.exchange(), always, who, error) == Handshake::Malformed);

    Peer trailing;
    trailing.pingBytes = pingReply(VERSION, "1.1", 42);
    trailing.buildBytes = buildReply(VERSION, kBuild) + "x";
    PeerIdentity other;
    CHECK(checkPeer(trailing.exchange(), always, other, error) == Handshake::Malformed);
}

int main() {
    matchingProtocol9();
    sameOwnerSkipsBuild();
    upstreamProtocol8();
    oldCustomProtocol11();
    oldCustomProtocol11TruncatedReply();
    higherProtocolIsNotAccepted();
    malformedPing();
    shortPing();
    pingWithTrailingBytes();
    pingWithZeroPid();
    noResponseToPing();
    noResponseToBuild();
    buildReplyProtocolMismatch();
    buildReplyMalformed();
    if (failures) {
        std::fprintf(stderr, "%d protocol handshake check(s) failed\n", failures);
        return 1;
    }
    std::puts("protocol handshake ok: v9 accepted; v8, v11, malformed and silent peers rejected before any custom command");
    return 0;
}
