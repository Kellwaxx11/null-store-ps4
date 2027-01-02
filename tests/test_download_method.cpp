// Going on with a download through another method, with the torrent engine and the Debrid service replaced.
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

static std::atomic<int> engineRuns{0}, providerCalls{0};
static std::atomic<bool> finish{false}, indexCurrent{false};
static std::string root, folder;
static const std::string kBig = "/game/data/big.pkg", kReadme = "/game/readme.txt";

static std::string text(const std::string& path) { return readFile(folder + path); }
static bool there(const std::string& path) {
    struct stat info{};
    return stat(path.c_str(), &info) == 0;
}
// The engine must find the files where it keeps them, and no index from before a service had them. Its own
// index stays when the last of several quick choices is the method in use: the files never moved.
static int fakeRun(const char* metadata, const char* destination, const torrent_callbacks* callbacks) {
    assert(destination == folder && !there(std::string(metadata) + ".debrid"));
    assert(indexCurrent || !there(std::string(metadata) + ".resume"));
    assert(text(kReadme) == "readme" && text(kBig) == "big" && !there(folder + "/readme.txt"));
    assert(durableReplace(std::string(metadata) + ".resume", "index\n"));
    indexCurrent = true;
    ++engineRuns;
    callbacks->progress(callbacks->user, "Downloading", 9, 11, 1);
    for (int i = 0; i < 2000 && !finish && !callbacks->stopped(callbacks->user); ++i) usleep(5000);
    if (!finish) return 1;
    callbacks->progress(callbacks->user, "Downloading", 11, 11, 1);
    return 0;
}
static bool fetch(const std::string&, std::string&, size_t, const std::string&) { return false; }
static DebridNet refusingProvider() {
    DebridNet net;
    net.request = [](const std::string&, const std::string&, const std::vector<std::string>&, const std::string&,
                     std::string& out, int& status, const std::function<bool()>&) {
        // A service finds the files next to each other.
        assert(text("/readme.txt") == "readme" && text("/big.pkg") == "big" && !there(folder + "/game"));
        indexCurrent = false;
        ++providerCalls;
        out = "{\"success\":false,\"detail\":\"Refused\"}";
        status = 403;
        return true;
    };
    net.download = [](const std::string&, uint64_t, uint64_t, const std::function<bool(uint64_t, uint64_t)>&,
                      const std::function<bool(const unsigned char*, size_t)>&, const std::function<bool()>&,
                      std::string&) { return false; };
    net.sleep = [](int) {};
    return net;
}
static DownloadRow waitFor(DownloadManager& manager, const std::function<bool(const DownloadRow&)>& condition) {
    std::vector<DownloadRow> jobs;
    for (int i = 0; i < 1000; ++i) {
        uint64_t version = 0;
        manager.snapshot(version, jobs);
        if (jobs.size() == 1 && condition(jobs[0])) return jobs[0];
        usleep(5000);
    }
    fprintf(stderr, "state %d, %s, %s\n", jobs.empty() ? -1 : int(jobs[0].state), jobs.empty() ? "" : jobs[0].phase.c_str(),
            jobs.empty() ? "" : jobs[0].error.c_str());
    assert(!"the download never reached the expected state");
    return {};
}
static bool failed(const DownloadRow& job) { return job.state == DownloadState::Failed; }
static bool active(const DownloadRow& job) { return job.state == DownloadState::Active && job.done == 9; }

static std::string file(int length, const std::string& path) {
    return "d6:lengthi" + std::to_string(length) + "e4:pathl" + path + "ee";
}
static std::string torrent(const std::string& files) {
    return "d4:infod5:filesl" + files + "e4:name4:game12:piece lengthi16e6:pieces20:aaaaaaaaaaaaaaaaaaaaee";
}
// Two bytes of big.pkg have not arrived yet.
static const std::string metadata = torrent(file(5, "4:data7:big.pkg") + file(6, "10:readme.txt"));

