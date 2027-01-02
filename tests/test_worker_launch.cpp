// Exercise the store's actual launch path with simulated PS4 and IPC replies.
#define PORTAL_HOST
#ifdef __APPLE__
typedef int pthread_barrier_t;
typedef int pthread_barrierattr_t;
#endif
#include "../src/service_setup_log.h"
#include <cassert>

static char rootDir[] = "/tmp/nullstore-launch-XXXXXX";
#define nullStoreDataRoot() rootDir
#define serviceSetupLog(...) ((void)0)
#include "../src/packaged_worker_launch.cpp"
#undef serviceSetupLog
#undef nullStoreDataRoot

static const std::string expected(64, 'a'), previous(64, 'b');
static std::string liveBuild;
static bool exited = true, verified = true, respond = true;
static uint64_t now = 0, readyAt = 0;
static int launches = 0, missedBuildRequests = 0;
static uint32_t launchResult = 0x60000E0Du;

bool ps4WorkerInstallVerified(bool) { return verified; }
bool ps4WaitForWorkerExit(std::string& error) {
    if (!exited) error = "still closing";
    return exited;
}
extern "C" int32_t sceUserServiceGetForegroundUser(int32_t* user) { *user = 7; return 0; }
extern "C" uint64_t sceKernelGetProcessTime() { return now; }
extern "C" int32_t sceKernelUsleep(uint32_t delay) { now += delay; return 0; }
extern "C" int32_t sceLncUtilLaunchApp(const char* title, const char* args[], LncAppParam* params) {
    assert(std::string(title) == "NULL00003" && params->user_id == 7);
    assert(std::string(args[0]) == kWorkerStartArgument && !args[1]);
    assert(readWorkerLaunchBuild(rootDir) == expected);
    ++launches;
    if (respond) liveBuild = expected;
    return static_cast<int32_t>(launchResult);
}
bool PortalIPC::request(const std::string& bytes, std::string& reply, std::string&, int port) {
    assert(port == PORT);
    if (liveBuild.empty() || now < readyAt) return false;
    Reader in(bytes);
    Writer out;
    const auto command = in.u32();
    in.end();
    out.u32(VERSION);
    if (command == PING) {
        out.string("1.1");
        out.u32(71);
    } else {
        assert(command == BUILD_ID);
        if (missedBuildRequests) { --missedBuildRequests; return false; }
        out.string(liveBuild);
    }
    reply = out.bytes;
    return true;
}

int main() {
    char cwd[4096];
    assert(getcwd(cwd, sizeof cwd) && mkdtemp(rootDir) && chdir(rootDir) == 0);
    assert(mkdir("assets", 0700) == 0 && mkdir("assets/worker", 0700) == 0);
    assert(writeFile("assets/worker/build-id.txt", expected));
    const auto legacy = std::string(rootDir) + "/worker-launch-" + previous;
    std::string error;
    assert(recordWorkerLaunch(rootDir, legacy + ".pending", error));
    assert(!portalStartPackagedWorker(error) && launches == 0);
    verified = false;
    assert(!portalStartPackagedWorker(error, true) && launches == 0);
    verified = true;
    exited = false;
    assert(!portalStartPackagedWorker(error, true) && error == "still closing" && launches == 0);
    assert(access((legacy + ".pending").c_str(), F_OK) == 0);
    exited = true;
    missedBuildRequests = 1;
    assert(portalStartPackagedWorker(error, true) && launches == 1 && missedBuildRequests == 0);
    assert(access((legacy + ".recovered").c_str(), F_OK) == 0);
    assert(workerLaunchGuard(rootDir) == WorkerLaunchGuard::Clear);
    assert(portalStartPackagedWorker(error) && launches == 1);
    liveBuild = previous;
    assert(!portalStartPackagedWorker(error) && launches == 1);

    liveBuild.clear();
    respond = false;
    launchResult = 0x80990019u;
    assert(!portalStartPackagedWorker(error) && workerLaunchNeedsRepair(rootDir, expected));
    assert(!portalStartPackagedWorker(error) && launches == 2);
    assert(clearWorkerLaunchRepair(rootDir, expected));
    launchResult = 0x80020003u;
    respond = true;
    readyAt = now + 1000000;
    assert(portalStartPackagedWorker(error) && now >= readyAt && launches == 3);
    assert(workerLaunchGuard(rootDir) == WorkerLaunchGuard::Clear);
    liveBuild.clear();
    respond = false;
    assert(!portalStartPackagedWorker(error) && error.find("0x80020003") != std::string::npos);
    assert(workerLaunchGuard(rootDir) == WorkerLaunchGuard::Blocked);
    assert(!portalStartPackagedWorker(error, true) && launches == 4);

    assert(unlink(workerLaunchRecord(rootDir).c_str()) == 0);
    assert(unlink((legacy + ".recovered").c_str()) == 0);
    assert(unlink("worker-lifecycle.lock") == 0 && unlink("assets/worker/build-id.txt") == 0);
    assert(rmdir("assets/worker") == 0 && rmdir("assets") == 0 && chdir(cwd) == 0);
    assert(rmdir(rootDir) == 0);
    puts("Worker exit checks, verified replacement, delayed readiness, repair and launch guard passed.");
}
