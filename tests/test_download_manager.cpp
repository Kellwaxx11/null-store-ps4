#include "../src/download_manager.h"
#include "test_source_setup.h"
#include "../src/queue_store.h"
#include "../src/download_queue.h"
#include <cassert>
#include <atomic>
#include <ctime>
#include <thread>
#include <fcntl.h>
#include <chrono>
#include <filesystem>
#include <unistd.h>
#include <sys/stat.h>
#include <iostream>
static std::atomic<bool> fetching(false);
static void delay(int ms){struct timespec ts={ms/1000,(ms%1000)*1000000};nanosleep(&ts,0);}
static std::string identityMeta;
static bool duplicateFetch(const std::string&,std::string&out,size_t,const std::string&){out=identityMeta;return true;}
static bool fetch(const std::string&url,std::string&out,size_t,const std::string&referer){if(url.find("/files/fixed.torrent")!=std::string::npos || url.find("do=download")!=std::string::npos){assert(sourceURL(referer));fetching=true;delay(600);out="not a torrent";return true;}out="<a class=\"dl__btn\" href=\"/files/fixed.torrent\">Sugar Rush Rescue.torrent</a>";return true;}
static std::string fixedPage(){return "<a class=\"dl__btn\" href=\"/files/fixed.torrent\">Sugar Rush Rescue.torrent</a>";}
namespace fs = std::filesystem;
static std::atomic<bool> answerNow(false);
static bool deadFetch(const std::string&,std::string&,size_t,const std::string&){fetching=true;while(!answerNow)delay(5);return false;}

template<class Condition> static bool waitFor(Condition done) {
    for (int attempt=0; attempt<300; ++attempt) {
        if (done()) return true;
        delay(10);
    }
    return false;
}

// A hidden row can still have pending work. Check the files and the committed queue.
static bool deletionFinished(const std::string& root, int id) {
    const auto meta = root+"/torrents/"+std::to_string(id)+".torrent";
    if (fs::exists(defaultDownloadDir(root,id))) return false;
    for (const char* suffix : {"", ".resume", ".resume.tmp", ".transport"})
        if (fs::exists(meta+suffix)) return false;
    downloadQueue::Rows rows;
    if (!downloadQueue::snapshot(root,readFile(root+"/downloads.tsv"),rows)) return false;
    const auto saved = rows.find(id);
    return saved==rows.end() || (saved->second.removed && !saved->second.deleteFiles);
}

static std::atomic<int> blockedFetches{0};
static std::atomic<bool> releaseFetches{false};
static bool blockedFetch(const std::string& url, std::string&, size_t, const std::string&) {
    assert(url=="https://example.org/1.torrent" || url=="https://example.org/2.torrent");
    ++blockedFetches;
    while (!releaseFetches) delay(5);
    --blockedFetches;
    return false;
}

// Reading the settings can take seconds on a busy drive. A named pipe without a writer stands in for it.
static void checkSettingsReadWithoutLock() {
    char scratch[]="/tmp/nullstore-settings-XXXXXX";
    assert(mkdtemp(scratch));
    const std::string root=fs::canonical(scratch).string(), settings=root+"/torrent.txt";
    std::vector<DownloadRow> rows;
    {
        DownloadManager manager(root,blockedFetch);
        assert(manager.start());
        assert(mkfifo(settings.c_str(),0600)==0);
        std::atomic<long> longest{0};
        for (int i=0; i<60; ++i) {
            uint64_t stamp=0;
            const auto started=std::chrono::steady_clock::now();
            std::atomic<bool> returned{false};
            std::thread rescue([&]{ // lets a blocked snapshot() return, so that the test fails instead of hanging
                for (int j=0; j<100 && !returned; ++j) delay(10);
                if (returned) return;
                const int fd=open(settings.c_str(),O_WRONLY|O_NONBLOCK);
                if (fd>=0) close(fd);
            });
            manager.snapshot(stamp,rows);
            returned=true;
            rescue.join();
            const long took=std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now()-started).count();
            if (took>longest) longest=took;
            delay(40);
        }
        assert(longest<500);
        // The reader must have been at it: a writer finds the other end open.
        const int fd=open(settings.c_str(),O_WRONLY|O_NONBLOCK);
        assert(fd>=0);
        close(fd);
        assert(unlink(settings.c_str())==0);
    }
    fs::remove_all(root);
}

