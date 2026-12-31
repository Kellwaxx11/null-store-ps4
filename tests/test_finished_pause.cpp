// Finished downloads stay finished, with the torrent engine and the Debrid service replaced so the timing is exact.
#include "../src/torrent.h"
static int fakeRun(const char*, const char*, const torrent_callbacks*);
#define torrent_run fakeRun
#include "../src/download_manager.cpp"
#undef torrent_run
#include "test_source_setup.h"
#undef NDEBUG
#include <atomic>
#include <cassert>
#include <functional>

static std::atomic<int> runs{0};
static int fakeRun(const char*, const char*, const torrent_callbacks* callbacks) {
    ++runs;
    // Every byte is here and the engine is about to report the download as finished.
    callbacks->progress(callbacks->user, "Downloading", 1, 1, 1);
    for (int i = 0; i < 1000 && !callbacks->stopped(callbacks->user); ++i) usleep(5000);
    return 0;
}
static bool fetch(const std::string&, std::string&, size_t, const std::string&) { return false; }
static DownloadRow waitFor(DownloadManager& manager, const std::function<bool(const DownloadRow&)>& condition) {
    std::vector<DownloadRow> jobs;
    for (int i = 0; i < 1000; ++i) {
        uint64_t version = 0;
        manager.snapshot(version, jobs);
        if (jobs.size() == 1 && condition(jobs[0])) return jobs[0];
        usleep(5000);
    }
    fprintf(stderr, "state %d, %s\n", jobs.empty() ? -1 : int(jobs[0].state), jobs.empty() ? "" : jobs[0].phase.c_str());
    assert(!"the download never reached the expected state");
    return {};
}
static bool settled(const DownloadRow& job) {
    return job.state == DownloadState::Paused || job.state == DownloadState::Complete;
}

static std::atomic<int> providerCalls{0};
static DebridNet refusingProvider() {
    DebridNet net;
    net.request = [](const std::string&, const std::string&, const std::vector<std::string>&, const std::string&,
                     std::string& out, int& status, const std::function<bool()>&) {
        ++providerCalls;
        out = "{\"success\":false,\"detail\":\"Refused\"}";
        status = 403;
        return true;
    };
    net.download = [](const std::string&, uint64_t, uint64_t, const std::function<bool(uint64_t, uint64_t)>&,
                      const std::function<bool(const unsigned char*, size_t)>&, const std::function<bool()>&,
                      std::string&) { ++providerCalls; return false; };
    net.sleep = [](int) {};
    return net;
}
static bool checkedJob(const DownloadRow& job) {
    return !job.verify && job.state != DownloadState::Queued && job.state != DownloadState::Active &&
           job.state != DownloadState::Pausing;
}

