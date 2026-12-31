// Changing the method of a download, through a connected worker and without one.
#include "../src/download_controller.h"
#include "../src/download_queue.h"
#include "test_source_setup.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <thread>

using namespace PortalIPC;
static const char* const kLink = "https://example.org/1.torrent";
static std::atomic<bool> connected{true}, oldWorker{false};
static std::atomic<int> fetches{0};
static std::mutex logMutex;
static std::vector<std::string> received;

static bool got(const std::string& entry) {
    std::lock_guard<std::mutex> lock(logMutex);
    return !received.empty() && received.back() == entry;
}

template<class Condition> static void await(Condition done) {
    for (int i = 0; i < 500; ++i) {
        if (done()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(!"Method change timed out");
}

static bool fetch(const std::string& link, std::string& out, size_t, const std::string&) {
    assert(link == kLink);
    ++fetches;
    out = "d8:announce";
    return true;
}

// Job 1 never got its torrent file, job 2 stopped at its Debrid service.
bool PortalIPC::request(const std::string& bytes, std::string& reply, std::string& error, int) {
    if (!connected) {
        error = "offline";
        return false;
    }
    Reader in(bytes);
    Writer out;
    const auto op = in.u32();
    if (op == PING) {
        out.u32(VERSION);
        out.string("fixture");
        out.u32(41);
    } else if (op == BUILD_ID) {
        out.u32(VERSION);
        out.string("host-test");
    } else if (op == QUEUE) {
        out.u32(2);
        for (int id = 1; id <= 2; ++id) {
            DownloadRow job;
            job.id = id;
            job.gameId = 10 + id;
            job.title = "Fixture";
            job.page = "https://example.org/fixture";
            job.url = "https://example.org/" + std::to_string(id) + ".torrent";
            job.state = DownloadState::Failed;
            job.error = id == 1 ? "Could not reach the torrent source. Press X to retry." : "The API key was refused.";
            row(out, job);
        }
    } else if (op == SET_METHOD) {
        if (oldWorker) {
            error = "Unsupported service command";
            return false;
        }
        const auto id = in.u32();
        const auto provider = in.u32();
        std::lock_guard<std::mutex> lock(logMutex);
        received.push_back("method " + std::to_string(id) + " " + std::to_string(provider));
        out.string("The download goes on as a direct torrent.");
    } else {
        assert(op == ENQUEUE_METHOD);
        assert(game(in).id == 11 && in.string() == "Fixture" && in.string() == kLink);
        assert(in.string() == "d8:announce" && in.string().empty());
        std::lock_guard<std::mutex> lock(logMutex);
        received.push_back("enqueue 1 " + std::to_string(in.u32()));
        out.string("Queued");
    }
    in.end();
    reply = out.bytes;
    return true;
}

static void testWorker(const std::string& root) {
    DownloadController controller(root, fetch);
    assert(controller.start());
    uint64_t stamp = 0;
    std::vector<DownloadRow> jobs;
    await([&] {
        DownloadQueueState state{};
        controller.snapshot(stamp, jobs, &state);
        return state == DownloadQueueState::Ready && jobs.size() == 2;
    });
    const auto notice = [&](const std::string& expected) {
        await([&] {
            std::string text;
            return controller.takeNotice(text) && text == expected;
        });
    };
    controller.setMethod(2, 0);
    await([] { return got("method 2 0"); });
    notice("The download goes on as a direct torrent.");
    assert(fetches == 0);
    // The worker could not fetch the torrent file itself, so the store sends it along with the choice.
    controller.setMethod(1, 3);
    await([] { return got("enqueue 1 3"); });
    assert(fetches == 1);
    oldWorker = true;
    controller.setMethod(2, 4);
    notice("To change the download method, open Downloads and press L3 to update the BG worker.");
}

static void testStore(const std::string& root) {
    connected = false;
    std::filesystem::create_directories(root + "/torrents");
    DownloadRow job;
    job.id = job.gameId = 1;
    job.title = "Fixture";
    job.url = kLink;
    job.outputDir = root + "/downloads/1";
    job.state = DownloadState::Paused;
    assert(saveQueue(root + "/downloads.tsv", downloadQueue::serialize({job}), 0644));
    assert(writeFile(root + "/torrents/1.torrent.transport", "4\n"));
    DownloadController controller(root, fetch);
    assert(controller.start());
    await([&] { return controller.ownsQueue(); });
    controller.setMethod(1, 0);
    await([&] {
        std::string text;
        return controller.takeNotice(text) && text == "The download goes on as a direct torrent.";
    });
    assert(readFile(root + "/torrents/1.torrent.transport") == "0\n");
}

int main() {
    registerTestSource("fixture", "https://example.org");
    char root[] = "/tmp/nullstore-controller-method-XXXXXX";
    assert(mkdtemp(root));
    const std::string base = std::filesystem::canonical(root).string();
    testWorker(base);
    testStore(base);
    std::filesystem::remove_all(base);
    std::cout << "A download changes its method in the store and in the worker.\n";
}
