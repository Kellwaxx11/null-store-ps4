#include "installer.h"
#include "mapped_module.h"
#include "install_log.h"
#include "bgft_abi.h"
#include "worker_package.h"
#include "worker_launch_attempt.h"
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <orbis/AppInstUtil.h>
#include <orbis/_types/bgft.h>
#ifndef PORTAL_HOST
#include <orbis/libkernel.h>
#else
#include <orbis/_types/kernel.h>
extern "C" int32_t sceKernelGetModuleList(uint32_t*,size_t,size_t*);
extern "C" int32_t sceKernelGetModuleInfo(uint32_t,OrbisKernelModuleInfo*);
extern "C" uint32_t sceKernelLoadStartModule(const char*,size_t,const void*,uint32_t,void*,void*);
extern "C" const char* sceKernelGetFsSandboxRandomWord();
extern "C" int32_t sceKernelDlsym(int32_t,const char*,void**);
#endif
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <time.h>
// PS4 Games Installer uses a public BGFT session with StorageEx for local PKGs.
// Keep task start, resume and progress on that same session.
using NullBGFT::Init;using NullBGFT::ParamsEx;using NullBGFT::Progress;
extern "C" int bgftInit(Init*) __asm__("sceBgftServiceInit");
extern "C" int bgftTerm() __asm__("sceBgftServiceTerm");
extern "C" int bgftRegister(ParamsEx*,int*) __asm__("sceBgftServiceIntDownloadRegisterTaskByStorageEx");
extern "C" int bgftStart(int) __asm__("sceBgftServiceDownloadStartTask");
extern "C" int bgftResume(int) __asm__("sceBgftServiceDownloadResumeTask");
extern "C" int bgftProgress(int,Progress*) __asm__("sceBgftServiceDownloadGetProgress");
static bool bgftReady=false,moduleReady=false,cleanupRegistered=false;static void*heap=nullptr;
static std::map<int,int>progressReports;
static std::string apiError(const char*what,int code){installLog("%s: 0x%08X",what,(unsigned)code);char s[240];snprintf(s,sizeof s,"%s (0x%08X). See installer.log for details.",what,(unsigned)code);return s;}
static void finalize(){
    if(bgftReady){int r=bgftTerm();installLog("sceBgftServiceTerm: 0x%08X",(unsigned)r);bgftReady=false;}
    free(heap);heap=nullptr;
}
static bool loadNativeModule(const char*name,const char*path,std::string&error){
    // Match flatz/module.c: titles see system libraries through a randomized
    // mount. /system/common/lib is a path outside the normal title namespace.
    const char*word=sceKernelGetFsSandboxRandomWord();
    if(word&&*word){
        const char*file=strrchr(path,'/');file=file?file+1:path;
        std::string sandboxPath="/"+std::string(word)+"/common/lib/"+file;
        int entryResult=0;int handle=(int)sceKernelLoadStartModule(sandboxPath.c_str(),0,0,0,0,&entryResult);
        installLog("Installer module %s: sandbox path=%s handle=0x%08X start=0x%08X",name,sandboxPath.c_str(),(unsigned)handle,(unsigned)entryResult);
        if(handle>=0&&entryResult>=0)return true;
        int code=handle<0?handle:entryResult;
        // Only missing paths fall through to the global namespace. Preserve a
        // real loader/start error instead of hiding it behind another ENOENT.
        if((uint32_t)code!=0x80020002u&&(uint32_t)code!=0x80020014u){
            std::string stage="Could not load installer module ";stage+=name;
            error=apiError(stage.c_str(),code);return false;
        }
    }else installLog("Installer module %s: no sandbox mount reported; trying global path",name);
    // The global path remains useful when running outside a title sandbox.
    int entryResult=0;int handle=(int)sceKernelLoadStartModule(path,0,0,0,0,&entryResult);
    installLog("Installer module %s: native path=%s handle=0x%08X start=0x%08X",name,path,(unsigned)handle,(unsigned)entryResult);
    if(handle>=0&&entryResult>=0)return true;
    std::string stage="Could not load installer module ";stage+=name;
    error=apiError(stage.c_str(),handle<0?handle:entryResult);return false;
}
static bool loadModule(OrbisSysModuleInternal id,const char*name,const char*path,std::string&error){
    if(loadedModule(path)>=0)return true;
    int r=(int)sceSysmoduleLoadModuleInternal(id);installLog("Installer module %s id=0x%08X: sysmodule=0x%08X",name,(unsigned)id,(unsigned)r);
    if(!r)return true;return loadNativeModule(name,path,error);
}
static bool initialize(std::string&error){
    if(bgftReady)return true;
    installLog("NULL_store " NS_VERSION " local PKG installer: opening public BGFT session (module ready=%d, SELF installer auth configured)",moduleReady);
    if(!moduleReady){
        if(!loadModule(ORBIS_SYSMODULE_INTERNAL_BGFT,"BGFT","/system/common/lib/libSceBgft.sprx",error))return false;
        moduleReady=true;
    }
    if(!cleanupRegistered){if(atexit(finalize)){error="Could not register installer cleanup";return false;}cleanupRegistered=true;}
    const size_t bytes=1024*1024;
    heap=calloc(1,bytes);if(!heap){error="Cannot allocate installer memory";return false;}
    Init params={heap,bytes};int r=bgftInit(&params);installLog("sceBgftServiceInit: heap=%zu params=%zu result=0x%08X",bytes,sizeof params,(unsigned)r);
    if(r){free(heap);heap=nullptr;error=apiError("BGFT service initialization failed",r);return false;}
    bgftReady=true;return true;
}
static constexpr const char* kWorkerContent = "IV0000-NULL00003_00-NULLSTOREWORKER0";
static constexpr const char* kWorkerTitle = "NULL00003";
static bool verifiedWorker(const InstallPackage& pkg) {
    return pkg.jobId == 0 && pkg.verifiedWorkerInstall && pkg.contentId == kWorkerContent &&
           pkg.titleId == kWorkerTitle && pkg.contentType == 0x1a && !pkg.patch;
}
static bool registerTask(const InstallPackage&pkg,int&id,std::string&error){
    id=-1;const char*type=NullBGFT::packageType(pkg.contentType);
    if(!type){error="Unsupported PS4 package type";return false;}
    if (pkg.workerUpdate && !verifiedWorker(pkg)) {
        error = "Could not verify the BG worker package.";
        return false;
    }
    if(!initialize(error))return false;
    if(pkg.contentId.size()!=36||pkg.titleId.size()!=9||pkg.contentId.substr(7,9)!=pkg.titleId){error="Package identity does not match its verified PKG header";return false;}
    const char*title=pkg.titleId.c_str();
    installLog("PKG identity from validated header: title=%s content=%s type=0x%X",title,pkg.contentId.c_str(),pkg.contentType);
    int user=-1;int r=sceUserServiceGetForegroundUser(&user);
    installLog("Foreground installer user: result=0x%08X user=%d",(unsigned)r,user);
    if(r||user<0){user=-1;r=sceUserServiceGetInitialUser(&user);installLog("Initial-user fallback: result=0x%08X user=%d",(unsigned)r,user);}
    if(r){error=apiError("Cannot determine installer user",r);return false;}
    if(user<0){error="Sign in to a PS4 user before installing.";return false;}
    std::string path=storageInstallPath(pkg.path);ParamsEx params={};
    params.params.userId=user;params.params.entitlementType=5;params.params.id=pkg.contentId.c_str();params.params.url=path.c_str();params.params.name=pkg.name.c_str();params.params.icon="";params.params.scenario="0";
    params.params.option=NullBGFT::DisableCDNQuery;params.params.type=type;params.params.subtype="";params.params.size=pkg.bytes;params.slot=0;
    // A verified, installed BG worker uses the system update task. Never
    // apply this option to a game, fresh installation, or unrelated PKG.
    if (pkg.workerUpdate) params.params.option |= ORBIS_BGFT_TASK_OPT_FORCE_UPDATE;
    installLog("StorageEx register: %s content=%s type=%s flags=0x%08X patch=%d size=%llu user=%d option=0x%X",path.c_str(),pkg.contentId.c_str(),type,pkg.contentFlags,pkg.patch,(unsigned long long)pkg.bytes,user,params.params.option);
    r=bgftRegister(&params,&id);installLog("sceBgftServiceIntDownloadRegisterTaskByStorageEx: result=0x%08X task=%d",(unsigned)r,id);
    if (r && pkg.workerUpdate && static_cast<uint32_t>(r) == 0x8099008Bu) {
        id = -1;
        error = "PS4 declined the BG worker update (0x8099008B). Restart the PS4 and try again.";
        return false;
    }
    if(r){id=-1;if((uint32_t)r==0x80990088u)error=apiError("This package is already installed",r);else if((uint32_t)r==0x80990015u||(uint32_t)r==0x80990086u)error=apiError("A system installation task already exists",r);else error=apiError("Could not register installation",r);return false;}
    if(id<0){error="PS4 returned no installation task ID.";return false;}return true;
}
static bool startTask(int id,std::string&error){
    if(id<0){error="Invalid installation task ID";return false;}if(!initialize(error))return false;
    int r=bgftStart(id);installLog("sceBgftServiceDownloadStartTask: task=%d result=0x%08X",id,(unsigned)r);if(r){error=apiError("Could not start system installation",r);return false;}return true;
}
static bool resumeTask(int id,std::string&error){
    if(id<0){error="Invalid installation task ID";return false;}if(!initialize(error))return false;
    int r=bgftResume(id);installLog("sceBgftServiceDownloadResumeTask: task=%d result=0x%08X",id,(unsigned)r);
    // A registered task that has not started yet needs Start rather than Resume.
    if(r)return startTask(id,error);return true;
}
static bool pollTask(int id,int&percent,bool&complete,std::string&error){
    complete=false;if(id<0){error="Invalid installation task ID";return false;}if(!initialize(error))return false;
    Progress p={};int r=bgftProgress(id,&p);
    if(r||p.error){installLog("BGFT progress failed: task=%d result=0x%08X error=0x%08X bits=0x%X",id,(unsigned)r,(unsigned)p.error,p.bits);error=apiError("System installation needs attention",r?r:p.error);return false;}
    const uint64_t length=p.lengthTotal?p.lengthTotal:p.length;
    const uint64_t done=p.lengthTotal?p.transferredTotal:p.transferred;
    // StorageEx can report copy=100 before the system transfers any bytes.
    // Use the whole transfer for progress and check all three fields before
    // completing the task, as in PS4 Games Installer's taskProgress().
    complete=length>0&&done>=length&&p.preparing==100&&p.localCopy==100;
    percent=-1;
    if(complete)percent=100;
    else if(length>0&&done<length)percent=int((long double)done*100/length);
    else if(p.localCopy>0&&p.localCopy<100)percent=p.localCopy;
    int bucket=percent<0?-1:percent/5;if(!progressReports.count(id)||progressReports[id]!=bucket||complete){
        installLog("BGFT progress: task=%d bits=0x%X bytes=%llu/%llu prepare=%d copy=%d percent=%d complete=%d",id,p.bits,(unsigned long long)done,(unsigned long long)length,p.preparing,p.localCopy,percent,complete);
        if(progressReports.size()>256)progressReports.clear();progressReports[id]=bucket;
    }
    return true;
}
template<class Function>
static bool appInstSymbol(int handle, const char* name, Function& function, std::string& error) {
    void* symbol = nullptr;
    const int result = sceKernelDlsym(handle, name, &symbol);
    if (result || !symbol) {
        error = apiError(name, result);
        return false;
    }
    function = reinterpret_cast<Function>(symbol);
    return true;
}