// Every byte came from a Debrid service, but there is no record of a check. That is the user's business:
// the download is finished, and only the user can start a check.
static void testUncheckedDebridDownload(const std::string& root) {
    const std::string metadata = std::string("d4:infod6:lengthi1e4:name1:x12:piece lengthi1e6:pieces20:") +
        "\x11\xf6\xad\x8e\xc5\x2a\x29\x84\xab\xaa\xfd\x7c\x3b\x51\x65\x03\x78\x5c\x20\x72" + "ee";
    char hash[41];
    assert(!torrent_identity(reinterpret_cast<const unsigned char*>(metadata.data()), metadata.size(), hash));
    const DebridNet net = refusingProvider();
    const std::string path = root + "/torrents/1.torrent", folder = root + "/downloads/1";
    const auto prepare = [&](DownloadState state, const char* content) {
        DownloadRow row;
        row.id = 1;
        row.gameId = 1;
        row.title = "Finished";
        row.page = "https://example.org/1-finished.html";
        row.url = "https://example.org/files/fixed.torrent";
        row.infoHash = hash;
        row.outputDir = folder;
        row.state = state;
        row.done = row.total = 1;
        mkdir(folder.c_str(), 0777);
        assert(writeFile(path, metadata) && writeFile(path + ".transport", "4\n") && writeFile(folder + "/x", content));
        assert(writeFile(root + "/debrid-keys.txt", "4=fixture-key\n"));
        unlink((path + ".verified").c_str());
        assert(saveQueue(root + "/downloads.tsv", downloadQueue::serialize({row}), 0644));
        providerCalls = 0;
    };
    const std::string receipt = std::string(hash) + "\nx\t1\n";
    for (const auto state : {DownloadState::Paused, DownloadState::Complete}) {
        prepare(state, "x");
        DownloadManager manager(root, fetch, &net);
        // Installable at once, before any thread runs.
        assert(waitFor(manager, checkedJob).state == DownloadState::Complete);
        assert(manager.start());
        manager.setPaused(1, false);
        manager.setPaused(1, true);
        usleep(100000);
        auto job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Complete && job.error.empty() && job.done == 1);
        assert(job.phase != "Files verified. No damage found." && readFile(path + ".verified").empty());
        // The check runs when the user asks for it, and good files need no service.
        manager.verify(1);
        job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Complete && job.phase == "Files verified. No damage found.");
        assert(readFile(path + ".verified") == receipt && providerCalls == 0 && runs == 1);
    }
    for (const auto state : {DownloadState::Cancelled, DownloadState::Failed}) {
        // Resumed by hand it is finished as well, whatever the service would answer.
        prepare(state, "x");
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        assert(waitFor(manager, checkedJob).state == state);
        manager.setPaused(1, false);
        const auto job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Complete && job.error.empty() && job.done == 1);
        assert(readFile(path + ".verified").empty() && providerCalls == 0);
    }
    {
        // A failed download whose files are gone starts again.
        prepare(DownloadState::Failed, "x");
        assert(unlink((folder + "/x").c_str()) == 0);
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        manager.setPaused(1, false);
        const auto job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Failed && job.done == 0 && providerCalls > 0);
    }
    {
        // A check that finds damage takes the bytes away and fetches them again.
        prepare(DownloadState::Complete, "y");
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        manager.verify(1);
        const auto job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Failed && job.done == 0 && providerCalls > 0);
        assert(readFile(path + ".verified").empty());
    }
    {
        // Files that cannot be read are no proof of damage.
        prepare(DownloadState::Complete, "x");
        assert(unlink((folder + "/x").c_str()) == 0 && mkdir((folder + "/x").c_str(), 0777) == 0);
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        manager.verify(1);
        const auto job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Complete && !job.error.empty() && job.done == 1 && providerCalls == 0);
        assert(rmdir((folder + "/x").c_str()) == 0);
    }
    prepare(DownloadState::Complete, "x");
    for (int turn = 0; turn < 40; ++turn) {
        // Stopping the check at any moment changes nothing.
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        manager.verify(1);
        usleep(turn % 10 * 100);
        manager.setPaused(1, true);
        const auto job = waitFor(manager, checkedJob);
        assert(job.state == DownloadState::Complete && job.done == 1 && job.error.empty() && providerCalls == 0);
    }
}

int main() {
    char dir[] = "/tmp/portal-finished-pause-XXXXXX";
    assert(mkdtemp(dir));
    const std::string root = dir;
    const std::string metadata = "d4:infod6:lengthi1e4:name1:x12:piece lengthi1e6:pieces20:aaaaaaaaaaaaaaaaaaaaee";
    replaceSources({});
    registerTestSource("one", "https://example.org");
    Game game;
    game.id = 1;
    game.title = "Finished";
    game.url = "https://example.org/1-finished.html";
    std::string why;
    {
        DownloadManager manager(root, fetch);
        const bool queued = manager.enqueue(game, {"one", "https://example.org/files/fixed.torrent"}, why, metadata);
        if (!queued) fprintf(stderr, "%s\n", why.c_str());
        assert(queued);
        assert(manager.start());
        waitFor(manager, [](const DownloadRow& job) { return job.state == DownloadState::Active && job.done == 1; });
        manager.setPaused(1, true);
        // The engine finished anyway: the game is downloaded, so it is installable and not paused.
        assert(waitFor(manager, settled).state == DownloadState::Complete);
        manager.setPaused(1, false);
        assert(waitFor(manager, settled).state == DownloadState::Complete);
        usleep(100000);
        assert(runs == 1);
    }
    {
        DownloadManager manager(root, fetch);
        assert(waitFor(manager, settled).state == DownloadState::Complete);
    }
    testUncheckedDebridDownload(root);
    std::string cleanup = "rm -rf '" + root + "'";
    assert(system(cleanup.c_str()) == 0);
    puts("Pausing a download as it finishes keeps it installable, and complete Debrid files need no service and no check.");
}
