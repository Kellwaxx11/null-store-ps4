#include <algorithm>
#include "download_manager.h"
#include "shared_dir.h"
#include "queue_store.h"
#include "download_paths.h"
#include "path_info.h"
#include "install_cleanup.h"
#include "debrid.h"
#include "installer.h"
#include "torrent_settings.h"
#include "install_log.h"
#ifndef PORTAL_HOST
#include "network_ps4.h"
#include "network_bypass.h"
#include "core/Log.h"
#include <time.h>
#endif
#include <sys/stat.h>
#include <sys/time.h>
#include <dirent.h>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <limits>
// Debrid API requests use the socket client; file HEAD/ranges use native SceHttp.
static const DebridNet* debridNetwork(){
#ifndef PORTAL_HOST
    static const DebridNet net=[]{DebridNet n;
        n.request=[](const std::string&method,const std::string&url,const std::vector<std::string>&headers,const std::string&body,std::string&out,int&status){PortalRequest r;r.method=method;r.headers=headers;r.body=body;return portalSocketRequest(url,r,out,4*1024*1024,status);};
        n.head=[](const std::string&url,std::map<std::string,std::string>&headers,int&status,std::string&why){return portalNetworkHead(url,headers,status,why);};
        n.download=[](const std::string&url,uint64_t offset,uint64_t end,const std::function<bool(uint64_t,uint64_t)>&begin,const std::function<bool(const unsigned char*,size_t)>&write,const std::function<bool()>&stopped,std::string&why){PortalStream s;s.offset=offset;s.end=end;s.begin=begin;s.write=write;s.stopped=stopped;return portalNetworkDownload(url,s,why);};
        n.queuePackage=[](const std::string&url,const std::string&contentId,const std::string&contentName,uint64_t packageSize,std::string&why){const bool ok=ps4QueueDirectDownload(url,contentId,contentName,packageSize,why);if(!ok)portalNetworkTrace("BGFT direct package task failed; falling back to NULL_store downloader: %s",why.c_str());return ok;};
        n.log=[](const std::string&message){NS_LOG_INFO("Debrid: %s",message.c_str());};
        n.sleep=[](int ms){struct timespec t={ms/1000,(long)(ms%1000)*1000000L};nanosleep(&t,0);};
        return n;}();
    return &net;
#else
    return nullptr;
#endif
}
static double secondsNow(){struct timeval tv;gettimeofday(&tv,0);return tv.tv_sec+tv.tv_usec/1000000.;}
static std::string field(std::string s){for(char&c:s)if(c=='\t'||c=='\r'||c=='\n')c=' ';return s;}
static bool removeTree(const std::string&path){struct stat st;if(portalPathInfo(path.c_str(),&st)){if(errno==ENOENT)return true;if(errno==ELOOP)return unlink(path.c_str())==0;return false;}if(S_ISDIR(st.st_mode)){DIR*d=opendir(path.c_str());if(!d)return false;bool ok=true;int failure=0;for(dirent*e=readdir(d);e;e=readdir(d)){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;if(!removeTree(path+"/"+e->d_name)){ok=false;failure=errno;break;}}closedir(d);if(!ok){errno=failure?failure:EIO;return false;}return rmdir(path.c_str())==0;}return unlink(path.c_str())==0;}
static bool removeDownloadFiles(const std::string&root,int id,const std::string&downloadDir){if(!validDownloadDir(root,id,downloadDir)){errno=EINVAL;return false;}std::string meta=root+"/torrents/"+std::to_string(id)+".torrent";if(!downloadDirectoryChain(downloadDir.substr(0,downloadDir.rfind('/')),true))return false;if(!removeTree(downloadDir))return false;const char*suffixes[]={".resume.tmp",".resume",".debrid",".debrid.tmp",""};for(const char*suffix:suffixes)if(unlink((meta+suffix).c_str())&&errno!=ENOENT)return false;return true;}
static bool removeInstalledDownloadFolder(const std::string&root,int id,const std::string&downloadDir){if(!validDownloadDir(root,id,downloadDir)||!downloadDirectoryChain(downloadDir)){errno=EINVAL;return false;}return removeTree(downloadDir);}
static bool hasPackageFiles(const std::string&directory,bool&found,int depth=0,int*entries=nullptr){int localEntries=0;if(!entries)entries=&localEntries;if(depth>32||*entries>8192){errno=EOVERFLOW;return false;}DIR*d=opendir(directory.c_str());if(!d)return false;bool ok=true;int failure=0;for(dirent*e=readdir(d);e;e=readdir(d)){if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;if(++*entries>8192){ok=false;failure=EOVERFLOW;break;}const std::string path=directory+"/"+e->d_name;struct stat info={};if(portalPathInfo(path.c_str(),&info)){if(errno==ELOOP||errno==ENOENT)continue;ok=false;failure=errno;break;}if(S_ISDIR(info.st_mode)){if(!hasPackageFiles(path,found,depth+1,entries)){ok=false;failure=errno;break;}}else if(S_ISREG(info.st_mode)){std::string name=e->d_name;for(char&c:name)c=static_cast<char>(tolower(static_cast<unsigned char>(c)));if(name.size()>=4&&name.compare(name.size()-4,4,".pkg")==0)found=true;}}closedir(d);if(!ok)errno=failure?failure:EIO;return ok;}
DownloadManager::DownloadManager(std::string p,DownloadFetch f):root(p),fetch(f){pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);mkdir(root.c_str(),0777);mkdir((root+"/torrents").c_str(),0777);makeSharedDirectory((root+"/downloads").c_str());
    int permissionError=repairSharedDownloadQueue(root);
    bool recovered=false;auto s=loadQueue(root+"/downloads.tsv",&recovered,&loadError);
