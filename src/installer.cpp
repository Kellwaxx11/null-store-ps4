#include "path_info.h"
#include "installer.h"
#include "queue_store.h"
#include "worker_package.h"
#include "download_paths.h"
#include "install_cleanup.h"
#include "torrent_settings.h"
#include "install_log.h"
#include "bgft_abi.h"
#include "worker_launch_attempt.h"
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctime>
#include <set>
static uint32_t big32(const unsigned char*p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
static uint64_t big64(const unsigned char*p){return uint64_t(big32(p))<<32|big32(p+4);}
bool inspectPackage(const std::string&path,InstallPackage&pkg,std::string&error){
    int flags=O_RDONLY;
#ifdef O_NOFOLLOW
    flags|=O_NOFOLLOW;
#endif
    int fd=open(path.c_str(),flags);if(fd<0){error="Cannot open package";installLog("open %s: errno %d",path.c_str(),errno);return false;}struct stat st;unsigned char h[0x1000];bool ok=portalDescriptorInfo(fd,&st)==0&&S_ISREG(st.st_mode)&&st.st_size>=0x1000;size_t got=0;while(ok&&got<sizeof h){ssize_t n=pread(fd,h+got,sizeof h-got,got);if(n<0&&errno==EINTR)continue;if(n<=0){ok=false;break;}got+=(size_t)n;}close(fd);
    if(!ok||big32(h)!=0x7f434e54){error="Not a PS4 PKG file";return false;}
    uint64_t size=big64(h+0x430),body=big64(h+0x20),bodySize=big64(h+0x28);installLog("inspect %s: file=%llu declared=%llu body=%llu+%llu type=0x%X",path.c_str(),(unsigned long long)st.st_size,(unsigned long long)size,(unsigned long long)body,(unsigned long long)bodySize,big32(h+0x74));if(size!=(uint64_t)st.st_size){error="Package size mismatch: header "+std::to_string(size)+" bytes, file "+std::to_string((uint64_t)st.st_size)+" bytes. Resume or recheck the download.";return false;}if(body>size||bodySize>size-body){error="Invalid package body range";return false;}
    std::string cid((const char*)h+0x40,36);for(unsigned char c:cid)if(!(isalnum(c)||c=='-'||c=='_')){error="Invalid package content ID";return false;}
    if(cid[6]!='-'||cid[16]!='_'||cid[19]!='-'){error="Invalid package content ID";return false;}uint32_t type=big32(h+0x74);if(type!=0x1a&&type!=0x1b&&type!=0x1c&&type!=0x1e){error="Unsupported PS4 package type";return false;}
    pkg.path=path;pkg.bytes=size;pkg.contentId=cid;pkg.titleId=cid.substr(7,9);pkg.contentType=type;pkg.contentFlags=big32(h+0x78);pkg.patch=NullBGFT::isPatch(type,pkg.contentFlags);auto slash=path.find_last_of('/');pkg.name=path.substr(slash==std::string::npos?0:slash+1);pkg.note=pkg.patch?"Update package; base game required":"Ready to install";return true;
}
static const char workerContentId[] = "IV0000-NULL00003_00-NULLSTOREWORKER0";
#ifdef PORTAL_HOST
static const char workerSource[] = "assets/worker/download-worker.pkg";
#else
static const char workerSource[] = "/app0/assets/worker/download-worker.pkg";
#endif
static std::string workerPath(const std::string& root) {
    return root + "/bundled-download-worker-1.1.pkg";
}
static std::vector<InstallPackage> prepareWorker(const std::string& root, std::string& error) {
    InstallPackage pkg;
    if (!inspectPackage(workerSource, pkg, error) || pkg.contentId != workerContentId) {
        error = "The included Download Worker package is missing or invalid.";
        return {};
    }
    const auto bytes = readFile(workerSource);
    if (bytes.size() != pkg.bytes) {
        error = "Could not read the complete Download Worker package.";
        return {};
    }
    const auto path = workerPath(root);
    std::string cached;
    if (readQueueFile(path, cached) != 1 || cached != bytes) {
        if (!durableReplace(path, bytes, 0644)) {
            error = "Could not stage the Download Worker: " + std::string(strerror(errno));
            return {};
        }
    }
    pkg.path = path;
    pkg.name = "NULL_store Download Worker";
    return {pkg};
}
static void scanDir(const std::string&path,int job,std::vector<InstallPackage>&v,std::string&error,int depth,int&entries){if(depth>16||entries>8192||v.size()>=128)return;struct stat root;if(portalPathInfo(path.c_str(),&root)||!S_ISDIR(root.st_mode))return;DIR*d=opendir(path.c_str());if(!d){error="Cannot read downloaded files";return;}while(auto*e=readdir(d)){std::string name=e->d_name;if(name=="."||name=="..")continue;if(++entries>8192)break;std::string p=path+"/"+name;struct stat st;if(portalPathInfo(p.c_str(),&st))continue;if(S_ISDIR(st.st_mode))scanDir(p,job,v,error,depth+1,entries);else if(S_ISREG(st.st_mode)&&name.size()>4&&lower(name.substr(name.size()-4))==".pkg"){InstallPackage pkg;std::string why;if(inspectPackage(p,pkg,why)){pkg.jobId=job;v.push_back(pkg);}else error=name+": "+why;}}closedir(d);}
static bool baseGame(const InstallPackage&pkg){return !pkg.patch&&pkg.contentType==0x1b;}
static bool packageNameLess(const InstallPackage&a,const InstallPackage&b){const auto left=lower(a.name),right=lower(b.name);return left==right?a.name<b.name:left<right;}
static void orderPackages(std::vector<InstallPackage>&packages){
    std::map<std::string,std::string>baseNames;
    for(const auto&pkg:packages)if(baseGame(pkg))baseNames[pkg.titleId]=lower(pkg.name);
    std::stable_sort(packages.begin(),packages.end(),[&](const InstallPackage&a,const InstallPackage&b){
        const int groupA=baseGame(a)?0:a.patch?1:2,groupB=baseGame(b)?0:b.patch?1:2;
        if(groupA!=groupB)return groupA<groupB;
        if(groupA!=1)return packageNameLess(a,b);
        const auto baseA=baseNames.find(a.titleId),baseB=baseNames.find(b.titleId);
        const bool hasBaseA=baseA!=baseNames.end(),hasBaseB=baseB!=baseNames.end();
        if(hasBaseA!=hasBaseB)return hasBaseA;
        if(hasBaseA&&baseA->second!=baseB->second)return baseA->second<baseB->second;
        if(!hasBaseA&&a.titleId!=b.titleId)return a.titleId<b.titleId;
        return packageNameLess(a,b);
    });
}
std::vector<InstallPackage> scanPackages(const std::string&root,int job,const std::string&downloadDir,std::string&error,bool extractArchives){std::vector<InstallPackage>v;int entries=0;if(job<=0||!validDownloadDir(root,job,downloadDir)||!downloadDirectoryChain(downloadDir)){error="Select a valid completed download first";installLog("scan packages rejected: job=%d path=%s",job,downloadDir.c_str());return v;}std::string path=downloadDir;installLog("scan packages begin: job=%d path=%s",job,path.c_str());scanDir(path,job,v,error,0,entries);orderPackages(v);if(v.empty()&&error.empty())error=extractArchives?"No complete .pkg files found.":"No complete .pkg files found. Archives must be extracted first.";installLog("scan packages complete: job=%d entries=%d packages=%zu error=%s",job,entries,v.size(),error.c_str());return v;}
std::vector<InstallPackage> scanPackages(const std::string&root,int job,std::string&error,bool extractArchives){return scanPackages(root,job,defaultDownloadDir(root,job),error,extractArchives);}
// An install that the PS4 refuses this many polls in a row is ended. A worker install
// (about a minute); other installs get longer, since a download can be refused for a moment.
constexpr int kWorkerPollFailureLimit = 30;
constexpr int kInstallPollFailureLimit = 30;
// A worker install is live while a worker request is queued, or while this process has a worker task it registered.
// Worker rows loaded from disk are not live: they are checked against the PS4 before they count.
static void publishWorkerTaskLive(const std::vector<InstallPackage>& tasks,const std::vector<InstallPackage>& requests,bool startedHere){
    bool live=false;
    for(const auto&t:requests)if(t.jobId==0&&(t.state==InstallState::Registering||t.state==InstallState::Registered||t.state==InstallState::Installing))live=true;
    if(startedHere)for(const auto&t:tasks)if(t.jobId==0&&(t.state==InstallState::Registering||t.state==InstallState::Registered||t.state==InstallState::Installing))live=true;
    workerInstallTaskLive.store(live);
}
// A BGFT task ID belongs to one install. When the PS4 hands an ID out again, the older row that still holds it is stale:
// a worker row is dropped; any other row keeps its record as an error and gives up the ID, so a retry registers it again.
// Returns true when the row must be removed.
static bool releaseStaleTask(InstallPackage& t){
    installLog("Stale task released: task=%d job=%d package=%s state=%d",t.taskId,t.jobId,t.name.c_str(),int(t.state));
    if(t.jobId==0)return true;
    t.taskId=-1;t.state=InstallState::Error;t.percent=-1;t.note="The PS4 reused this task for another install. Try the install again.";
    return false;
}
static std::string cleanInstall(std::string s){for(char&c:s)if(c=='\t'||c=='\r'||c=='\n')c=' ';return s;}
PackageInstaller::PackageInstaller(std::string p,InstallBackend b,bool allowWorker,
                                   std::function<bool(int,const std::string&,bool,std::string&)> cleanup)
    :root(p),backend(b),workerPackages(allowWorker),cleanupInstalled(std::move(cleanup)){
    pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);
    auto raw=loadQueue(root+"/installs.tsv");size_t p0=0;
    while(p0<raw.size()&&tasks.size()<256){
        auto end=raw.find('\n',p0);if(end==std::string::npos)break;
        auto line=raw.substr(p0,end-p0);p0=end+1;std::vector<std::string>f;size_t k=0;
        for(;;){auto e=line.find('\t',k);f.push_back(line.substr(k,e-k));if(e==std::string::npos)break;k=e+1;}
        if(f.size()!=9)continue;
        InstallPackage t;t.jobId=atoi(f[0].c_str());t.path=migratedDownloadPath(root,f[1]);t.name=f[2];
        t.contentId=f[3];t.bytes=strtoull(f[4].c_str(),0,10);t.taskId=atoi(f[5].c_str());
        int state=atoi(f[6].c_str());t.percent=std::max(-1,std::min(100,atoi(f[7].c_str())));t.note=f[8];
        bool safe=!downloadJobDirFromFile(root,t.jobId,t.path).empty();
        if(t.jobId<0)continue;
        if(t.jobId==0)safe=f[0]=="0"&&(t.path==workerPath(root)||t.path==root+"/bundled-download-worker.pkg")&&t.contentId==workerContentId;
        if(!safe||state<0||state>6||t.taskId<0)continue;
        t.titleId=t.contentId.size()==36?t.contentId.substr(7,9):"";t.state=InstallState(state);
        if(t.state==InstallState::Error&&t.note.find("System task registered, but its recovery record")==0){
            t.state=InstallState::Installing;t.percent=-1;t.note="Installing";
        }
        tasks.push_back(t);
    }
    claimTaskIdsLocked();
    publishWorkerTaskLive(tasks,requests,false);
}
PackageInstaller::~PackageInstaller(){pthread_mutex_lock(&mutex);quitting=true;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);if(started)pthread_join(worker,0);pthread_cond_destroy(&changed);pthread_mutex_destroy(&mutex);}
bool PackageInstaller::start(){if(started)return true;started=pthread_create(&worker,0,entry,this)==0;return started;}
void* PackageInstaller::entry(void*p){static_cast<PackageInstaller*>(p)->loop();return 0;}
bool PackageInstaller::saveLocked(){publishWorkerTaskLive(tasks,requests,workerTaskStartedHere);std::string s;for(auto&t:tasks)s+=std::to_string(t.jobId)+"\t"+cleanInstall(t.path)+"\t"+cleanInstall(t.name)+"\t"+t.contentId+"\t"+std::to_string(t.bytes)+"\t"+std::to_string(t.taskId)+"\t"+std::to_string(int(t.state))+"\t"+std::to_string(t.percent)+"\t"+cleanInstall(t.note)+"\n";bool wasDirty=journalDirty;
    bool ok=saveQueue(root+"/installs.tsv",s,0644);int code=ok?0:errno;
    journalDirty=!ok;
    if(!ok&&(!wasDirty||journalError!=code))installLog("Installer recovery save failed: path=%s/installs.tsv errno=%d (%s); continuing task monitoring",root.c_str(),code,strerror(code));
    if(ok&&wasDirty)installLog("Installer recovery save restored: %zu tasks",tasks.size());
    journalError=code;if(wasDirty!=journalDirty)++version;
    return ok;
}
void PackageInstaller::updateViewLocked(){for(auto&v:view)for(auto&t:tasks)if(v.path==t.path)v=t;++version;}
void PackageInstaller::cancelBatchLocked(){
    batchActive=false;batchPaused=false;batchCancelled=true;batchFinished=false;batchWaitingTask=-1;
    for(const auto&request:requests)if(request.batchRequest)for(auto&pkg:view)if(pkg.path==request.path){pkg.state=InstallState::Ready;pkg.note=pkg.patch?"Update package; base game required":"Ready to install";}
    requests.erase(std::remove_if(requests.begin(),requests.end(),[](const InstallPackage&pkg){return pkg.batchRequest;}),requests.end());
    ++version;
}
bool PackageInstaller::queueNextBatchLocked(){
    while(batchActive&&batchNext<batchPaths.size()){
        const std::string path=batchPaths[batchNext++];
        auto found=std::find_if(view.begin(),view.end(),[&](const InstallPackage&pkg){return pkg.path==path;});
        if(found==view.end()||found->jobId!=batchJob||
           !pathInsideDownloadDir(root,batchJob,scanDir,path)||
           found->state==InstallState::Registering||found->state==InstallState::Registered||
           found->state==InstallState::Installing||found->state==InstallState::Complete||
           (found->taskId>=0&&found->state!=InstallState::Error&&found->state!=InstallState::Unavailable)){
            installLog("Install all skip: job=%d package=%s reason=already handed off or outside job folder",batchJob,
                       found==view.end()?"unknown":found->name.c_str());
            continue;
        }
        InstallPackage request=*found;request.batchRequest=true;request.state=InstallState::Registering;
        request.note="Preparing system installation";requests.push_back(request);
        found->state=InstallState::Registering;found->note=request.note;
        batchPosition=batchNext;batchWaitingTask=-1;viewError.clear();++version;
        installLog("Install all submit: job=%d package=%s step=%zu/%zu",batchJob,found->name.c_str(),batchPosition,batchTotal);
        pthread_cond_signal(&changed);
        return true;
    }
    if(batchActive){
        batchActive=false;batchPaused=false;batchFinished=true;batchPosition=batchTotal;batchWaitingTask=-1;
        installLog("Install all complete: job=%d packages=%zu",batchJob,batchTotal);++version;
    }
    return false;
}
// Loading the journal: when two rows hold the same task ID, the later row is the current one.
void PackageInstaller::claimTaskIdsLocked(){
    std::set<int> claimed;std::vector<InstallPackage> kept;
    for(size_t i=tasks.size();i-->0;){
        InstallPackage t=tasks[i];
        if(t.taskId>=0){
            const bool stale=claimed.count(t.taskId)&&t.state!=InstallState::Complete;
            claimed.insert(t.taskId);
            if(stale&&releaseStaleTask(t))continue;
        }
        kept.push_back(t);
    }
    std::reverse(kept.begin(),kept.end());tasks.swap(kept);
}
// The check found no worker the PS4 still reports, so saved worker rows are stale. When no worker is installed at
// all (missing), even a row marked complete is stale. A worker task that this process registered and that is still
// running is kept; the poll settles it.
bool PackageInstaller::dropStaleWorkerTasksLocked(bool missing){
    bool dropped=false;
    for(auto it=tasks.begin();it!=tasks.end();){
        const bool live=workerTaskStartedHere&&(it->state==InstallState::Registered||it->state==InstallState::Installing);
        const bool complete=it->state==InstallState::Complete&&!missing;
        if(it->jobId==0&&it->contentId==workerContentId&&!complete&&!live){
            installLog("Stale worker task removed: task=%d state=%d",it->taskId,int(it->state));
            for(auto&v:view)if(v.path==it->path){v.state=InstallState::Ready;v.note="Ready to install";}
            it=tasks.erase(it);dropped=true;
        }else ++it;
    }
    return dropped;
}
// Starts a scan of the included worker. The scan branch of loop() queues the result as an install.
void PackageInstaller::queueWorkerReinstallLocked(){
    if(!busyPath.empty()||!requests.empty()||batchActive||batchPaused||scanPending||loading){
        installLog("Worker reinstall skipped: another install is active");return;
    }
    scanJob=viewJob=0;scanDir.clear();scanArchivesEnabled=false;scanPending=loading=true;view.clear();viewError.clear();
    autoWorkerSubmit=true;++version;
    installLog("Worker reinstall: the included worker is missing; staging it");
}
bool PackageInstaller::workerStaged(const std::string& root){return access(workerPath(root).c_str(),F_OK)==0;}
void PackageInstaller::reinstallWorkerIfMissing(){
    pthread_mutex_lock(&mutex);
    if(workerPackages&&backend.checkWorker&&workerStaged(root)){
        autoWorkerPending=checkWorkerPending=true;pthread_cond_signal(&changed);
    }
    pthread_mutex_unlock(&mutex);
}
void PackageInstaller::requestWorkerUpdateCheck(){
    pthread_mutex_lock(&mutex);
    if(workerPackages&&backend.checkWorker){
        autoWorkerUpdateCheck=checkWorkerPending=true;pthread_cond_signal(&changed);
    }
    pthread_mutex_unlock(&mutex);
}
bool PackageInstaller::takeWorkerUpdate(){
    pthread_mutex_lock(&mutex);
    const bool wanted=workerUpdateWanted;workerUpdateWanted=false;
    pthread_mutex_unlock(&mutex);
    return wanted;
}
void PackageInstaller::reinstallWorkerAfterRemoval(){
    pthread_mutex_lock(&mutex);
    if(workerPackages&&backend.checkWorker){
        autoWorkerPending=checkWorkerPending=true;pthread_cond_signal(&changed);
    }
    pthread_mutex_unlock(&mutex);
}
void PackageInstaller::scan(int job){scan(job,defaultDownloadDir(root,job));}
void PackageInstaller::scan(int job,const std::string&dir,bool extractArchives){pthread_mutex_lock(&mutex);if(batchActive||batchPaused)cancelBatchLocked();scanJob=viewJob=job;scanDir=dir;scanArchivesEnabled=extractArchives;scanPending=loading=true;view.clear();viewError.clear();++version;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
void PackageInstaller::submit(const std::string&path){pthread_mutex_lock(&mutex);if(batchActive){viewError="Install all is active. Cancel the remaining packages before installing one separately.";++version;pthread_mutex_unlock(&mutex);return;}for(auto&p:view)if(p.path==path){if(p.state==InstallState::Registering||(p.taskId>=0&&p.state!=InstallState::Error&&p.state!=InstallState::Unavailable)){viewError="Already handed to the system installer. Check PS4 Notifications.";++version;break;}bool duplicate=busyPath==path||std::find_if(requests.begin(),requests.end(),[&](const InstallPackage&r){return r.path==path;})!=requests.end();if(!duplicate){requests.push_back(p);p.state=InstallState::Registering;p.note="Preparing system installation";++version;pthread_cond_signal(&changed);}break;}pthread_mutex_unlock(&mutex);}
void PackageInstaller::submitAll(int job){
    pthread_mutex_lock(&mutex);
    if(job<=0){pthread_mutex_unlock(&mutex);return;}
    if(loading||job!=viewJob||batchActive||batchPaused||!busyPath.empty()||!requests.empty()){
        viewError="Wait for the current installation to finish before starting Install all.";++version;
        pthread_mutex_unlock(&mutex);return;
    }
    batchPaths.clear();std::set<std::string>baseIds;
    for(const auto&pkg:view)if(pkg.jobId==job&&baseGame(pkg))baseIds.insert(pkg.titleId);
    for(const auto&pkg:view){
        if(pkg.jobId!=job||pkg.state==InstallState::Registering||pkg.state==InstallState::Registered||
           pkg.state==InstallState::Installing||pkg.state==InstallState::Complete||
           (pkg.taskId>=0&&pkg.state!=InstallState::Error&&pkg.state!=InstallState::Unavailable))continue;
        if(!pathInsideDownloadDir(root,job,scanDir,pkg.path)){
            installLog("Install all skip: job=%d package=%s reason=outside job folder",job,pkg.name.c_str());continue;
        }
        if(pkg.patch&&!baseIds.count(pkg.titleId))
            installLog("Install all patch without base in job=%d: %s title=%s; attempting because the base may already be installed",
                       job,pkg.name.c_str(),pkg.titleId.c_str());
        batchPaths.push_back(pkg.path);
    }
    batchJob=job;batchNext=batchPosition=0;batchTotal=batchPaths.size();batchWaitingTask=-1;
    batchActive=batchTotal>0;batchPaused=batchFinished=batchCancelled=false;batchFailedPath.clear();viewError.clear();
    installLog("Install all start: job=%d packages=%zu",job,batchTotal);
    if(!batchActive){batchFinished=true;viewError="No packages are ready to install.";installLog("Install all empty: job=%d",job);}
    else queueNextBatchLocked();
    pthread_mutex_unlock(&mutex);
}
void PackageInstaller::continueInstallAll(){pthread_mutex_lock(&mutex);if(batchActive&&batchPaused){batchPaused=false;batchFailedPath.clear();viewError.clear();installLog("Install all continue: job=%d next=%zu/%zu",batchJob,batchNext+1,batchTotal);queueNextBatchLocked();}pthread_mutex_unlock(&mutex);}
void PackageInstaller::cancelRemaining(){pthread_mutex_lock(&mutex);if(batchActive||batchPaused){installLog("Install all cancel remaining: job=%d next=%zu/%zu",batchJob,batchNext,batchTotal);cancelBatchLocked();}pthread_mutex_unlock(&mutex);}
bool PackageInstaller::snapshot(uint64_t&v,std::vector<InstallPackage>&out,bool&busy,std::string&error,InstallBatchProgress*batch){pthread_mutex_lock(&mutex);bool changed=v!=version;if(changed){out=view;busy=loading;error=viewError;if(error.empty()&&journalDirty)error="Installation continues. Keep NULL_store open while its progress record is being saved.";v=version;}if(batch){batch->active=batchActive;batch->paused=batchPaused;batch->finished=batchFinished;batch->cancelled=batchCancelled;batch->position=batchPosition;batch->total=batchTotal;batch->failedPath=batchFailedPath;}pthread_mutex_unlock(&mutex);return changed;}
void PackageInstaller::checkWorker() {
    pthread_mutex_lock(&mutex);
    checkWorkerPending = workerPackages && backend.checkWorker;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&mutex);
}
WorkerInstallState PackageInstaller::workerInstallState() {
    pthread_mutex_lock(&mutex);
    const auto state = workerState;
    pthread_mutex_unlock(&mutex);
    return state;
}
bool PackageInstaller::canRemoveWorker(std::string& error) {
    pthread_mutex_lock(&mutex);
    bool busy = busyPath == workerPath(root);
    for (const auto& pkg : requests) if (pkg.jobId == 0) busy = true;
    for (const auto& pkg : tasks)
        if (pkg.jobId == 0 && (pkg.state == InstallState::Registered || pkg.state == InstallState::Installing))
            busy = true;
    pthread_mutex_unlock(&mutex);
    if (busy) error = "Wait for the worker installation to finish before removing it.";
    return !busy;
}

