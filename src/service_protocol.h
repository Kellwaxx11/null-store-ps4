#pragma once
#include "download_model.h"
#include <stdint.h>
#include <cstring>
#include <stdexcept>
#include <functional>
#include <string>
namespace PortalIPC {
static const int PORT=17941;static const unsigned VERSION=9,MAX_FRAME=16*1024*1024;
enum Command {PING=1,QUEUE=2,DISCOVER=3,SOURCES=4,ENQUEUE=5,PAUSE=6,RESUME=7,CANCEL=8,STOP=9,REMOVE=10,REMOVE_DELETE=11,BUILD_ID=12,ENQUEUE_FOLDER=13,ENQUEUE_METHOD=14,VERIFY=15,SET_METHOD=16,CLEANUP_INSTALLED=17,WORKER_PAUSE=18,WORKER_RESUME=19,WORKER_EXIT=20};
// Highest command ID in protocol VERSION. 14-16 keep upstream v1.2.0 meanings; 17-20 are this port's worker commands.
static const unsigned LAST_COMMAND=WORKER_EXIT;
struct Writer {std::string bytes;void u32(uint32_t v){for(int i=3;i>=0;--i)bytes+=char(v>>(i*8));}void u64(uint64_t v){u32(v>>32);u32(v);}void string(const std::string&s){if(s.size()>MAX_FRAME)throw std::runtime_error("IPC field too large");u32(s.size());bytes+=s;}};
struct Reader {const std::string&bytes;size_t pos=0;Reader(const std::string&s):bytes(s){}uint32_t u32(){if(bytes.size()-pos<4)throw std::runtime_error("Incomplete IPC integer");uint32_t v=0;for(int i=0;i<4;++i)v=v<<8|(unsigned char)bytes[pos++];return v;}uint64_t u64(){uint64_t hi=u32();return hi<<32|u32();}std::string string(){size_t n=u32();if(n>MAX_FRAME||n>bytes.size()-pos)throw std::runtime_error("Incomplete IPC string");auto s=bytes.substr(pos,n);pos+=n;return s;}void end(){if(pos!=bytes.size())throw std::runtime_error("Unexpected IPC data");}};
inline void game(Writer&w,const Game&g){w.u32(g.id);for(auto&s:{g.title,g.year,g.size,g.url,g.image})w.string(s);}
inline Game game(Reader&r){Game g;g.id=r.u32();g.title=r.string();g.year=r.string();g.size=r.string();g.url=r.string();g.image=r.string();if(g.id<=0||g.title.empty()||(!sourceURL(g.url)&&!isDiagnosticTorrent(g.url)))throw std::runtime_error("Invalid game");return g;}
inline void row(Writer&w,const DownloadRow&j){w.u32(j.id);w.u32(j.gameId);w.u32((unsigned)j.state);for(auto&s:{j.title,j.url,j.page,j.phase,j.error,j.outputDir})w.string(s);w.u64(j.done);w.u64(j.total);w.u64(j.rate>0?uint64_t(j.rate):0);w.u32(j.peers);}
inline DownloadRow row(Reader&r){DownloadRow j;j.id=r.u32();j.gameId=r.u32();auto state=r.u32();if(state>6)throw std::runtime_error("Invalid download state");j.state=DownloadState(state);j.title=r.string();j.url=r.string();j.page=r.string();j.phase=r.string();j.error=r.string();j.outputDir=r.string();j.done=r.u64();j.total=r.u64();j.rate=r.u64();j.peers=r.u32();return j;}
// ---- Compatibility -------------------------------------------------------
// A peer is usable only when its PING answer reports exactly VERSION. Never
// compare with >=: protocol 8 (upstream v1.2.0) and protocol 11 (an earlier
// custom build) use IDs 14-17 with other meanings. PING and BUILD_ID keep the
// same meaning in every version, so they are the only commands sent before the
// check passes. The protocol number is read first and checked before anything
// else, so a reply from an incompatible peer is never parsed further.
enum class Handshake { Compatible, Incompatible, NoResponse, Malformed };
using Exchange = std::function<bool(const std::string& request, std::string& reply, std::string& error)>;
struct PeerIdentity {
    bool answered = false;     // the peer replied to PING at all
    unsigned pid = 0;          // set only for a Compatible peer
    std::string runningBuild;  // PING build string, set only for a Compatible peer
    std::string build;         // BUILD_ID build string, set only when BUILD_ID was checked
};
// True only for a peer proven to speak VERSION: commands 14-20 may be sent.
inline bool commandsKnown(Handshake state) { return state == Handshake::Compatible; }
inline Handshake probePing(const Exchange& exchange, PeerIdentity& who, std::string& error) {
    who = PeerIdentity();
    Writer w;
    w.u32(PING);
    std::string reply;
    if (!exchange(w.bytes, reply, error)) return Handshake::NoResponse;
    who.answered = true;
    try {
        Reader r(reply);
        if (r.u32() != VERSION) {
            error = "BG worker speaks a different protocol; it must be reinstalled";
            return Handshake::Incompatible;
        }
        std::string build = r.string();
        unsigned id = r.u32();
        r.end();
        if (build.empty() || id == 0) throw std::runtime_error("Malformed PING reply");
        who.pid = id;
        who.runningBuild = build;
        return Handshake::Compatible;
    } catch (const std::exception& e) {
        error = e.what();
        return Handshake::Malformed;
    }
}
inline Handshake probeBuild(const Exchange& exchange, PeerIdentity& who, std::string& error) {
    Writer w;
    w.u32(BUILD_ID);
    std::string reply;
    if (!exchange(w.bytes, reply, error)) return Handshake::NoResponse;
    try {
        Reader r(reply);
        if (r.u32() != VERSION) {
            error = "BG worker speaks a different protocol; it must be reinstalled";
            return Handshake::Incompatible;
        }
        std::string build = r.string();
        r.end();
        if (build.empty()) throw std::runtime_error("Malformed BUILD_ID reply");
        who.build = build;
        return Handshake::Compatible;
    } catch (const std::exception& e) {
        error = e.what();
        return Handshake::Malformed;
    }
}
// The store's whole check: PING, then BUILD_ID only for a Compatible peer and
// only when wantBuild(pid) asks for it. Nothing else is sent.
inline Handshake checkPeer(const Exchange& exchange, const std::function<bool(unsigned)>& wantBuild,
                           PeerIdentity& who, std::string& error) {
    Handshake state = probePing(exchange, who, error);
    if (state != Handshake::Compatible || !wantBuild(who.pid)) return state;
    return probeBuild(exchange, who, error);
}
bool sendFrame(int,const std::string&);bool receiveFrame(int,std::string&);bool request(const std::string&,std::string&,std::string&,int port=PORT);
}