#ifndef PORTAL_HOST
    portalNetworkTrace("shared queue load: root=%s uid=%d bytes=%zu recovered=%d permission_errno=%d error=%s",root.c_str(),getuid(),s.size(),recovered,permissionError,loadError.c_str());
#else
    (void)permissionError;
#endif
    size_t p0=0;
    while(p0<s.size()&&jobs.size()<512){
        auto end=s.find('\n',p0);if(end==std::string::npos)end=s.size();
        auto line=s.substr(p0,end-p0);p0=end+1;
        std::vector<std::string>v;size_t k=0;
        for(;;){auto e=line.find('\t',k);v.push_back(line.substr(k,e-k));if(e==std::string::npos)break;k=e+1;}
        if(v.size()<8||v.size()>14)continue;
        DownloadRow j;j.id=atoi(v[0].c_str());j.gameId=atoi(v[1].c_str());j.title=v[2];j.url=v[3];
        int state=atoi(v[4].c_str());
        if(j.id<=0||j.id>1000000||j.gameId<=0||
           ((!isMagnetLink(j.url)&&(j.url.compare(0,8,"https://")!=0||urlHost(j.url).empty()))||
            j.url.find_first_of("\r\n\t ")!=std::string::npos)||state<0||state>7)continue;
        bool duplicate=false;for(auto&other:jobs)if(other.id==j.id)duplicate=true;
        if(duplicate)continue;
        j.state=state==int(DownloadState::Active)||state==int(DownloadState::Queued)?DownloadState::Queued:
                state==int(DownloadState::Pausing)?DownloadState::Paused:DownloadState(state);
        j.done=strtoull(v[5].c_str(),0,10);j.total=strtoull(v[6].c_str(),0,10);if(j.done>j.total)j.done=0;
        j.error=v[7];j.page=v.size()>=9&&sourceURL(v[8])?v[8]:"";
        j.infoHash=v.size()>=10?v[9]:"";j.removed=v.size()>=11&&v[10]=="1";
        j.deleteFiles=v.size()>=12&&v[11]=="1";
        auto savedDir=v.size()>=13?migratedDownloadPath(root,v[12]):std::string();
        j.outputDir=validDownloadDir(root,j.id,savedDir)?savedDir:defaultDownloadDir(root,j.id);
        j.deleteAfterInstall=j.deleteFiles&&v.size()>=14&&v[13]=="1";
        if(j.deleteFiles){j.state=DownloadState::Cancelled;j.phase=j.deleteAfterInstall?
                "Installed; waiting to remove download folder":"Delete pending; waiting for worker";}
        else if(j.removed&&j.state!=DownloadState::Complete)j.state=DownloadState::Cancelled;
        if(j.phase.empty())j.phase=j.state==DownloadState::Queued?
                "Resuming saved download; checking existing pieces":
                j.state==DownloadState::Paused?"Paused by you. Press X to resume.":stateName(j.state);
        if(recovered)j.error="Recovered saved queue from backup";
        jobs.push_back(j);nextId=std::max(nextId,j.id+1);
    }
    // Removed rows stay so that the same link restores its download, but the
    // list holds 512 rows: when it fills, the oldest removed rows go.
    for(size_t i=0;jobs.size()>400&&i<jobs.size();){if(jobs[i].removed&&!jobs[i].deleteFiles)jobs.erase(jobs.begin()+i);else ++i;}
}
DownloadManager::~DownloadManager(){pthread_mutex_lock(&mutex);quitting=true;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);if(started){for(int i=0;i<workerCount;i++)pthread_join(workers[i],0);pthread_join(sourceWorker,0);}if(saveStarted){pthread_mutex_lock(&mutex);saveStopping=true;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);pthread_join(saveWorker,0);}pthread_cond_destroy(&changed);pthread_mutex_destroy(&mutex);}
bool DownloadManager::start(){if(!loadError.empty())return false;if(started)return true;quitting=false;saveStopping=false;if(pthread_create(&saveWorker,0,saveEntry,this))return false;saveStarted=true;
    activeLimit=ns::loadTorrentSettings(root).activeDownloads();limitReadAt=secondsNow();
    pthread_mutex_lock(&mutex);while(workerCount<activeLimit&&spawnWorkerLocked()){}if(!workerCount)activeLimit=0;pthread_mutex_unlock(&mutex);
    auto fail=[&](){pthread_mutex_lock(&mutex);quitting=true;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);for(int i=0;i<workerCount;i++)pthread_join(workers[i],0);workerCount=0;quitting=false;pthread_mutex_lock(&mutex);saveStopping=true;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);pthread_join(saveWorker,0);saveStarted=false;saveStopping=false;return false;};
    if(!workerCount){return fail();}
    if(workerCount<activeLimit){activeLimit=workerCount;} // a thread that could not be created lowers the limit
    if(pthread_create(&sourceWorker,0,sourceEntry,this)){return fail();}
    started=true;return true;}
