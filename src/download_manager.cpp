#include "torrent_settings.h"
#include "download_manager.h"
#include "queue_store.h"
#include "download_queue.h"
#include "path_info.h"
#include "thread_start.h"
#include "debrid.h"
#include "debrid_receipt.h"
#ifndef PORTAL_HOST
#include "network_ps4.h"
#include "network_bypass.h"
#include <orbis/libkernel.h>
#include <time.h>
#endif
#include <sys/stat.h>
#include <sys/time.h>
#include <dirent.h>
#include <cstdlib>
#include <cstring>
#include <limits>
// The network a Debrid transfer uses: the console's sockets (none on the host).
static const DebridNet* debridNetwork(){
#ifndef PORTAL_HOST
    static const DebridNet net=[]{DebridNet n;
        n.request=[](const std::string&method,const std::string&url,const std::vector<std::string>&headers,const std::string&body,std::string&out,int&status,const std::function<bool()>&stopped){PortalRequest r;r.method=method;r.headers=headers;r.body=body;r.stopped=stopped;return portalSocketRequest(url,r,out,4*1024*1024,status);};
        n.download=[](const std::string&url,uint64_t offset,uint64_t end,const std::function<bool(uint64_t,uint64_t)>&begin,const std::function<bool(const unsigned char*,size_t)>&write,const std::function<bool()>&stopped,std::string&why){PortalStream s;s.offset=offset;s.end=end;s.begin=begin;s.write=write;s.stopped=stopped;return portalSocketDownload(url,s,why);};
        n.sleep=[](int ms){sceKernelUsleep(ms*1000);};
        return n;}();
    return &net;
#else
    return nullptr;
#endif
}
static double secondsNow(){struct timeval tv;gettimeofday(&tv,0);return tv.tv_sec+tv.tv_usec/1000000.;}


static int savedDebridService(const std::string& path)
{
    const auto saved = readFile(path + ".debrid");
    return saved.size() >= 3 && saved[0] >= '1' && saved[0] <= '5' && saved[1] == '\n' ? saved[0] - '0' : 0;
}

static DebridConfig jobDebridConfig(const std::string& root, const std::string& path, const DownloadRow& job)
{
    if (isDiagnosticTorrent(job.url)) return {};
    const int method = savedDownloadMethod(path);
    if (method >= 0) return debridConfig(root, method);
    if (job.done > 0 || downloadQueue::localTorrent(job)) return {};
    return debridConfig(root);
}
static std::string metadataPath(const std::string& root, int id) { return root + "/torrents/" + std::to_string(id) + ".torrent"; }
// Downloaded means every byte arrived, whatever the transfer does next. Damage that is found takes
// the affected bytes away again, so nothing else has to be asked: no service, no check of the files.
static bool downloaded(const DownloadRow& job) {
    return job.total && job.done == job.total && !job.infoHash.empty() && !isDiagnosticTorrent(job.url);
}
// The files of a direct torrent and of a Debrid download lie in different places. The record of the old
// method stays until runJob() has moved them, so a switch survives a restart.
static bool writeMethod(const std::string& path, int provider) {
    const bool debrid = savedDebridDownload(path), direct = !debrid && readFile(path + ".transport") == "0\n";
    struct stat info{};
    if (!provider && debrid && !savedDebridService(path)) {
        const auto old = readFile(path + ".transport");
        if (!durableReplace(path + ".debrid", old + "\n", 0644)) return false;
    }
    if (provider && direct && !savedDebridService(path) && portalPathInfo((path + ".resume").c_str(), &info) != 0 &&
        !durableReplace(path + ".resume", "moved\n", 0644)) return false;
    return durableReplace(path + ".transport", std::to_string(provider) + "\n", 0644);
}
static bool finishMethodChange(const std::string& path, const std::string& meta, const std::string& dest, bool debrid) {
    struct stat info{};
    if (portalPathInfo((path + (debrid ? ".resume" : ".debrid")).c_str(), &info) != 0) return errno == ENOENT;
    if (portalPathInfo(dest.c_str(), &info) == 0 && !changeDownloadLayout(meta, dest, debrid)) return false;
    // The index and the receipt describe the old files. The marker goes last.
    const char* suffixes[] = {".verified", debrid ? "" : ".resume", debrid ? ".resume" : ".debrid"};
    for (const char* suffix : suffixes)
        if (*suffix && unlink((path + suffix).c_str()) && errno != ENOENT) return false;
    return true;
}
enum { SEED_AUTO = 1, SEED_MANUAL = 2 };
static const double kSeedRetrySeconds = 60;
static void readSeedMark(const std::string& path, DownloadRow& job) {
    const auto mark = readFile(path + ".seed");
    if (mark.size() < 6 || mark.size() > 64 || (mark[0] != '1' && mark[0] != '2') || mark[1] != '\t' || mark.back() != '\n') return;
    char* end = nullptr;
    const auto uploaded = strtoull(mark.c_str() + 2, &end, 10);
    if (*end != '\t') return;
    job.seedElapsed = strtoull(end + 1, nullptr, 10);
    job.seedUploaded = uploaded;
    job.seed = mark[0] - '0';
    job.phase = "Waiting to seed";
}
static bool removeTree(const std::string&path){struct stat st;if(portalPathInfo(path.c_str(),&st)){if(errno==ENOENT)return true;if(errno==ELOOP)return unlink(path.c_str())==0;return false;}if(S_ISDIR(st.st_mode)){DIR*d=opendir(path.c_str());if(!d)return false;bool ok=true;int failure=0;for(dirent*e=readdir(d);e;e=readdir(d)){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;if(!removeTree(path+"/"+e->d_name)){ok=false;failure=errno;break;}}closedir(d);if(!ok){errno=failure?failure:EIO;return false;}return rmdir(path.c_str())==0;}return unlink(path.c_str())==0;}
static bool removeDownloadFiles(const std::string& root, int id, const std::string& dir) {
    if (!validDownloadDir(root,id,dir)) { errno=EINVAL; return false; }
    const auto parent=dir.substr(0,dir.rfind('/'));
    const auto volume=downloadVolume(root,parent.substr(0,parent.rfind('/')));
    if (volume!=root && !mountedUsbVolume(volume)) { errno=ENODEV; return false; }
    if (!downloadDirectoryChain(parent,true) || !downloadDirectoryChain(root+"/torrents",true)) return false;
    if (!removeTree(dir)) return false;
    const auto meta=root+"/torrents/"+std::to_string(id)+".torrent";
    const char* suffixes[]={".resume.tmp",".resume",".debrid",".debrid.tmp",".transport",".verified",".seed",""};
    for (const char* suffix : suffixes)
        if (unlink((meta+suffix).c_str()) && errno!=ENOENT) return false;
    return true;
}
DownloadManager::DownloadManager(std::string p,DownloadFetch f,const DebridNet* net):root(p),fetch(f),debridNet(net?net:debridNetwork()){pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);mkdir(root.c_str(),0777);mkdir((root+"/torrents").c_str(),0777);mkdir((root+"/downloads").c_str(),0777);
    int permissionError=repairSharedDownloadQueue(root);
    downloadQueue::load(root, jobs, nextId, loadError);
    uploads = ns::torrentOptions(ns::loadTorrentSettings(root)).upload != 0;