static void checkDeletionWhileBusy() {
    char scratch[]="/tmp/nullstore-delete-XXXXXX";
    assert(mkdtemp(scratch));
    const std::string root=fs::canonical(scratch).string(), queue=root+"/downloads.tsv";
    fs::create_directories(root+"/torrents");
    fs::create_directories(root+"/protected/downloads/6");
    assert(writeFile(root+"/protected/downloads/6/keep.bin","protected"));
    fs::create_directory_symlink(root+"/protected",root+"/redirect");
    std::vector<DownloadRow> saved;
    for (int id=1; id<=6; ++id) {
        const auto key=std::to_string(id);
        DownloadRow row;
        row.id=id;
        row.gameId=773;
        row.title="Fixture "+key;
        row.url="https://example.org/"+key+".torrent";
        row.outputDir=id==6 ? root+"/redirect/downloads/6" : defaultDownloadDir(root,id);
        row.state=id<=2 ? DownloadState::Queued : id==4 ? DownloadState::Complete : DownloadState::Paused;
        if (id>=3 && id<=5) {
            fs::create_directories(row.outputDir+"/nested");
            assert(writeFile(row.outputDir+"/nested/payload.bin","payload"));
            const auto meta=root+"/torrents/"+key+".torrent";
            assert(writeFile(meta,identityMeta) && writeFile(meta+".resume","checkpoint"));
            assert(writeFile(meta+".resume.tmp","partial") && writeFile(meta+".transport","0\n"));
        }
        saved.push_back(row);
    }
    assert(saveQueue(queue,downloadQueue::serialize(saved),0644));
    {
        DownloadManager manager(root,blockedFetch);
        assert(manager.start() && waitFor([]{return blockedFetches==2;}));
        uint64_t stamp=0;
        std::vector<DownloadRow> jobs;
        for (int id : {3,4}) {
            manager.remove(id,true);
            assert(manager.snapshot(stamp,jobs));
            assert(std::none_of(jobs.begin(),jobs.end(),[&](const DownloadRow& row){return row.id==id;}));
            assert(waitFor([&]{return deletionFinished(root,id);}));
            assert(blockedFetches==2 && !releaseFetches);
            if (id==3) assert(readFile(root+"/downloads/4/nested/payload.bin")=="payload");
        }
        manager.remove(5,false);
        assert(manager.snapshot(stamp,jobs));
        assert(std::none_of(jobs.begin(),jobs.end(),[](const DownloadRow& row){return row.id==5;}));
        manager.remove(6,true);
        assert(waitFor([&]{
            manager.snapshot(stamp,jobs);
            return std::any_of(jobs.begin(),jobs.end(),[](const DownloadRow& row){
                return row.id==6 && row.state==DownloadState::Failed && !row.deleteFiles && !row.error.empty();
            });
        }));
        assert(readFile(root+"/protected/downloads/6/keep.bin")=="protected");
        assert(blockedFetches==2);
        // An active callback still owns its files until it returns, even if a
        // late pause, cancel or keep-files command arrives during deletion.
        fs::create_directories(root+"/downloads/1");
        assert(writeFile(root+"/downloads/1/in-use.bin","active"));
        manager.remove(1,true);
        manager.toggle(1);
        manager.cancel(1);
        manager.setPaused(1,false);
        manager.remove(1,false);
        assert(waitFor([&]{
            downloadQueue::Rows rows;
            return downloadQueue::snapshot(root,readFile(queue),rows) && rows.at(1).deleteFiles;
        }));
        assert(readFile(root+"/downloads/1/in-use.bin")=="active");
        manager.snapshot(stamp,jobs);
        assert(jobs.size()==2 && jobs[0].id==2 && jobs[1].id==6);
        releaseFetches=true;
        assert(waitFor([&]{return deletionFinished(root,1);}));
    }
    assert(blockedFetches==0);
    assert(readFile(root+"/downloads/5/nested/payload.bin")=="payload");
    assert(readFile(root+"/torrents/5.torrent")==identityMeta && readFile(root+"/torrents/5.torrent.resume")=="checkpoint");
    {
        DownloadManager reopened(root,blockedFetch);
        uint64_t stamp=0;
        std::vector<DownloadRow> jobs;
        assert(reopened.startupError().empty() && reopened.snapshot(stamp,jobs));
        assert(jobs.size()==2 && jobs[0].id==2 && jobs[1].id==6);
        assert(jobs[1].state==DownloadState::Failed && !jobs[1].error.empty());
    }
    // Simulate a queue that cannot be committed. Do not start deleting data.
    assert(saveQueue(queue,downloadQueue::serialize({saved[4]}),0644));
    {
        DownloadManager manager(root,blockedFetch);
        assert(manager.start());
        fs::remove(queue+".bak");
        fs::create_directory(queue+".bak");
        manager.remove(5,true);
        std::vector<DownloadRow> jobs;
        uint64_t stamp=0;
        assert(waitFor([&]{
            manager.snapshot(stamp,jobs);
            return jobs.size()==1 && jobs.front().state==DownloadState::Failed &&
                jobs.front().error=="Queue could not be saved to disk";
        }));
        assert(readFile(root+"/downloads/5/nested/payload.bin")=="payload");
        fs::remove(queue+".bak");
    }
    // A previous owner saved a confirmed deletion before it could unlink the files.
    auto pending=saved[4];
    pending.deleteFiles=true;
    pending.state=DownloadState::Cancelled;
    assert(saveQueue(queue,downloadQueue::serialize({pending}),0644));
    {
        DownloadManager restarted(root,blockedFetch);
        assert(restarted.start());
        assert(waitFor([&]{return deletionFinished(root,5);}));
    }
    assert(deletionFinished(root,5) && readFile(root+"/protected/downloads/6/keep.bin")=="protected");
    fs::remove_all(root);
}

