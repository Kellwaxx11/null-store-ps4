#include "service_protocol.h"
#include "service_setup_log.h"
#include "service_start_ps4.h"
#include "installer.h"
#include "worker_entry.h"
#include "worker_launch_attempt.h"
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>

// The system's application id for the worker, used to refuse a start while an old instance is still listed.
extern "C" int workerAppId(const char*) __asm__("sceLncUtilGetAppId");

// Every query of the worker's application id goes through here, so service-setup.log shows the raw value
// before and after each call. Each line is fsynced by serviceSetupLog.
static uint32_t workerInstanceLogged(const char* when) {
    serviceSetupLog(false, "worker instance %s: querying NULL00003", when);
    const uint32_t raw = static_cast<uint32_t>(workerAppId("NULL00003"));
    serviceSetupLog(false, "worker instance %s: NULL00003 raw=0x%08X", when, static_cast<unsigned>(raw));
    return raw;
}

bool portalWorkerRunning() {
    PortalIPC::Writer w;
    w.u32(PortalIPC::PING);
    std::string reply, error;
    if (!PortalIPC::request(w.bytes, reply, error)) return false;
    try {
        PortalIPC::Reader r(reply);
        r.u32();
        r.string();
        r.u32();
        r.end();
        return true;
    } catch (...) {
        return false;
    }
}
static std::string runningBuild() {
    PortalIPC::Writer w;
    w.u32(PortalIPC::BUILD_ID);
    std::string reply, error;
    if (!PortalIPC::request(w.bytes, reply, error)) return {};
    try {
        PortalIPC::Reader r(reply);
        if (r.u32() != PortalIPC::VERSION) return {};
        auto build = r.string();
        r.end();
        return build;
    } catch (...) {
        return {};
    }
}

bool portalWorkerBuildCompatible(const std::string& build){
    static const std::string bundled=readFile("/app0/assets/worker/build-id.txt");
    return build.size()==64 && build==bundled;
}

