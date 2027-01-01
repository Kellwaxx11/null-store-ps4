#define PORTAL_HOST
#include "../src/data_root.h"
// Keep inventory and repair records inside the test fixture.
static const char* workerDataRoot = nullptr;
#define nullStoreDataRoot() workerDataRoot
#include "../src/installer_ps4.cpp"
#undef nullStoreDataRoot
#include <cassert>
#include <iostream>
#include <unistd.h>
static int initCalls=0,registerCalls=0,startCalls=0,resumeCalls=0,initialCalls=0,termCalls=0,nativeCalls=0;
static int initResult=0,registerResult=0,taskId=42,foregroundResult=0,foregroundUser=7,initialResult=0,initialUser=9,progressResult=0,startResult=0,resumeResult=0;
static uint32_t bgftModuleResult=0;static int nativeResult=101,nativeStartResult=0;
static std::string expectedType="PS4GD", expectedContent="IV0000-TEST00001_00-TESTPACKAGE00001",nativePath;
static unsigned expectedOption=0x10000;static int expectedUser=7;
static int bgftModuleCalls=0;
static const char*sandboxWord="testSandbox";static bool globalMissing=false,sandboxMissing=false;
static std::vector<std::string>mappedNames={"libSceLibcInternal"};
static Progress returnedProgress={};
static int workerPresent=1, removeCalls=0, removeResult=0;
static uint32_t workerRuntimeId = 0;
static int runtimeChecksUntilExit = 0;
static bool installingWorker=false;
static bool updatingWorker=false;
static int installingChecksRemaining=0;
static int userRemoveResult=-1, userRemoveCalls=0;
static int disappearAfterChecks = 0;
static int prepareCalls=0, directInstallCalls=0;
static int prepareOverwrite(const char*) {
    ++prepareCalls;
    return (int)0x8099008B;
}
static int installPrepared(const char*, void*) {
    ++directInstallCalls;
    return (int)0x8099008B;
}
static int removeWorkerForUser(const char* title, int32_t user) {
    assert(std::string(title) == "NULL00003" && user == foregroundUser);
    ++userRemoveCalls;
    if (!userRemoveResult) workerPresent=0;
    return userRemoveResult;
}
static int initUtil(){ return 0; }
static int launcherInitializations = 0;
extern "C" int32_t sceLncUtilInitialize() { ++launcherInitializations; return 0; }
extern "C" int32_t sceLncUtilGetAppId(const char* title) {
    assert(std::string(title) == "NULL00003");
    if (runtimeChecksUntilExit && !--runtimeChecksUntilExit) workerRuntimeId = 0;
    return static_cast<int32_t>(workerRuntimeId);
}
static int existsWorker(const char* title,int32_t* present){assert(std::string(title)=="NULL00003");
    if(disappearAfterChecks && !--disappearAfterChecks) workerPresent=0;
    *present=workerPresent;return 0;}