static std::mutex workerInventoryMutex;

// Import from the same library as sceLncUtilLaunchApp. A failed module
// inventory must never be cached as permission to skip the shutdown check.
extern "C" int32_t sceLncUtilInitialize(void);
extern "C" int32_t sceLncUtilGetAppId(const char*);
bool ps4WaitForWorkerExit(std::string& error) {
    static const auto initialized = [] {
        const auto result = sceLncUtilInitialize();
        installLog("Worker launcher initialization: 0x%08X", static_cast<unsigned>(result));
        return result;
    }();
    (void)initialized;
    const auto hasAppId = [](uint32_t id) { return (id & 0xFF000000u) == 0x60000000u; };
    auto id = static_cast<uint32_t>(sceLncUtilGetAppId(kWorkerTitle));
    installLog("PS4 worker runtime status (%s): 0x%08X", kWorkerTitle, id);
    for (int attempt = 0; hasAppId(id) && attempt < 50; ++attempt) {
        const timespec pause{0, 100000000};
        nanosleep(&pause, nullptr);
        id = static_cast<uint32_t>(sceLncUtilGetAppId(kWorkerTitle));
    }
    if (!hasAppId(id)) return true;

    installLog("PS4 still reports worker runtime ID 0x%08X after waiting", id);
    error = "The PS4 is still closing the BG worker. If this continues, restart the PS4.";
    return false;
}

