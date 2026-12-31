#include "../src/download_controller.h"
#include "test_source_setup.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>

using namespace PortalIPC;
static std::atomic<bool> fetchingFirst{false}, releaseFirst{false};
static std::atomic<int> fetches{0}, enqueues{0};

template<class Condition> static void await(Condition done) {
    for (int i=0; i<500; ++i) {
        if (done()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(!"Controller retry timed out");
}

static std::string url(int id) {
    return "https://example.org/"+std::to_string(id)+".torrent";
}

static bool fetch(const std::string& link, std::string& out, size_t, const std::string&) {
    const int attempt=++fetches;
    if (attempt==1) {
        assert(link==url(1));
        fetchingFirst=true;
        await([]{return releaseFirst.load();});
    } else {
        // Job 2 was removed before its retry reached the monitor.
        assert((attempt==2 && link==url(3)) || (attempt==3 && link==url(1)));
    }
    out="d"+std::to_string(attempt);
    return true;
}

// Script a connected worker entirely in memory. An unintended restoration
// would send the first fetch result after the worker acknowledged removal.
bool PortalIPC::request(const std::string& bytes, std::string& reply, std::string&, int) {
    static bool removed[4]={};
    Reader in(bytes);
    Writer out;
    const auto op=in.u32();
    if (op==PING) {
        out.u32(VERSION);
        out.string("fixture");
        out.u32(41);
    } else if (op==BUILD_ID) {
        out.u32(VERSION);
        out.string("host-test");
    } else if (op==QUEUE) {
        out.u32(3-removed[1]-removed[2]);
        for (int id=1; id<=3; ++id) {
            if (removed[id]) continue;
            DownloadRow job;
            job.id=id;
            job.gameId=10+id;
            job.title="Fixture";
            job.page="https://example.org/fixture";
            job.url=url(id);
            job.state=DownloadState::Failed;
            job.error="Could not reach the torrent source. Press X to retry.";
            row(out,job);
        }
    } else if (op==REMOVE || op==REMOVE_DELETE) {
        const auto id=in.u32();
        assert((op==REMOVE_DELETE && id==1) || (op==REMOVE && id==2));
        removed[id]=true;
    } else {
        assert(op==ENQUEUE);
        const auto item=game(in);
        const int expected=enqueues==0 ? 3 : 1;
        assert(item.id==10+expected && in.string()=="Fixture" && in.string()==url(expected));
        assert(in.string()==(expected==3 ? "d2" : "d3"));
        out.string("Queued");
        ++enqueues;
    }
    in.end();
    reply=out.bytes;
    return true;
}

int main() {
    registerTestSource("fixture","https://example.org");
    char root[]="/tmp/nullstore-controller-retry-XXXXXX";
    assert(mkdtemp(root));
    {
        DownloadController controller(root,fetch);
        assert(controller.start());
        uint64_t stamp=0;
        std::vector<DownloadRow> jobs;
        auto visible=[&](size_t count) {
            DownloadQueueState state{};
            controller.snapshot(stamp,jobs,&state);
            return state==DownloadQueueState::Ready && jobs.size()==count;
        };
        await([&]{return visible(3);});
        controller.toggle(1);
        await([]{return fetchingFirst.load();});
        controller.toggle(2);
        controller.toggle(3);
        controller.remove(1,true);
        controller.remove(2,false);
        await([&]{return visible(1) && jobs.front().id==3;});
        // An intentional new request for the same URL is distinct from the
        // cancelled retry, even before the old fetch returns.
        Game again;
        again.id=11;
        again.title="Fixture";
        again.url="https://example.org/fixture";
        std::string why;
        assert(controller.enqueue(again,{"Fixture",url(1)},why));
        releaseFirst=true;
        await([]{return enqueues==2;});
    }
    assert(fetches==3 && enqueues==2);
    std::filesystem::remove_all(root);
}
