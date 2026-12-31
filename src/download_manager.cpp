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
    const auto pinned = readFile(path + ".transport");
    if (pinned.size() == 2 && pinned[1] == '\n' && pinned[0] >= '0' && pinned[0] <= '5')
        return debridConfig(root, pinned[0] - '0');
    if (const int saved = savedDebridService(path)) return debridConfig(root, saved);
    if (job.done > 0 || downloadQueue::localTorrent(job)) return {};
    return debridConfig(root);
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
    const char* suffixes[]={".resume.tmp",".resume",".debrid",".debrid.tmp",".transport",".verified",""};
    for (const char* suffix : suffixes)
        if (unlink((meta+suffix).c_str()) && errno!=ENOENT) return false;
    return true;
}
DownloadManager::DownloadManager(std::string p,DownloadFetch f,const DebridNet* net):root(p),fetch(f),debridNet(net?net:debridNetwork()){pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);mkdir(root.c_str(),0777);mkdir((root+"/torrents").c_str(),0777);mkdir((root+"/downloads").c_str(),0777);
    int permissionError=repairSharedDownloadQueue(root);
    downloadQueue::load(root, jobs, nextId, loadError);
#ifndef PORTAL_HOST
    portalNetworkTrace("shared queue load: uid=%d jobs=%zu permission_errno=%d error=%s", getuid(), jobs.size(), permissionError, loadError.c_str());
#else
    (void)permissionError;