#ifndef PORTAL_HOST
    portalNetworkTrace("shared queue load: uid=%d jobs=%zu permission_errno=%d error=%s", getuid(), jobs.size(), permissionError, loadError.c_str());
#else
    (void)permissionError;
#endif
    for (auto& job : jobs) {
        // Older versions could leave a finished download paused.
        if (!job.removed && job.state == DownloadState::Paused && downloaded(job)) finishLocked(job);
        if (job.removed || job.state != DownloadState::Complete) continue;
        const auto path = metadataPath(root, job.id);
        if (!savedDebridDownload(path)) readSeedMark(path, job);
    }
}
void DownloadManager::quit() {
    MutexLock lock(mutex);
    quitting=true;
    pthread_cond_broadcast(&changed);
}
DownloadManager::~DownloadManager() {
    quit();
    if (started) {
        for (int i=0;i<workerCount;++i) pthread_join(workers[i],0);
        if (verifierStarted) pthread_join(verifyWorker,0);
        pthread_join(sourceWorker,0);
        pthread_join(cleanupWorker,0);
    }
    if (saveStarted) {
        pthread_mutex_lock(&mutex);
        saveStopping=true;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&mutex);
        pthread_join(saveWorker,0);
    }
    pthread_cond_destroy(&changed);
    pthread_mutex_destroy(&mutex);
}
bool DownloadManager::start() {
    if (!loadError.empty()) return false;
    if (started) return true;
    quitting=saveStopping=false;
    if (startThread(&saveWorker,saveEntry,this)) return false;
    saveStarted=true;
    pthread_mutex_lock(&mutex);
    activeLimit=ns::loadTorrentSettings(root).activeDownloads();
    settingsReadAt=secondsNow();
    while (workerCount<activeLimit && spawnWorkerLocked()) {}
    activeLimit=workerCount;
    const bool ready=workerCount>0;
    pthread_mutex_unlock(&mutex);
    const bool sources=ready && !startThread(&sourceWorker,sourceEntry,this);
    if (sources && !startThread(&cleanupWorker,cleanupEntry,this)) {
        started=true;
        return true;
    }
    pthread_mutex_lock(&mutex);
    quitting=true;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
    for (int i=0;i<workerCount;++i) pthread_join(workers[i],0);
    workerCount=0;
    if (sources) pthread_join(sourceWorker,0);
    pthread_mutex_lock(&mutex);
    saveStopping=true;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
    pthread_join(saveWorker,0);
    saveStarted=saveStopping=quitting=false;
    return false;
}
void* DownloadManager::entry(void*p){WorkerContext*w=static_cast<WorkerContext*>(p);w->manager->loop(w);return 0;}
void* DownloadManager::saveEntry(void*p){static_cast<DownloadManager*>(p)->saveLoop();return 0;}
DownloadRow* DownloadManager::findLocked(int id){for(auto&j:jobs)if(j.id==id)return &j;return 0;}
// Never unlink files before the queue contains the request. A later owner can
// then finish an interrupted deletion without restoring an apparently live job.
void DownloadManager::savedLocked(bool ok, const std::set<int>& requests) {
    for (int id : requests) {
        unsavedDeletes.erase(id);
        if (!ok) {
            if (auto* job=findLocked(id)) {
                job->deleteFiles=false;
                job->state=DownloadState::Failed;
                job->phase="File deletion failed";
            }
        }
    }
    if (!ok) {
        for (auto& job : jobs) if (!job.removed) job.error="Queue could not be saved to disk";
        // An update queued during the write may still contain the failed requests.
        if (saveDirty) pendingSave=downloadQueue::serialize(jobs);
        ++version;
    }
    if (!requests.empty()) pthread_cond_broadcast(&changed);
}
void DownloadManager::saveLocked() {
    if (!loadError.empty()) return;
    auto payload=downloadQueue::serialize(jobs);
    if (!saveStarted) {
        const auto requests=unsavedDeletes;
        savedLocked(saveQueue(root+"/downloads.tsv",payload,0644),requests);
        return;
    }
    pendingSave.swap(payload);
    saveDirty=true;
    pthread_cond_broadcast(&changed);
}
// What seeding has shared so far lives next to the torrent: the queue format stays readable by older versions.
void DownloadManager::seedChangedLocked(int id) {
    seedDirty.insert(id);
    if (saveStarted) pthread_cond_broadcast(&changed);
    else writeSeedMarks(takeSeedMarksLocked());
}
std::map<int,std::string> DownloadManager::takeSeedMarksLocked() {
    std::map<int,std::string> marks;
    for (int id : seedDirty) {
        const auto* job=findLocked(id);
        marks[id]=!job || job->removed || job->deleteFiles || !job->seed ? std::string() :
            std::to_string(job->seed)+"\t"+std::to_string(job->seedUploaded)+"\t"+std::to_string(job->seedElapsed)+"\n";
    }
    seedDirty.clear();
    return marks;
}
void DownloadManager::writeSeedMarks(const std::map<int,std::string>& marks) const {
    for (const auto& mark : marks) {
        const auto path=metadataPath(root,mark.first)+".seed";
        if (mark.second.empty()) unlink(path.c_str());
        else durableReplace(path,mark.second,0644);
    }
}
void DownloadManager::saveLoop() {
    pthread_mutex_lock(&mutex);
    for (;;) {
        while (!saveDirty && seedDirty.empty() && !saveStopping) pthread_cond_wait(&changed,&mutex);
        if (!saveDirty && seedDirty.empty()) break;
        const auto marks=takeSeedMarksLocked();
        const bool saveRows=saveDirty;
        std::string payload;
        std::set<int> requests;
        if (saveRows) {
            payload.swap(pendingSave);
            requests=unsavedDeletes;
            saveDirty=false;
        }
        pthread_mutex_unlock(&mutex);
        writeSeedMarks(marks);
        const bool ok=!saveRows || saveQueue(root+"/downloads.tsv",payload,0644);
        pthread_mutex_lock(&mutex);
        if (saveRows) savedLocked(ok,requests);
    }
    pthread_mutex_unlock(&mutex);
}
void DownloadManager::discover(const Game&g){pthread_mutex_lock(&mutex);sourceGame=g;discovery=true;sourceReady=false;links.clear();sourceError.clear();pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);}
bool DownloadManager::takeSources(std::vector<TorrentLink>&v,std::string&title,std::string&error){pthread_mutex_lock(&mutex);bool result=sourceReady;if(result){v=links;title=sourceGame.title;error=sourceError;sourceReady=false;}pthread_mutex_unlock(&mutex);return result;}
bool DownloadManager::snapshot(uint64_t& stamp, std::vector<DownloadRow>& out) {
    MutexLock lock(mutex); // also given back when the copy runs out of memory
    if (stamp == version) return false;
    out.clear();
    for (const auto& job : jobs)
        if (!job.removed && !job.deleteFiles) out.push_back(job);
    stamp = version;
    return true;
}
bool DownloadManager::enqueue(const Game& game, const TorrentLink& link, std::string& why,
                              const std::string& metadata, const std::string& destination, int provider) {
    if (provider < -1 || provider > 5) {
        why = "Invalid download method.";
        return false;
    }
    if (isDiagnosticTorrent(link.url)) provider = 0;
    char hash[41] = {};
    if (!metadata.empty() && (metadata.size() > 8 * 1024 * 1024 ||
        torrent_identity(reinterpret_cast<const unsigned char*>(metadata.data()), metadata.size(), hash) != 0)) {
        why = "The cached torrent file is invalid or too large.";
        return false;
    }
    pthread_mutex_lock(&mutex);
    DownloadRow* existing = nullptr;
    size_t visible = 0;
    for (auto& row : jobs) {
        if (!row.removed) ++visible;
        if (row.url == link.url && !existing) existing = &row;
    }
    const bool retry = existing && existing->state == DownloadState::Failed && (!metadata.empty() || provider >= 0);
    bool ok = false;
    if (!loadError.empty()) why = loadError;
    else if (!sourceURL(link.url) && !isDiagnosticTorrent(link.url))
        why = "Only torrents from your sources, or the built-in connection probe, can be queued.";
    else if (!existing && nextId > 1000000) why = "Download ID limit reached.";
    else if (existing && existing->deleteFiles) why = "File deletion is still in progress for this download.";
    else if (existing && !existing->removed && !retry) why = "Already in Downloads. Resume the existing entry with X.";
    else if ((!existing || existing->removed) && (visible >= 128 || (!existing && jobs.size() >= 512)))
        why = "Download history is full.";
    else if (existing && hash[0] && !existing->infoHash.empty() && existing->infoHash != hash)
        why = "This link now serves a different torrent. Choose another source.";
    else {
        std::string base;
        if (!existing) {
            base = destination.empty() ? readFile(root + "/download-location.txt") : destination;
            while (!base.empty() && (base.back() == '\n' || base.back() == '\r')) base.pop_back();
            base = migratedDownloadPath(root, base);
            if (!validDownloadBase(root, base)) base = root;
            struct stat info{};
            while (nextId <= 1000000) {
                const auto dir = base + "/downloads/" + std::to_string(nextId);
                if (portalPathInfo(dir.c_str(), &info) != 0) {
                    if (errno == ENOENT) break;
                    why = "Could not check the selected download folder. Reconnect its drive and retry.";
                    pthread_mutex_unlock(&mutex);
                    return false;
                }
                ++nextId;
            }
            if (nextId > 1000000) { why = "Download ID limit reached."; pthread_mutex_unlock(&mutex); return false; }
        }
        const int id = existing ? existing->id : nextId;
        const auto path = root + "/torrents/" + std::to_string(id) + ".torrent";
        const bool running = existing && transferringLocked(id);
        const bool chooseMethod = provider >= 0 && (!existing || existing->state != DownloadState::Complete);
        if (!metadata.empty() && !durableReplace(path, metadata, 0644)) {
            why = "Could not save cached torrent data for the background service.";
        } else if (chooseMethod && !running && !writeMethod(path, provider)) {
            if (!existing && !metadata.empty()) unlink(path.c_str());
            why = "Could not save the download method. Check storage and retry.";
        } else {
            if (existing) {
                existing->removed = false;
                if (chooseMethod && running) {
                    existing->nextMethod = provider;
                    existing->state = DownloadState::Pausing;
                    existing->phase = "Changing the download method";
                } else if (existing->state != DownloadState::Complete) {
                    existing->state = DownloadState::Queued;
                    existing->phase = "Queued for resume";
                } else existing->phase = stateName(existing->state);
                existing->error.clear();
                why = chooseMethod ? "Restored the existing download with the chosen method." :
                      "Restored the existing download with its saved method and progress.";
            } else {
                DownloadRow row;
                row.id = nextId++;
                row.gameId = game.id;
                row.title = game.title + " / " + link.title;
                row.url = link.url;
                row.page = sourceURL(game.url) ? game.url : "";
                row.outputDir = base + "/downloads/" + std::to_string(id);
                row.phase = metadata.empty() ? "Queued" : "Queued with cached torrent file";
                jobs.push_back(std::move(row));
                why = provider > 0 ? std::string("Added to Downloads via ") + debridServiceName(provider) + "." :
                      provider == 0 ? "Added to Downloads as a direct torrent." : "Added to Downloads.";
            }
#ifndef PORTAL_HOST
            portalNetworkTrace("queue metadata job=%d restored=%d handed_bytes=%zu", id, existing != nullptr, metadata.size());
#endif
            saveLocked();
            ++version;
            pthread_cond_broadcast(&changed);
            ok = true;
        }
    }
    pthread_mutex_unlock(&mutex);
    return ok;
}
bool DownloadManager::transferringLocked(int id) const {
    for (const auto& worker : workerContexts) if (worker.jobId==id) return true;
    return verifyContext.jobId==id;
}
DownloadRow* DownloadManager::nextQueuedLocked() {
    // Give fresh jobs a turn first, then retry idle torrents in the order they yielded.
    DownloadRow* next=nullptr;
    for (auto& job : jobs) {
        if (job.removed || job.deleteFiles || job.state!=DownloadState::Queued || job.verify || job.nextMethod>=0 || transferringLocked(job.id)) continue;
        if (!job.retryOrder) return &job;
        if (!next || job.retryOrder<next->retryOrder) next=&job;
    }
    return next;
}
DownloadRow* DownloadManager::nextVerifyLocked() {
    for (auto& job : jobs)
        if (job.verify && job.state==DownloadState::Queued && !job.removed && !job.deleteFiles && !transferringLocked(job.id)) return &job;
    return nullptr;
}
// Only for workers with nothing to download.
DownloadRow* DownloadManager::nextSeedLocked() {
    DownloadRow* next=nullptr;
    const double now=secondsNow();
    for (auto& job : jobs) {
        if (!job.seed || job.state!=DownloadState::Complete || job.removed || job.deleteFiles || transferringLocked(job.id)) continue;
        // A clock set back must not postpone the retry.
        if (job.seedRetryAt>now && job.seedRetryAt-now<=kSeedRetrySeconds) continue;
        if (!next || job.retryOrder<next->retryOrder) next=&job;
    }
    return next;
}
int DownloadManager::yieldIfIdle(void* p) {
    auto* worker=static_cast<WorkerContext*>(p);
    auto* manager=worker->manager;
    pthread_mutex_lock(&manager->mutex);
    const auto* job=manager->findLocked(worker->jobId);
    if (!manager->quitting && job && job->state==DownloadState::Active) {
        // A connection test needs a finite answer even with an empty queue.
        // For regular jobs, keep the swarm alive if another slot can take the work.
        bool slotAvailable=false;
        for (int i=0;i<manager->activeLimit;++i)
            if (!manager->workerContexts[i].jobId || manager->workerContexts[i].yielding) slotAvailable=true;
        // The thread that checks files hands a repair without peers back to the regular workers.
        worker->yielding=isDiagnosticTorrent(job->url) || worker==&manager->verifyContext || (!slotAvailable && manager->nextQueuedLocked());
    }
    const bool yield=worker->yielding;
    pthread_mutex_unlock(&manager->mutex);
    return yield;
}
void DownloadManager::remove(int id,bool deleteFiles) {
    pthread_mutex_lock(&mutex);
    auto* job=findLocked(id);
    if (loadError.empty() && job && !job->removed && !job->deleteFiles) {
        if (deleteFiles) {
            unsavedDeletes.insert(id);
            job->deleteFiles=true;
            job->error.clear();
            const bool active=transferringLocked(id);
            job->state=active ? DownloadState::Pausing : DownloadState::Cancelled;
            job->phase=active ? "Stopping before deleting downloaded files" : "Waiting to delete downloaded files";
        } else {
            job->removed=true;
            job->state=job->state==DownloadState::Complete || job->verify ? DownloadState::Complete : DownloadState::Cancelled;
            job->phase="Removed from Downloads; files kept";
        }
        job->verify=false;
        if (job->seed) {
            job->seed=0;
            seedChangedLocked(id);
        }
        job->rate=0;
        ++version;
        saveLocked();
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&mutex);
}
void DownloadManager::finishLocked(DownloadRow& job) {
    job.state=DownloadState::Complete;
    job.verify=false;
    job.done=job.total;
    job.phase=job.seed ? "Waiting to seed" : stateName(job.state);
    job.error.clear();
    job.rate=0;
    job.peers=0;
}
void DownloadManager::setPausedLocked(DownloadRow& job,bool pause) {
    if (job.removed || job.deleteFiles) return;
    if (job.state==DownloadState::Complete) {
        // Nothing is left to transfer: only sharing starts or stops, and the files stay installable.
        if (pause) {
            if (!job.seed) return;
            job.seed=0;
            job.phase=stateName(job.state);
            job.rate=0;
            job.peers=0;
        } else if (savedDebridDownload(metadataPath(root,job.id))) {
            job.phase="Debrid downloads are not seeded.";
        } else if (!uploads) {
            job.phase="Uploads are off in the torrent client settings.";
        } else if (job.seed) {
            return;
        } else if (job.infoHash.empty() || isDiagnosticTorrent(job.url)) {
            job.phase="This download cannot be seeded.";
        } else {
            job.seed=SEED_MANUAL;
            job.seedRetryAt=0;
            job.phase="Waiting to seed";
        }
        job.error.clear();
        seedChangedLocked(job.id);
    } else if (pause && job.state==DownloadState::Active) {
        job.state=DownloadState::Pausing;
        job.phase=job.verify ? "Stopping the file check" : "Pausing; keeping downloaded pieces";
    } else if (pause && job.state==DownloadState::Queued) {
        if (job.verify || downloaded(job)) finishLocked(job);
        else {
            job.verify=false;
            job.state=DownloadState::Paused;
            job.phase="Paused";
        }
    } else if (!pause && (job.state==DownloadState::Paused || job.state==DownloadState::Failed || job.state==DownloadState::Cancelled)) {
        // A failed job may have lost files, so runJob() looks for them first.
        if (job.state!=DownloadState::Failed && downloaded(job)) finishLocked(job);
        else {
            job.state=DownloadState::Queued;
            job.phase="Queued for resume";
            job.error.clear();
        }
    } else return;
    ++version;
    saveLocked();
    pthread_cond_broadcast(&changed);
}
void DownloadManager::toggle(int id) {
    MutexLock lock(mutex);
    if (auto* job=findLocked(id))
        setPausedLocked(*job,job->state==DownloadState::Active || job->state==DownloadState::Queued || seedingDownload(*job));
}
void DownloadManager::setPaused(int id,bool pause) {
    MutexLock lock(mutex);
    if (auto* job=findLocked(id)) setPausedLocked(*job,pause);
}
void DownloadManager::cancel(int id) {
    MutexLock lock(mutex);
    auto* job=findLocked(id);
    if (!job || job->removed || job->deleteFiles || job->state==DownloadState::Complete) return;
    if (job->verify) {
        setPausedLocked(*job,true);
        return;
    }
    job->state=DownloadState::Cancelled;
    job->phase="Cancelled; files kept on disk";
    job->rate=0;
    ++version;
    saveLocked();
    pthread_cond_broadcast(&changed);
}
// The check has its own thread, so it never waits for a download slot.
bool DownloadManager::queueCheckLocked(DownloadRow& job) {
    if (!started || quitting) return false;
    if (!verifierStarted) {
        verifyContext.manager=this;
        verifyContext.index=-1;
        verifierStarted=!startThread(&verifyWorker,entry,&verifyContext);
    }
    if (!verifierStarted) return false;
    job.verify=true;
    job.state=DownloadState::Queued;
    job.phase="Waiting to verify files";
    job.error.clear();
    job.rate=0;
    job.peers=0;
    return true;
}
// Hash every piece of a finished download and fetch again only what does not match.
void DownloadManager::verify(int id) {
    MutexLock lock(mutex);
    auto* job=findLocked(id);
    if (!started || quitting || !job || job->removed || job->deleteFiles || job->state!=DownloadState::Complete ||
        isDiagnosticTorrent(job->url)) return;
    if (!queueCheckLocked(*job)) job->error="Could not start the file check. Try again.";
    ++version;
    saveLocked();
    pthread_cond_broadcast(&changed);
}
// Go on with an unfinished download as a direct torrent (0) or through a Debrid service.
bool DownloadManager::setMethod(int id,int provider,std::string& why) {
    {
        MutexLock lock(mutex);
        auto* job=findLocked(id);
        if (!job || job->removed || job->deleteFiles || provider<0 || provider>5 || isDiagnosticTorrent(job->url)) {
            why="This download cannot use another method.";
            return false;
        }
        if (job->state==DownloadState::Complete || job->verify) {
            why="This download is already finished.";
            return false;
        }
        why=provider ? "The download goes on through the Debrid service." : "The download goes on as a direct torrent.";
        const bool changing=job->nextMethod>=0;
        job->nextMethod=provider;
        job->error.clear();
        ++version;
        if (transferringLocked(id)) {
            // Its thread applies the choice as soon as the transfer has let go of the files.
            job->state=DownloadState::Pausing;
            job->phase="Changing the download method";
            pthread_cond_broadcast(&changed);
            return true;
        }
        if (changing) return true;
        job->state=DownloadState::Paused;
    }
    applyMethod(id);
    return true;
}
// nextMethod keeps every other thread away from the download until its files are written.
void DownloadManager::applyMethod(int id) {
    MutexLock lock(mutex);
    auto* job=findLocked(id);
    while (job && job->nextMethod>=0) {
        const int provider=job->nextMethod;
        const bool deleting=job->deleteFiles;
        pthread_mutex_unlock(&mutex);
        bool ok=false;
        try {
            ok=deleting || writeMethod(metadataPath(root,id),provider);
        } catch (const std::exception&) {
        }
        pthread_mutex_lock(&mutex);
        job=findLocked(id);
        if (!job || job->nextMethod!=provider) continue; // chosen again meanwhile
        job->nextMethod=-1;
        if (!job->removed && !job->deleteFiles && job->state!=DownloadState::Complete && job->state!=DownloadState::Cancelled) {
            job->state=ok ? DownloadState::Queued : DownloadState::Failed;
            job->phase=ok ? "Queued for resume" : stateName(job->state);
            job->error=ok ? "" : "Could not save the download method. Check storage and retry.";
        }
        ++version;
        saveLocked();
        pthread_cond_broadcast(&changed);
    }
}
bool DownloadManager::spawnWorkerLocked() {
    if (quitting || workerCount >= MAX_PARALLEL_DOWNLOADS)
        return false;
    WorkerContext &c = workerContexts[workerCount];
    c.manager = this;
    c.jobId = 0;
    c.seeding = false;
    c.overLimit = false;
    c.index = workerCount;
    if (startThread(&workers[workerCount], entry, &c))
        return false;
    ++workerCount;
    return true;
}
// Settings changed in the store apply to a running queue. Their file is read without the lock: on a busy
// drive that takes seconds, and transfers and the screen need the lock all the time.
void DownloadManager::applySettingsLocked(const ns::TorrentSettings &settings) {
    uploads = ns::torrentOptions(settings).upload != 0;
    settingsReadAt = secondsNow();
    const int wanted = settings.activeDownloads();
    if (quitting || wanted == activeLimit)
        return;
    activeLimit = wanted;
    while (workerCount < activeLimit && spawnWorkerLocked()) {
    }
    if (workerCount < activeLimit)
        activeLimit = workerCount;
    ++version;
    pthread_cond_broadcast(&changed);
}
int DownloadManager::stopped(void *p) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    MutexLock lock(m->mutex);
    auto *j = m->findLocked(w->jobId);
    bool stop;
    if (w->seeding) { // the download is complete and the files are shared: stop when the job goes away, the
                      // app quits or another download is waiting for a worker
        int queued = 0, idle = 0; // a queued file check has its own thread and needs no slot
        for (auto &other : m->jobs)
            if (other.state == DownloadState::Queued && !other.verify && !other.removed)
                ++queued;
        for (int i = 0; i < m->workerCount && i < m->activeLimit; i++)
            if (!m->workerContexts[i].jobId)
                ++idle;
        stop = m->quitting || !j || j->state != DownloadState::Complete || !j->seed || j->removed || j->deleteFiles ||
               queued > idle;
    } else
        stop = m->quitting || !j || j->state != DownloadState::Active ||
               (j && isDiagnosticTorrent(j->url) && j->done > 0);
    if (!stop && w->index >= m->activeLimit) {
        stop = true;
        w->overLimit = !w->seeding;
    } // the limit was lowered: this worker gives its download back to the queue
    if (stop)
        w->halted = true;
    return stop;
}
void DownloadManager::completed(void *p) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    MutexLock lock(m->mutex);
    auto *j = m->findLocked(w->jobId);
    if (j && j->state == DownloadState::Active && !j->removed && !j->deleteFiles) {
        if (!j->seed)
            j->seed = SEED_AUTO;
        m->finishLocked(*j);
        j->phase = "Seeding";
        w->seeding = true;
        w->seedError.clear();
        m->seedChangedLocked(j->id);
        m->saveLocked();
        ++m->version;
        pthread_cond_broadcast(&m->changed);
    }
}
// The files were compared with their hashes, before anything is downloaded.
void DownloadManager::checked(void *p, uint64_t have, uint64_t total) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    MutexLock lock(m->mutex);
    auto *j = m->findLocked(w->jobId);
    if (w->seeding || have == total || !j)
        return;
    if (j->verify && w->intact)
        j->phase = "Damaged files found. Downloading the affected parts again.";
    w->intact = false;
    j->verify = false;
    j->done = have;
    j->total = total;
    ++m->version;
    m->saveLocked();
}
void DownloadManager::seeding(void *p, uint64_t uploaded, uint64_t elapsed) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    MutexLock lock(m->mutex);
    auto *j = m->findLocked(w->jobId);
    if (!w->seeding || !j || !j->seed)
        return;
    const double now = secondsNow(), spent = now - w->rateTime;
    if (w->seedSavedAt && spent > 0)
        j->rate = uploaded > j->seedUploaded ? double(uploaded - j->seedUploaded) / spent : 0;
    w->rateTime = now;
    j->seedUploaded = uploaded;
    j->seedElapsed = elapsed;
    if (!w->seedSavedAt)
        w->seedSavedAt = now;
    if (now - w->seedSavedAt >= 60 || now < w->seedSavedAt) {
        w->seedSavedAt = now;
        m->seedChangedLocked(j->id);
    }
    ++m->version;
}
// These run inside the C engine, which an exception must not cross.
unsigned char *DownloadManager::http(void *p, const char *url, size_t *n) {
    auto *m = static_cast<WorkerContext *>(p)->manager;
    *n = 0;
    try {
        std::string s;
        if (stopped(p) || !m->fetch(url, s, 8 * 1024 * 1024, "") || s.empty())
            return 0;
        auto *b = static_cast<unsigned char *>(malloc(s.size()));
        if (!b)
            return 0;
        memcpy(b, s.data(), s.size());
        *n = s.size();
        return b;
    } catch (const std::exception &) {
        return 0;
    }
}
void DownloadManager::progress(void *p, const char *phase, uint64_t done, uint64_t total, unsigned peers) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    MutexLock lock(m->mutex);
    auto *j = m->findLocked(w->jobId);
    if (!j)
        return;
    if (w->seeding) {
        if (j->state != DownloadState::Complete || !j->seed || strncmp(phase, "Seeding", 7))
            return;
        j->phase = phase;
        j->peers = peers;
        ++m->version;
        return;
    }
    if (j->state != DownloadState::Active)
        return;
    // A check counts up from zero. The files stay complete until it finds damage.
    if (!w->intact && !j->verify && (done || total)) {
        j->done = done;
        j->total = total;
    }
    j->phase = phase;
    j->peers = peers;
    ++m->version;
    // The engine keeps its own piece checkpoint; this only refreshes the numbers shown after a restart.
    const double now = secondsNow();
    if (now - m->lastCheckpoint >= 30 || now < m->lastCheckpoint) {
        m->saveLocked();
        m->lastCheckpoint = now;
    }
}
void DownloadManager::traffic(void *p, uint64_t received) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    MutexLock lock(m->mutex);
    auto *j = m->findLocked(w->jobId);
    if (!j || j->state != DownloadState::Active)
        return;
    const double now = secondsNow(), dt = now - w->rateTime;
    if (dt < 0)
        w->rateTime = now;
    if (dt < .4)
        return;
    const double instant = received >= w->rateBytes ? (received - w->rateBytes) / dt : 0;
    w->rateValue = w->rateValue * .6 + instant * .4;
    j->rate = w->rateValue;
    w->rateBytes = received;
    w->rateTime = now;
    ++m->version;
}
void DownloadManager::error(void *p, const char *why) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    {
        MutexLock lock(m->mutex);
        // Trouble while sharing says nothing about the finished download.
        if (w->seeding)
            w->seedError = why;
        else if (auto *j = m->findLocked(w->jobId))
            j->error = why;
    }