// The store or the worker closes while a busy site is asked for the torrent
// file: the request ends without an answer, and the download is not to blame.
static void checkQuitDuringFetch(){
    char dir[]="/tmp/portal-download-quit-XXXXXX";assert(mkdtemp(dir));const std::string root=dir;
    replaceSources({});registerTestSource("one","https://example.org");
    Game game;game.id=9;game.title="Closing";game.url="https://example.org/9-closing.html";
    const auto links=parseDownloadLinks(fixedPage(),1);assert(links.size()==1);
    std::string why;uint64_t stamp=0;std::vector<DownloadRow> rows;
    {
        DownloadManager manager(root,deadFetch);
        assert(manager.enqueue(game,links[0],why)&&manager.start());
        assert(waitFor([]{return fetching.load();}));
        manager.quit();
        answerNow=true;
        delay(200); // the rest of the program closes before the queue does
    }
    DownloadManager manager(root,deadFetch);
    assert(manager.snapshot(stamp,rows)&&rows.size()==1);
    assert(rows[0].state==DownloadState::Queued&&rows[0].error.empty());
    fetching=false;
    fs::remove_all(root);
}

static void checkDownloadSize() {
    // At 800 KiB/s the counters in two consecutive half-second snapshots should differ.
    constexpr uint64_t base = 1250ull * 1024 * 1024;
    const auto first = downloadSizeText(base);
    const auto next = downloadSizeText(base + 400 * 1024);
    assert(first == "1250.0 MB" && next == "1250.4 MB");
    assert(downloadSizeText(512) == bytesText(512));
}