static bool isInstallingWorker(const char* content){
    assert(std::string(content)=="IV0000-NULL00003_00-NULLSTOREWORKER0");
    if (installingChecksRemaining) { --installingChecksRemaining; return true; }
    return installingWorker;
}
static int isUpdatingWorker(const char* title, int32_t* updating) {
    assert(std::string(title)==kWorkerTitle);
    *updating = updatingWorker ? 1 : 0;
    return 0;
}
static int removeWorker(const char* title){assert(std::string(title)=="NULL00003");++removeCalls;if(!removeResult)workerPresent=0;return removeResult;}
extern "C" int32_t sceKernelDlsym(int32_t,const char* name,void** out){
    std::string symbol=name;
    if(symbol=="sceAppInstUtilInitialize"||symbol=="sceAppInstUtilTerminate")*out=(void*)initUtil;
    else if(symbol=="sceAppInstUtilAppExists")*out=(void*)existsWorker;
    else if(symbol=="sceAppInstUtilAppIsInInstalling")*out=(void*)isInstallingWorker;
    else if(symbol=="sceAppInstUtilAppIsInUpdating")*out=(void*)isUpdatingWorker;
    else if(symbol=="sceAppInstUtilAppUnInstall")*out=(void*)removeWorker;
    else if(symbol=="sceAppInstUtilAppUnInstallByUser")*out=(void*)removeWorkerForUser;
    else if(symbol=="sceAppInstUtilAppPrepareOverwritePkg")*out=(void*)prepareOverwrite;
    else if(symbol=="sceAppInstUtilAppInstallPkg")*out=(void*)installPrepared;
    else return -1;
    return 0;
}
extern "C" int32_t sceKernelGetModuleList(uint32_t*handles,size_t size,size_t*count){assert(size>=mappedNames.size());*count=mappedNames.size();for(size_t i=0;i<*count;i++)handles[i]=(uint32_t)i+20;return 0;}
extern "C" int32_t sceKernelGetModuleInfo(uint32_t h,OrbisKernelModuleInfo*info){assert(info->size==sizeof *info&&h>=20&&h-20<mappedNames.size());snprintf(info->name,sizeof info->name,"%s",mappedNames[h-20].c_str());return 0;}
extern "C" uint32_t sceSysmoduleLoadModuleInternal(enum OrbisSysModuleInternal module){
    assert(module==ORBIS_SYSMODULE_INTERNAL_BGFT);
    ++bgftModuleCalls;
    return bgftModuleResult;
}
extern "C" const char* sceKernelGetFsSandboxRandomWord(){return sandboxWord;}
extern "C" uint32_t sceKernelLoadStartModule(const char*path,size_t,const void*,uint32_t,void*,void*result){++nativeCalls;nativePath=path;*(int*)result=nativeStartResult;bool global=nativePath.find("/system/")==0;if((global&&globalMissing)||(!global&&sandboxMissing))return 0x80020002u;return (uint32_t)nativeResult;}
extern "C" int32_t sceUserServiceGetForegroundUser(int32_t*user){*user=foregroundUser;return foregroundResult;}
extern "C" int32_t sceUserServiceGetInitialUser(int32_t*user){++initialCalls;*user=initialUser;return initialResult;}
extern "C" int bgftInit(Init*p){
    ++initCalls;
    assert(moduleReady);
    assert(p->heap&&p->size==1024*1024&&((unsigned char*)p->heap)[0]==0);
    return initResult;
}
extern "C" int bgftTerm(){++termCalls;return 0;}
extern "C" int bgftRegister(ParamsEx*p,int*id){
 ++registerCalls;assert(*id==-1);assert(p->slot==0&&p->params.userId==expectedUser&&p->params.entitlementType==5);
 assert(std::string(p->params.url)=="/user/data/portal-store/downloads/7/base.pkg"&&std::string(p->params.type)==expectedType);
 assert(p->params.id&&std::string(p->params.id)==expectedContent);
 assert(p->params.option==expectedOption&&p->params.size==12ULL*1024*1024*1024&&std::string(p->params.subtype).empty()&&std::string(p->params.scenario)=="0");
 *id=taskId;return registerResult;
}
extern "C" int bgftStart(int id){assert(id==42);++startCalls;return startResult;}
extern "C" int bgftResume(int id){assert(id==42);++resumeCalls;return resumeResult;}
extern "C" int bgftProgress(int id,Progress*p){assert(id==42);*p=returnedProgress;return progressResult;}
static void resetInit(){
    finalize();
    moduleReady=false;
    initCalls=termCalls=nativeCalls=bgftModuleCalls=0;
    bgftModuleResult=0;
    nativeResult=101;
    nativeStartResult=0;
    nativePath.clear();
    sandboxWord="testSandbox";
    globalMissing=sandboxMissing=false;
    mappedNames={"libSceLibcInternal"};
}
int main(){
    {
        char directory[] = "/tmp/nullstore-worker-check-XXXXXX";
        assert(mkdtemp(directory));
        const std::string installed = std::string(directory) + "/installed.pkg";
        const std::string bundled = std::string(directory) + "/bundled.pkg";
        std::string header(0x460, '\0');
        header.replace(0, 4, "\x7f" "CNT");
        header[0x440] = 1;
        assert(writeFile(bundled, header));
        assert(workerPackageMatch(installed.c_str(), bundled.c_str()) == WorkerPackageMatch::Unverified);
        assert(writeFile(installed, header));
        assert(workerPackageMatch(installed.c_str(), bundled.c_str()) == WorkerPackageMatch::Current);
        header[0x440] = 2;
        assert(writeFile(installed, header));
        assert(workerPackageMatch(installed.c_str(), bundled.c_str()) == WorkerPackageMatch::Different);
        assert(writeFile(installed, header.substr(0, 0x445)));
        assert(workerPackageMatch(installed.c_str(), bundled.c_str()) == WorkerPackageMatch::Unverified);
        const std::string manifest = std::string(directory) + "/app.json";
        header.resize(0x1000, '\0');
        header[0xFE0] = static_cast<char>(0xAB);
        assert(writeFile(bundled, header));
        assert(writeFile(manifest, "{\"packageDigest\":\"aB" + std::string(62, '0') + "\"}"));
        assert(workerManifestMatch(manifest.c_str(), bundled.c_str()) == WorkerPackageMatch::Current);
        assert(writeFile(manifest, "{\"packageDigest\":\"ee" + std::string(62, '0') + "\"}"));
        assert(workerManifestMatch(manifest.c_str(), bundled.c_str()) == WorkerPackageMatch::Different);
        assert(writeFile(manifest, "{\"packageDigest\":\"broken\"}"));
        assert(workerManifestMatch(manifest.c_str(), bundled.c_str()) == WorkerPackageMatch::Unverified);
        assert(unlink(installed.c_str()) == 0 && unlink(bundled.c_str()) == 0);
        assert(unlink(manifest.c_str()) == 0 && rmdir(directory) == 0);
    }
    {
        mappedNames.push_back("libSceAppInstUtil");
        char dir[] = "/tmp/nullstore-update-XXXXXX";
        assert(mkdtemp(dir));
        workerDataRoot = dir;
        std::string error;
        workerRuntimeId = 0x60000E0Du;
        assert(!ps4InstallBackend().removeWorker(error) && removeCalls == 0 && workerPresent);
        assert(error.find("still closing") != std::string::npos);
        runtimeChecksUntilExit = 2;
        assert(ps4WaitForWorkerExit(error) && workerRuntimeId == 0 && runtimeChecksUntilExit == 0);
        assert(launcherInitializations == 1);
        installingWorker=true;
        assert(!ps4InstallBackend().removeWorker(error) && !removeCalls);
        installingWorker=false; removeResult=-1; error.clear();
        assert(!ps4InstallBackend().removeWorker(error) && workerPresent && removeCalls==1);
        removeResult=0; error.clear();
        assert(ps4InstallBackend().removeWorker(error) && !workerPresent && removeCalls==2);
        assert(ps4InstallBackend().removeWorker(error) && removeCalls==2);
        workerPresent=1; removeResult=-1; userRemoveResult=0; error.clear();
        assert(ps4InstallBackend().removeWorker(error) && !workerPresent && userRemoveCalls==2);
        workerPresent=1;removeResult=(int)0x80990007;userRemoveResult=(int)0x8099008B;disappearAfterChecks=4;error.clear();
        assert(ps4InstallBackend().removeWorker(error) && !workerPresent && error.empty());
        workerPresent=1;
        workerInstallConfirmedThisSession=true;
        assert(ps4WorkerInstallVerified());
        installingWorker=true;
        assert(ps4InstallBackend().checkWorker() == WorkerInstallState::Installing);
        installingWorker=false;
        installingChecksRemaining=1;
        assert(ps4WorkerInstallVerified() && !installingChecksRemaining);
        workerPresent=0;
        assert(!ps4WorkerInstallVerified() && !workerInstallConfirmedThisSession);
        char workingDirectory[4096];
        assert(getcwd(workingDirectory, sizeof workingDirectory));
        assert(chdir(dir) == 0 && mkdir("assets",0700) == 0 && mkdir("assets/worker",0700) == 0);
        assert(writeFile("assets/worker/build-id.txt",std::string(64,'a')));
        InstallPackage worker;
        worker.titleId = kWorkerTitle;
        worker.contentId = kWorkerContent;
        worker.contentType = 0x1a;
        worker.path = std::string(dir) + "/worker.pkg";
        worker.bytes = 6;
        assert(writeFile(worker.path, "staged"));
        const int previousRemovals = removeCalls;
        const int previousUserRemovals = userRemoveCalls;
        auto backend = ps4InstallBackend();
        assert(!backend.prepareWorkerInstall(worker, error) && prepareCalls == 0);
        worker.verifiedWorkerInstall = true;
        worker.contentType = 0x1b;
        assert(!backend.prepareWorkerInstall(worker, error));
        worker.contentType = 0x1a;
        worker.patch = true;
        assert(!backend.prepareWorkerInstall(worker, error));
        worker.patch = false;
        worker.workerUpdate = true;
        error.clear();
        assert(backend.prepareWorkerInstall(worker, error) && !worker.workerUpdate);
        workerPresent = 1;
        removeResult = userRemoveResult = (int)0x8099008B;
        workerRuntimeId = 0x60000E0Du;
        assert(!backend.prepareWorkerInstall(worker, error));
        workerRuntimeId = 0xFFFFFFFFu;
        installingWorker = true;
        assert(!backend.prepareWorkerInstall(worker, error));
        installingWorker = false;
        updatingWorker = true;
        assert(backend.checkWorker()==WorkerInstallState::Installing);
        assert(!backend.prepareWorkerInstall(worker, error) && !worker.workerUpdate);
        assert(!backend.removeWorker(error) && removeCalls==previousRemovals);
        updatingWorker = false;
        error.clear();
        assert(backend.prepareWorkerInstall(worker, error) && worker.workerUpdate && workerPresent);
        const std::string build(64,'a');
        assert(!workerLaunchNeedsRepair(dir, build));
        assert(writeFile(workerLaunchRecord(dir),build));
        assert(!backend.prepareWorkerInstall(worker, error) && !worker.workerUpdate);
        assert(unlink(workerLaunchRecord(dir).c_str())==0);
        assert(writeFile(workerLaunchRepairRecord(dir, build), "pending repair"));
        assert(backend.checkWorker()==WorkerInstallState::RepairRequired);
        error.clear();
        worker.workerUpdate = false;
        assert(backend.prepareWorkerInstall(worker, error) && worker.workerUpdate && workerPresent);
        assert(removeCalls==previousRemovals && userRemoveCalls==previousUserRemovals);
        assert(prepareCalls==0 && directInstallCalls==0 && readFile(worker.path)=="staged");
        assert(!backend.removeWorker(error) && error.find("8099008B")!=std::string::npos && workerPresent);
        assert(removeCalls==previousRemovals+1 && prepareCalls==0 && directInstallCalls==0);
        assert(readFile(workerLaunchRepairRecord(dir, build))=="pending repair");
        assert(!workerInstallConfirmedThisSession && clearWorkerLaunchRepair(dir, build));
        assert(unlink(worker.path.c_str()) == 0 && unlink("assets/worker/build-id.txt") == 0);
        assert(rmdir("assets/worker") == 0 && rmdir("assets") == 0 && chdir(workingDirectory) == 0);
        assert(rmdir(dir) == 0);
        workerDataRoot = nullptr;
        mappedNames.pop_back();
    }
 auto api=ps4InstallBackend();InstallPackage pkg;pkg.path="/data/portal-store/downloads/7/base.pkg";pkg.name="Base";pkg.contentId="IV0000-TEST00001_00-TESTPACKAGE00001";pkg.titleId="TEST00001";pkg.contentType=0x1a;pkg.bytes=12ULL*1024*1024*1024;
 std::string error;int id=123;
 assert(api.registerTask(pkg,id,error)&&id==42&&initCalls==1&&initialCalls==0);
 {
     InstallPackage worker=pkg;worker.titleId="NULL00003";worker.contentId=kWorkerContent;
     worker.verifiedWorkerInstall=true;expectedContent=kWorkerContent;
     const int removals=removeCalls;
     assert(api.registerTask(worker,id,error) && removeCalls==removals);
     worker.workerUpdate=true;
     expectedOption=0x10008;
     const int beforeUpdate=registerCalls;
     assert(api.registerTask(worker,id,error) && id==42 && registerCalls==beforeUpdate+1);
     registerResult=(int)0x8099008B;
     assert(!api.registerTask(worker,id,error) && id==-1 && error.find("8099008B")!=std::string::npos);
     registerResult=0;
     assert(registerCalls==beforeUpdate+2 && removeCalls==removals && !prepareCalls && !directInstallCalls);
     auto rejectUpdate = [&](const InstallPackage& invalid) {
         const auto before=registerCalls;
         error.clear();
         assert(!api.registerTask(invalid,id,error) && id==-1 && !error.empty() && registerCalls==before);
     };
     auto invalid=worker;
     invalid.verifiedWorkerInstall=false;
     rejectUpdate(invalid);
     invalid=worker;
     invalid.jobId=7;
     rejectUpdate(invalid);
     invalid=worker;
     invalid.contentType=0x1b;
     rejectUpdate(invalid);
     invalid=worker;
     invalid.patch=true;
     rejectUpdate(invalid);
     invalid=worker;
     invalid.contentId=pkg.contentId;
     invalid.titleId=pkg.titleId;
     rejectUpdate(invalid);
     worker.workerUpdate=false;worker.verifiedWorkerInstall=false;expectedOption=0x10000;
     assert(api.registerTask(worker,id,error));
     expectedContent=pkg.contentId;
 }
 assert(bgftModuleCalls==1&&nativeCalls==0);
 for(auto type:{0x1a,0x1b,0x1c,0x1e}){pkg.contentType=type;expectedType=NullBGFT::packageType(type);assert(api.registerTask(pkg,id,error));}
 assert(initCalls==1);pkg.contentType=0x1a;expectedType="PS4GD";
 foregroundResult=-1;expectedUser=9;assert(api.registerTask(pkg,id,error)&&initialCalls==1);foregroundResult=0;foregroundUser=-1;assert(api.registerTask(pkg,id,error)&&initialCalls==2);foregroundUser=7;expectedUser=7;
 pkg.patch=true;int before=registerCalls;assert(api.registerTask(pkg,id,error)&&registerCalls==before+1);pkg.patch=false;
 pkg.titleId="DIFF00001";before=registerCalls;assert(!api.registerTask(pkg,id,error)&&id==-1&&registerCalls==before);pkg.titleId="TEST00001";
 registerResult=(int)0x80990088;assert(!api.registerTask(pkg,id,error)&&id==-1&&error.find("80990088")!=std::string::npos);registerResult=0;taskId=-1;assert(!api.registerTask(pkg,id,error)&&id==-1);taskId=42;
 assert(api.startTask(42,error)&&startCalls==1);assert(api.resumeTask(42,error)&&resumeCalls==1);resumeResult=-1;assert(api.resumeTask(42,error)&&startCalls==2);resumeResult=0;
 int percent=0;bool complete=false;returnedProgress.lengthTotal=4096;returnedProgress.transferredTotal=4096;returnedProgress.localCopy=40;
 returnedProgress.preparing=100;
 assert(api.pollTask(42,percent,complete,error)&&percent==40&&!complete);
 returnedProgress.localCopy=0;assert(api.pollTask(42,percent,complete,error)&&percent==-1&&!complete);
 returnedProgress.localCopy=-1;assert(api.pollTask(42,percent,complete,error)&&percent==-1&&!complete);
 returnedProgress.transferredTotal=1024;assert(api.pollTask(42,percent,complete,error)&&percent==25&&!complete);
 // Replay the console's first polls for a local base package. Its copy
 // counter reaches 100 before the transfer has even begun.
 returnedProgress={};
 returnedProgress.localCopy=100;
 assert(api.pollTask(42,percent,complete,error)&&percent==-1&&!complete);
 returnedProgress.lengthTotal=375980032;
 returnedProgress.transferredTotal=4653056;
 returnedProgress.preparing=100;
 assert(api.pollTask(42,percent,complete,error)&&percent==1&&!complete);
 returnedProgress.transferredTotal=187990016;
 returnedProgress.localCopy=90;
 assert(api.pollTask(42,percent,complete,error)&&percent==50&&!complete);
 returnedProgress.transferredTotal=returnedProgress.lengthTotal;
 returnedProgress.localCopy=100;
 returnedProgress.preparing=80;
 assert(api.pollTask(42,percent,complete,error)&&percent==-1&&!complete);
 returnedProgress.preparing=100;
 assert(api.pollTask(42,percent,complete,error)&&complete&&percent==100);
 returnedProgress.error=(int)0x80990001;assert(!api.pollTask(42,percent,complete,error)&&!complete);returnedProgress.error=0;
 resetInit();
 initResult=(int)0x80990050;
 assert(!api.registerTask(pkg,id,error)&&initCalls==1&&!heap&&error.find("80990050")!=std::string::npos);
 initResult=0;
 assert(api.registerTask(pkg,id,error)&&initCalls==2&&bgftModuleCalls==1);
 finalize();
 assert(!heap&&!bgftReady&&termCalls==1);
 finalize();
 assert(termCalls==1);

 resetInit();
 mappedNames={"/testSandbox/common/lib/libSceBgft.sprx"};
 assert(api.registerTask(pkg,id,error)&&bgftModuleCalls==0&&nativeCalls==0&&initCalls==1);

 resetInit();
 bgftModuleResult=0x80020008u;
 sandboxWord="anotherMount";
 globalMissing=true;
 assert(api.registerTask(pkg,id,error)&&nativeCalls==1&&nativePath=="/anotherMount/common/lib/libSceBgft.sprx");

 resetInit();
 bgftModuleResult=0x80020008u;
 sandboxWord=nullptr;
 assert(api.registerTask(pkg,id,error)&&nativeCalls==1&&nativePath=="/system/common/lib/libSceBgft.sprx");

 resetInit();
 bgftModuleResult=0x80020008u;
 sandboxMissing=true;
 assert(api.registerTask(pkg,id,error)&&nativeCalls==2&&nativePath=="/system/common/lib/libSceBgft.sprx");

 resetInit();
 bgftModuleResult=0x80020008u;
 sandboxMissing=globalMissing=true;
 assert(!api.registerTask(pkg,id,error)&&initCalls==0&&error.find("80020002")!=std::string::npos);

 resetInit();
 bgftModuleResult=0x80020008u;
 nativeResult=(int)0x8002000D;
 assert(!api.registerTask(pkg,id,error)&&initCalls==0&&nativeCalls==1&&!heap&&error.find("8002000D")!=std::string::npos);
 nativeResult=101;
 assert(api.registerTask(pkg,id,error));

 resetInit();
 bgftModuleResult=0x80020008u;
 nativeStartResult=-7;
 assert(!api.registerTask(pkg,id,error)&&initCalls==0);
 nativeStartResult=0;
 assert(api.registerTask(pkg,id,error));

 resetInit();
 std::cout<<"BGFT session setup, module fallback, task retries and progress passed.\n";
}