static int appInstallModule(std::string& error) {
    int handle = loadedModule("libSceAppInstUtil");
    if (handle < 0) {
        const int result = sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_APP_INST_UTIL);
        if (result) { error = apiError("Worker install module unavailable", result); return -1; }
        handle = loadedModule("libSceAppInstUtil");
    }
    if (handle < 0) error = "PS4 could not open the worker install module.";
    return handle;
}

static WorkerInstallState reportWorkerCheck(WorkerInstallState state, int result, int pkgError = 0, int manifestError = 0) {
    static auto previous = WorkerInstallState::Unchecked;
    if (state != previous) {
        installLog("Worker inventory: state=%d result=0x%08X package errno=%d manifest errno=%d",
                   static_cast<int>(state), static_cast<unsigned>(result), pkgError, manifestError);
        previous = state;
    }
    return state;
}

static bool workerUpdateInProgress(int handle) {
    decltype(&sceAppInstUtilAppIsInUpdating) updating;
    std::string ignored;
    int32_t busy = 0;
    return appInstSymbol(handle, "sceAppInstUtilAppIsInUpdating", updating, ignored) &&
           updating(kWorkerTitle, &busy) == 0 && busy != 0;
}

static WorkerInstallState checkDownloadWorker() {
    const std::lock_guard<std::mutex> lock(workerInventoryMutex);
    std::string error;
    const int handle = appInstallModule(error);
    if (handle < 0) return reportWorkerCheck(WorkerInstallState::Unknown, handle);

    decltype(&sceAppInstUtilInitialize) init;
    decltype(&sceAppInstUtilTerminate) term;
    decltype(&sceAppInstUtilAppExists) exists;
    if (!appInstSymbol(handle, "sceAppInstUtilInitialize", init, error) ||
        !appInstSymbol(handle, "sceAppInstUtilTerminate", term, error) ||
        !appInstSymbol(handle, "sceAppInstUtilAppExists", exists, error))
        return reportWorkerCheck(WorkerInstallState::Unknown, -1);
    int result = init();
    if (result != 0) return reportWorkerCheck(WorkerInstallState::Unknown, result);

    int32_t present = 0;
    result = exists(kWorkerTitle, &present);
    decltype(&sceAppInstUtilAppIsInInstalling) installing;
    const bool installingKnown = appInstSymbol(handle, "sceAppInstUtilAppIsInInstalling", installing, error);
    const bool busy = (installingKnown && installing(kWorkerContent)) ||
                      (!result && present && workerUpdateInProgress(handle));
    term();
    if (busy) return reportWorkerCheck(WorkerInstallState::Installing, 0);
    if (result != 0) return reportWorkerCheck(WorkerInstallState::Unknown, result);
    if (!present) {
        if (!forgetWorkerInstallReceipt(nullStoreDataRoot()))
            installLog("Could not clear absent worker confirmation: errno=%d", errno);
        return reportWorkerCheck(WorkerInstallState::Missing, 0);
    }
    const auto build = bundledWorkerBuildId();
    const std::string root = nullStoreDataRoot();
    const auto launchGuard = workerLaunchHistory(root, build).guard;
    if (launchGuard == WorkerLaunchGuard::Blocked)
        return reportWorkerCheck(WorkerInstallState::LaunchBlocked, result);
    const bool needsRepair = workerLaunchNeedsRepair(root, build);
    const bool managedInstall = installingKnown && workerInstallReceiptMatches(root, build);
    int pkgError = 0, manifestError = 0;
    const auto match = installedWorkerPackageMatch(pkgError, manifestError);
    // A previous build's receipt is still valid for that build. Do not lose
    // it merely by opening Downloads or if the new registration is refused.
    if (match == WorkerPackageMatch::Different && managedInstall) {
        if (!forgetWorkerInstallReceipt(root))
            installLog("Could not clear superseded worker confirmation: errno=%d", errno);
    }
    if (launchGuard == WorkerLaunchGuard::PreviousBuild) {
        const auto state = managedInstall && !needsRepair && match != WorkerPackageMatch::Different
            ? WorkerInstallState::ReplacementReady : WorkerInstallState::ReplacementAvailable;
        return reportWorkerCheck(state, result, pkgError, manifestError);
    }
    if (needsRepair) return reportWorkerCheck(WorkerInstallState::RepairRequired, result);
    if (match == WorkerPackageMatch::Different)
        return reportWorkerCheck(WorkerInstallState::Different, result, pkgError, manifestError);
    if (match == WorkerPackageMatch::Current || managedInstall || (installingKnown && workerInstallConfirmedThisSession))
        return reportWorkerCheck(WorkerInstallState::Current, result, pkgError, manifestError);
    return reportWorkerCheck(WorkerInstallState::Installed, 0, pkgError, manifestError);
}

