#include "service_server.h"
#include <cstdlib>
#ifdef PORTAL_HOST
#include "catalog.h"
static bool hostFetch(const std::string&url,std::string&out,size_t,const std::string&){const char*path=getenv(url.find("info_hash=")!=std::string::npos?"PORTAL_TEST_TRACKER":"PORTAL_TEST_META");if(!path)return false;out=readFile(path);return !out.empty();}
int main(int argc,char**argv){if(argc<2)return 1;return runPortalService(argv[1],hostFetch,argc>2?atoi(argv[2]):17941);}
#else
#include "data_root.h"
#include "network_ps4.h"
#include "service_start_ps4.h"
#include "core/Log.h"
#include <orbis/UserService.h>
#include <orbis/SystemService.h>
#include "service_log.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#ifdef NULLSTORE_PACKAGED_WORKER
#include "worker_entry.h"
#include "worker_privileges.h"
#else
static void serviceEarlyStartup() __attribute__((constructor));
static void serviceEarlyStartup(){serviceLogReopen();serviceLogInstallCrashHandlers();serviceLog("early constructor reached; entering C++ runtime, pid=%d uid=%d",getpid(),getuid());}
#endif
static void serviceAtExit(){serviceLog("C runtime exit handler reached");}
#ifdef NULLSTORE_PACKAGED_WORKER
extern "C" uint32_t sceKernelLoadStartModule(const char*,size_t,const void*,uint32_t,void*,void*);
extern "C" int32_t sceKernelDlsym(int32_t,const char*,void**);
// Unregisters the worker as a daemon before it returns after STOP. The system may keep a registered daemon
// until it is unregistered, which could be why uninstall is refused. The symbol is looked up at run time, so a
// missing symbol cannot break the build or the start. Every step is logged to service.log.
static void unregisterWorkerDaemon(){
    const int module=(int)sceKernelLoadStartModule("/system/common/lib/libSceLncUtil.sprx",0,0,0,0,0);
    serviceLog("load LncUtil => 0x%08X",(unsigned)module);
    if(module<0)return;
    void*symbol=nullptr;
    const int found=sceKernelDlsym(module,"sceLncUtilUnregisterDaemon",&symbol);
    serviceLog("sceLncUtilUnregisterDaemon lookup => 0x%08X symbol=%p",(unsigned)found,symbol);
    if(found!=0||!symbol)return;
    const int result=reinterpret_cast<int(*)()>(symbol)();
    serviceLog("sceLncUtilUnregisterDaemon => 0x%08X",(unsigned)result);
}
int runPackagedWorker(){
    serviceLogReopen();
    serviceLogInstallCrashHandlers();
#else
int main(){
#endif
    serviceLog("main entered; pid=%d uid=%d",getpid(),getuid());
    if(atexit(serviceAtExit)!=0)serviceLog("could not register C runtime exit marker");
#ifdef NULLSTORE_PACKAGED_WORKER
    serviceLog("Packaged worker started by request from the Downloads menu or service setup");
    {
        // Without this the local listener is refused (EACCES) and the store never reaches the worker.
        std::string grantError;
        const bool granted = workerGrantPrivileges(grantError);
        serviceLog("worker permission grant result=%d uid=%d error=%s", granted ? 1 : 0, getuid(), grantError.c_str());
    }
#else
    std::string error;
    serviceLog("permission elevation begin");
    bool permitted=portalServicePrivileges(error);
    serviceLogReopen();
    serviceLog("permission elevation result=%d uid=%d error=%s",permitted?1:0,getuid(),error.c_str());
    if(!permitted)serviceLog("SDK unavailable; trying daemon registration and queue access with existing permissions");
#endif
    OrbisUserServiceInitializeParams p={};p.priority=256;
    serviceLog("sceUserServiceInitialize begin");
    int user=sceUserServiceInitialize(&p);
    serviceLog("sceUserServiceInitialize => 0x%08X",(unsigned)user);
    serviceLog("sceSystemServiceRegisterDaemon begin");
    sceSystemServiceRegisterDaemon();
    serviceLog("sceSystemServiceRegisterDaemon returned");
    serviceLog("network initialization begin");
    bool networkReady=portalNetworkInit();
    serviceLog("network initialization result=%d",networkReady?1:0);
    if(!networkReady)return 11;
    const char*root=nullStoreDataRoot();
    ns::log::setDirectory(root);
    NS_LOG_INFO("Packaged worker application log initialized (root %s)",root);
    serviceLog("service server begin; root=%s port=17941",root);
    int result=runPortalService(root,portalNetworkFetch);
    serviceLog("service server returned=%d errno=%d",result,errno);
#ifdef NULLSTORE_PACKAGED_WORKER
    unregisterWorkerDaemon();
#endif
    return result;
}
#endif