bool portalStartPackagedWorker(std::string& error) {
    const auto expected = readFile("/app0/assets/worker/build-id.txt");
    error.clear();
    if (expected.size() != 64 || expected.find_first_not_of("0123456789abcdef") != std::string::npos) {
        error = "Missing worker build ID. Reinstall the store package.";
        return false;
    }
    serviceSetupLog(false, "Packaged worker startup: NULL00003 build=%s", expected.c_str());
    std::string attempt;
    if (!portalWorkerRunning()) {
        // A previous instance that the system still lists would collide with this start, so it is refused.
        // The worker's own id is NULL00003; PRTS00001 is the rooted service and is not checked here.
        const uint32_t listed = workerInstanceLogged("before start");
        if ((listed & 0xff000000u) == 0x60000000u) {
            error = "The previous worker is still listed by the PS4. Wait a moment, then try again.";
            serviceSetupLog(false, "Worker launch blocked: instance 0x%08X still listed", static_cast<unsigned>(listed));
            return false;
        }
        int32_t user = -1;
        const int userResult = sceUserServiceGetForegroundUser(&user);
        if (userResult != 0 || user <= 0) {
            error = "Sign in to a PS4 user before starting the worker.";
            serviceSetupLog(false, "Worker launch blocked: foreground user result=0x%08X", static_cast<unsigned>(userResult));
            return false;
        }
        const std::string root = nullStoreDataRoot();
        attempt = root + "/worker-launch-" + expected + ".pending";
        if (access(attempt.c_str(), F_OK) == 0) {
            if (!workerLaunchRecordStale(attempt, 120, time(nullptr))) {
                error = "This worker's previous start failed or was interrupted. Keep NULL_store open to download.";
                serviceSetupLog(false, "Worker launch blocked by previous start record");
                return false;
            }
            serviceSetupLog(false, "Removing stale worker start record");
            unlink(attempt.c_str());
        }
        if (!ps4WorkerInstallVerified()) {
            error = "The installed worker could not be verified. Keep NULL_store open to download.";
            serviceSetupLog(false, "Worker launch skipped: %s", error.c_str());
            return false;
        }
        removeWorkerLaunchRecords(root, attempt);
        if (!recordWorkerLaunch(root, attempt, error)) {
            serviceSetupLog(false, "Worker launch skipped: %s", error.c_str());
            return false;
        }
        LncAppParam params = {};
        params.size = sizeof params;
        params.user_id = static_cast<uint32_t>(user);
        params.LaunchAppCheck_flag = LaunchApp_None;
        const char* arguments[] = { kWorkerStartArgument, nullptr };
        serviceSetupLog(false, "Calling PS4 launcher for the foreground user");
        serviceSetupLog(false, "sceLncUtilLaunchApp begin: NULL00003 user=%u", params.user_id);
        const uint64_t launchBegin = sceKernelGetProcessTime();
        const int result = sceLncUtilLaunchApp("NULL00003", arguments, &params);
        serviceSetupLog(false, "sceLncUtilLaunchApp returned raw=0x%08X after %llu us", static_cast<unsigned>(result),
                        static_cast<unsigned long long>(sceKernelGetProcessTime() - launchBegin));
        serviceSetupLog(false, "Packaged worker launch => 0x%08X", static_cast<unsigned>(result));
        if (result < 0 && !portalWorkerRunning()) {
            char code[16];
            snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(result));
            error = std::string("PS4 could not launch Download Worker (") + code +
                    "). Keep NULL_store open to download.";
            serviceSetupLog(false, "Worker launch failed: raw=0x%08X; start record kept at %s", static_cast<unsigned>(result),
                            attempt.c_str());
            return false;
        }
        const uint64_t deadline = sceKernelGetProcessTime() + 15000000;
        while (sceKernelGetProcessTime() < deadline) {
            if (portalWorkerRunning()) break;
            sceKernelUsleep(250000);
        }
    }
    if (!portalWorkerRunning()) error = "Download Worker did not answer. Check service.log for startup details.";
    else if (!portalWorkerBuildCompatible(runningBuild()))
        error = "A different worker is running. Finish its downloads before switching builds.";
    else {
        if (!attempt.empty() && unlink(attempt.c_str()) != 0)
            serviceSetupLog(false, "Could not clear the completed worker start record: errno=%d", errno);
        removeWorkerLaunchRecords(nullStoreDataRoot(), "");
    }
    serviceSetupLog(false, "Packaged worker result: %s", error.empty() ? "ready" : error.c_str());
    return error.empty();
}

// The system's application ids are used the same way for the rooted service (service_start_ps4.cpp).
// OpenOrbis SystemService.h line 19: sceSystemServiceKillApp(appid, opt, method, reason). Used only after the
// 0x60000000-range check in portalEndStoppedWorker, with the same argument pattern the daemon writeup documents.
extern "C" int workerKillApp(uint32_t, int32_t, int32_t, int32_t) __asm__("sceSystemServiceKillApp");

// After a worker STOP, the system can still list the worker's application instance as running, and it then
// refuses to uninstall the worker. If that instance is still there, it is ended with the same system call the
// rooted service uses. Each step is logged to service-setup.log.
void portalEndStoppedWorker() {
    const uint32_t id = workerInstanceLogged("before uninstall");
    if ((id & 0xff000000u) != 0x60000000u) {
        serviceSetupLog(false, "worker instance before uninstall: none (0x%08X)", static_cast<unsigned>(id));
        return;
    }
    const int result = workerKillApp(id, -1, 0, 0);
    serviceSetupLog(false, "worker instance 0x%08X before uninstall: kill => 0x%08X", static_cast<unsigned>(id),
                    static_cast<unsigned>(result));
    uint32_t after = id;
    for (int i = 0; i < 30; i++) {
        after = workerInstanceLogged("after kill");
        if (after != id) break;
        sceKernelUsleep(100000);
    }
    serviceSetupLog(false, "worker instance after kill: 0x%08X", static_cast<unsigned>(after));
}