void PackageInstaller::removeWorker() {
    pthread_mutex_lock(&mutex);
    removingWorker = true;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&mutex);
}

bool PackageInstaller::takeWorkerRemoval(std::string& error) {
    pthread_mutex_lock(&mutex);
    const bool ready = removalReady;
    if (ready) { error = removalError; removalReady = false; }
    pthread_mutex_unlock(&mutex);
    return ready;
}

void PackageInstaller::loop(){for(;;){pthread_mutex_lock(&mutex);if(quitting){pthread_mutex_unlock(&mutex);return;}
    if (removingWorker) {
        removingWorker = false;
        pthread_mutex_unlock(&mutex);
        std::string error;
        workerInstallConfirmedThisSession = false;
        bool ok = workerPackages && backend.removeWorker && backend.removeWorker(error);
        pthread_mutex_lock(&mutex);
        if (ok) {
            workerState = WorkerInstallState::Missing;
            workerTaskStartedHere = false;
            unlink((root + "/worker-enabled.txt").c_str());
            unlink(workerPath(root).c_str());
            removeWorkerLaunchRecords(root, "");
            const auto previous = tasks.size();
            tasks.erase(std::remove_if(tasks.begin(), tasks.end(), [](const InstallPackage& p) {
                return p.jobId == 0 && p.contentId == workerContentId;
            }), tasks.end());
            if (tasks.size() != previous) saveLocked();
            if (!viewJob) view.clear();
            ++version;
        }
        removalError = ok ? "" : (error.empty() ? "Worker removal is unavailable." : error);
        removalReady = true;
        pthread_mutex_unlock(&mutex);
        continue;
    }
    if (checkWorkerPending) {
        checkWorkerPending = false;
        pthread_mutex_unlock(&mutex);
        const auto state = backend.checkWorker();
        pthread_mutex_lock(&mutex);
        workerState = state;
        if (state != WorkerInstallState::Unknown && state != WorkerInstallState::Installing) {
            if (state == WorkerInstallState::Different && autoWorkerUpdateCheck) workerUpdateWanted = true;
            autoWorkerUpdateCheck = false;
        }
        if (state == WorkerInstallState::Current) {
            // The expected worker is on disk, so any saved worker task still marked as installing is stale.
            bool changed = false;
            for (auto& t : tasks) {
                if (t.jobId != 0 || t.contentId != workerContentId || t.state == InstallState::Complete) continue;
                installLog("Worker task %d marked installed: the expected worker package is on disk", t.taskId);
                t.state = InstallState::Complete;
                t.percent = 100;
                t.note = "Installed";
                changed = true;
            }
            if (changed) {
                saveLocked();
                updateViewLocked();
            }
        }
        if (state != WorkerInstallState::Installing && state != WorkerInstallState::Unknown) {
            if (dropStaleWorkerTasksLocked(state == WorkerInstallState::Missing)) { saveLocked(); updateViewLocked(); }
        }
        if (state == WorkerInstallState::Missing && autoWorkerPending) queueWorkerReinstallLocked();
        autoWorkerPending = false;
        pthread_mutex_unlock(&mutex);
        continue;
    }
    if(scanPending){int job=scanJob;std::string dir=scanDir;bool extractArchives=scanArchivesEnabled;scanPending=false;pthread_mutex_unlock(&mutex);std::string error;auto found=workerPackages&&job==0&&dir.empty()?prepareWorker(root,error):scanPackages(root,job,dir,error,extractArchives);pthread_mutex_lock(&mutex);const bool autoSubmit=autoWorkerSubmit;autoWorkerSubmit=false;if(viewJob==job&&scanDir==dir){
        // An explicit worker installation can be repeated after the user removes it in system settings.
        if(job==0&&!found.empty()){
            auto finished=std::remove_if(tasks.begin(),tasks.end(),[&](const InstallPackage& t){
                return t.jobId==0&&t.path==workerPath(root)&&t.state==InstallState::Complete;
            });
            if(finished!=tasks.end()){tasks.erase(finished,tasks.end());saveLocked();}
        }
        view=found;viewError=error;loading=false;updateViewLocked();
        if(autoSubmit&&job==0&&!found.empty()&&busyPath.empty()&&requests.empty()&&!batchActive){
            // Launch-time reinstall: the included worker goes through the same path as a manual install.
            InstallPackage request=found.front();request.state=InstallState::Registering;request.note="Preparing system installation";
            requests.push_back(request);installLog("Worker reinstall queued");pthread_cond_signal(&changed);
        }}pthread_mutex_unlock(&mutex);continue;}
    if(!requests.empty()){
        InstallPackage request=requests.front();requests.erase(requests.begin());std::string path=request.path;busyPath=path;int job=request.jobId;
        pthread_mutex_unlock(&mutex);
        InstallPackage pkg;std::string error;bool reused=request.taskId>=0,alreadyComplete=false,alreadyInstalled=false,ok=false;
        pkg.batchRequest=request.batchRequest;
        if(reused){
            pkg=request;int percent=pkg.percent;
            ok=backend.pollTask&&backend.pollTask(pkg.taskId,percent,alreadyComplete,error);pkg.percent=percent;
            if(ok&&!alreadyComplete)ok=backend.resumeTask?backend.resumeTask(pkg.taskId,error):backend.startTask&&backend.startTask(pkg.taskId,error);
            installLog("Retry owned task: path=%s task=%d complete=%d ok=%d",path.c_str(),pkg.taskId,alreadyComplete,ok);
        }else{
            ok=inspectPackage(path,pkg,error);
            if(ok && job==0){
                std::string staged;
                ok=path==workerPath(root)&&pkg.contentId==workerContentId&&readQueueFile(path,staged)==1&&staged==readFile(workerSource);
                if(!ok)error="Bundled worker verification failed. Reopen worker setup.";
                pkg.name="NULL_store Download Worker";
                pkg.verifiedWorkerInstall = ok;
                if (ok) workerInstallConfirmedThisSession = false;
            }else if(job<=0)ok=false;
            pkg.jobId=job;
            if(ok&&job>0&&!pkg.patch&&backend.isInstalled&&backend.isInstalled(pkg))alreadyInstalled=true;
            else if(ok)ok=backend.registerTask&&backend.registerTask(pkg,pkg.taskId,error)&&pkg.taskId>=0;
        }
        if(alreadyInstalled){
            // The PS4 already has this title: it is listed as installed, and nothing is sent to BGFT.
            pkg.taskId=-1;pkg.state=InstallState::Complete;pkg.percent=100;pkg.note="Already installed on this PS4";
            pthread_mutex_lock(&mutex);
            tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const InstallPackage&t){return t.path==path;}),tasks.end());tasks.push_back(pkg);
            for(auto&v:view)if(v.path==path){v.state=InstallState::Complete;v.note=pkg.note;}
            viewError.clear();saveLocked();
            installLog("Already installed: job=%d title=%s package=%s",job,pkg.titleId.c_str(),path.c_str());
            if(request.batchRequest&&batchActive){batchWaitingTask=-1;queueNextBatchLocked();}
            busyPath.clear();updateViewLocked();pthread_mutex_unlock(&mutex);continue;
        }
        pthread_mutex_lock(&mutex);
        if(ok&&!reused){
            pkg.state=InstallState::Registered;pkg.note="Registered with PS4 installer";
            for(auto it=tasks.begin();it!=tasks.end();){
                if(it->taskId==pkg.taskId&&it->path!=path&&it->state!=InstallState::Complete&&releaseStaleTask(*it))it=tasks.erase(it);
                else ++it;
            }
            tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const InstallPackage&t){return t.path==path;}),tasks.end());tasks.push_back(pkg);
            if(job==0)workerTaskStartedHere=true;
            saveLocked();
        }
        pthread_mutex_unlock(&mutex);
        if(ok&&!reused)ok=backend.startTask&&backend.startTask(pkg.taskId,error);
        pthread_mutex_lock(&mutex);
        if(ok){
            if (alreadyComplete && pkg.verifiedWorkerInstall) workerInstallConfirmedThisSession = true;
            viewError.clear();for(auto&t:tasks)if(t.taskId==pkg.taskId&&t.path==path){t.state=alreadyComplete?InstallState::Complete:InstallState::Installing;t.percent=alreadyComplete?100:std::max(-1,std::min(99,pkg.percent));t.note=alreadyComplete?"Installed":"Installing";}saveLocked();
            if(request.batchRequest&&batchActive){
                if(alreadyComplete){batchWaitingTask=-1;queueNextBatchLocked();}
                else batchWaitingTask=pkg.taskId;
            }
        }else{
            viewError=error.empty()?"Could not install this package":error;
            for(auto&v:view)if(v.path==path){v.state=InstallState::Error;v.note=viewError;}
            for(auto&t:tasks){if(t.path==path){t.state=InstallState::Error;t.note=viewError;}}
            saveLocked();
            if(request.batchRequest&&batchActive){batchPaused=true;batchWaitingTask=-1;batchFailedPath=path;
                installLog("Install all paused: job=%d package=%s error=%s",batchJob,pkg.name.c_str(),viewError.c_str());}
        }
        busyPath.clear();updateViewLocked();pthread_mutex_unlock(&mutex);continue;
    }
    // Only IDs created by Portal are polled; never adopt a task by content ID.
    std::vector<InstallPackage>poll;for(auto&t:tasks)if((workerPackages||t.jobId>0)&&(t.state==InstallState::Registered||t.state==InstallState::Installing||t.state==InstallState::Unavailable))poll.push_back(t);pthread_mutex_unlock(&mutex);
    for(auto&t:poll){
        std::string error;bool ok=true;
        if(t.state==InstallState::Registered)
            ok=backend.resumeTask?backend.resumeTask(t.taskId,error):backend.startTask&&backend.startTask(t.taskId,error);
        int percent=t.percent;bool complete=false;
        if(ok)ok=backend.pollTask&&backend.pollTask(t.taskId,percent,complete,error);
        int cleanupJob=0;std::string cleanupPath;bool allowFolderRemoval=false;
        pthread_mutex_lock(&mutex);
        for(auto&owned:tasks)if(owned.taskId==t.taskId&&owned.path==t.path){
            const bool batchTask=owned.batchRequest;
            // An install the PS4 keeps refusing is ended: nothing else stops the poll.
            owned.pollFailures=ok?0:owned.pollFailures+1;
            const int failureLimit=owned.jobId==0?kWorkerPollFailureLimit:kInstallPollFailureLimit;
            const bool abandon=!ok&&owned.pollFailures>=failureLimit;
            const InstallState state=abandon?InstallState::Error:!ok?(batchTask?InstallState::Error:InstallState::Unavailable):
                                     complete?InstallState::Complete:InstallState::Installing;
            const int value=complete?100:std::max(-1,std::min(99,percent));
            const std::string note=abandon?"The PS4 no longer reports this "+std::string(owned.jobId==0?"worker ":"")+"install ("+error+"). Try the install again.":
                                   !ok?error:complete?"Installed":"Installing";
            if(abandon)installLog("%s install ended after %d refused polls: task=%d error=%s",owned.jobId==0?"Worker":"Package",owned.pollFailures,owned.taskId,error.c_str());
            const bool changed=owned.state!=state||owned.percent!=value||owned.note!=note;
            owned.state=state;owned.percent=value;owned.note=note;
            if(complete&&ok)owned.completedThisSession=true;
            if(changed){
                if(complete&&ok&&owned.verifiedWorkerInstall)workerInstallConfirmedThisSession=true;
                saveLocked();updateViewLocked();
            }
            if(batchTask&&batchActive&&owned.jobId==batchJob){
                if(!ok){
                    batchPaused=true;batchWaitingTask=-1;batchFailedPath=owned.path;
                    viewError=error.empty()?"System installation needs attention":error;
                    installLog("Install all paused: job=%d package=%s error=%s",batchJob,owned.name.c_str(),viewError.c_str());++version;
                }else if(batchWaitingTask==owned.taskId){
                    batchWaitingTask=-1;installLog("Install all acknowledged: job=%d package=%s state=%s",batchJob,owned.name.c_str(),complete?"complete":"installing");queueNextBatchLocked();
                }
            }
            if(complete&&ok&&owned.jobId>0&&ns::loadTorrentSettings(root).choice[ns::TORRENT_INSTALL_CLEANUP]==1){
                cleanupJob=owned.jobId;cleanupPath=owned.path;
                bool activeInstall=false,preexistingComplete=false;
                for(const auto&other:tasks){
                    if(other.jobId!=cleanupJob||other.taskId==owned.taskId)continue;
                    if(other.state==InstallState::Registered||other.state==InstallState::Installing||
                       other.state==InstallState::Registering)activeInstall=true;
                    if(other.state==InstallState::Complete&&!other.completedThisSession)preexistingComplete=true;
                }
                for(const auto&request:requests)if(request.jobId==cleanupJob)activeInstall=true;
                if(!busyPath.empty()&&downloadJobDirFromFile(root,cleanupJob,busyPath)==
                   downloadJobDirFromFile(root,cleanupJob,cleanupPath))activeInstall=true;
                allowFolderRemoval=!activeInstall&&!preexistingComplete;
            }
            break;
        }
        pthread_mutex_unlock(&mutex);
        if(cleanupJob){
            std::string cleanupError;
            const bool cleaned=cleanupInstalled&&cleanupInstalled(cleanupJob,cleanupPath,allowFolderRemoval,cleanupError);
            installLog("Post-install cleanup %s: job=%d package=%s folder_removal=%d%s%s",
                       cleaned?"accepted":"failed",cleanupJob,t.name.c_str(),allowFolderRemoval?1:0,
                       cleaned?"":" reason=",cleaned?"":cleanupError.c_str());
            if(!cleaned){
                if(cleanupError.empty())cleanupError="Post-install cleanup is unavailable.";
                pthread_mutex_lock(&mutex);
                for(auto&owned:tasks)if(owned.taskId==t.taskId&&owned.path==t.path){
                    owned.note="Installed; cleanup failed: "+cleanupError;
                    saveLocked();updateViewLocked();break;
                }
                pthread_mutex_unlock(&mutex);
            }
        }
    }
    pthread_mutex_lock(&mutex);if(journalDirty)saveLocked();if(!quitting&&!scanPending&&!removingWorker&&!checkWorkerPending&&requests.empty()){struct timespec until;clock_gettime(CLOCK_REALTIME,&until);until.tv_sec+=1;pthread_cond_timedwait(&changed,&mutex,&until);}pthread_mutex_unlock(&mutex);
}}