static void testLayout() {
    folder = root + "/layout";
    assert(!mkdir(folder.c_str(), 0777));
    const auto put = [](const std::string& path, const char* content) {
        assert(writeFile(folder + path, content));
    };
    put("/big.pkg", "big");
    put("/readme.txt", "readme");
    put("/big.pkg.parts", "ranges");
    for (int turn = 0; turn < 2; ++turn) { // doing it again changes nothing
        assert(changeDownloadLayout(metadata, folder, false));
        assert(text(kBig) == "big" && text(kReadme) == "readme");
        assert(!there(folder + "/big.pkg") && !there(folder + "/readme.txt") && !there(folder + "/big.pkg.parts"));
    }
    put("/game/data/own.txt", "mine");
    for (int turn = 0; turn < 2; ++turn) {
        assert(changeDownloadLayout(metadata, folder, true));
        assert(text("/big.pkg") == "big" && text("/readme.txt") == "readme" && text("/game/data/own.txt") == "mine");
        assert(!there(folder + kBig) && !there(folder + kReadme));
    }
    // The app was closed after the first file had moved aside.
    assert(!rename((folder + "/big.pkg").c_str(), (folder + "/.moving-0").c_str()));
    assert(changeDownloadLayout(metadata, folder, false) && text(kBig) == "big" && text(kReadme) == "readme");
    assert(!there(folder + "/.moving-0"));
    // A file with the name of the torrent's folder.
    folder = root + "/same-name";
    assert(!mkdir(folder.c_str(), 0777));
    put("/game", "x");
    const auto same = torrent(file(1, "4:game"));
    assert(changeDownloadLayout(same, folder, false) && text("/game/game") == "x");
    assert(changeDownloadLayout(same, folder, true) && text("/game") == "x");
    // Two files that would get one name stay where they are: no service can deliver them.
    folder = root + "/duplicate";
    assert(!mkdir(folder.c_str(), 0777) && !mkdir((folder + "/game").c_str(), 0777) &&
           !mkdir((folder + "/game/a").c_str(), 0777));
    put("/game/x", "1");
    put("/game/a/x", "2");
    assert(changeDownloadLayout(torrent(file(1, "1:x") + file(1, "1:a1:x")), folder, true));
    assert(text("/game/x") == "1" && text("/game/a/x") == "2");
}