bool ps4WorkerInstallVerified(bool replacement) {
    auto state = checkDownloadWorker();
    // File copy can finish while the system is still publishing the title.
    for (int attempt = 0; state == WorkerInstallState::Installing && attempt < 24; ++attempt) {
        const timespec pause{0, 250000000};
        nanosleep(&pause, nullptr);
        state = checkDownloadWorker();
    }
    return state == WorkerInstallState::Current || (replacement && state == WorkerInstallState::ReplacementReady);
}

static bool uninstallDownloadWorker(std::string& error) {
    error.clear();
    if (!ps4WaitForWorkerExit(error)) return false;
    const std::lock_guard<std::mutex> lock(workerInventoryMutex);
    const int handle = appInstallModule(error);
    if (handle < 0) return false;

    decltype(&sceAppInstUtilInitialize) init;
    decltype(&sceAppInstUtilTerminate) term;
    decltype(&sceAppInstUtilAppExists) exists;
    decltype(&sceAppInstUtilAppIsInInstalling) installing;
    decltype(&sceAppInstUtilAppUnInstall) remove;
    if (!appInstSymbol(handle, "sceAppInstUtilInitialize", init, error) ||
        !appInstSymbol(handle, "sceAppInstUtilTerminate", term, error) ||
        !appInstSymbol(handle, "sceAppInstUtilAppExists", exists, error) ||
        !appInstSymbol(handle, "sceAppInstUtilAppIsInInstalling", installing, error) ||
        !appInstSymbol(handle, "sceAppInstUtilAppUnInstall", remove, error)) return false;

    int result = init();
    if (result) { error = apiError("Could not initialize worker removal", result); return false; }
    int32_t present = 0;
    if (installing(kWorkerContent) || workerUpdateInProgress(handle)) {
        error = "Wait for the worker installation to finish before removing it.";
    } else if ((result = exists(kWorkerTitle, &present)) != 0) {
        error = apiError("Could not check the installed worker", result);
    } else if (present) {
        result = remove(kWorkerTitle);
        if (result != 0) {
            installLog("Worker removal returned 0x%08X", static_cast<unsigned>(result));
            // Try the user-scoped API for the signed-in user who installed it.
            int32_t user = -1;
            decltype(&sceAppInstUtilAppUnInstallByUser) removeForUser;
            std::string lookupError;
            int32_t stillPresent = 0;
            if (exists(kWorkerTitle, &stillPresent) == 0) {
                if (!stillPresent) result = 0;
                else if (!installing(kWorkerContent) && sceUserServiceGetForegroundUser(&user) == 0 && user >= 0 &&
                         appInstSymbol(handle, "sceAppInstUtilAppUnInstallByUser", removeForUser, lookupError)) {
                    result = removeForUser(kWorkerTitle, user);
                    installLog("User-scoped worker removal returned 0x%08X", static_cast<unsigned>(result));
                }
            }
        }
        // Removal may complete asynchronously even when the request reports an
        // error. The installed-title inventory is the observable result.
        const int removalCode = result;
        for (int attempt = 0; attempt < 12; ++attempt) {
            result = exists(kWorkerTitle, &present);
            if (result || !present || attempt == 11) break;
            const timespec pause{0, 250000000};
            nanosleep(&pause, nullptr);
        }
        if (result) error = apiError("Could not verify worker removal", result);
        else if (present && removalCode) {
            error = apiError("PS4 refused to remove the worker", removalCode);
            if (static_cast<uint32_t>(removalCode) == 0x8099008Bu)
                error = "PS4 declined removal (0x8099008B). Restart the PS4 before trying again.";
        } else if (present) {
            error = "The worker is still listed. Check PS4 Notifications before trying removal again.";
        }
    }
    term();
    installLog("Download Worker uninstall (%s): %s", kWorkerTitle, error.empty() ? "confirmed absent" : error.c_str());
    return error.empty();
}

