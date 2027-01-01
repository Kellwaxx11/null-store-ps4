#include "path_info.h"
#include "installer.h"
#include "queue_store.h"
#include "worker_package.h"
#include "worker_launch_attempt.h"
#include "download_paths.h"
#include "debrid_receipt.h"
#include "install_log.h"
#include "bgft_abi.h"
#include <dirent.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctime>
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
static std::string workerPath(const std::string& root) {
    return root + "/bundled-download-worker-" + bundledWorkerPackageDigest() + ".pkg";
}
static bool verifiedWorkerStaging(const std::string& root, const InstallPackage& pkg) {
    const auto build = bundledWorkerBuildId();
    if (build.empty() || pkg.jobId != 0 || pkg.path != workerPath(root) || pkg.contentId != workerContentId) return false;
    std::string staged;
    return readQueueFile(pkg.path, staged) == 1 && !staged.empty() &&
           staged.size() == pkg.bytes && staged == readFile(kIncludedWorkerPkg);
}
static void confirmedManagedWorkerInstall(const std::string& root) {
    const auto build = bundledWorkerBuildId();
    const auto receipt = workerInstallReceipt(build);
    if (receipt.empty()) return;
    workerInstallConfirmedThisSession = true;
    if (!durableReplace(workerInstallReceiptPath(root), receipt, 0644))
        installLog("Could not save managed worker installation confirmation: errno=%d", errno);
    if (!clearWorkerLaunchRepair(root, build))
        installLog("Could not clear repaired worker launch record: errno=%d", errno);
}
static std::vector<InstallPackage> prepareWorker(const std::string& root, std::string& error) {
    InstallPackage pkg;
    if (bundledWorkerBuildId().empty() || bundledWorkerPackageDigest().empty() ||
        !inspectPackage(kIncludedWorkerPkg, pkg, error) || pkg.contentId != workerContentId) {
        error = "The BG worker package is missing or invalid.";
        return {};
    }
    const auto bytes = readFile(kIncludedWorkerPkg);
    if (bytes.size() != pkg.bytes) {
        error = "Could not read the complete BG worker package.";
        return {};
    }
    const auto path = workerPath(root);
    std::string cached;
    if (readQueueFile(path, cached) != 1 || cached != bytes) {
        if (!durableReplace(path, bytes, 0644)) {
            error = "Could not stage the BG worker: " + std::string(strerror(errno));
            return {};
        }
    }
    pkg.path = path;
    pkg.name = "NULL_store BG worker";
    return {pkg};
}
static void scanDir(const std::string&path,int job,std::vector<InstallPackage>&v,std::string&error,int depth,int&entries){if(depth>16||entries>8192||v.size()>=128)return;struct stat root;if(portalPathInfo(path.c_str(),&root)||!S_ISDIR(root.st_mode))return;DIR*d=opendir(path.c_str());if(!d){error="Cannot read downloaded files";return;}while(auto*e=readdir(d)){std::string name=e->d_name;if(name=="."||name=="..")continue;if(++entries>8192)break;std::string p=path+"/"+name;struct stat st;if(portalPathInfo(p.c_str(),&st))continue;if(S_ISDIR(st.st_mode))scanDir(p,job,v,error,depth+1,entries);else if(S_ISREG(st.st_mode)&&name.size()>4&&lower(name.substr(name.size()-4))==".pkg"){InstallPackage pkg;std::string why;if(inspectPackage(p,pkg,why)){pkg.jobId=job;v.push_back(pkg);}else error=name+": "+why;}}closedir(d);}
static std::string metadataPath(const std::string& root, int job)
{
    return root + "/torrents/" + std::to_string(job) + ".torrent";
}

// A Debrid transfer keeps its checkpoint next to the file until every part has arrived.
static bool unfinishedDebridFile(const std::string& path)
{
    struct stat info{};
    return portalPathInfo((path + ".parts").c_str(), &info) == 0;
}

// The record of a check lists the files that belong to the download and their sizes. It is not needed to
// install: a finished download is checked only when the user asks for it.
static bool verifiedForInstall(const std::string& root, int job, const InstallPackage& pkg)
{
    if (job <= 0 || !savedDebridDownload(metadataPath(root, job))) return true;
    std::string hash;
    std::map<std::string,uint64_t> verified;
    if (!readDebridReceipt(metadataPath(root, job), hash, verified)) return !unfinishedDebridFile(pkg.path);
    const auto dir = downloadJobDirFromFile(root, job, pkg.path);
    if (dir.empty() || pkg.path != dir + "/" + pkg.name) return false;
    const auto file = verified.find(pkg.name);
    return file != verified.end() && file->second == pkg.bytes;
}

