#include "../src/service_client.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>

using namespace std::chrono_literals;
using namespace PortalIPC;

// Exercise real client dispatch against a scripted v8 worker, without sockets.
enum Worker : unsigned { Current = 1, Previous, Legacy, OlderProtocol, WrongBuildProtocol, BadQueue, BadPing };
static std::atomic<Worker> worker{Current};
static std::atomic<unsigned> reads{0}, edits{0}, pings{0};
static std::atomic<bool> stopped{false}, missedPing{false};
static std::atomic<unsigned> hold{QUEUE}, waiting{0};

template<class Predicate> static void await(Predicate predicate) {
    for (int i = 0; i < 500; ++i) {
        if (predicate()) return;
        std::this_thread::sleep_for(10ms);
    }
    assert(!"Timed out waiting for the worker client");
}

static void release() {
    hold = 0;
    await([] { return !waiting; });
}

bool PortalIPC::request(const std::string& data, std::string& reply, std::string& error, int) {
    Reader reader(data);
    Writer writer;
    const auto command = reader.u32();
    if (stopped) return false;
    if (hold == command) {
        waiting = command;
        await([] { return !hold; });
        waiting = 0;
    }
    // Switch scripted workers only at a handshake boundary.
    static Worker owner = Current;
    if (command == PING) {
        owner = worker.load();
        ++pings;
        if (missedPing) return false;
        writer.u32(owner == OlderProtocol ? VERSION - 1 : VERSION);
        writer.string("1.1");
        if (owner != BadPing) writer.u32(owner);
    } else if (command == BUILD_ID) {
        if (owner == Legacy) {
            error = "Unsupported service command";
            return false;
        }
        writer.u32(owner == WrongBuildProtocol ? VERSION - 1 : VERSION);
        writer.string(owner == Current ? "host-test" : "previous-build");
    } else if (command == STOP) {
        stopped = true;
    } else if (command == QUEUE) {
        assert(owner != OlderProtocol && owner != WrongBuildProtocol && owner != BadPing);
        ++reads;
        if (owner == Current) writer.u32(0);
        else {
            writer.u32(owner == Legacy ? 7 : 1);
            DownloadRow job;
            job.id = 14;
            job.state = (edits & (1u << PAUSE)) ? DownloadState::Paused : DownloadState::Active;
            job.done = 100 + reads;
            job.total = 100000;
            row(writer, job);
            if (owner == Legacy) {
                for (const char* phase : {"Stopping before deleting downloaded files",
                                          "Waiting to delete downloaded files",
                                          "Deleting downloaded files",
                                          "Delete pending; waiting for worker",
                                          "Cancelled; files kept on disk"}) {
                    ++job.id;
                    job.state = job.id == 15 ? DownloadState::Pausing : DownloadState::Cancelled;
                    job.phase = phase;
                    row(writer, job);
                }
                ++job.id;
                job.state = DownloadState::Failed;
                job.phase = "File deletion failed";
                job.error = "Could not delete downloaded files: busy";
                row(writer, job);
            }
            if (owner == BadQueue) writer.u32(99); // trailing data invalidates the entire snapshot
        }
    } else if (command == ENQUEUE_METHOD) {
        assert(owner == Previous || owner == Legacy);
        assert(game(reader).id == 15);
        assert(reader.string() == "Fixture" && reader.string() == "https://ps4torrent.net/new.torrent");
        assert(reader.string() == "metadata" && reader.string().empty() && reader.u32() == 1);
        reader.end();
        if (owner == Legacy) {
            error = "Unsupported service command";
            return false;
        }
        writer.string("Added to Downloads.");
        edits |= 1u << command;
    } else {
        // No stale edit to another process, and no retry with a different provider.
        assert(owner == Previous);
        assert(command == PAUSE || command == RESUME || command == CANCEL ||
               command == REMOVE || command == REMOVE_DELETE);
        assert(reader.u32() == 14);
        reader.end();
        edits |= 1u << command;
    }
    reply = writer.bytes;
    return true;
}