static bool prepareWorkerInstall(InstallPackage& pkg, std::string& error) {
    pkg.workerUpdate = false;
    error.clear();
    if (!verifiedWorker(pkg)) {
        error = "Could not verify the BG worker package.";
        return false;
    }
    if (!ps4WaitForWorkerExit(error)) return false;
    const auto state = checkDownloadWorker();
    if (state == WorkerInstallState::Missing) return true;
    if (state == WorkerInstallState::Unknown || state == WorkerInstallState::Unchecked) {
        error = "Could not check the BG worker.";
        return false;
    }
    if (state == WorkerInstallState::Installing) {
        error = "Wait for the PS4 to finish installing the BG worker.";
        return false;
    }
    if (state == WorkerInstallState::LaunchBlocked) {
        error = "Startup failed. Update NULL_store to try again.";
        return false;
    }
    // A .repair marker from an earlier failed update is valid here. Only
    // a completed managed task may clear it. Never remove the old title
    // in order to register its update.
    pkg.workerUpdate = true;
    installLog("Worker present and stopped (state=%d). Requesting in-place BGFT update.", static_cast<int>(state));
    return true;
}

InstallBackend ps4InstallBackend(){return {registerTask,startTask,pollTask,resumeTask,
    uninstallDownloadWorker,checkDownloadWorker,prepareWorkerInstall};}