std::vector<InstallPackage> scanPackages(const std::string& root, int job, const std::string& downloadDir,
                                         std::string& error)
{
    std::vector<InstallPackage> packages;
    if (job <= 0 || !validDownloadDir(root, job, downloadDir) || !downloadDirectoryChain(downloadDir)) {
        error = "Select a valid completed download first";
        installLog("scan packages rejected: job=%d path=%s", job, downloadDir.c_str());
        return packages;
    }
    int entries = 0;
    installLog("scan packages begin: job=%d path=%s", job, downloadDir.c_str());
    std::string hash;
    std::map<std::string,uint64_t> verified;
    const bool debrid = savedDebridDownload(metadataPath(root, job));
    if (debrid && readDebridReceipt(metadataPath(root, job), hash, verified)) {
        for (const auto& file : verified) {
            const auto& name = file.first;
            if (packages.size() >= 128) break;
            if (name.size() <= 4 || lower(name.substr(name.size() - 4)) != ".pkg") continue;
            InstallPackage pkg;
            if (!inspectPackage(downloadDir + "/" + name, pkg, error)) continue;
            if (pkg.bytes != file.second) {
                error = "A verified package changed size.";
                continue;
            }
            pkg.jobId = job;
            packages.push_back(std::move(pkg));
        }
    } else {
        scanDir(downloadDir, job, packages, error, 0, entries);
        if (debrid) packages.erase(std::remove_if(packages.begin(), packages.end(), [](const InstallPackage& pkg) {
            return unfinishedDebridFile(pkg.path);
        }), packages.end());
    }
    std::sort(packages.begin(), packages.end(), [](const InstallPackage& a, const InstallPackage& b) {
        return lower(a.name) < lower(b.name);
    });
    if (packages.empty() && error.empty())
        error = "No complete .pkg files found. Archives must be extracted first.";
    installLog("scan packages complete: job=%d entries=%d packages=%zu error=%s",
               job, entries, packages.size(), error.c_str());
    return packages;
}
std::vector<InstallPackage> scanPackages(const std::string&root,int job,std::string&error){return scanPackages(root,job,defaultDownloadDir(root,job),error);}
static std::string cleanInstall(std::string s){for(char&c:s)if(c=='\t'||c=='\r'||c=='\n')c=' ';return s;}
PackageInstaller::PackageInstaller(std::string p,InstallBackend b,bool allowWorker):root(p),backend(b),workerPackages(allowWorker){pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);auto raw=loadQueue(root+"/installs.tsv");size_t p0=0;while(p0<raw.size()&&tasks.size()<256){auto end=raw.find('\n',p0);if(end==std::string::npos)break;auto line=raw.substr(p0,end-p0);p0=end+1;std::vector<std::string>f;size_t k=0;for(;;){auto e=line.find('\t',k);f.push_back(line.substr(k,e-k));if(e==std::string::npos)break;k=e+1;}if(f.size()!=9)continue;InstallPackage t;t.jobId=atoi(f[0].c_str());t.path=migratedDownloadPath(root,f[1]);t.name=f[2];t.contentId=f[3];t.bytes=strtoull(f[4].c_str(),0,10);t.taskId=atoi(f[5].c_str());int state=atoi(f[6].c_str());t.percent=std::max(-1,std::min(100,atoi(f[7].c_str())));t.note=f[8];bool safe=!downloadJobDirFromFile(root,t.jobId,t.path).empty();if(t.jobId<0)continue;if(t.jobId==0)safe=f[0]=="0"&&(t.path==workerPath(root)||t.path==root+"/bundled-download-worker-1.1.pkg"||t.path==root+"/bundled-download-worker.pkg")&&t.contentId==workerContentId;if(!safe||state<0||state>6||t.taskId<0)continue;t.titleId=t.contentId.size()==36?t.contentId.substr(7,9):"";t.verifiedWorkerInstall=workerPackages&&t.jobId==0&&verifiedWorkerStaging(root,t);t.state=InstallState(state);if(t.state==InstallState::Error&&t.note.find("System task registered, but its recovery record") == 0){t.state=InstallState::Installing;t.percent=-1;t.note="Installing";}tasks.push_back(t);}}
PackageInstaller::~PackageInstaller(){pthread_mutex_lock(&mutex);quitting=true;pthread_cond_broadcast(&changed);pthread_mutex_unlock(&mutex);if(started)pthread_join(worker,0);pthread_cond_destroy(&changed);pthread_mutex_destroy(&mutex);}
bool PackageInstaller::start(){if(started)return true;started=pthread_create(&worker,0,entry,this)==0;return started;}
void* PackageInstaller::entry(void*p){static_cast<PackageInstaller*>(p)->loop();return 0;}
bool PackageInstaller::saveLocked(){std::string s;for(auto&t:tasks)s+=std::to_string(t.jobId)+"\t"+cleanInstall(t.path)+"\t"+cleanInstall(t.name)+"\t"+t.contentId+"\t"+std::to_string(t.bytes)+"\t"+std::to_string(t.taskId)+"\t"+std::to_string(int(t.state))+"\t"+std::to_string(t.percent)+"\t"+cleanInstall(t.note)+"\n";bool wasDirty=journalDirty;
    bool ok=saveQueue(root+"/installs.tsv",s,0644);int code=ok?0:errno;
    journalDirty=!ok;
    if(!ok&&(!wasDirty||journalError!=code))installLog("Installer recovery save failed: path=%s/installs.tsv errno=%d (%s); continuing task monitoring",root.c_str(),code,strerror(code));
    if(ok&&wasDirty)installLog("Installer recovery save restored: %zu tasks",tasks.size());
    journalError=code;if(wasDirty!=journalDirty)++version;
    return ok;
}
void PackageInstaller::updateViewLocked(){for(auto&v:view)for(auto&t:tasks)if(v.path==t.path)v=t;++version;}
void PackageInstaller::scan(int job){scan(job,defaultDownloadDir(root,job));}
void PackageInstaller::scan(int job,const std::string&dir){pthread_mutex_lock(&mutex);scanJob=viewJob=job;scanDir=dir;scanPending=loading=true;view.clear();viewError.clear();++version;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
void PackageInstaller::submit(const std::string& path, bool asNew) {
    pthread_mutex_lock(&mutex);
    for (auto& package : view) {
        if (package.path != path) continue;
        if (asNew && !canRetryInstallAsNew(package)) break;
        if (package.state == InstallState::Registering ||
            (package.taskId >= 0 && package.state != InstallState::Error && package.state != InstallState::Unavailable)) {
            viewError = "Already handed to the system installer. Check PS4 Notifications.";
            ++version;
            break;
        }
        const bool duplicate = busyPath == path || std::any_of(requests.begin(), requests.end(),
            [&](const Request& request) { return request.package.path == path; });
        if (!duplicate) {
            requests.push_back({package, asNew});
            package.state = InstallState::Registering;
            package.note = "Preparing system installation";
            viewError.clear();
            ++version;
            pthread_cond_signal(&changed);
        }
        break;
    }
    pthread_mutex_unlock(&mutex);
}
bool PackageInstaller::snapshot(uint64_t&v,std::vector<InstallPackage>&out,bool&busy,std::string&error){pthread_mutex_lock(&mutex);bool changed=v!=version;if(changed){out=view;busy=loading;error=viewError;if(error.empty()&&journalDirty)error="Installation continues. Keep NULL_store open while its progress record is being saved.";v=version;}pthread_mutex_unlock(&mutex);return changed;}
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
    for (const auto& request : requests) if (request.package.jobId == 0) busy = true;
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
        const WorkerLaunchLock lifecycle(root, error);
        // Uninstall is the only action allowed to remove a worker. A refused
        // removal must never turn into an install or a second removal.
        const bool ok = lifecycle && workerPackages && backend.removeWorker && backend.removeWorker(error);
        pthread_mutex_lock(&mutex);
        if (ok) {
            if (!forgetWorkerInstallReceipt(root))
                installLog("Could not clear removed worker confirmation: errno=%d", errno);
            const auto build = bundledWorkerBuildId();
            if (!build.empty() && !clearWorkerLaunchRepair(root, build))
                installLog("Could not clear removed worker repair record: errno=%d", errno);
            workerState = WorkerInstallState::Missing;
            unlink((root + "/worker-enabled.txt").c_str());
            unlink(workerPath(root).c_str());
            const auto previous = tasks.size();
            tasks.erase(std::remove_if(tasks.begin(), tasks.end(), [](const InstallPackage& p) {
                return p.jobId == 0 && p.contentId == workerContentId;
            }), tasks.end());
            if (tasks.size() != previous) saveLocked();
            if (!viewJob) view.clear();
            ++version;
        }
        removalError = ok ? "" : (error.empty() ? "Cannot remove the BG worker right now." : error);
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
        pthread_mutex_unlock(&mutex);
        continue;
    }
    if(scanPending){int job=scanJob;std::string dir=scanDir;scanPending=false;pthread_mutex_unlock(&mutex);std::string error;auto found=workerPackages&&job==0&&dir.empty()?prepareWorker(root,error):scanPackages(root,job,dir,error);pthread_mutex_lock(&mutex);if(viewJob==job&&scanDir==dir){
        // An explicit worker installation can be repeated after the user removes it in system settings.
        if(job==0&&!found.empty()){
            auto finished=std::remove_if(tasks.begin(),tasks.end(),[&](const InstallPackage& t){
                return t.jobId==0&&t.path==workerPath(root)&&t.state==InstallState::Complete;
            });
            if(finished!=tasks.end()){tasks.erase(finished,tasks.end());saveLocked();}
        }
        view=found;viewError=error;loading=false;updateViewLocked();}pthread_mutex_unlock(&mutex);continue;}
    if(!requests.empty()){
        const bool asNew = requests.front().asNew;
        const InstallPackage request = std::move(requests.front().package);
        requests.erase(requests.begin());
        const std::string& path = request.path;
        const int job = request.jobId;
        // A poll already in progress when the user confirmed may have changed the task.
        if (asNew && std::none_of(tasks.begin(), tasks.end(), [&](const InstallPackage& task) {
                return task.taskId == request.taskId && task.jobId == job && task.path == path &&
                       task.contentId == request.contentId && task.bytes == request.bytes && canRetryInstallAsNew(task);
            })) {
            updateViewLocked();
            pthread_mutex_unlock(&mutex);
            continue;
        }
        busyPath=path;
        pthread_mutex_unlock(&mutex);
        InstallPackage pkg;std::string error;bool reused=request.taskId>=0,alreadyComplete=false,ok=false;
        if(reused){
            pkg=request;int percent=pkg.percent;
            ok=backend.pollTask&&backend.pollTask(pkg.taskId,percent,alreadyComplete,error);pkg.percent=percent;
            if (asNew) {
                // A responding task stays under normal monitoring. Only the same
                // failure on a fresh query allows another registration attempt.
                pkg.note = error;
                if (!ok && !alreadyComplete && canRetryInstallAsNew(pkg)) {
                    reused = false;
                    pkg = InstallPackage{};
                    error.clear();
                }
            } else if (ok && !alreadyComplete) {
                ok=backend.resumeTask?backend.resumeTask(pkg.taskId,error):backend.startTask&&backend.startTask(pkg.taskId,error);
            }
            installLog("Retry owned task: path=%s task=%d complete=%d ok=%d fresh=%d",path.c_str(),request.taskId,alreadyComplete,ok,!reused);
        }
        if(!reused){
            if (asNew && (downloadJobDirFromFile(root, job, path).empty() ||
                          !downloadDirectoryChain(path.substr(0, path.find_last_of('/'))))) {
                error = "Check the download folder before trying again.";
            } else {
                ok=inspectPackage(path,pkg,error);
            }
            if (ok && asNew && (pkg.path != request.path || pkg.contentId != request.contentId || pkg.bytes != request.bytes)) {
                ok = false;
                error = "The package has changed. Check the download before installing.";
            }
            if (ok && !verifiedForInstall(root,job,pkg)) {
                ok=false;
                error="Resume and verify the Debrid download before installing this package.";
            }
            if(ok && job==0){
                ok=verifiedWorkerStaging(root,pkg);
                if(!ok)error="Could not verify the BG worker. Open Downloads and press L3 to try again.";
                pkg.name="NULL_store BG worker";
                pkg.verifiedWorkerInstall = ok;
            }else if(job<=0)ok=false;
            pkg.jobId=job;
            if (ok && pkg.verifiedWorkerInstall) {
                const WorkerLaunchLock lifecycle(root, error);
                ok = static_cast<bool>(lifecycle);
                // Leave the previous installation and its receipt intact if
                // preflight or registration fails. Completion replaces the
                // receipt with one bound to this exact package digest.
                if (ok && backend.prepareWorkerInstall) ok = backend.prepareWorkerInstall(pkg, error);
                if (ok) ok = backend.registerTask && backend.registerTask(pkg,pkg.taskId,error) && pkg.taskId>=0;
            } else if (ok) {
                ok = backend.registerTask && backend.registerTask(pkg,pkg.taskId,error) && pkg.taskId>=0;
            }
        }
        // If validation or registration failed, the original task still owns
        // this path. Its journal entry must survive a relaunch unchanged.
        const bool keepOriginal = asNew && !reused && !ok;
        pthread_mutex_lock(&mutex);
        if(ok&&!reused){
            pkg.state=InstallState::Registered;pkg.note="Registered with PS4 installer";
            tasks.erase(std::remove_if(tasks.begin(),tasks.end(),[&](const InstallPackage&t){return t.path==path;}),tasks.end());tasks.push_back(pkg);
            saveLocked();
        }
        pthread_mutex_unlock(&mutex);
        if(ok&&!reused)ok=backend.startTask&&backend.startTask(pkg.taskId,error);
        pthread_mutex_lock(&mutex);
        if(ok){
            if (alreadyComplete && pkg.verifiedWorkerInstall) confirmedManagedWorkerInstall(root);
            viewError.clear();for(auto&t:tasks)if(t.taskId==pkg.taskId){t.state=alreadyComplete?InstallState::Complete:InstallState::Installing;t.percent=alreadyComplete?100:std::max(-1,std::min(99,pkg.percent));t.note=alreadyComplete?"Installed":"Installing";}saveLocked();
        }else{
            viewError=error.empty()?"Could not install this package":error;
            if (!keepOriginal) {
                for(auto&v:view)if(v.path==path){v.state=InstallState::Error;v.note=viewError;}
                for(auto&t:tasks)if(t.path==path){t.state=InstallState::Error;t.note=viewError;}
                saveLocked();
            }
        }
        busyPath.clear();updateViewLocked();pthread_mutex_unlock(&mutex);continue;
    }
    // Only IDs created by Portal are polled; never adopt a task by content ID.
    std::vector<InstallPackage>poll;for(auto&t:tasks)if((workerPackages||t.jobId>0)&&(t.state==InstallState::Registered||t.state==InstallState::Installing||t.state==InstallState::Unavailable))poll.push_back(t);pthread_mutex_unlock(&mutex);
    for(auto&t:poll){std::string error;bool ok=true;if(t.state==InstallState::Registered)ok=backend.resumeTask?backend.resumeTask(t.taskId,error):backend.startTask&&backend.startTask(t.taskId,error);int percent=t.percent;bool complete=false;if(ok)ok=backend.pollTask&&backend.pollTask(t.taskId,percent,complete,error);pthread_mutex_lock(&mutex);for(auto&owned:tasks)if(owned.taskId==t.taskId){InstallState state=!ok?InstallState::Unavailable:complete?InstallState::Complete:InstallState::Installing;int value=complete?100:std::max(-1,std::min(99,percent));std::string note=!ok?error:complete?"Installed":"Installing";bool changed=owned.state!=state||owned.percent!=value||owned.note!=note;owned.state=state;owned.percent=value;owned.note=note;if(changed){if (complete && ok && owned.verifiedWorkerInstall) confirmedManagedWorkerInstall(root);saveLocked();updateViewLocked();}break;}pthread_mutex_unlock(&mutex);}
    pthread_mutex_lock(&mutex);if(journalDirty)saveLocked();if(!quitting&&!scanPending&&!removingWorker&&!checkWorkerPending&&requests.empty()){struct timespec until;clock_gettime(CLOCK_REALTIME,&until);until.tv_sec+=1;pthread_cond_timedwait(&changed,&mutex,&until);}pthread_mutex_unlock(&mutex);
}}
