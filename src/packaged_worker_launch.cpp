#include "service_protocol.h"
#include "service_setup_log.h"
#include "service_start_ps4.h"
#include "installer.h"
#include "worker_entry.h"
#include "worker_launch_attempt.h"
#include "worker_boot_state.h"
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

// Resumes a worker that is already running (after Pause worker). No PS4 launch is made.
static bool portalWorkerResume(std::string& error) {
    PortalIPC::Writer w;
    w.u32(PortalIPC::WORKER_RESUME);
    std::string reply, why;
    if (!PortalIPC::request(w.bytes, reply, why)) {
        error = "Could not resume the worker. Keep NULL_store open to download.";
        serviceSetupLog(false, "Worker resume failed: %s", why.c_str());
        return false;
    }
    return true;
}

bool portalStartPackagedWorker(std::string& error) {
    const auto expected = readFile("/app0/assets/worker/build-id.txt");
    error.clear();
    if (expected.size() != 64 || expected.find_first_not_of("0123456789abcdef") != std::string::npos) {
        error = "Missing worker build ID. Reinstall the store package.";
        return false;
    }
    serviceSetupLog(false, "Packaged worker startup: NULL00003 build=%s", expected.c_str());
    const std::string root = nullStoreDataRoot();
    const bool answering = portalWorkerRunning();

    // The launch is decided once, here (worker_boot_state.h). A worker that answers is resumed, never launched.
    // A worker launched or stopped in this boot is not launched again until the PS4 restarts.
    WorkerBoot::BootReadings clock;
    bool launchedThisBoot = false, exitedThisBoot = false;
    if (!answering) {
        std::string clockError;
        const long long processAge = static_cast<long long>(sceKernelGetProcessTime() / 1000000ULL);
        if (!WorkerBoot::readBootClocks(processAge, clock, clockError)) {
            error = "Could not read the PS4 clock, so the worker was not started. Try again.";
            serviceSetupLog(false, "Worker launch refused: %s", clockError.c_str());
            serviceSetupLog(false, "Packaged worker result: %s", error.c_str());
            return false;
        }
        serviceSetupLog(false, "boot clocks: %s", WorkerBoot::describeBootReadings(clock).c_str());
        WorkerBoot::Marker launchRecord, exitRecord;
        const bool launchPresent = WorkerBoot::readMarker(root + "/worker-boot-launch.txt", launchRecord);
        const bool exitPresent = WorkerBoot::readMarker(root + "/worker-boot-exit.txt", exitRecord);
        const WorkerBoot::MarkerCheck launchCheck = WorkerBoot::checkMarker(launchPresent, launchRecord, clock);
        const WorkerBoot::MarkerCheck exitCheck = WorkerBoot::checkMarker(exitPresent, exitRecord, clock);
        const WorkerBoot::MarkerState launchState = launchCheck.state, exitState = exitCheck.state;
        for (const auto* check : {&launchCheck, &exitCheck}) {
            if (!check->disagrees) continue;
            serviceSetupLog(false, "clock disagreement: wall delta=%lld s, uptime delta=%lld s, tolerance %lld s; "
                            "marker counts as this boot (fail closed)", check->wallDelta, check->uptimeDelta,
                            WorkerBoot::kSameBootToleranceSeconds);
        }
        // An untrusted clock with a marker fails closed: the marker counts as this boot.
        launchedThisBoot = launchState == WorkerBoot::MarkerState::ThisBoot ||
                           launchState == WorkerBoot::MarkerState::Untrusted;
        exitedThisBoot = exitState == WorkerBoot::MarkerState::ThisBoot ||
                         exitState == WorkerBoot::MarkerState::Untrusted;
        serviceSetupLog(false, "boot marker check: boot=%lld trusted=%d launch=%s exit=%s", clock.boot,
                        clock.trusted ? 1 : 0, WorkerBoot::markerStateName(launchState),
                        WorkerBoot::markerStateName(exitState));
    }
    const WorkerBoot::StartDecision decision = WorkerBoot::decideStart(answering, launchedThisBoot, exitedThisBoot);

    if (decision == WorkerBoot::StartDecision::Resume) {
        if (!portalWorkerBuildCompatible(runningBuild())) {
            error = "A different worker is running. Finish its downloads before switching builds.";
            serviceSetupLog(false, "Worker answered with a different build; not resumed");
        } else if (portalWorkerResume(error)) {
            serviceSetupLog(false, "Worker answered: resume sent, no PS4 launch made");
            removeWorkerLaunchRecords(root, "");
        }
        serviceSetupLog(false, "Packaged worker result: %s", error.empty() ? "ready" : error.c_str());
        return error.empty();
    }

    if (decision == WorkerBoot::StartDecision::RefuseUntilReboot) {
        error = "Restart the PS4 to start the worker again.";
        serviceSetupLog(false, "Worker launch refused: already %s in this boot; no PS4 launch made",
                        launchedThisBoot ? "launched" : "stopped");
        serviceSetupLog(false, "Packaged worker result: %s", error.c_str());
        return false;
    }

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
    const std::string attempt = root + "/worker-launch-" + expected + ".pending";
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
    // Written and synced before the call, so a crash inside the call still blocks a second launch in this boot.
    std::string markerError;
    if (!WorkerBoot::writeMarker(root + "/worker-boot-launch.txt", clock, markerError)) {
        unlink(attempt.c_str());
        error = "Could not save the worker start record. Try again.";
        serviceSetupLog(false, "Worker launch skipped: launch marker not written (%s)", markerError.c_str());
        serviceSetupLog(false, "Packaged worker result: %s", error.c_str());
        return false;
    }
    serviceSetupLog(false, "boot launch marker written: %s", WorkerBoot::describeBootReadings(clock).c_str());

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
    if (result < 0) {
        // Any negative return: the start record goes at once, so it cannot block the next Start for 120 s.
        if (unlink(attempt.c_str()) != 0 && errno != ENOENT)
            serviceSetupLog(false, "Could not remove the worker start record: errno=%d", errno);
    }
    if (result < 0 && !portalWorkerRunning()) {
        // The boot launch record stays: the next Start in this boot is refused, and the message says to restart the PS4.
        char code[16];
        snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(result));
        error = std::string("PS4 could not launch Download Worker (") + code + "). Restart the PS4 before trying again.";
        serviceSetupLog(false, "Worker launch failed: raw=%s; start record removed; boot record kept", code);
        serviceSetupLog(false, "Packaged worker result: %s", error.c_str());
        return false;
    }
    const uint64_t deadline = sceKernelGetProcessTime() + 15000000;
    while (sceKernelGetProcessTime() < deadline) {
        if (portalWorkerRunning()) break;
        sceKernelUsleep(250000);
    }
    if (!portalWorkerRunning()) {
        error = "Download Worker did not answer. Restart the PS4 before trying again.";
        serviceSetupLog(false, "Worker did not answer after launch; boot record kept");
    } else if (!portalWorkerBuildCompatible(runningBuild())) {
        error = "A different worker is running. Finish its downloads before switching builds.";
    } else {
        if (unlink(attempt.c_str()) != 0 && errno != ENOENT)
            serviceSetupLog(false, "Could not clear the completed worker start record: errno=%d", errno);
        removeWorkerLaunchRecords(root, "");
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
// Start records (worker-launch-*.pending) name an instance that is stopped by now, so they are removed here.
// Boot markers (worker-boot-*.txt) stay: they keep this boot's refusal in place.
static void clearStartRecords(const char* when) {
    removeWorkerLaunchRecords(nullStoreDataRoot(), "");
    serviceSetupLog(false, "start records cleared (%s); boot markers kept", when);
}

void portalEndStoppedWorker() {
    const uint32_t id = workerInstanceLogged("before uninstall");
    if ((id & 0xff000000u) != 0x60000000u) {
        serviceSetupLog(false, "worker instance before uninstall: none (0x%08X)", static_cast<unsigned>(id));
        clearStartRecords("no worker instance");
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
    clearStartRecords("after kill");
}

// Opens PS4 Settings once, when the user chooses it in the Install update dialog. The Settings title ID
// NPXS20101 comes from the PS Developer Wiki Title ID page. The Package Installer has no verified deep link, so
// Settings opens at its top level and the dialog gives the menu path. The raw return is logged and synced.
// The caller never retries. Unverified on console.
// Returns true when the launch call returned a non-negative value. Otherwise refusedCode holds the raw return
// (0x........), or stays empty when no foreground user was found and the call was not made.
bool portalOpenSettingsOnce(std::string& refusedCode) {
    int32_t user = -1;
    const int userResult = sceUserServiceGetForegroundUser(&user);
    if (userResult != 0 || user <= 0) {
        serviceSetupLog(false, "Settings launch blocked: foreground user result=0x%08X", static_cast<unsigned>(userResult));
        return false;
    }
    LncAppParam params = {};
    params.size = sizeof params;
    params.user_id = static_cast<uint32_t>(user);
    params.LaunchAppCheck_flag = LaunchApp_None;
    serviceSetupLog(false, "sceLncUtilLaunchApp begin: Settings NPXS20101 user=%u (once, not retried)", params.user_id);
    const uint64_t launchBegin = sceKernelGetProcessTime();
    const int result = sceLncUtilLaunchApp("NPXS20101", nullptr, &params);
    serviceSetupLog(false, "sceLncUtilLaunchApp returned raw=0x%08X after %llu us (Settings)", static_cast<unsigned>(result),
                    static_cast<unsigned long long>(sceKernelGetProcessTime() - launchBegin));
    if (result < 0) {
        char code[16];
        snprintf(code, sizeof code, "0x%08X", static_cast<unsigned>(result));
        refusedCode = code;
        return false;
    }
    return true;
}