int main() {
    char dir[] = "/tmp/portal-download-method-XXXXXX";
    assert(mkdtemp(dir));
    root = dir;
    testLayout();
    const DebridNet net = refusingProvider();
    replaceSources({});
    registerTestSource("one", "https://example.org");
    Game game;
    game.id = 1;
    game.title = "Game";
    game.url = "https://example.org/1-game.html";
    const TorrentLink link{"one", "https://example.org/files/game.torrent"};
    std::string why;
    char hash[41];
    assert(!torrent_identity(reinterpret_cast<const unsigned char*>(metadata.data()), metadata.size(), hash));
    const std::string path = root + "/torrents/1.torrent";
    folder = root + "/downloads/1";
    // A TorBox download that stopped because the key had expired. The user has switched the service off.
    const auto prepare = [&] {
        DownloadRow row;
        row.id = 1;
        row.gameId = game.id;
        row.title = game.title;
        row.page = game.url;
        row.url = link.url;
        row.infoHash = hash;
        row.outputDir = folder;
        row.state = DownloadState::Failed;
        row.done = 4;
        row.total = 11;
        assert(system(("rm -rf '" + folder + "'").c_str()) == 0);
        mkdir((root + "/torrents").c_str(), 0777);
        mkdir((root + "/downloads").c_str(), 0777);
        assert(!mkdir(folder.c_str(), 0777));
        unlink((path + ".resume").c_str());
        assert(writeFile(path, metadata) && writeFile(path + ".transport", "4\n") && writeFile(path + ".debrid", "4\n77\n"));
        assert(writeFile(folder + "/big.pkg", "big") && writeFile(folder + "/readme.txt", "readme"));
        assert(writeFile(folder + "/big.pkg.parts", "ranges") && writeFile(root + "/debrid-keys.txt", "4=expired\n"));
        assert(saveQueue(root + "/downloads.tsv", downloadQueue::serialize({row}), 0644));
        engineRuns = providerCalls = 0;
        finish = indexCurrent = false;
    };
    {
        prepare();
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        assert(!manager.setMethod(2, 0, why) && !manager.setMethod(1, 6, why) && !manager.setMethod(1, -1, why));
        assert(why == "This download cannot use another method.");
        assert(manager.setMethod(1, 0, why) && why == "The download goes on as a direct torrent.");
        assert(waitFor(manager, active).error.empty());
        assert(readFile(path + ".transport") == "0\n" && providerCalls == 0 && engineRuns == 1);
        // Back to the service while it runs: the engine lets go of the files first.
        assert(manager.setMethod(1, 4, why) && why == "The download goes on through the Debrid service.");
        waitFor(manager, failed);
        assert(readFile(path + ".transport") == "4\n" && providerCalls > 0 && !there(path + ".resume"));
        // The last of several quick choices counts.
        for (int i = 0; i < 20; ++i) assert(manager.setMethod(1, i % 2 ? 0 : 4, why));
        waitFor(manager, active);
        for (int i = 0; i < 21; ++i) assert(manager.setMethod(1, i % 2 ? 0 : 4, why));
        waitFor(manager, failed);
        assert(readFile(path + ".transport") == "4\n");
        // A paused download goes on as well, and a finished one has nothing left to change.
        assert(manager.setMethod(1, 0, why));
        waitFor(manager, active);
        manager.setPaused(1, true);
        waitFor(manager, [](const DownloadRow& job) { return job.state == DownloadState::Paused; });
        unlink((path + ".resume").c_str());
        finish = true;
        assert(manager.setMethod(1, 0, why));
        waitFor(manager, [](const DownloadRow& job) { return job.state == DownloadState::Complete; });
        assert(!manager.setMethod(1, 4, why) && why == "This download is already finished.");
        assert(readFile(path + ".transport") == "0\n");
    }
    {
        // The console went off right after the choice: the files move when the download goes on.
        prepare();
        { DownloadManager manager(root, fetch, &net); assert(manager.setMethod(1, 0, why)); }
        assert(readFile(path + ".transport") == "0\n" && there(folder + "/big.pkg"));
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        waitFor(manager, active);
        assert(engineRuns == 1 && providerCalls == 0);
    }
    {
        // Choosing the game again with another method in the store does the same.
        prepare();
        DownloadManager manager(root, fetch, &net);
        assert(manager.start());
        assert(manager.enqueue(game, link, why, "", "", 0));
        assert(why == "Restored the existing download with the chosen method.");
        waitFor(manager, active);
        assert(!manager.enqueue(game, link, why, "", "", 4) && why.find("Already in Downloads") == 0);
        // Removed from the list while it runs, and chosen again at once.
        manager.remove(1);
        assert(manager.enqueue(game, link, why, "", "", 4));
        waitFor(manager, failed);
        assert(readFile(path + ".transport") == "4\n" && providerCalls > 0);
        // Deleting wins over a change that is still waiting.
        assert(manager.setMethod(1, 0, why));
        waitFor(manager, active);
        assert(manager.setMethod(1, 4, why));
        manager.remove(1, true);
        for (int i = 0; i < 1000 && (there(folder) || there(path + ".transport")); ++i) usleep(5000);
        assert(!there(folder) && !there(path + ".transport"));
    }
    assert(system(("rm -rf '" + root + "'").c_str()) == 0);
    puts("A download goes on with another method, and its files move to where that method keeps them.");
}