int main() {
    ServiceClient client(".");
    Game game;
    game.id = 15;
    game.title = "Fixture";
    game.url = "https://ps4torrent.net/fixture/";
    const TorrentLink link{"Fixture", "https://ps4torrent.net/new.torrent"};
    std::string why;
    assert(client.start());
    await([] { return waiting == QUEUE; });
    assert(!client.isConnected() && !client.hasQueue());
    assert(!client.enqueue(game, link, "metadata", why, 1));
    client.remove(14, true);
    assert(client.connectionStatus().find("Background service connected") != 0);
    release();
    await([&] { return client.isConnected(); });
    assert(client.connectionStatus().find("Background service connected") == 0);

    uint64_t stamp = 0;
    std::vector<DownloadRow> jobs;
    DownloadQueueState state{};
    assert(client.snapshot(stamp, jobs, &state) && jobs.empty() && state == DownloadQueueState::Ready);
    bool running = false, current = false;
    client.workerStatus(running, current);
    assert(running && current);

    worker = Previous;
    await([&] {
        client.snapshot(stamp, jobs, &state);
        return state == DownloadQueueState::WorkerUpdate && jobs.size() == 1;
    });
    client.workerStatus(running, current);
    assert(running && !current && client.isConnected() && client.hasQueue());
    assert(jobs.front().id == 14 && jobs.front().state == DownloadState::Active);
    const auto progress = jobs.front().done;
    client.toggle(14);
    await([&] {
        client.snapshot(stamp, jobs, &state);
        return jobs.front().state == DownloadState::Paused && jobs.front().done > progress;
    });
    client.toggle(14);
    client.cancel(14);
    client.remove(14);
    client.remove(14, true);
    assert(client.enqueue(game, link, "metadata", why, 1));
    const auto expected = (1u << PAUSE) | (1u << RESUME) | (1u << CANCEL) |
                          (1u << REMOVE) | (1u << REMOVE_DELETE) | (1u << ENQUEUE_METHOD);
    await([&] { return edits == expected; });

    // A command submitted during a ping belongs to the old PID, even if the
    // new worker returns the same queue ID and speaks the same protocol.
    hold = PING;
    await([] { return waiting == PING; });
    assert(client.isConnected());
    client.remove(14, true);
    client.stopService(); // The new PID must not receive a stop meant for the previous worker.
    worker = Legacy;
    const auto beforeChange = reads.load();
    release();
    await([&] { return reads >= beforeChange + 2 && client.isConnected(); });
    client.workerStatus(running, current);
    assert(running && !current);
    assert(client.snapshot(stamp, jobs, &state) && state == DownloadQueueState::WorkerUpdate);
    // Previous v8 owners can still report accepted deletions in the queue.
    // A cancelled transfer and a failed deletion must both stay actionable.
    assert(jobs.size() == 3 && jobs[0].id == 14);
    assert(jobs[1].id == 19 && jobs[1].state == DownloadState::Cancelled);
    assert(jobs[2].id == 20 && jobs[2].state == DownloadState::Failed && !jobs[2].error.empty());
    // Nothing that would override a pending deletion may reach the legacy worker.
    client.cancel(16);
    client.remove(17, false);
    assert(client.enqueue(game, link, "metadata", why, 1));
    std::string notice;
    await([&] { return client.takeNotice(notice) && notice.find("update the BG worker") != std::string::npos; });

    // Also discard pending edits on a missed handshake, even if the original
    // worker reconnects with its PID unchanged.
    hold = QUEUE;
    await([] { return waiting == QUEUE; });
    client.remove(14, true);
    client.cancel(14);
    missedPing = true;
    release();
    await([&] { return !client.hasQueue(); });
    assert(!client.isConnected() && !client.enqueue(game, link, "metadata", why, 1));
    missedPing = false;
    await([&] { return client.hasQueue(); });

    const auto beforeBadQueue = reads.load();
    worker = BadQueue;
    await([&] { return reads >= beforeBadQueue + 2 && !client.hasQueue(); });
    assert(!client.enqueue(game, link, "metadata", why, 1));
    assert(!client.snapshot(stamp, jobs, &state) && state == DownloadQueueState::Loading);
    assert(jobs.front().id == 14);

    // Incompatible or truncated handshakes must not trigger queue reads.
    for (auto invalid : {WrongBuildProtocol, BadPing, OlderProtocol}) {
        worker = invalid;
        const auto start = pings.load();
        await([&] { return pings >= start + 2; });
        assert(!client.hasQueue() && !client.isConnected());
        assert(!client.enqueue(game, link, "metadata", why, 1));
        assert(!client.snapshot(stamp, jobs, &state) && state == DownloadQueueState::Loading);
    }
    assert(!stopped);
    client.stopService();
    await([] { return stopped.load(); });
    std::cout << "Worker controls: v8 edits, stale command rejection, method selection and explicit stop passed.\n";
}