int main(){checkDownloadSize();checkSettingsReadWithoutLock();checkQuitDuringFetch();replaceSources({});registerTestSource("one","https://example.org");registerTestSource("two","https://games2.example.org");auto links=parseDownloadLinks(fixedPage(),1);assert(links.size()==1);assert(links[0].url=="https://example.org/files/fixed.torrent");assert(links[0].title=="Sugar Rush Rescue.torrent");assert(parseDownloadLinks("<a class='dl__btn' href='https://evil.example/file.torrent'>No</a>",1).empty());
    auto several=parseDownloadLinks("<div class='dl__title'>One</div><a class='dl__btn' href='/index.php?do=download&amp;id=1'>Get</a><div class='dl__title'>Two</div><a href='/uploads/two.torrent'>Get</a>",1);assert(several.size()==2&&several[0].url.find("&id=1")!=std::string::npos&&several[1].url.find("two.torrent")!=std::string::npos);
    char dir[]="/tmp/portal-download-tests-XXXXXX";assert(mkdtemp(dir));std::string root=dir;Game g;g.id=773;g.title="Generated catalog fixture";g.url="https://example.org/773-sugar-rush-rescue.html";uint64_t stamp=0;std::vector<DownloadRow>jobs;std::string why;
    {DownloadManager m(root,fetch);assert(m.enqueue(g,links[0],why));assert(!m.enqueue(g,links[0],why));assert(m.snapshot(stamp,jobs)&&jobs.size()==1);m.remove(jobs[0].id);assert(m.snapshot(stamp,jobs)&&jobs.empty());assert(m.enqueue(g,links[0],why));assert(m.snapshot(stamp,jobs)&&jobs.size()==1&&jobs[0].id==1);m.toggle(jobs[0].id);assert(m.snapshot(stamp,jobs)&&jobs[0].state==DownloadState::Paused);}
    {DownloadManager m(root,fetch);stamp=0;assert(m.snapshot(stamp,jobs)&&jobs[0].state==DownloadState::Paused);assert(m.start());m.toggle(jobs[0].id);
        for(int i=0;i<100&&!fetching;i++)delay(10);assert(fetching);m.discover(g);std::vector<TorrentLink>found;std::string title,error;bool ready=false;for(int i=0;i<30;i++){if(m.takeSources(found,title,error)){ready=true;break;}delay(10);}assert(ready&&error.empty()&&found.size()==1); // discovery remains responsive during an active transfer fetch
        bool failed=false;for(int i=0;i<150;i++){m.snapshot(stamp,jobs);if(jobs[0].state==DownloadState::Failed){failed=true;break;}delay(10);}assert(failed&&!jobs[0].error.empty());m.cancel(jobs[0].id);assert(m.snapshot(stamp,jobs)&&jobs[0].state==DownloadState::Cancelled);m.toggle(jobs[0].id);m.cancel(jobs[0].id);
    }
    {DownloadManager m(root,fetch);stamp=0;assert(m.snapshot(stamp,jobs)&&jobs[0].state==DownloadState::Cancelled);}
    {
        const TorrentLink direct={"Direct transfer", "https://example.org/direct.torrent"};
        assert(writeFile(root+"/settings.txt","debrid=1\ndownload-method=2\n"));
        DownloadManager manager(root,fetch);
        assert(manager.enqueue(g,direct,why,"","",0));
        assert(readFile(root+"/torrents/2.torrent.transport")=="0\n");
        manager.remove(2);
        assert(manager.enqueue(g,direct,why,"","",1)); // added again: the method chosen now counts
        assert(readFile(root+"/torrents/2.torrent.transport")=="1\n");
        assert(unlink((root+"/torrents/2.torrent.transport").c_str())==0);
        assert(unlink((root+"/settings.txt").c_str())==0);
    }
    // Startup preserves user intent: active/queued resume; manual pause and errors do not.
    std::string states;for(int state=0;state<7;++state)states+=std::to_string(state+1)+"\t773\tFixture\thttps://example.org/index.php?do=download&id="+std::to_string(state+1)+"\t"+std::to_string(state)+"\t0\t0\t\thttps://example.org/773-test.html\n";
    assert(saveQueue(root+"/downloads.tsv",states));
    {DownloadManager m(root,fetch);stamp=0;m.snapshot(stamp,jobs);assert(jobs.size()==7);assert(jobs[0].state==DownloadState::Queued&&jobs[1].state==DownloadState::Queued);assert(jobs[2].state==DownloadState::Paused&&jobs[3].state==DownloadState::Paused);assert(jobs[4].state==DownloadState::Complete&&jobs[5].state==DownloadState::Failed&&jobs[6].state==DownloadState::Cancelled);}
    {
        const auto configured = sourceSnapshot();
        replaceSources({});
        DownloadManager m(root,fetch);
        stamp=0;
        assert(m.snapshot(stamp,jobs) && jobs.size()==7);
        assert(jobs[4].state==DownloadState::Complete);
        replaceSources(*configured);
    }
    assert(saveQueue(root+"/downloads.tsv",states));assert(writeFile(root+"/downloads.tsv","PORTAL_QUEUE_V2\tbroken\n"));
    {DownloadManager m(root,fetch);stamp=0;m.snapshot(stamp,jobs);assert(jobs.size()==7&&jobs[0].error.find("Recovered")!=std::string::npos);}
    identityMeta="d4:infod6:lengthi1e4:name1:x12:piece lengthi1e6:pieces20:aaaaaaaaaaaaaaaaaaaaee";char hash[41];assert(torrent_identity((const unsigned char*)identityMeta.data(),identityMeta.size(),hash)==0);
    checkDeletionWhileBusy();
    std::string canonical="1\t773\tOriginal torrent\thttps://example.org/original.torrent\t3\t0\t1\t\thttps://example.org/773-test.html\t"+std::string(hash)+"\t0\n";assert(saveQueue(root+"/downloads.tsv",canonical));
    {DownloadManager m(root,duplicateFetch);Game other=g;other.id=1000000137;other.url="https://games2.example.org/category/playstation-4/137-test.html";TorrentLink duplicate={"Same torrent from another source","https://games2.example.org/duplicate.torrent"};assert(m.enqueue(other,duplicate,why));assert(m.start());for(int i=0;i<100;i++){stamp=0;m.snapshot(stamp,jobs);if(jobs.size()==1)break;delay(10);}assert(jobs.size()==1&&jobs[0].id==1&&jobs[0].state==DownloadState::Paused);struct stat st;assert(stat((root+"/downloads/2").c_str(),&st)!=0);}
    for (bool removed : {false, true}) {
        const std::string saved = "3\t773\tOriginal entry\t" + links[0].url + "\t5\t0\t0\tCould not fetch a torrent file.\t" +
            g.url + "\t\t" + (removed ? "1" : "0") + "\t0\n";
        assert(saveQueue(root + "/downloads.tsv", saved));
        unlink((root + "/torrents/3.torrent").c_str());
        DownloadManager restored(root, fetch);
        assert(!restored.enqueue(g, links[0], why, "d-invalid"));
        assert(restored.enqueue(g, links[0], why, identityMeta));
        assert(readFile(root + "/torrents/3.torrent") == identityMeta);
        stamp = 0;
        assert(restored.snapshot(stamp, jobs) && jobs.size() == 1 && jobs[0].id == 3);
        assert(jobs[0].state == DownloadState::Queued && jobs[0].error.empty());
        assert(!restored.enqueue(g, links[0], why, identityMeta));
    }
    std::string legacy="1\t773\tOlder queued alias\thttps://example.org/older.torrent\t0\t0\t1\t\thttps://example.org/773-test.html\t\t0\n2\t773\tExisting known torrent\thttps://games2.example.org/known.torrent\t3\t0\t1\t\thttps://games2.example.org/category/playstation-4/137-test.html\t"+std::string(hash)+"\t0\n";assert(saveQueue(root+"/downloads.tsv",legacy));
    {DownloadManager m(root,duplicateFetch);assert(m.start());for(int i=0;i<100;i++){stamp=0;m.snapshot(stamp,jobs);if(jobs.size()==1)break;delay(10);}assert(jobs.size()==1&&jobs[0].id==2&&jobs[0].state==DownloadState::Paused);struct stat st;assert(stat((root+"/downloads/1").c_str(),&st)!=0);}
    // Delete-files removes payload, metainfo and both committed/temporary resume
    // sidecars, after the worker has stopped using them.
    assert(writeFile(root+"/torrents/2.torrent",identityMeta));assert(writeFile(root+"/torrents/2.torrent.resume","checkpoint"));assert(writeFile(root+"/torrents/2.torrent.resume.tmp","interrupted checkpoint"));
    {
        DownloadManager m(root,duplicateFetch);
        assert(m.start());
        m.remove(2,true);
        assert(waitFor([&]{return deletionFinished(root,2);}));
        stamp=0;
        assert(m.snapshot(stamp,jobs) && jobs.empty());
    }
    // Shared queue and backup stay readable under a restrictive daemon umask.
    mode_t priorMask=umask(0077);assert(writeFile(root+"/downloads.tsv.tmp","stale temporary"));
    assert(saveQueue(root+"/downloads.tsv",canonical,0644));assert(saveQueue(root+"/downloads.tsv",canonical,0644));umask(priorMask);
    struct stat queueStat;assert(stat((root+"/downloads.tsv").c_str(),&queueStat)==0&&(queueStat.st_mode&0777)==0644);assert(stat((root+"/downloads.tsv.bak").c_str(),&queueStat)==0&&(queueStat.st_mode&0777)==0644);
    assert(chmod((root+"/downloads.tsv").c_str(),0600)==0);{DownloadManager m(root,fetch);assert(m.startupError().empty());assert(stat((root+"/downloads.tsv").c_str(),&queueStat)==0&&(queueStat.st_mode&0777)==0644);}
    remove((root+"/downloads.tsv.tmp").c_str());
    // An inaccessible primary must not be replaced by an empty or stale queue.
    if(getuid()!=0){assert(chmod((root+"/downloads.tsv").c_str(),0000)==0);{DownloadManager m(root,fetch);assert(!m.startupError().empty()&&!m.start());assert(!m.enqueue(g,links[0],why)&&why==m.startupError());}assert(!saveQueue(root+"/downloads.tsv",states,0644));assert(chmod((root+"/downloads.tsv").c_str(),0644)==0);assert(loadQueue(root+"/downloads.tsv")==canonical);}
    // A queue with neither rows nor torrent metadata cannot be reconstructed.
    char emptyDir[]="/tmp/nullstore-unrecoverable-XXXXXX";assert(mkdtemp(emptyDir));
    const std::string damagedPath=std::string(emptyDir)+"/downloads.tsv";
    assert(writeFile(damagedPath,"corrupt queue kept for recovery"));
    {DownloadManager m(emptyDir,fetch);assert(!m.start()&&!m.enqueue(g,links[0],why));}
    assert(readFile(damagedPath)=="corrupt queue kept for recovery");
    remove((root+"/downloads.tsv").c_str());rmdir((root+"/torrents").c_str());rmdir((root+"/downloads").c_str());rmdir(root.c_str());std::cout<<"Portal torrent links, queue persistence, pause/resume, duplicate prevention, async discovery and failure handling passed.\n";
}
