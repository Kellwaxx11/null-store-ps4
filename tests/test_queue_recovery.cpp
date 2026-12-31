#include "../src/download_queue.h"
#include "../src/download_manager.h"
#include "test_source_setup.h"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <thread>
namespace fs = std::filesystem;

int main() {
    char scratch[]="/tmp/nullstore-queue-recovery-XXXXXX";
    assert(mkdtemp(scratch));
    const std::string root=fs::canonical(scratch).string(), queue=root+"/downloads.tsv", metaDir=root+"/torrents/";
    fs::create_directories(metaDir);
    const std::string base=root+"/custom", dir=base+"/downloads/12";
    fs::create_directories(dir);
    assert(writeFile(root+"/download-location.txt",base+"\n"));
    const std::string meta = "d4:infod6:lengthi1e4:name7:one.bin12:piece lengthi1e6:pieces20:" +
        std::string("\x11\xf6\xad\x8e\xc5\x2a\x29\x84\xab\xaa\xfd\x7c\x3b\x51\x65\x03\x78\x5c\x20\x72",20) + "ee";
    assert(writeFile(metaDir+"12.torrent",meta) && writeFile(dir+"/one.bin","x"));
    assert(writeFile(metaDir+"12.torrent.resume","saved checkpoint"));
    assert(writeFile(metaDir+"12.torrent.transport","0\n"));
    char digest[41];
    assert(torrent_identity(reinterpret_cast<const unsigned char*>(meta.data()),meta.size(),digest)==0);
    const std::string row="12\t7\tSaved title\thttps://example.org/item.torrent\t1\t1\t1\t\t\t"+
        std::string(digest)+"\t0\t1\t"+dir+"\n";
    assert(saveQueue(queue,row));
    const auto snapshot=readFile(queue);
    assert(writeFile(queue+".tmp-complete",snapshot));
    const std::string broken="PORTAL_QUEUE_V2\tbad\n"+row+"15\t";
    assert(writeFile(queue,broken) && writeFile(queue+".bak","truncated"));
    {
        DownloadManager manager(root,nullptr);
        std::vector<DownloadRow> jobs; uint64_t stamp=0;
        assert(manager.startupError().empty() && manager.start() && manager.snapshot(stamp,jobs));
        assert(jobs.size()==1 && jobs[0].id==12 && jobs[0].state==DownloadState::Paused && !jobs[0].deleteFiles);
        assert(jobs[0].outputDir==dir && jobs[0].title=="Saved title");
    }
    assert(readFile(dir+"/one.bin")=="x" && readFile(metaDir+"12.torrent.resume")=="saved checkpoint");
    bool archived=false;
    for(const auto& file : fs::directory_iterator(root)) {
        if(file.path().filename().string().find("queue-recovery-")==0) {
            archived=readFile(file.path().string()+"/downloads.tsv")==broken &&
                     readFile(file.path().string()+"/downloads.tsv.bak")=="truncated";
        }
    }
    assert(archived && !loadQueue(queue).empty());
    fs::remove(queue+".tmp-complete");
    // No snapshot survives: a hash-matched row recovers a custom folder.
    assert(writeFile(queue,broken));
    registerTestSource("fixture","https://example.org");
    const TorrentLink fresh{"New file","https://example.org/new.torrent"};
    {
        DownloadManager manager(root,nullptr);
        std::vector<DownloadRow> jobs; uint64_t stamp=0;
        assert(manager.snapshot(stamp,jobs) && jobs.size()==1 && jobs.front().outputDir==dir && jobs.front().title=="Saved title");
        Game game;
        game.id=8;
        game.title="New download";
        std::string why;
        assert(manager.enqueue(game,fresh,why));
    }
    // Reopening must preserve both the recovered download and the newly queued one.
    {
        DownloadManager manager(root,nullptr);
        std::vector<DownloadRow> jobs; uint64_t stamp=0;
        assert(manager.startupError().empty() && manager.snapshot(stamp,jobs) && jobs.size()==2);
        assert(jobs[0].id==12 && jobs[0].state==DownloadState::Paused && jobs[0].outputDir==dir);
        assert(jobs[1].id==13 && jobs[1].state==DownloadState::Queued && jobs[1].url==fresh.url);
        assert(jobs[1].outputDir==base+"/downloads/13");
        assert(readFile(dir+"/one.bin")=="x" && readFile(metaDir+"12.torrent.resume")=="saved checkpoint");
    }
    // Only metainfo remains. An absent drive stays unresolved until the original folder returns.
    assert(writeFile(queue,"bad") && writeFile(queue+".bak","bad"));
    fs::rename(base,base+"-offline");
    for(int pass=0;pass<2;pass++) {
        DownloadManager manager(root,nullptr); std::vector<DownloadRow> jobs; uint64_t stamp=0;
        assert(manager.startupError().empty() && manager.start() && manager.snapshot(stamp,jobs));
        assert(jobs.size()==1 && jobs[0].id==12 && jobs[0].outputDir.empty() && downloadQueue::localTorrent(jobs[0]));
        assert(jobs[0].state==DownloadState::Paused && jobs[0].title=="one.bin");
        if(pass) {
            fs::rename(base+"-offline",base);
            fs::create_directories(root+"/downloads/12");
            assert(downloadQueue::existingDestination(root,12).empty());
            manager.setPaused(12,false);
            for(int wait=0;wait<300;wait++) {
                manager.snapshot(stamp,jobs);
                if(jobs[0].state==DownloadState::Complete) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            assert(jobs[0].state==DownloadState::Complete && jobs[0].outputDir==dir);
        }
    }
    assert(readFile(dir+"/one.bin")=="x");
    assert(fs::is_empty(root+"/downloads/12"));
    // Removing the recovered local torrent must leave a queue that parses on
    // its own. Falling back to an older snapshot would bring the job back.
    {
        DownloadManager manager(root,nullptr);
        std::vector<DownloadRow> jobs;
        uint64_t stamp=0;
        assert(manager.startupError().empty() && manager.start() && manager.snapshot(stamp,jobs));
        assert(jobs.size()==1 && jobs[0].state==DownloadState::Complete && downloadQueue::localTorrent(jobs[0]));
        manager.remove(12,true);
        assert(manager.snapshot(stamp,jobs) && jobs.empty());
        bool finished=false;
        for (int wait=0; wait<300 && !finished; ++wait) {
            downloadQueue::Rows rows;
            finished=!fs::exists(dir) && !fs::exists(metaDir+"12.torrent") &&
                !fs::exists(metaDir+"12.torrent.resume") && !fs::exists(metaDir+"12.torrent.transport") &&
                downloadQueue::snapshot(root,readFile(queue),rows) &&
                (!rows.count(12) || (rows.at(12).removed && !rows.at(12).deleteFiles));
            if (!finished) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(finished && fs::is_empty(root+"/downloads/12"));
    }
    const auto committed=readFile(queue);
    {
        DownloadManager reopened(root,nullptr);
        std::vector<DownloadRow> jobs;
        uint64_t stamp=0;
        assert(reopened.startupError().empty() && reopened.snapshot(stamp,jobs) && jobs.empty());
        assert(readFile(queue)==committed);
    }
    fs::remove_all(root);
    std::cout<<"Queue recovery: temporary snapshot, cancelled deletion, archived originals, damaged rows, metadata-only restart and verified local resume passed.\n";
}
