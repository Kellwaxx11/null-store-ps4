#include "service_protocol.h"
#include "service_setup_log.h"
#include "service_start_ps4.h"
#include "installer.h"
#include "worker_entry.h"
#include "worker_launch_attempt.h"
#include "worker_heartbeat.h"
#include "worker_package.h"
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>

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
    static const std::string bundled=bundledWorkerBuildId();
    return build.size()==64 && build==bundled;
}

bool portalWorkerProbeMode() {
    static const bool probe = readFile("/app0/assets/worker/mode.txt") == "probe\n";
    return probe;
}

bool portalStartPackagedWorker(std::string& error, bool replacement) {
    error.clear();
    const auto expected = bundledWorkerBuildId();
    if (expected.empty()) {
        error = "Missing BG worker version. Reinstall NULL_store.";
        return false;
    }
    serviceSetupLog(false, "Packaged worker startup: NULL00003 build=%s replacement=%d", expected.c_str(), replacement);

    if (portalWorkerRunning()) {
        if (portalWorkerBuildCompatible(runningBuild())) return true;
        error = "Stop the BG worker before updating it.";
        return false;
    }
    const std::string root = nullStoreDataRoot();
    const bool probe = portalWorkerProbeMode();
    const auto previousBeat = probe ? currentProbeHeartbeat(root, expected) : std::string();
    const WorkerLaunchLock lock(root, error);
    if (!lock) return false;

    const auto history = workerLaunchHistory(root, expected);
    if (!canLaunchWorker(history.guard, replacement, error)) {
        serviceSetupLog(false, "Worker launch blocked by startup guard: %s", error.c_str());
        return false;
    }
    if (workerLaunchNeedsRepair(root, expected)) {
        error = "The PS4 could not find the BG worker. Reinstall it from Downloads.";
        return false;
    }
    if (!ps4WorkerInstallVerified(replacement)) {
        error = "Could not verify the BG worker. Reinstall it from Downloads.";
        serviceSetupLog(false, "Worker launch skipped: %s", error.c_str());
        return false;
    }
    int32_t user = -1;
    const int userResult = sceUserServiceGetForegroundUser(&user);
    if (userResult != 0 || user <= 0) {
        error = "Sign in on the PS4 before starting the BG worker.";
        serviceSetupLog(false, "Worker launch blocked: foreground user result=0x%08X", static_cast<unsigned>(userResult));
        return false;
    }
    if (!ps4WaitForWorkerExit(error) ||
        !beginWorkerLaunch(root, expected, history, error)) {
        serviceSetupLog(false, "Worker launch skipped: %s", error.c_str());
        return false;
    }

    LncAppParam params = {};
    params.size = sizeof params;
    params.user_id = static_cast<uint32_t>(user);
    params.LaunchAppCheck_flag = LaunchApp_None;
    const char* arguments[] = { kWorkerStartArgument, nullptr };
    serviceSetupLog(false, "Calling PS4 launcher for the foreground user");
    const int result = sceLncUtilLaunchApp("NULL00003", arguments, &params);
    serviceSetupLog(false, "Packaged worker launch => 0x%08X", static_cast<unsigned>(result));
    // PING and BUILD_ID use separate connections. A single slow or interrupted
    // second request must not permanently mark a healthy worker as failed.
    // Even when the launcher reports ESRCH, wait briefly for a late reply.
    // Never submit a second launch.
    const uint64_t wait = result >= 0 ? 15000000 : static_cast<uint32_t>(result) == 0x80020003u ? 3000000 : 0;
    const uint64_t deadline = sceKernelGetProcessTime() + wait;
    bool ready = false;
    bool different = false;
    for (;;) {
        if (probe) {
            const auto beat = currentProbeHeartbeat(root, expected);
            ready = !beat.empty() && beat != previousBeat;
        } else if (portalWorkerRunning()) {
            const auto build = runningBuild();
            ready = portalWorkerBuildCompatible(build);
            different = !build.empty() && !ready;
        }
        if (ready || different || sceKernelGetProcessTime() >= deadline) break;
        sceKernelUsleep(250000);
    }
    if (different) {
        error = "Stop the BG worker before updating it.";
    } else if (result < 0 && !ready) {
        if (recordWorkerLaunchRejection(root, expected, static_cast<uint32_t>(result))) {
            serviceSetupLog(false, "Worker launch rejected before startup. Managed reinstall required.");
            error = "The PS4 could not find the BG worker. Reinstall it from Downloads.";
            return false;
        }
        char code[16];
        snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(result));
        error = std::string("Could not start the BG worker (") + code +
                "). Restart the PS4 before trying again.";
        return false;
    } else if (!ready) {
        error = probe ? "The heartbeat probe did not report readiness. See service.log."
                      : "The BG worker did not respond. Check service.log for details.";
    } else if (!finishWorkerLaunch(root, probe ? WorkerLaunchHistory{} : history))
        serviceSetupLog(false, "Could not archive the completed worker launch history: errno=%d", errno);
    serviceSetupLog(false, "Packaged worker result (%s): %s", probe ? "heartbeat probe" : "download worker",
                    error.empty() ? "ready" : error.c_str());
    return error.empty();
}
