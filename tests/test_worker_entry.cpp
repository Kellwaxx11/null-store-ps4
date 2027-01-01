#define PORTAL_HOST
#ifdef __APPLE__
typedef int pthread_barrier_t;
typedef int pthread_barrierattr_t;
#endif
#define main workerEntry
#include "../src/worker_entry.cpp"
#undef main

#include <cassert>
#include <cstdlib>
#include <string>
#include "../src/worker_launch_attempt.h"
#include "../src/worker_heartbeat.h"
#include "../src/worker_daemon.h"
#include "../src/ui/I18n.h"
#include <orbis/libkernel.h>

static int starts = 0, exits = 0;
static std::string events;
static int initResult = 0;
extern "C" int32_t sceUserServiceInitialize(void* raw) {
    assert(static_cast<OrbisUserServiceInitializeParams*>(raw)->priority == 256);
    events += 'I';
    return initResult;
}
extern "C" void sceSystemServiceRegisterDaemon() { events += 'R'; }
extern "C" int32_t sceLncUtilUnregisterDaemon() { events += 'U'; return 0; }
extern "C" int32_t sceUserServiceTerminate() { events += 'T'; return 0; }
int runPackagedWorker() {
    const WorkerDaemon daemon;
    events += 'W';
    ++starts;
    return 17;
}
// Opened from the home screen, the worker shows a notification and stays until the system has opened it.
static uint64_t stayed = 0;
static int32_t screenResult = 0;
static std::string notification;
extern "C" int32_t sceSystemServiceParamGetInt(int32_t id, int32_t* value) {
    assert(id == ORBIS_SYSTEM_SERVICE_PARAM_ID_LANG);
    if (screenResult == 0) *value = 3; // Spanish
    return screenResult;
}
extern "C" int32_t sceSystemServiceHideSplashScreen() { events += 'H'; return screenResult; }
extern "C" int32_t sceKernelSendNotificationRequest(int32_t device, OrbisNotificationRequest* request, size_t size,
                                                    int32_t blocking) {
    assert(device == 0 && size == sizeof *request && blocking == 0 && request->type == NotificationRequest);
    notification = request->message;
    events += 'N';
    return screenResult;
}
extern "C" int32_t sceKernelUsleep(uint32_t microseconds) {
    if (events.empty() || events.back() != 'S') events += 'S';
    stayed += microseconds;
    return 0;
}
extern "C" int32_t sceSystemServiceLoadExec(const char* path, const char* args[]) {
    // The worker must never reach this: it would be a LoadExec from the worker process.
    (void)path; (void)args;
    events += 'E';
    ++exits;
    return 0;
}