#endif
    for (auto& job : jobs) {
        if (job.removed || job.state != DownloadState::Complete) continue;
        const auto path = root + "/torrents/" + std::to_string(job.id) + ".torrent";
        std::string hash;
        std::map<std::string, uint64_t> files;
        if (savedDebridDownload(path) && (!readDebridReceipt(path, hash, files) || hash != job.infoHash)) {
            job.state = DownloadState::Paused;
            job.phase = "Press X to verify this saved Debrid download before installing.";
        }
    }
}
DownloadManager::~DownloadManager() {
    pthread_mutex_lock(&mutex);
    quitting=true;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
    if (started) {
        for (int i=0;i<workerCount;++i) pthread_join(workers[i],0);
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
    limitReadAt=secondsNow();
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
void DownloadManager::saveLoop() {
    pthread_mutex_lock(&mutex);
    for (;;) {
        while (!saveDirty && !saveStopping) pthread_cond_wait(&changed,&mutex);
        if (!saveDirty && saveStopping) break;
        std::string payload;
        payload.swap(pendingSave);
        const auto requests=unsavedDeletes;
        saveDirty=false;
        pthread_mutex_unlock(&mutex);
        const bool ok=saveQueue(root+"/downloads.tsv",payload,0644);
        pthread_mutex_lock(&mutex);
        savedLocked(ok,requests);
    }
    pthread_mutex_unlock(&mutex);
}
void DownloadManager::discover(const Game&g){pthread_mutex_lock(&mutex);sourceGame=g;discovery=true;sourceReady=false;links.clear();sourceError.clear();pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);}
bool DownloadManager::takeSources(std::vector<TorrentLink>&v,std::string&title,std::string&error){pthread_mutex_lock(&mutex);bool result=sourceReady;if(result){v=links;title=sourceGame.title;error=sourceError;sourceReady=false;}pthread_mutex_unlock(&mutex);return result;}
bool DownloadManager::snapshot(uint64_t&stamp,std::vector<DownloadRow>&out){pthread_mutex_lock(&mutex);bool result=stamp!=version;if(result){out.clear();for(auto&j:jobs)if(!j.removed&&!j.deleteFiles)out.push_back(j);stamp=version;}pthread_mutex_unlock(&mutex);return result;}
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
    const bool retry = existing && existing->state == DownloadState::Failed && !metadata.empty();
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
        const bool chooseMethod = provider >= 0 && (!existing ||
            (existing->removed && existing->done == 0 && existing->infoHash.empty() &&
             readFile(path + ".transport").empty() && !savedDebridService(path)));
        if (!metadata.empty() && !durableReplace(path, metadata, 0644)) {
            why = "Could not save cached torrent data for the background service.";
        } else if (chooseMethod && !durableReplace(path + ".transport", std::to_string(provider) + "\n", 0644)) {
            if (!existing && !metadata.empty()) unlink(path.c_str());
            why = "Could not save the download method. Check storage and retry.";
        } else {
            if (existing) {
                existing->removed = false;
                if (existing->state != DownloadState::Complete) {
                    existing->state = DownloadState::Queued;
                    existing->phase = "Queued for resume";
                }
                existing->error.clear();
                why = "Restored the existing download with its saved method and progress.";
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
    return false;
}
DownloadRow* DownloadManager::nextQueuedLocked() {
    // Give fresh jobs a turn first, then retry idle torrents in the order they yielded.
    DownloadRow* next=nullptr;
    for (auto& job : jobs) {
        if (job.removed || job.deleteFiles || job.state!=DownloadState::Queued || transferringLocked(job.id)) continue;
        if (!job.retryOrder) return &job;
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
        worker->yielding=isDiagnosticTorrent(job->url) || (!slotAvailable && manager->nextQueuedLocked());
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
            if (job->state!=DownloadState::Complete) job->state=DownloadState::Cancelled;
            job->phase="Removed from Downloads; files kept";
        }
        job->rate=0;
        ++version;
        saveLocked();
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&mutex);
}
void DownloadManager::toggle(int id){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j&&!j->removed&&!j->deleteFiles){if(j->state==DownloadState::Active){j->state=DownloadState::Pausing;j->phase="Pausing; keeping downloaded pieces";}else if(j->state==DownloadState::Queued){j->state=DownloadState::Paused;j->phase="Paused";}else if(j->state==DownloadState::Paused||j->state==DownloadState::Failed||j->state==DownloadState::Cancelled){j->state=DownloadState::Queued;j->phase="Queued for resume";j->error.clear();}++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
void DownloadManager::setPaused(int id,bool pause){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j&&!j->removed&&!j->deleteFiles){if(pause&&j->state==DownloadState::Active){j->state=DownloadState::Pausing;j->phase="Pausing; keeping downloaded pieces";}else if(pause&&j->state==DownloadState::Queued){j->state=DownloadState::Paused;j->phase="Paused";}else if(!pause&&(j->state==DownloadState::Paused||j->state==DownloadState::Failed||j->state==DownloadState::Cancelled)){j->state=DownloadState::Queued;j->phase="Queued for resume";j->error.clear();}++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
void DownloadManager::cancel(int id){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j&&!j->removed&&!j->deleteFiles&&j->state!=DownloadState::Complete){j->state=DownloadState::Cancelled;j->phase="Cancelled; files kept on disk";j->rate=0;++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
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
void DownloadManager::refreshLimitLocked() {
    double now = secondsNow();
    if (quitting || now - limitReadAt < 2)
        return;
    limitReadAt = now;
    int wanted = ns::loadTorrentSettings(root).activeDownloads();
    if (wanted == activeLimit)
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
    pthread_mutex_lock(&m->mutex);
    auto *j = m->findLocked(w->jobId);
    m->refreshLimitLocked();
    bool stop;
    if (w->seeding) { // the download is complete and the files are shared: stop when the job goes away, the
                      // app quits or another download is waiting for a worker
        int queued = 0, idle = 0;
        for (auto &other : m->jobs)
            if (other.state == DownloadState::Queued && !other.removed)
                ++queued;
        for (int i = 0; i < m->workerCount && i < m->activeLimit; i++)
            if (!m->workerContexts[i].jobId)
                ++idle;
        stop = m->quitting || !j || j->state != DownloadState::Complete || j->removed || j->deleteFiles ||
               queued > idle;
    } else
        stop = m->quitting || !j || j->state != DownloadState::Active ||
               (j && isDiagnosticTorrent(j->url) && j->done > 0);
    if (!stop && w->index >= m->activeLimit) {
        stop = true;
        w->overLimit = !w->seeding;
    } // the limit was lowered: this worker gives its download back to the queue
    pthread_mutex_unlock(&m->mutex);
    return stop;
}
void DownloadManager::completed(void *p) {
    auto *w = static_cast<WorkerContext *>(p);
    auto *m = w->manager;
    pthread_mutex_lock(&m->mutex);
    auto *j = m->findLocked(w->jobId);
    if (j && j->state == DownloadState::Active) {
        j->state = DownloadState::Complete;
        if (j->total)
            j->done = j->total;
        j->phase = "Seeding";
        j->rate = 0;
        j->peers = 0;
        w->seeding = true;
        m->saveLocked();
        ++m->version;
        pthread_cond_broadcast(&m->changed);
    }
    pthread_mutex_unlock(&m->mutex);
}
unsigned char* DownloadManager::http(void*p,const char*url,size_t*n){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;std::string s;*n=0;if(stopped(p)||!m->fetch(url,s,8*1024*1024,""))return 0;auto*b=static_cast<unsigned char*>(malloc(s.size()));if(!b)return 0;memcpy(b,s.data(),s.size());*n=s.size();return b;}
void DownloadManager::progress(void*p,const char*phase,uint64_t done,uint64_t total,unsigned peers){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);if(j&&j->state==DownloadState::Active){double now=secondsNow();if(done||total){j->done=done;j->total=total;}j->phase=phase;j->peers=peers;++m->version;if(now-m->lastCheckpoint>=5){m->saveLocked();m->lastCheckpoint=now;}}pthread_mutex_unlock(&m->mutex);}
void DownloadManager::traffic(void*p,uint64_t received){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);if(j&&j->state==DownloadState::Active){double now=secondsNow(),dt=now-w->rateTime;if(dt>=.4){double instant=received>=w->rateBytes?(received-w->rateBytes)/dt:0;w->rateValue=w->rateValue*.6+instant*.4;j->rate=w->rateValue;w->rateBytes=received;w->rateTime=now;++m->version;}}pthread_mutex_unlock(&m->mutex);}
void DownloadManager::error(void*p,const char*why){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);if(j)j->error=why;pthread_mutex_unlock(&m->mutex);
#ifndef PORTAL_HOST
// Record the job and a safe error category. Provider messages can include URLs or tokens.
portalNetworkTrace("download failure job=%d category=%s",w->jobId,
    strstr(why,"verif")?"verification":strstr(why,"disk")||strstr(why,"checkpoint")?"storage":
    strstr(why,"API key")?"credentials":strstr(why,"http")||strstr(why,"HTTP")?"http":"transfer");
#endif
}
void* DownloadManager::sourceEntry(void*p){static_cast<DownloadManager*>(p)->sourceLoop();return 0;}
void DownloadManager::sourceLoop(){for(;;){pthread_mutex_lock(&mutex);while(!discovery&&!quitting)pthread_cond_wait(&changed,&mutex);if(quitting){pthread_mutex_unlock(&mutex);return;}Game g=sourceGame;discovery=false;pthread_mutex_unlock(&mutex);const auto table=sourceSnapshot();const int source=table->indexForURL(g.url);std::string s;
#ifndef PORTAL_HOST
portalNetworkTrace("game-page start game=%d source=%d",g.id,source);
#endif
bool ok=source&&fetch(g.url,s,4*1024*1024,table->origin(source)+"/");auto found=ok?parseDownloadLinksWith(*table,s,source):std::vector<TorrentLink>{};std::string result=!ok?"Could not read the game page. Check internet and retry.":found.empty()?"No public torrent link found on this game page.":"ok";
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
            if (!job.deleteFiles || unsavedDeletes.count(job.id) || transferringLocked(job.id)) continue;
            id=job.id;
            dir=job.outputDir;
            break;
        }
        if (!id) {
            pthread_cond_wait(&changed,&mutex);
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
        }
        ++version;
        saveLocked();
    }
    pthread_mutex_unlock(&mutex);
}
void DownloadManager::loop(WorkerContext*worker){for(;;){
    pthread_mutex_lock(&mutex);
    DownloadRow* j=nullptr;
    while (!quitting) {
        refreshLimitLocked();
        if (worker->index<activeLimit && (j=nextQueuedLocked())) break;
        struct timespec until;
        clock_gettime(CLOCK_REALTIME,&until);
        until.tv_sec+=2;
        pthread_cond_timedwait(&changed,&mutex,&until);
    }
    if (quitting) { pthread_mutex_unlock(&mutex); return; }
    const int id=j->id;
    j->retryOrder=0;
    DownloadRow job=*j;j->state=DownloadState::Active;j->phase="Fetching torrent file";j->error.clear();j->rate=0;worker->jobId=id;worker->seeding=worker->overLimit=false;worker->rateTime=secondsNow();worker->rateBytes=0;worker->rateValue=0;++version;saveLocked();pthread_mutex_unlock(&mutex);
    std::string path=root+"/torrents/"+std::to_string(id)+".torrent";
    std::string dest = job.outputDir;
    if (dest.empty() && downloadQueue::localTorrent(job)) {
        dest = downloadQueue::existingDestination(root,id,true);
        if (!dest.empty()) {
            pthread_mutex_lock(&mutex);
            if (auto* current = findLocked(id)) { current->outputDir = dest; saveLocked(); }
            pthread_mutex_unlock(&mutex);
        }
    }
    const auto parent=dest.substr(0,dest.rfind('/'));
    const auto base=parent.substr(0,parent.rfind('/'));
    const auto volume=downloadVolume(root,base);
    bool safe=validDownloadDir(root,id,dest) && (volume==root||mountedUsbVolume(volume)) &&
        downloadDirectoryChain(base)&&downloadDirectoryChain(parent,true);
    struct stat parentInfo={};
    if(safe&&portalPathInfo(parent.c_str(),&parentInfo)==0)safe=downloadDirectoryChain(dest,true);
    std::string meta;
    int result=-1;
    if(safe)meta=readFile(path);
    else error(worker,dest.empty() ? "Select the original download location in Settings, reconnect its drive and retry." :
               "Download folder is unavailable or unsafe. Reconnect its drive and retry.");
    if(safe && meta.empty() && !sourceURL(job.url) && !isDiagnosticTorrent(job.url)) {
        error(worker,downloadQueue::localTorrent(job) ? "The recovered torrent metadata is missing. Restore its original .torrent file." :
              "Restore this catalogue source in Settings to fetch the torrent file.");
    } else if (safe && meta.empty() && !stopped(worker)) {
        if (!fetch(job.url, meta, 8 * 1024 * 1024, job.page)) {
            error(worker, "Could not reach the torrent source. Press X to retry.");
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
            } else {
                pthread_mutex_lock(&mutex);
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
                pthread_mutex_unlock(&mutex);
            }
        } else {
            error(worker, "The saved torrent metadata is damaged. The download files were preserved.");
            meta.clear();
        }
    }
    if(!meta.empty()&&!stopped(worker)){torrent_callbacks cb={worker,http,stopped,progress,error,traffic};
        // With a Debrid service chosen in Settings the service fetches the torrent and the files come from it.
        DebridConfig debrid=jobDebridConfig(root,path,job);const DebridNet*net=debridNet;
        if (!durableReplace(path+".transport",std::to_string(debrid.service)+"\n",0644)) {
            error(worker,"Could not save the download method. Check storage and retry.");
        } else if (debrid.service && (!debrid.enabled() || !net)) {
            error(worker,"The saved Debrid provider needs its API key in Settings. Press X to retry after setting it.");
        } else if(debrid.enabled()){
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
        }
        else {
            cb.yield_if_idle=yieldIfIdle;
            cb.completed=completed;
            cb.data_dir=root.c_str();
            auto options=ns::torrentOptions(ns::loadTorrentSettings(root));
            if (isDiagnosticTorrent(job.url)) options.seed_mode=0;
            cb.options=&options;
            result=torrent_run(path.c_str(),dest.c_str(),&cb);
        }
    }
    pthread_mutex_lock(&mutex);
    j=findLocked(id);
    if (j) {
        if (j->deleteFiles) {
            j->state=DownloadState::Cancelled;
            j->phase="Waiting to delete downloaded files";
        } else if (j->state==DownloadState::Pausing) {
            j->state=DownloadState::Paused;
            j->phase="Paused";
        } else if (worker->seeding && j->state==DownloadState::Complete) {
            j->phase=stateName(j->state);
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
        saveLocked();
        ++version;
    }
    worker->jobId=0;
    worker->yielding=false;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&mutex);
}}
