#include "installer.h"
#include "mapped_module.h"
#include "install_log.h"
#include "bgft_abi.h"
#include "worker_package.h"
#include "worker_launch_gate.h"
#include "data_root.h"
#include "catalog.h"
#include <orbis/Bgft.h>
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <orbis/AppInstUtil.h>
#if !defined(PORTAL_HOST)
#include "core/Log.h"
#define BGFT_DIAG(...) NS_LOG_INFO(__VA_ARGS__)
#else
#define BGFT_DIAG(...) ((void)0)
#endif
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
using NullBGFT::ParamsEx;using NullBGFT::Progress;
extern "C" int bgftRegister(ParamsEx*,int*) __asm__("sceBgftServiceIntDownloadRegisterTaskByStorageEx");
extern "C" int bgftRegisterDirect(NullBGFT::Params*,int*) __asm__("sceBgftServiceIntDownloadRegisterTask");
extern "C" int bgftStart(int) __asm__("sceBgftServiceDownloadStartTask");
extern "C" int bgftResume(int) __asm__("sceBgftServiceDownloadResumeTask");
extern "C" int bgftProgress(int,Progress*) __asm__("sceBgftServiceDownloadGetProgress");
static bool bgftReady=false,moduleReady=false,cleanupRegistered=false;static void*heap=nullptr;
static std::map<int,int>progressReports;
static std::mutex bgftMutex;
static std::string apiError(const char*what,int code){installLog("%s: 0x%08X",what,(unsigned)code);BGFT_DIAG("%s: 0x%08X",what,(unsigned)code);char s[240];snprintf(s,sizeof s,"%s (0x%08X). See installer.log for details.",what,(unsigned)code);return s;}
static bool initialize(std::string&error);
static void finalize(){
    if(bgftReady){int r=sceBgftServiceIntTerm();installLog("sceBgftServiceIntTerm: 0x%08X",(unsigned)r);BGFT_DIAG("sceBgftServiceIntTerm result=0x%08X",(unsigned)r);bgftReady=false;}
    free(heap);heap=nullptr;
}
bool ps4QueueDirectDownload(const std::string&url,const std::string&contentId,const std::string&contentName,
                            uint64_t packageSize,std::string&error){
    std::lock_guard<std::mutex> guard(bgftMutex);
    if(url.compare(0,8,"https://")!=0||contentId.size()!=36||contentName.empty()||!packageSize){
        error="Invalid direct package download parameters";return false;
    }
    if(!initialize(error))return false;
    int user=-1;int r=sceUserServiceGetInitialUser(&user);
    installLog("Direct PKG initial user: result=0x%08X user=%d",(unsigned)r,user);
    BGFT_DIAG("Direct PKG initial user result=0x%08X user=%d",(unsigned)r,user);
    if(r){error=apiError("Cannot determine download user",r);return false;}
    if(user<0){error="Sign in to a PS4 user before downloading a package.";return false;}
    NullBGFT::Params params={};
    params.userId=user;params.entitlementType=5;params.id=contentId.c_str();params.url=url.c_str();
    params.name=contentName.c_str();params.icon="";params.option=0;params.scenario="0";
    params.type="PS4GD";params.subtype="";params.size=packageSize;
    int id=-1;
    r=bgftRegisterDirect(&params,&id);
    installLog("sceBgftServiceIntDownloadRegisterTask: result=0x%08X task=%d content=%s size=%llu",
               (unsigned)r,id,contentId.c_str(),(unsigned long long)packageSize);
    BGFT_DIAG("sceBgftServiceIntDownloadRegisterTask result=0x%08X task=%d content=%s packageSize=%llu",
              (unsigned)r,id,contentId.c_str(),(unsigned long long)packageSize);
    if(r){error=apiError("Could not register direct package download",r);return false;}
    if(id<0){error="PS4 returned no direct download task ID.";return false;}
    r=bgftStart(id);
    installLog("sceBgftServiceDownloadStartTask: direct task=%d result=0x%08X",id,(unsigned)r);
    BGFT_DIAG("sceBgftServiceDownloadStartTask direct task=%d result=0x%08X",id,(unsigned)r);
    if(r){error=apiError("Could not start direct package download",r);return false;}
    return true;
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
    installLog("NULL_store 1.1 local PKG installer: opening public BGFT session (module ready=%d, SELF installer auth configured)",moduleReady);
    if(!moduleReady){
        if(!loadModule(ORBIS_SYSMODULE_INTERNAL_BGFT,"BGFT","/system/common/lib/libSceBgft.sprx",error))return false;
        moduleReady=true;
    }
    if(!cleanupRegistered){if(atexit(finalize)){error="Could not register installer cleanup";return false;}cleanupRegistered=true;}
    const size_t bytes=1024*1024;
    heap=calloc(1,bytes);if(!heap){error="Cannot allocate installer memory";return false;}
    OrbisBgftInitParams params={heap,bytes};int r=sceBgftServiceIntInit(&params);installLog("sceBgftServiceIntInit: heap=%zu params=%zu result=0x%08X",bytes,sizeof params,(unsigned)r);BGFT_DIAG("sceBgftServiceIntInit result=0x%08X",(unsigned)r);
    if(r){free(heap);heap=nullptr;error=apiError("BGFT service initialization failed",r);return false;}
    bgftReady=true;return true;
}
static bool registerTask(const InstallPackage&pkg,int&id,std::string&error){
    std::lock_guard<std::mutex> guard(bgftMutex);
    id=-1;const char*type=NullBGFT::packageType(pkg.contentType);
    if(!type){error="Unsupported PS4 package type";return false;}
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
    installLog("StorageEx register: %s content=%s type=%s flags=0x%08X patch=%d size=%llu user=%d option=0x%X",path.c_str(),pkg.contentId.c_str(),type,pkg.contentFlags,pkg.patch,(unsigned long long)pkg.bytes,user,params.params.option);
    r=bgftRegister(&params,&id);installLog("sceBgftServiceIntDownloadRegisterTaskByStorageEx: result=0x%08X task=%d",(unsigned)r,id);
    if(r){id=-1;if((uint32_t)r==0x80990088u)error=apiError("This package is already installed",r);else if((uint32_t)r==0x80990015u||(uint32_t)r==0x80990086u)error=apiError("A system installation task already exists",r);else error=apiError("Could not register installation",r);return false;}
    if(id<0){error="PS4 returned no installation task ID.";return false;}return true;
}
static bool startTask(int id,std::string&error){
    std::lock_guard<std::mutex> guard(bgftMutex);
    if(id<0){error="Invalid installation task ID";return false;}if(!initialize(error))return false;
    int r=bgftStart(id);installLog("sceBgftServiceDownloadStartTask: task=%d result=0x%08X",id,(unsigned)r);if(r){error=apiError("Could not start system installation",r);return false;}return true;
}
static bool resumeTask(int id,std::string&error){
    std::lock_guard<std::mutex> guard(bgftMutex);
    if(id<0){error="Invalid installation task ID";return false;}if(!initialize(error))return false;
    int r=bgftResume(id);installLog("sceBgftServiceDownloadResumeTask: task=%d result=0x%08X",id,(unsigned)r);
    // A registered task that has not started yet needs Start rather than Resume.
    if(r){r=bgftStart(id);installLog("sceBgftServiceDownloadStartTask: task=%d result=0x%08X",id,(unsigned)r);if(r){error=apiError("Could not start system installation",r);return false;}}return true;
}
static bool pollTask(int id,int&percent,bool&complete,std::string&error){
    std::lock_guard<std::mutex> guard(bgftMutex);
    complete=false;if(id<0){error="Invalid installation task ID";return false;}if(!initialize(error))return false;
    Progress p={};int r=bgftProgress(id,&p);
    if(r||p.error){
        // The same refusal is logged once, not on every poll: the poll repeats until the installer ends it.
        const int code=r?r:p.error;
        static int reportedTask=-1,reportedCode=0;
        if(id!=reportedTask||code!=reportedCode){
            reportedTask=id;reportedCode=code;
            installLog("BGFT progress failed: task=%d result=0x%08X error=0x%08X bits=0x%X",id,(unsigned)r,(unsigned)p.error,p.bits);
            error=apiError("System installation needs attention",code);
        }else{
            char s[240];snprintf(s,sizeof s,"System installation needs attention (0x%08X). See installer.log for details.",(unsigned)code);error=s;
        }
        return false;
    }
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
static constexpr const char* kWorkerTitle = "NULL00003";
static constexpr const char* kWorkerContent = "IV0000-NULL00003_00-NULLSTOREWORKER0";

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

static WorkerInstallState reportWorkerCheck(WorkerInstallState state, int result, int pkgError = 0, int manifestError = 0,
                                            const char* basis = "") {
    static auto previous = WorkerInstallState::Unchecked;
    if (state != previous) {
        installLog("Worker inventory: state=%d result=0x%08X package errno=%d manifest errno=%d basis=%s",
                   static_cast<int>(state), static_cast<unsigned>(result), pkgError, manifestError, basis);
        previous = state;
    }
    return state;
}

// The verified-build record (worker_record.h) and the bundled build it must match.
static std::string workerRecordPath() { return WorkerRecord::recordPath(nullStoreDataRoot()); }
static bool bundledWorker(WorkerRecord::Record& bundled) {
    return WorkerRecord::bundledRecord(readFile("/app0/assets/worker/build-id.txt"), kIncludedWorkerPkg, bundled);
}
// Written after a confirmed install or a matching build ID, so a later start after a PS4 restart can verify the
// installed worker without reading the sandbox-hidden files. Written only when it differs from the bundled build.
static void rememberVerifiedWorker(const WorkerRecord::Record& bundled) {
    if (WorkerRecord::matchRecord(workerRecordPath(), bundled) == WorkerRecord::Match::Matches) return;
    std::string error;
    if (WorkerRecord::save(workerRecordPath(), bundled, error)) {
        installLog("Worker record written: build=%s size=%lld", bundled.build.c_str(), bundled.size);
    } else {
        // Logged once per reason: this runs on each worker check.
        static std::string reported;
        if (error != reported) installLog("Worker record not written: %s", error.c_str());
        reported = error;
    }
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
    const bool busy = installingKnown && installing(kWorkerContent);
    term();
    // The system's installing flag counts only while this app tracks a worker install,
    // live or confirmed in this session; a flag left behind by an earlier install does not.
    WorkerRecord::Record bundled;
    const bool haveBundled = bundledWorker(bundled);
    if (busy && (workerInstallTaskLive.load() || workerInstallConfirmedThisSession.load())) {
        // The expected build on disk means the install finished; a stale installing flag must not hide it.
        int pkgError = 0, manifestError = 0;
        if (result == 0 && present && installedWorkerPackageMatch(pkgError, manifestError) == WorkerPackageMatch::Current) {
            if (haveBundled) rememberVerifiedWorker(bundled);
            return reportWorkerCheck(WorkerInstallState::Current, result, pkgError, manifestError, "digest");
        }
        return reportWorkerCheck(WorkerInstallState::Installing, 0);
    }
    if (result != 0) return reportWorkerCheck(WorkerInstallState::Unknown, result);
    if (!present) {
        workerInstallConfirmedThisSession = false;
        WorkerRecord::clear(workerRecordPath());
        return reportWorkerCheck(WorkerInstallState::Missing, 0);
    }
    const bool installedHere = installingKnown && workerInstallConfirmedThisSession;
    int pkgError = 0, manifestError = 0;
    const auto match = installedWorkerPackageMatch(pkgError, manifestError);
    const auto recordMatch = haveBundled ? WorkerRecord::matchRecord(workerRecordPath(), bundled) : WorkerRecord::Match::Absent;
    const auto state = installedState(true, match, installedHere, recordMatch);
    if (state == WorkerInstallState::Different) {
        workerInstallConfirmedThisSession = false;
        WorkerRecord::clear(workerRecordPath());
        return reportWorkerCheck(WorkerInstallState::Different, result, pkgError, manifestError, "digest");
    }
    if (state == WorkerInstallState::Current) {
        const char* basis = match == WorkerPackageMatch::Current ? "digest" : installedHere ? "install" : "record";
        if (haveBundled && (match == WorkerPackageMatch::Current || installedHere)) rememberVerifiedWorker(bundled);
        return reportWorkerCheck(WorkerInstallState::Current, result, pkgError, manifestError, basis);
    }
    return reportWorkerCheck(WorkerInstallState::Installed, 0, pkgError, manifestError, "none");
}

WorkerInstallState ps4WorkerInstallState() {
    return checkDownloadWorker();
}

// The store's own update. BGFT refuses a package whose content ID is already installed,
// so the system app installer is asked to apply the verified package in place
// (sceAppInstUtilAppInstallPkg, declared in orbis/AppInstUtil.h). Returns false, with the
// reason, when the system refuses; the caller then leaves the package for manual install.
bool installPackageInPlace(const std::string& path, std::string& error) {
    const std::lock_guard<std::mutex> lock(workerInventoryMutex);
    const int handle = appInstallModule(error);
    if (handle < 0) return false;

    decltype(&sceAppInstUtilInitialize) init;
    decltype(&sceAppInstUtilTerminate) term;
    decltype(&sceAppInstUtilAppInstallPkg) install;
    if (!appInstSymbol(handle, "sceAppInstUtilInitialize", init, error) ||
        !appInstSymbol(handle, "sceAppInstUtilTerminate", term, error) ||
        !appInstSymbol(handle, "sceAppInstUtilAppInstallPkg", install, error))
        return false;
    int result = init();
    if (result != 0) {
        error = apiError("Could not start the system installer", result);
        return false;
    }
    result = install(path.c_str(), nullptr);
    term();
    installLog("sceAppInstUtilAppInstallPkg: result=0x%08X path=%s", static_cast<unsigned>(result), path.c_str());
    if (result != 0) {
        error = apiError("The system installer refused the update", result);
        return false;
    }
    return true;
}

static bool uninstallDownloadWorker(std::string& error) {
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
    if (installing(kWorkerContent)) {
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
        if (result != 0) {
            char code[16];
            snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(result));
            error = std::string("PS4 refused to remove the Download Worker (error ") + code +
                "). If the worker is still running, restart the PS4 and try again. "
                "Otherwise remove NULL_store Download Worker in PS4 Settings > Storage.";
        } else {
            for (int attempt = 0; attempt < 12; ++attempt) {
                result = exists(kWorkerTitle, &present);
                if (result || !present) break;
                const timespec pause{0, 250000000};
                nanosleep(&pause, nullptr);
            }
            if (result) error = apiError("Could not verify worker removal", result);
            else if (present) error = "PS4 is still removing the worker. Check Notifications before reinstalling.";
        }
    }
    term();
    installLog("Download Worker uninstall (%s): %s", kWorkerTitle, error.empty() ? "confirmed absent" : error.c_str());
    return error.empty();
}
// Asks the system whether this title is installed. A patch is never "installed" here: it
// updates the game. Any error means "not known to be installed", so the install goes ahead.
static bool isInstalledHere(const InstallPackage& pkg) {
    if (pkg.patch || pkg.titleId.size() != 9) return false;
    const std::lock_guard<std::mutex> lock(workerInventoryMutex);
    std::string error;
    const int handle = appInstallModule(error);
    if (handle < 0) return false;
    decltype(&sceAppInstUtilInitialize) init;
    decltype(&sceAppInstUtilTerminate) term;
    decltype(&sceAppInstUtilAppExists) exists;
    if (!appInstSymbol(handle, "sceAppInstUtilInitialize", init, error) ||
        !appInstSymbol(handle, "sceAppInstUtilTerminate", term, error) ||
        !appInstSymbol(handle, "sceAppInstUtilAppExists", exists, error))
        return false;
    if (init() != 0) return false;
    int32_t present = 0;
    const int result = exists(pkg.titleId.c_str(), &present);
    term();
    installLog("Installed check: title=%s result=0x%08X installed=%d", pkg.titleId.c_str(),
               static_cast<unsigned>(result), present);
    return result == 0 && present != 0;
}

InstallBackend ps4InstallBackend(){return {registerTask,startTask,pollTask,resumeTask,uninstallDownloadWorker,checkDownloadWorker,isInstalledHere};}