int main() {
    char executable[] = "/app0/eboot.bin";
    char expected[sizeof kWorkerStartArgument];
    std::strcpy(expected, kWorkerStartArgument);
    char unrelated[] = "--start";
    char* home[] = { executable, nullptr };
    char* other[] = { executable, unrelated, nullptr };
    char* extras[] = { executable, unrelated, expected, nullptr };
    assert(workerEntry(0, nullptr) == 0);
    assert(workerEntry(1, home) == 0);
    assert(workerEntry(2, other) == 0);
    assert(workerEntry(3, extras) == 0);
    assert(starts == 0 && exits == 0 && events == "HNSHNSHNSHNS"); // no LoadExec: the worker returns from main
    assert(stayed >= 4 * 3000000u && stayed <= 4 * 10000000u);
    assert(notification.find("Descargas") != std::string::npos && notification.find("NULL_store") != std::string::npos);
    // Nothing on screen is no reason to leave sooner.
    events.clear();
    stayed = 0;
    screenResult = -1;
    ns::setLanguage(ns::Language::English);
    assert(workerEntry(1, home) == 0);
    assert(events == "HNS" && stayed >= 3000000u);
    assert(notification.find("Downloads") != std::string::npos);

    char* launch[] = { expected, nullptr };
    char* prefixed[] = { executable, expected, nullptr };
    events.clear();
    assert(workerEntry(1, launch) == 17);
    assert(events == "IRWT"); // registered, started, user service released; no unregister
    events.clear();
    initResult = -1;
    assert(workerEntry(2, prefixed) == 17);
    assert(events == "IRW");
    assert(starts == 2 && exits == 0);

    char folder[] = "/tmp/nullstore-worker-launch-XXXXXX";
    assert(mkdtemp(folder));
    const std::string pending = std::string(folder) + "/worker.pending";
    std::string error;
    assert(recordWorkerLaunch(folder, pending, error));
    assert(!recordWorkerLaunch(folder, pending, error));
    assert(error == "The last worker start did not finish. Try again, or reinstall the worker from this menu.");
    assert(unlink(pending.c_str()) == 0);
    assert(recordWorkerLaunch(folder, pending, error));
    assert(unlink(pending.c_str()) == 0);
    const std::string build(64, 'a');
    const auto guarded = workerLaunchRecord(folder);
    const auto oldGuard = std::string(folder) + "/worker-launch-" + std::string(64,'b') + ".pending";
    assert(workerLaunchGuard(folder) == WorkerLaunchGuard::Clear);
    assert(recordWorkerLaunch(folder, oldGuard, error));
    assert(!canLaunchWorker(folder,error) && workerLaunchGuard(folder) == WorkerLaunchGuard::Blocked);
    assert(error == "The last worker start did not finish. Try again, or reinstall the worker from this menu.");
    assert(unlink(oldGuard.c_str()) == 0);
    const auto archive = oldGuard + ".archive";
    assert(recordWorkerLaunch(folder, archive, error));
    assert(canLaunchWorker(folder,error));
    assert(recordWorkerLaunch(folder, guarded, error));
    assert(!canLaunchWorker(folder,error));
    assert(!recordWorkerLaunchRejection(folder, build, 0x80020003u));
    assert(!workerLaunchNeedsRepair(folder, build) && workerLaunchGuard(folder) == WorkerLaunchGuard::Blocked);
    assert(recordWorkerLaunchRejection(folder, build, 0x80990019u));
    assert(workerLaunchNeedsRepair(folder, build) && access(guarded.c_str(), F_OK) < 0);
    assert(!workerLaunchNeedsRepair(folder, std::string(64, 'b')));
    assert(clearWorkerLaunchRepair(folder, build) && !workerLaunchNeedsRepair(folder, build));
    assert(canLaunchWorker(folder,error) && unlink(archive.c_str())==0);
    const std::string replacement(64,'c');
    assert(recordWorkerLaunch(folder, guarded, error, build));
    auto history = workerLaunchHistory(folder,replacement);
    assert(history.guard == WorkerLaunchGuard::PreviousBuild && history.pendingBuild == build);
    assert(!canLaunchWorker(history.guard,false,error) && canLaunchWorker(history.guard,true,error));
    {
        const WorkerLaunchLock owner(folder,error);
        assert(owner);
        const WorkerLaunchLock duplicate(folder,error);
        assert(!duplicate);
        assert(beginWorkerLaunch(folder,replacement,history,error));
        assert(workerLaunchHistory(folder,replacement).guard == WorkerLaunchGuard::Blocked);
        assert(workerLaunchHistory(folder,std::string(64,'d')).guard == WorkerLaunchGuard::PreviousBuild);
        assert(finishWorkerLaunch(folder,history));
    }
    const auto recovered = std::string(folder)+"/worker-launch-"+build+".recovered";
    assert(access(recovered.c_str(),F_OK)==0 && workerLaunchGuard(folder)==WorkerLaunchGuard::Clear);
    assert(publishWorkerHeartbeat(folder,replacement.c_str(),1,true));
    const auto firstBeat = currentProbeHeartbeat(folder,replacement);
    assert(!firstBeat.empty() && currentProbeHeartbeat(folder,build).empty());
    assert(publishWorkerHeartbeat(folder,replacement.c_str(),2,true));
    assert(currentProbeHeartbeat(folder,replacement) != firstBeat);
    assert(durableReplace(workerHeartbeatPath(folder,true),replacement+"\t1\t1\t1\n"));
    assert(currentProbeHeartbeat(folder,replacement).empty());
    assert(unlink(workerHeartbeatPath(folder,true).c_str())==0);
    assert(unlink(recovered.c_str())==0);
    assert(unlink((std::string(folder)+"/worker-lifecycle.lock").c_str())==0);
    assert(rmdir(folder) == 0);
    assert(workerLaunchGuard(folder) == WorkerLaunchGuard::Unavailable && !canLaunchWorker(folder,error));
    assert(error == "Could not read the worker start history. Restart the PS4 and try again.");
    assert(!recordWorkerLaunch(folder, pending, error));
}