#ifndef PORTAL_HOST
    // Record the job and a safe error category. Provider messages can include URLs or tokens.
    portalNetworkTrace("download failure job=%d category=%s", w->jobId,
                       strstr(why, "verif")                                ? "verification"
                       : strstr(why, "disk") || strstr(why, "checkpoint") ? "storage"
                       : strstr(why, "API key")                           ? "credentials"
                       : strstr(why, "http") || strstr(why, "HTTP")       ? "http"
                                                                          : "transfer");
#endif
}
void* DownloadManager::sourceEntry(void*p){static_cast<DownloadManager*>(p)->sourceLoop();return 0;}
void DownloadManager::sourceLoop(){for(;;){pthread_mutex_lock(&mutex);while(!discovery&&!quitting)pthread_cond_wait(&changed,&mutex);if(quitting){pthread_mutex_unlock(&mutex);return;}Game g=sourceGame;discovery=false;pthread_mutex_unlock(&mutex);const auto table=sourceSnapshot();const int source=table->indexForURL(g.url);std::string s;
#ifndef PORTAL_HOST
portalNetworkTrace("game-page start game=%d source=%d",g.id,source);
#endif
bool ok=source&&fetch(g.url,s,4*1024*1024,table->origin(source)+"/");auto found=ok?parseDownloadLinksWith(*table,s,source):std::vector<TorrentLink>{};std::string result=!ok?"The source site did not answer. It may be busy. Try again in a moment.":found.empty()?"No public torrent link found on this game page.":"ok";
#ifndef PORTAL_HOST
portalNetworkTrace("game-page fetched game=%d source=%d ok=%d bytes=%zu links=%zu result=%s",g.id,source,ok?1:0,s.size(),found.size(),result.c_str());
#endif
pthread_mutex_lock(&mutex);if(sourceGame.id==g.id&&!discovery){links=found;sourceError=result=="ok"?"":result;sourceReady=true;}pthread_mutex_unlock(&mutex);}}
void* DownloadManager::cleanupEntry(void* p) {
    static_cast<DownloadManager*>(p)->cleanupLoop();
    return nullptr;
}
void DownloadManager::cleanupLoop() {
    pthread_mutex_lock(&mutex);
    while (!quitting) {
        // Only this thread removes files. Transfers release their job ID after
        // all callbacks and file writes have finished, even during cancellation.
        int id=0;
        std::string dir;
        for (const auto& job : jobs) {
            if (!job.deleteFiles || job.nextMethod>=0 || unsavedDeletes.count(job.id) || transferringLocked(job.id)) continue;
            id=job.id;
            dir=job.outputDir;
            break;
        }
        if (!id) {
            const double due=settingsReadAt+2-secondsNow();
            if (due<=0 || due>2) {
                pthread_mutex_unlock(&mutex);
                const auto settings=ns::loadTorrentSettings(root);
                pthread_mutex_lock(&mutex);
                applySettingsLocked(settings);
                continue;
            }
            struct timespec until;
            clock_gettime(CLOCK_REALTIME,&until);
            until.tv_sec+=2;
            pthread_cond_timedwait(&changed,&mutex,&until);
            continue;
        }
        pthread_mutex_unlock(&mutex);
        const bool ok=removeDownloadFiles(root,id,dir);
        const int code=ok ? 0 : errno;
#ifndef PORTAL_HOST
        portalNetworkTrace("file deletion job=%d errno=%d",id,code);
#endif
        pthread_mutex_lock(&mutex);
        auto* job=findLocked(id);
        if (!job) continue;
        job->deleteFiles=false;
        job->removed=ok;
        job->rate=job->peers=0;
        if (ok) {
            job->state=DownloadState::Cancelled;
            job->phase="Removed; downloaded files deleted";
            job->error.clear();
            // The hash is part of the persisted identity of a recovered torrent.
            if (!downloadQueue::localTorrent(*job)) job->infoHash.clear();
            job->done=job->total=0;
        } else {
            job->state=DownloadState::Failed;
            job->phase="File deletion failed";
            job->error="Could not delete downloaded files: "+std::string(strerror(code));
            job->done=0; // some files may be gone, so they no longer count as downloaded
        }
        ++version;
        saveLocked();
    }
    pthread_mutex_unlock(&mutex);
}
// The C engine must not see an exception. Whatever ran out of memory is tried again by the next callback.
template <auto Callback, typename... Args> static void guarded(void* p, Args... args) {
    try {
        Callback(p, args...);
    } catch (const std::exception&) {
    }
}
void DownloadManager::loop(WorkerContext*worker){for(;;){
    pthread_mutex_lock(&mutex);
    DownloadRow* j=nullptr;
    bool seed=false;
    while (!quitting) {
        if (worker==&verifyContext) {
            if ((j=nextVerifyLocked())) break;
        } else {
            if (worker->index<activeLimit) {
                if ((j=nextQueuedLocked())) break;
                if ((seed=(j=nextSeedLocked()))) break;
            }
        }
        struct timespec until;
        clock_gettime(CLOCK_REALTIME,&until);
        until.tv_sec+=2;
        pthread_cond_timedwait(&changed,&mutex,&until);
    }
    if (quitting) { pthread_mutex_unlock(&mutex); return; }
    const int id=j->id;
    const bool verifying=j->verify;
    worker->jobId=id;
    worker->seeding=seed;
    worker->intact=seed || verifying || downloaded(*j);
    worker->overLimit=worker->halted=false;
    worker->seedError.clear();
    worker->rateTime=secondsNow();
    worker->rateBytes=0;
    worker->rateValue=worker->seedSavedAt=0;
    if (!seed) {
        j->retryOrder=0;
        j->state=DownloadState::Active;
        j->phase=verifying ? "Preparing the file check" : "Fetching torrent file";
        j->error.clear();
        saveLocked();
    }
    j->rate=0;
    ++version;
    const DownloadRow job=*j;
    pthread_mutex_unlock(&mutex);
    int result=-1;
    try {
        result=runJob(worker,job);
    } catch (const std::exception&) {
        guarded<error>(worker,"Not enough memory for this transfer. Lower the active downloads in Settings and retry.");
    }
    pthread_mutex_lock(&mutex);
    j=findLocked(id);
    if (j) {
        const bool passed=result==0 && !isDiagnosticTorrent(j->url);
        const bool undamaged=j->verify; // damage ends the check and starts a repair
        if (j->deleteFiles) {
            j->state=DownloadState::Cancelled;
            j->phase="Waiting to delete downloaded files";
        } else if (worker->seeding) {
            // Sharing never changes a finished download. A check requested meanwhile starts after this.
            if (j->state==DownloadState::Complete && !j->removed) {
                if (!j->seed) j->phase=stateName(j->state);
                else if (worker->seedError==TORRENT_SEED_DAMAGED) {
                    j->seed=0;
                    j->phase=worker->seedError;
                } else if (result==0 && !worker->halted) {
                    j->seed=0;
                    j->phase="Finished seeding. Thank you for sharing.";
                } else {
                    j->phase="Waiting to seed";
                    j->retryOrder=nextRetryOrder++;
                    j->seedRetryAt=worker->halted ? 0 : secondsNow()+kSeedRetrySeconds;
                }
            }
            seedChangedLocked(id);
        } else if ((j->state==DownloadState::Active || j->state==DownloadState::Pausing) && (passed || (undamaged && worker->intact))) {
            // Finished. A check that was stopped or could not read the files found no damage, so they stay installable.
            const std::string why=j->error;
            finishLocked(*j);
            if (!passed) j->error=why;
            else if (verifying && !j->seed)
                j->phase=undamaged ? "Files verified. No damage found." : "Files repaired and verified.";
        } else if (j->state==DownloadState::Pausing) {
            if (worker->intact || downloaded(*j)) finishLocked(*j);
            else {
                j->state=DownloadState::Paused;
                j->phase="Paused";
            }
        } else if (worker->overLimit && j->state==DownloadState::Active) {
            j->state=DownloadState::Queued;
            j->phase=stateName(j->state);
        } else if (j->state==DownloadState::Active && result==TORRENT_YIELDED && !quitting) {
            if (isDiagnosticTorrent(j->url)) {
                j->state=DownloadState::Failed;
                j->phase=stateName(j->state);
                j->error="No peers answered. Retry later or try another source.";
            } else {
                j->state=DownloadState::Queued;
                j->retryOrder=nextRetryOrder++;
                j->phase="Waiting for peers. Will retry automatically.";
            }
        } else if (j->state==DownloadState::Active) {
            j->state=quitting ? DownloadState::Queued : result==0 ? DownloadState::Complete :
                result==1 ? DownloadState::Paused : DownloadState::Failed;
            j->phase=isDiagnosticTorrent(j->url)&&j->done ?
                "Connection test passed: received a verified piece from a peer" : stateName(j->state);
        }
        j->rate=0;
        j->peers=0;
        if (j->state==DownloadState::Complete) j->nextMethod=-1;
        saveLocked();
        ++version;
        if (j->nextMethod>=0) {
            pthread_mutex_unlock(&mutex);
            applyMethod(id);
            pthread_mutex_lock(&mutex);
        }
    }
    worker->jobId=0;
    worker->yielding=false;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
}}
int DownloadManager::runJob(WorkerContext* worker,const DownloadRow& job) {
    const int id=job.id;
    const bool seeds=worker->seeding;
    const std::string path=metadataPath(root,id);
    std::string dest = job.outputDir;
    if (dest.empty() && downloadQueue::localTorrent(job)) {
        dest = downloadQueue::existingDestination(root,id,true);
        if (!dest.empty()) {
            MutexLock lock(mutex);
            if (auto* current = findLocked(id)) { current->outputDir = dest; saveLocked(); }
        }
    }
    const auto parent=dest.substr(0,dest.rfind('/'));
    const auto base=parent.substr(0,parent.rfind('/'));
    const auto volume=downloadVolume(root,base);
    bool safe=validDownloadDir(root,id,dest) && (volume==root||mountedUsbVolume(volume)) &&
        downloadDirectoryChain(base)&&downloadDirectoryChain(parent,!seeds);
    struct stat parentInfo={};
    if(safe&&portalPathInfo(parent.c_str(),&parentInfo)==0)safe=downloadDirectoryChain(dest,!seeds);
    std::string meta;
    int result=-1;
    if(safe)meta=readFile(path);
    else error(worker,dest.empty() ? "Select the original download location in Settings, reconnect its drive and retry." :
               "Download folder is unavailable or unsafe. Reconnect its drive and retry.");
    if(safe && meta.empty() && worker->seeding) {
        error(worker, "The torrent metadata is missing. Verify the files to restore it.");
    } else if(safe && meta.empty() && !sourceURL(job.url) && !isDiagnosticTorrent(job.url)) {
        error(worker,downloadQueue::localTorrent(job) ? "The recovered torrent metadata is missing. Restore its original .torrent file." :
              "Restore this catalogue source in Settings to fetch the torrent file.");
    } else if (safe && meta.empty() && !stopped(worker)) {
        if (!fetch(job.url, meta, 8 * 1024 * 1024, job.page)) {
            if (!stopped(worker)) error(worker, "Could not reach the torrent source. Press X to retry.");
            meta.clear();
        } else {
            char hash[41];
            if (torrent_identity(reinterpret_cast<const unsigned char*>(meta.data()), meta.size(), hash) != 0) {
                error(worker, "The source returned an invalid torrent file. Try another source or retry.");
                meta.clear();
            } else if (!job.infoHash.empty() && job.infoHash != hash) {
                error(worker, "The source now serves a different torrent. Your saved files were preserved.");
                meta.clear();
            } else if (!durableReplace(path, meta, 0644)) {
                error(worker, "Cannot save torrent metadata to disk");
                meta.clear();
            }
        }
    }
    if (!meta.empty() && !stopped(worker)) {
        char hash[41];
        if (torrent_identity(reinterpret_cast<const unsigned char*>(meta.data()), meta.size(), hash) == 0) {
            if (!job.infoHash.empty() && job.infoHash != hash) {
                error(worker, "The torrent identity changed. The existing download files were preserved.");
                meta.clear();
            } else if (!worker->intact && !job.verify) { // a finished download already passed the duplicate check
                MutexLock lock(mutex);
                auto* current = findLocked(id);
                if (current && !current->removed && !current->deleteFiles && current->state==DownloadState::Active) {
                    current->infoHash = hash;
                    for (auto& other : jobs) {
                        if (other.id == id || other.infoHash != hash || other.deleteFiles ||
                            (other.removed && !other.done && !other.total && downloadQueue::localTorrent(other))) continue;
                        if (other.removed || other.state == DownloadState::Failed) {
                            const auto oldPath = root + "/torrents/" + std::to_string(other.id) + ".torrent";
                            if (other.state != DownloadState::Complete && !durableReplace(oldPath, meta, 0644)) {
                                if (!downloadQueue::localTorrent(*current)) current->infoHash.clear();
                                current->state = DownloadState::Failed;
                                current->error = "Cannot save torrent metadata to disk";
                                current->phase = stateName(current->state);
                                break;
                            }
                            other.removed = false;
                            if (other.state != DownloadState::Complete) other.state = DownloadState::Queued;
                            other.error.clear();
                            other.phase = "Restored existing torrent; duplicate transfer skipped";
                        }
                        if (!downloadQueue::localTorrent(*current)) current->infoHash.clear();
                        current->removed = true;
                        current->state = DownloadState::Cancelled;
                        current->error = "Duplicate torrent: using existing download #" + std::to_string(other.id);
                        break;
                    }
                    saveLocked();
                    ++version;
                }
            }
        } else {
            error(worker, "The saved torrent metadata is damaged. The download files were preserved.");
            meta.clear();
        }
    }
    if (meta.empty() || stopped(worker)) return result;
    torrent_callbacks cb={};
    cb.user=worker;
    cb.http=http;
    cb.stopped=[](void* p) -> int {
        try {
            return stopped(p);
        } catch (const std::exception&) {
            return 0;
        }
    };
    cb.progress=guarded<progress,const char*,uint64_t,uint64_t,unsigned>;
    cb.error=guarded<error,const char*>;
    cb.traffic=guarded<traffic,uint64_t>;
    cb.checked=guarded<checked,uint64_t,uint64_t>;
    auto options=ns::torrentOptions(ns::loadTorrentSettings(root));
    if (seeds) {
        // Started by hand it runs until stopped by hand, otherwise up to the limit in Settings.
        if (job.seed==SEED_MANUAL) options.seed_mode=3;
        if (!options.upload || !options.seed_mode) return 0;
        options.seed_only=1;
        options.seed_uploaded=job.seedUploaded;
        options.seed_elapsed_ms=job.seedElapsed;
    } else {
        // With a Debrid service chosen in Settings the service fetches the torrent and the files come from it.
        const DebridConfig debrid=jobDebridConfig(root,path,job);
        const DebridNet* net=debridNet;
        if (!durableReplace(path+".transport",std::to_string(debrid.service)+"\n",0644)) {
            error(worker,"Could not save the download method. Check storage and retry.");
            return -1;
        }
        if (!finishMethodChange(path,meta,dest,debrid.service!=0)) {
            error(worker,"Could not move the files for the other download method. Check the download drive and retry.");
            return -1;
        }
        if (debrid.service && (job.verify || debridFilesPresent(meta,dest))) {
            if (worker->intact && !job.verify) return 0; // finished before, and nobody asked for a check
            // The files are already here: only a repair needs the service.
            const int verified=debridVerify(meta,dest,&cb,path+".verified");
            if (verified!=DEBRID_DAMAGED) return verified;
        } else if (debrid.service && worker->intact) {
            checked(worker,0,job.total); // files are gone, so this is a download again
        }
        if (debrid.service && (!debrid.enabled() || !net)) {
            error(worker,"The saved Debrid provider needs its API key in Settings. Press X to retry after setting it.");
            return -1;
        }
        if (debrid.enabled()) {
#ifndef PORTAL_HOST
            portalNetworkTrace("debrid start job=%d service=%s",id,debridServiceName(debrid.service));
#endif
            if (unlink((path+".verified").c_str()) && errno!=ENOENT)
                error(worker,"Could not reset the old verification record. Check storage and retry.");
            else {
                DebridNet transferNet = *net;
#ifndef PORTAL_HOST
                transferNet.trace = [id, service=debrid.service](const char* operation, int status) {
                    portalNetworkTrace("debrid request failed job=%d service=%s operation=%s status=%d",
                                       id,debridServiceName(service),operation,status);
                };
                transferNet.recoveredSize = [id](size_t fileIndex, uint64_t before, uint64_t after) {
                    portalNetworkTrace("debrid legacy size recovery job=%d file=%zu old=%llu kept_for_verification=%llu",
                                       id,fileIndex,(unsigned long long)before,(unsigned long long)after);
                };
#endif
                result=debridRun(transferNet,debrid,meta,path+".debrid",dest,&cb,path+".verified");
            }
#ifndef PORTAL_HOST
            portalNetworkTrace("debrid end job=%d service=%s result=%d",id,debridServiceName(debrid.service),result);
#endif
            return result;
        }
        if (job.verify) {
            options.full_check=1;
            options.seed_mode=0;
        }
        if (isDiagnosticTorrent(job.url)) options.seed_mode=0;
    }
    cb.yield_if_idle=yieldIfIdle;
    cb.completed=guarded<completed>;
    cb.seeding=guarded<seeding,uint64_t,uint64_t>;
    cb.data_dir=root.c_str();
    cb.options=&options;
    return torrent_run(path.c_str(),dest.c_str(),&cb);
}
