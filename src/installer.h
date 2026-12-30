#pragma once
#include "catalog.h"
#include <stdint.h>
#include <pthread.h>
#include <functional>
enum class InstallState {Ready,Registering,Registered,Installing,Complete,Error,Unavailable};
struct InstallPackage {int jobId=0,taskId=-1,pollFailures=0;std::string path,name,contentId,titleId,note;uint64_t bytes=0;uint32_t contentType=0,contentFlags=0;bool patch=false,verifiedWorkerInstall=false,batchRequest=false,completedThisSession=false;InstallState state=InstallState::Ready;int percent=-1;};
inline std::string installStatusText(const InstallPackage& package){
    if(package.state==InstallState::Complete)return "Installed";
    if(package.state!=InstallState::Installing)return package.note;
    if(package.percent>0&&package.percent<100)return "Installing  "+std::to_string(package.percent)+"%";
    return "Installing";
}
enum class WorkerInstallState { Unchecked, Unknown, Missing, Current, Different, Installed, Installing };

struct InstallBackend {
    bool (*registerTask)(const InstallPackage&,int&,std::string&);
    bool (*startTask)(int,std::string&);
    bool (*pollTask)(int,int&,bool&,std::string&);
    bool (*resumeTask)(int,std::string&);
    bool (*removeWorker)(std::string&) = nullptr;
    WorkerInstallState (*checkWorker)() = nullptr;
    // True when a base game (not a patch) is already installed, so it is not sent to the PS4 again.
    bool (*isInstalled)(const InstallPackage&) = nullptr;
};
struct InstallBatchProgress {
    bool active=false,paused=false,finished=false,cancelled=false;
    size_t position=0,total=0;
    std::string failedPath;
};
bool inspectPackage(const std::string&,InstallPackage&,std::string&);
std::vector<InstallPackage> scanPackages(const std::string&,int,std::string&,bool extractArchives=false);
std::vector<InstallPackage> scanPackages(const std::string&,int,const std::string&,std::string&,bool extractArchives=false);
inline std::string storageInstallPath(const std::string&p){return p.compare(0,6,"/data/")==0?"/user"+p:p;}
class PackageInstaller {
    std::string root;InstallBackend backend;bool workerPackages;std::function<bool(int,const std::string&,bool,std::string&)> cleanupInstalled;pthread_mutex_t mutex;pthread_cond_t changed;pthread_t worker;bool started=false,quitting=false,scanPending=false;int scanJob=0,viewJob=0;std::string scanDir,viewError;bool loading=false;uint64_t version=1;std::vector<InstallPackage>view,tasks;
    std::vector<InstallPackage> requests;std::string busyPath;bool journalDirty=false;int journalError=0;
    std::vector<std::string> batchPaths;size_t batchNext=0,batchPosition=0,batchTotal=0;int batchJob=0,batchWaitingTask=-1;bool batchActive=false,batchPaused=false,batchFinished=false,batchCancelled=false,scanArchivesEnabled=false;std::string batchFailedPath;
    bool removingWorker=false, removalReady=false;
    std::string removalError;
    bool checkWorkerPending = false;
    WorkerInstallState workerState = WorkerInstallState::Unchecked;
    // True once this process registered a worker task. Worker rows loaded from disk are not live until then.
    bool workerTaskStartedHere = false;
    // Set by reinstallWorkerIfMissing(): queue the included worker when the check finds it missing.
    bool autoWorkerPending = false, autoWorkerSubmit = false;
    // Set by requestWorkerUpdateCheck(): report once when the installed worker differs from the included one.
    bool autoWorkerUpdateCheck = false, workerUpdateWanted = false;
    static void* entry(void*);void loop();bool saveLocked();void updateViewLocked();bool queueNextBatchLocked();void cancelBatchLocked();
    void claimTaskIdsLocked();bool dropStaleWorkerTasksLocked(bool missing);void queueWorkerReinstallLocked();
public:
    // True when the included worker was installed by this store before (its staged copy is kept until removal).
    static bool workerStaged(const std::string& root);
    // Installs the included worker again if the check finds it missing. Used at launch.
    void reinstallWorkerIfMissing();
    // Checks at launch whether the installed worker differs from this store's build; takeWorkerUpdate() reports it once.
    void requestWorkerUpdateCheck();
    bool takeWorkerUpdate();
    // Installs the included worker after a removal made for an update (the removal deletes the staged copy).
    void reinstallWorkerAfterRemoval();
    void checkWorker();
    WorkerInstallState workerInstallState();
    bool canRemoveWorker(std::string& error);
    void removeWorker();
    bool takeWorkerRemoval(std::string& error);
    PackageInstaller(std::string,InstallBackend,bool workerPackages=true,
                     std::function<bool(int,const std::string&,bool,std::string&)> cleanupInstalled={});~PackageInstaller();bool start();
    void scan(int);void scan(int,const std::string&,bool extractArchives=false);void submit(const std::string&);void submitAll(int);void continueInstallAll();void cancelRemaining();bool snapshot(uint64_t&,std::vector<InstallPackage>&,bool&,std::string&,InstallBatchProgress* = nullptr);
};
InstallBackend ps4InstallBackend();
bool ps4WorkerInstallVerified();
// Applies a verified package to the installed store in place (see installer_ps4.cpp).
bool installPackageInPlace(const std::string&, std::string&);
bool ps4QueueDirectDownload(const std::string& url, const std::string& contentId, const std::string& contentName,
                            uint64_t packageSize, std::string& error);