// Creates the next worker thread (the caller holds the mutex). Threads are never stopped early: one above the limit sits idle.
bool DownloadManager::spawnWorkerLocked(){if(quitting||workerCount>=MAX_PARALLEL_DOWNLOADS)return false;WorkerContext&c=workerContexts[workerCount];c.manager=this;c.jobId=0;c.deleteJobId=0;c.seeding=false;c.overLimit=false;c.index=workerCount;if(pthread_create(&workers[workerCount],0,entry,&c))return false;++workerCount;return true;}
// Re-reads the number of active downloads from the settings at most every 2 s and starts the threads it needs.
void DownloadManager::refreshLimitLocked(){double now=secondsNow();if(quitting||now-limitReadAt<2)return;limitReadAt=now;int wanted=ns::loadTorrentSettings(root).activeDownloads();if(wanted==activeLimit)return;activeLimit=wanted;while(workerCount<activeLimit&&spawnWorkerLocked()){}if(workerCount<activeLimit)activeLimit=workerCount;++version;pthread_cond_broadcast(&changed);}
void* DownloadManager::entry(void*p){WorkerContext*w=static_cast<WorkerContext*>(p);w->manager->loop(w);return 0;}
void* DownloadManager::saveEntry(void*p){static_cast<DownloadManager*>(p)->saveLoop();return 0;}
DownloadRow* DownloadManager::findLocked(int id){for(auto&j:jobs)if(j.id==id)return &j;return 0;}
void DownloadManager::saveLocked(){if(!loadError.empty())return;std::string s;for(auto&j:jobs)s+=std::to_string(j.id)+"\t"+std::to_string(j.gameId)+"\t"+field(j.title)+"\t"+field(j.url)+"\t"+std::to_string(int(j.state))+"\t"+std::to_string(j.done)+"\t"+std::to_string(j.total)+"\t"+field(j.error)+"\t"+field(j.page)+"\t"+field(j.infoHash)+"\t"+(j.removed?"1":"0")+"\t"+(j.deleteFiles?"1":"0")+"\t"+field(j.outputDir)+"\t"+(j.deleteAfterInstall?"1":"0")+"\n";if(!saveStarted){if(!saveQueue(root+"/downloads.tsv",s,0644))for(auto&j:jobs)if(!j.removed)j.error="Queue could not be saved to disk";return;}pendingSave.swap(s);saveDirty=true;pthread_cond_broadcast(&changed);}
void DownloadManager::saveLoop(){for(;;){pthread_mutex_lock(&mutex);while(!saveDirty&&!saveStopping)pthread_cond_wait(&changed,&mutex);if(!saveDirty&&saveStopping){pthread_mutex_unlock(&mutex);return;}std::string payload=pendingSave;saveDirty=false;pthread_mutex_unlock(&mutex);if(!saveQueue(root+"/downloads.tsv",payload,0644)){pthread_mutex_lock(&mutex);for(auto&j:jobs)if(!j.removed)j.error="Queue could not be saved to disk";++version;pthread_mutex_unlock(&mutex);}}}
void DownloadManager::discover(const Game&g){pthread_mutex_lock(&mutex);sourceGame=g;discovery=true;sourceReady=false;links.clear();sourceError.clear();pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);}
bool DownloadManager::takeSources(std::vector<TorrentLink>&v,std::string&title,std::string&error){pthread_mutex_lock(&mutex);bool result=sourceReady;if(result){v=links;title=sourceGame.title;error=sourceError;sourceReady=false;}pthread_mutex_unlock(&mutex);return result;}
bool DownloadManager::snapshot(uint64_t&stamp,std::vector<DownloadRow>&out){pthread_mutex_lock(&mutex);bool result=stamp!=version;if(result){out.clear();for(auto&j:jobs)if(!j.removed)out.push_back(j);stamp=version;}pthread_mutex_unlock(&mutex);return result;}
bool DownloadManager::enqueue(const Game& game, const TorrentLink& link, std::string& why,
                              const std::string& metadata, const std::string& destination) {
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
    else if (!sourceURL(link.url) && !isMagnetLink(link.url) && !isDiagnosticTorrent(link.url))
        why = "Only torrents from your sources, or the built-in connection probe, can be queued.";
    else if (existing && existing->deleteFiles) why = "File deletion is still in progress for this download.";
    else if (existing && !existing->removed && !retry) why = "Already in Downloads. Resume the existing entry with X.";
    else if ((!existing || existing->removed) && (visible >= 128 || (!existing && jobs.size() >= 512)))
        why = "Download history is full.";
    else if (existing && hash[0] && !existing->infoHash.empty() && existing->infoHash != hash)
        why = "This link now serves a different torrent. Choose another source.";
    else {
        const int id = existing ? existing->id : nextId;
        const auto path = root + "/torrents/" + std::to_string(id) + ".torrent";
        if (!metadata.empty() && !durableReplace(path, metadata, 0644)) {
            why = "Could not save cached torrent data for the background service.";
        } else {
            if (existing) {
                existing->removed = false;
                existing->deleteAfterInstall = false;
                if (existing->state != DownloadState::Complete) {
                    existing->state = DownloadState::Queued;
                    existing->phase = "Queued for resume";
                }
                existing->error.clear();
                why = "Restored the existing download instead of adding a duplicate.";
            } else {
                // A new job must not inherit files a lost queue row left under the same number.
                if (metadata.empty())
                    for (const char* suffix : {".resume.tmp", ".resume", ".debrid", ".debrid.tmp", ""})
                        unlink((path + suffix).c_str());
                std::string base = destination.empty() ? readFile(root + "/download-location.txt") : destination;
                while (!base.empty() && (base.back() == '\n' || base.back() == '\r')) base.pop_back();
                base = migratedDownloadPath(root, base);
                if (!validDownloadBase(root, base)) base = root;
                DownloadRow row;
                row.id = nextId++;
                row.gameId = game.id;
                row.title = game.title + " / " + link.title;
                row.url = link.url;
                row.page = sourceURL(game.url) ? game.url : "";
                row.outputDir = base + "/downloads/" + std::to_string(id);
                row.phase = metadata.empty() ? "Queued" : "Queued with cached torrent file";
                jobs.push_back(std::move(row));
                why = "Added to Downloads.";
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
void DownloadManager::remove(int id,bool deleteFiles){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j){if(deleteFiles){if(j->deleteFiles){pthread_mutex_unlock(&mutex);return;}j->deleteFiles=true;j->deleteAfterInstall=false;j->error.clear();bool active=false;for(int i=0;i<workerCount;i++)if(workerContexts[i].jobId==id)active=true;if(active){j->state=DownloadState::Pausing;j->phase="Stopping before deleting downloaded files";}else{j->state=DownloadState::Cancelled;j->phase="Waiting to delete downloaded files";}}else{j->removed=true;j->deleteFiles=false;j->deleteAfterInstall=false;if(j->state!=DownloadState::Complete)j->state=DownloadState::Cancelled;j->phase="Removed from Downloads; files kept";}j->rate=0;++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
bool DownloadManager::cleanupInstalledPackage(int id,const std::string&packagePath,bool allowFolderRemoval,std::string&error){
    pthread_mutex_lock(&mutex);
    auto*j=findLocked(id);
    if(!j||id<=0){error="Download job is no longer available.";pthread_mutex_unlock(&mutex);return false;}
    if(!validInstallCleanupPath(root,id,j->outputDir,packagePath)){
        const int code=errno;
        error="Installed package path is missing or unsafe (error "+std::to_string(code)+").";
        j->phase="Install cleanup failed";j->error=error;
        installLog("Post-install cleanup rejected: job=%d errno=%d",id,code);
        ++version;saveLocked();pthread_mutex_unlock(&mutex);return false;
    }
    installLog("Post-install package deletion begin: job=%d",id);
    if(unlink(packagePath.c_str())!=0){
        const int code=errno;
        error="Could not delete installed package (error "+std::to_string(code)+").";
        j->phase="Install cleanup failed";j->error=error;
        installLog("Post-install package deletion failed: job=%d errno=%d",id,code);
        ++version;saveLocked();pthread_mutex_unlock(&mutex);return false;
    }
    installLog("Post-install package deleted: job=%d",id);
    bool packagesRemain=false;
    if(!hasPackageFiles(j->outputDir,packagesRemain)){
        const int code=errno;
        error="Could not safely inspect the remaining download files (error "+std::to_string(code)+").";
        j->phase="Install cleanup failed";j->error=error;
        installLog("Post-install folder inspection failed: job=%d errno=%d",id,code);
        ++version;saveLocked();pthread_mutex_unlock(&mutex);return false;
    }
    j->error.clear();
    j->phase="Installed; package deleted";
    if(allowFolderRemoval&&!packagesRemain&&j->state==DownloadState::Complete){
        bool active=false;
        for(int i=0;i<workerCount;i++)if(workerContexts[i].jobId==id)active=true;
        j->deleteFiles=true;j->deleteAfterInstall=true;j->rate=0;j->peers=0;
        if(active){j->state=DownloadState::Pausing;j->phase="Stopping before deleting installed files";}
        else{j->state=DownloadState::Cancelled;j->phase="Waiting to delete installed files";}
        installLog("Post-install folder deletion queued: job=%d",id);
        pthread_cond_broadcast(&changed);
    }else if(packagesRemain){
        installLog("Post-install folder retained: job=%d reason=other package files remain",id);
    }else if(!allowFolderRemoval){
        installLog("Post-install folder retained: job=%d reason=other or pre-existing install task",id);
    }else{
        installLog("Post-install folder retained: job=%d reason=download is not complete",id);
    }
    ++version;saveLocked();pthread_mutex_unlock(&mutex);error.clear();return true;
}
void DownloadManager::toggle(int id){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j){if(j->state==DownloadState::Active){j->state=DownloadState::Pausing;j->phase="Pausing; keeping downloaded pieces";}else if(j->state==DownloadState::Queued){j->state=DownloadState::Paused;j->phase="Paused";}else if(j->state==DownloadState::Paused||j->state==DownloadState::Failed||j->state==DownloadState::Cancelled){j->state=DownloadState::Queued;j->phase="Queued for resume";j->error.clear();j->queueOrder=0;j->stalls=0;}++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
void DownloadManager::pauseWorker(){pthread_mutex_lock(&mutex);if(!workerPaused){workerPaused=true;for(auto&j:jobs)if(j.state==DownloadState::Active){j.state=DownloadState::Pausing;j.phase="Pausing; keeping downloaded pieces";pausedByWorker.push_back(j.id);}++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
// A job the worker pause stopped goes back to the queue. Used by RESUME and by EXIT, so the next start runs it.
static void queueAfterWorkerPause(DownloadRow& j){j.state=DownloadState::Queued;j.phase="Queued for resume";j.error.clear();j.queueOrder=0;j.stalls=0;}
void DownloadManager::resumeWorker(){pthread_mutex_lock(&mutex);if(workerPaused){workerPaused=false;std::vector<int>waiting;for(int id:pausedByWorker){auto*j=findLocked(id);if(j&&j->state==DownloadState::Paused)queueAfterWorkerPause(*j);else if(j&&j->state==DownloadState::Pausing)waiting.push_back(id);}pausedByWorker.swap(waiting);++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
// EXIT: the jobs are saved as Queued, so a later start (after a reboot) runs them. workerPaused stays set, so no job starts during shutdown.
void DownloadManager::requeueWorkerPausedForExit(){pthread_mutex_lock(&mutex);for(int id:pausedByWorker){auto*j=findLocked(id);if(j&&(j->state==DownloadState::Paused||j->state==DownloadState::Pausing))queueAfterWorkerPause(*j);}pausedByWorker.clear();++version;saveLocked();pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);}
void DownloadManager::setPaused(int id,bool pause){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j){if(pause&&j->state==DownloadState::Active){j->state=DownloadState::Pausing;j->phase="Pausing; keeping downloaded pieces";}else if(pause&&j->state==DownloadState::Queued){j->state=DownloadState::Paused;j->phase="Paused";}else if(!pause&&(j->state==DownloadState::Paused||j->state==DownloadState::Failed||j->state==DownloadState::Cancelled)){j->state=DownloadState::Queued;j->phase="Queued for resume";j->error.clear();j->queueOrder=0;j->stalls=0;}++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
void DownloadManager::cancel(int id){pthread_mutex_lock(&mutex);auto*j=findLocked(id);if(j&&j->state!=DownloadState::Complete){j->state=DownloadState::Cancelled;j->phase="Cancelled; files kept on disk";j->rate=0;++version;saveLocked();pthread_cond_broadcast(&changed);}pthread_mutex_unlock(&mutex);}
int DownloadManager::stopped(void*p){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);m->refreshLimitLocked();bool stop;
    if(w->seeding){ // the download is complete and the files are shared: stop when the job goes away, the app quits or another download is waiting for a worker
        int queued=0,idle=0;for(auto&other:m->jobs)if(other.state==DownloadState::Queued&&!other.removed)++queued;for(int i=0;i<m->workerCount&&i<m->activeLimit;i++)if(!m->workerContexts[i].jobId)++idle;
        stop=m->quitting||!j||j->state!=DownloadState::Complete||j->removed||j->deleteFiles||queued>idle;}
    else stop=m->quitting||!j||j->state!=DownloadState::Active||(j&&isDiagnosticTorrent(j->url)&&j->done>0);
    if(!stop&&w->index>=m->activeLimit){stop=true;w->overLimit=!w->seeding;} // the limit was lowered: this worker gives its download back to the queue
    pthread_mutex_unlock(&m->mutex);return stop;}
void DownloadManager::completed(void*p){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);
    if(j&&j->state==DownloadState::Active){j->state=DownloadState::Complete;if(j->total)j->done=j->total;j->phase="Seeding";j->rate=0;j->peers=0;w->seeding=true;m->saveLocked();++m->version;pthread_cond_broadcast(&m->changed);}
    pthread_mutex_unlock(&m->mutex);}
unsigned char* DownloadManager::http(void*p,const char*url,size_t*n){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;std::string s;*n=0;if(stopped(p)||!m->fetch(url,s,8*1024*1024,""))return 0;auto*b=static_cast<unsigned char*>(malloc(s.size()));if(!b)return 0;memcpy(b,s.data(),s.size());*n=s.size();return b;}
void DownloadManager::progress(void*p,const char*phase,uint64_t done,uint64_t total,unsigned peers){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);if(j&&j->state==DownloadState::Active){double now=secondsNow();if(done||total){j->done=done;j->total=total;}j->phase=phase;j->peers=peers;++m->version;if(now-m->lastCheckpoint>=5){m->saveLocked();m->lastCheckpoint=now;}}pthread_mutex_unlock(&m->mutex);}
void DownloadManager::traffic(void*p,uint64_t received){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);if(j&&j->state==DownloadState::Active){double now=secondsNow(),dt=now-w->rateTime;if(dt>=.4){double instant=received>=w->rateBytes?(received-w->rateBytes)/dt:0;w->rateValue=w->rateValue*.6+instant*.4;j->rate=w->rateValue;w->rateBytes=received;w->rateTime=now;++m->version;}}pthread_mutex_unlock(&m->mutex);}
void DownloadManager::error(void*p,const char*why){auto*w=static_cast<WorkerContext*>(p);auto*m=w->manager;pthread_mutex_lock(&m->mutex);auto*j=m->findLocked(w->jobId);if(j)j->error=why;pthread_mutex_unlock(&m->mutex);}
void* DownloadManager::sourceEntry(void*p){static_cast<DownloadManager*>(p)->sourceLoop();return 0;}
void DownloadManager::sourceLoop(){for(;;){pthread_mutex_lock(&mutex);while(!discovery&&!quitting)pthread_cond_wait(&changed,&mutex);if(quitting){pthread_mutex_unlock(&mutex);return;}Game g=sourceGame;discovery=false;pthread_mutex_unlock(&mutex);const auto table=sourceSnapshot();const int source=table->indexForURL(g.url);std::string s;
#ifndef PORTAL_HOST
portalNetworkTrace("game-page start game=%d source=%d",g.id,source);
#endif
auto found=linksFromPageURL(*table,g.url,source,g.title);bool ok=!found.empty()||(source&&fetch(g.url,s,4*1024*1024,table->origin(source)+"/"));if(ok&&found.empty())found=parseDownloadLinksWith(*table,s,source);std::string result=!ok?"Could not read the game page. Check internet and retry.":found.empty()?"No public torrent link found on this game page.":"ok";
#ifndef PORTAL_HOST
portalNetworkTrace("game-page fetched game=%d source=%d ok=%d bytes=%zu links=%zu result=%s",g.id,source,ok?1:0,s.size(),found.size(),result.c_str());
#endif
pthread_mutex_lock(&mutex);if(sourceGame.id==g.id&&!discovery){links=found;sourceError=result=="ok"?"":result;sourceReady=true;}pthread_mutex_unlock(&mutex);}}
void DownloadManager::loop(WorkerContext*worker){for(;;){pthread_mutex_lock(&mutex);int id=0,deleteId=0;while(!quitting){refreshLimitLocked();for(auto&j:jobs)if(j.deleteFiles&&j.state!=DownloadState::Active&&j.state!=DownloadState::Pausing){bool reserved=false;for(int i=0;i<workerCount;i++)if(workerContexts[i].deleteJobId==j.id)reserved=true;if(!reserved){deleteId=j.id;j.phase=j.deleteAfterInstall?"Deleting installed download folder":"Deleting downloaded files";worker->deleteJobId=deleteId;++version;saveLocked();break;}}if(deleteId)break;{const DownloadRow*pick=0;if(worker->index<activeLimit&&!workerPaused)for(auto&j:jobs)if(j.state==DownloadState::Queued&&(!pick||j.queueOrder<pick->queueOrder))pick=&j;if(pick)id=pick->id;}if(id)break;{struct timespec until;clock_gettime(CLOCK_REALTIME,&until);until.tv_sec+=2;pthread_cond_timedwait(&changed,&mutex,&until);}}if(quitting){pthread_mutex_unlock(&mutex);return;}
    if(deleteId){auto*pending=findLocked(deleteId);std::string deleteDir=pending?pending->outputDir:defaultDownloadDir(root,deleteId);bool installedCleanup=pending&&pending->deleteAfterInstall;pthread_mutex_unlock(&mutex);bool ok=installedCleanup?removeInstalledDownloadFolder(root,deleteId,deleteDir):removeDownloadFiles(root,deleteId,deleteDir);int code=errno;pthread_mutex_lock(&mutex);auto*j=findLocked(deleteId);if(j){j->deleteFiles=false;j->deleteAfterInstall=false;j->rate=0;j->peers=0;if(ok){j->removed=true;j->state=DownloadState::Cancelled;j->phase=installedCleanup?"Installed, files deleted":"Removed; downloaded files deleted";j->error.clear();j->infoHash.clear();j->done=j->total=0;installLog("Post-install folder deleted: job=%d",deleteId);}else if(installedCleanup){j->state=DownloadState::Complete;j->phase="Install cleanup failed";j->error="Could not delete the download folder (error "+std::to_string(code)+").";installLog("Post-install folder deletion failed: job=%d errno=%d",deleteId,code);}else{j->state=DownloadState::Failed;j->phase="File deletion failed";j->error="Could not delete downloaded files: "+std::string(strerror(code));}++version;saveLocked();}worker->deleteJobId=0;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);continue;}
    auto*j=findLocked(id);DownloadRow job=*j;j->state=DownloadState::Active;j->phase="Fetching torrent file";j->error.clear();j->rate=0;worker->jobId=id;worker->seeding=false;worker->overLimit=false;worker->rateTime=secondsNow();worker->rateBytes=0;worker->rateValue=0;++version;saveLocked();pthread_mutex_unlock(&mutex);
    std::string path=root+"/torrents/"+std::to_string(id)+".torrent",dest=validDownloadDir(root,id,job.outputDir)?job.outputDir:defaultDownloadDir(root,id);auto parent=dest.substr(0,dest.rfind('/'));
    const auto base=parent.substr(0,parent.rfind('/'));
    const auto volume=downloadVolume(root,base);
    bool safe=(volume==root||mountedUsbVolume(volume))&&downloadDirectoryChain(base)&&downloadDirectoryChain(parent,true);
    struct stat parentInfo={};
    if(safe&&portalPathInfo(parent.c_str(),&parentInfo)==0)safe=downloadDirectoryChain(dest,true);
    std::string meta;
    int result=-1;
    if(safe)meta=readFile(path);
    else error(worker,"Download folder is unavailable or unsafe. Reconnect its drive and retry.");
    if (safe && meta.empty() && isMagnetLink(job.url)) {
        // The engine replaces this file with real metadata once a peer supplies it.
        meta = job.url;
        if (!durableReplace(path, meta, 0644)) {
            error(worker, "Cannot save torrent metadata to disk");
            meta.clear();
        }
    } else if(safe && meta.empty() && !sourceURL(job.url) && !isDiagnosticTorrent(job.url)) {
        error(worker,"Restore this catalogue source in Settings to fetch the torrent file.");
    } else if (safe && meta.empty() && !stopped(worker)) {
        if (!fetch(job.url, meta, 8 * 1024 * 1024, job.page)) {
            error(worker, "Could not reach the torrent source. Press X to retry.");
            meta.clear();
        } else {
            char hash[41];
            if (torrent_identity(reinterpret_cast<const unsigned char*>(meta.data()), meta.size(), hash) != 0) {
                error(worker, "The source returned an invalid torrent file. Try another source or retry.");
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
            pthread_mutex_lock(&mutex);
            if (auto* current = findLocked(id)) {
                current->infoHash = hash;
                for (auto& other : jobs) {
                    if (other.id == id || other.infoHash != hash || other.deleteFiles) continue;
                    if ((other.removed || other.state == DownloadState::Failed) && !other.deleteFiles) {
                        const auto oldPath = root + "/torrents/" + std::to_string(other.id) + ".torrent";
                        if (other.state != DownloadState::Complete && !durableReplace(oldPath, meta, 0644)) {
                            current->infoHash.clear();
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
                    current->infoHash.clear();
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
    }
    if(!meta.empty()&&!stopped(worker)){torrent_callbacks cb={worker,http,stopped,progress,error,traffic};cb.completed=completed;
#ifndef PORTAL_HOST
        cb.data_dir=nullStoreDataRoot();  // the engine keeps torrent.log in the store's data folder
#endif
        // Settings > Download Settings, read again for every transfer.
        const torrent_options torrentSettings=ns::torrentOptions(ns::loadTorrentSettings(root));
        if(!isDiagnosticTorrent(job.url))cb.options=&torrentSettings;
        // With a Debrid service chosen in Settings the service fetches the torrent and the files come from it.
        DebridConfig debrid=isDiagnosticTorrent(job.url)?DebridConfig():debridConfig(root);const DebridNet*net=debridNetwork();
        if(debrid.enabled()&&net){
#ifndef PORTAL_HOST
            portalNetworkTrace("debrid start job=%d service=%s",id,debridServiceName(debrid.service));
#endif
            std::string contentName=job.title;const size_t release=contentName.rfind(" / ");if(release!=std::string::npos)contentName.resize(release);
            result=debridRun(*net,debrid,meta,path+".debrid",dest,&cb,contentName,isMagnetLink(job.url));}
        else result=torrent_run(path.c_str(),dest.c_str(),&cb);}
    pthread_mutex_lock(&mutex);j=findLocked(id);bool cleanup=j&&j->deleteFiles;
    if(cleanup){
        const bool installedCleanup=j->deleteAfterInstall;
        j->state=DownloadState::Cancelled;j->phase=installedCleanup?"Deleting installed download folder":"Deleting downloaded files";
        j->rate=0;j->peers=0;worker->jobId=0;worker->deleteJobId=id;saveLocked();++version;pthread_mutex_unlock(&mutex);
        bool ok=installedCleanup?removeInstalledDownloadFolder(root,id,job.outputDir):removeDownloadFiles(root,id,job.outputDir);int code=errno;
        pthread_mutex_lock(&mutex);j=findLocked(id);
        if(j){j->deleteFiles=false;j->deleteAfterInstall=false;if(ok){j->removed=true;j->state=DownloadState::Cancelled;j->phase=installedCleanup?"Installed, files deleted":"Removed; downloaded files deleted";j->error.clear();j->infoHash.clear();j->done=j->total=0;if(installedCleanup)installLog("Post-install folder deleted: job=%d",id);}else if(installedCleanup){j->state=DownloadState::Complete;j->phase="Install cleanup failed";j->error="Could not delete the download folder (error "+std::to_string(code)+").";installLog("Post-install folder deletion failed: job=%d errno=%d",id,code);}else{j->state=DownloadState::Failed;j->phase="File deletion failed";j->error="Could not delete downloaded files: "+std::string(strerror(code));}saveLocked();++version;}
        worker->deleteJobId=0;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);continue;
    }
    if(j){if(result==3){j->state=DownloadState::System;j->phase="Queued in PS4 Notifications -> Downloads";j->stalls=0;j->queueOrder=0;}else if(worker->seeding&&j->state==DownloadState::Complete)j->phase=stateName(j->state);else if(j->state==DownloadState::Pausing){j->state=DownloadState::Paused;j->phase="Paused";auto held=std::find(pausedByWorker.begin(),pausedByWorker.end(),j->id);if(held!=pausedByWorker.end()&&!workerPaused){pausedByWorker.erase(held);queueAfterWorkerPause(*j);}}else if(j->state==DownloadState::Active){const bool stalled=result==2&&!quitting&&!isDiagnosticTorrent(j->url),limited=worker->overLimit&&!quitting;j->state=quitting||stalled||limited?DownloadState::Queued:result==0?DownloadState::Complete:result==1?DownloadState::Paused:DownloadState::Failed;j->phase=isDiagnosticTorrent(j->url)&&j->done?"Connection test passed: received a verified piece from a peer":stateName(j->state);if(limited)j->phase="Waiting: the active download limit was lowered";else if(stalled){j->queueOrder=nextQueueOrder++;++j->stalls;j->phase="No seeders; moved to the back of the queue (attempt "+std::to_string(j->stalls)+")";}else if(result==2)j->state=DownloadState::Failed;if(j->state==DownloadState::Complete)j->stalls=0,j->queueOrder=0;}j->rate=0;j->peers=0;saveLocked();++version;}worker->jobId=0;worker->overLimit=false;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);
}}
