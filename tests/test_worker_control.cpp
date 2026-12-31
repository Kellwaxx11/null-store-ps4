// Host test of the worker's control commands against a real service loop (runPortalService over TCP):
// WORKER_PAUSE keeps the process answering, WORKER_RESUME answers too, WORKER_EXIT replies and then ends the
// loop, releases the queue lock and writes the exit marker. The legacy STOP command still ends the loop.
#include "service_server.h"
#include "service_protocol.h"
#include "worker_boot_state.h"
#include <atomic>
// assert() carries side effects in these tests: keep it live even when a build defines NDEBUG.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

bool noFetch(const std::string&, std::string&, size_t, const std::string&) { return false; }

struct Server {
    std::string root;
    int port = 0;
    std::atomic<bool> done{false};
    std::atomic<int> result{-1};
    pthread_t thread{};
};

void* serve(void* pointer) {
    auto* server = static_cast<Server*>(pointer);
    server->result = runPortalService(server->root, noFetch, server->port);
    server->done = true;
    return nullptr;
}

bool command(int port, PortalIPC::Command cmd) {
    PortalIPC::Writer writer;
    writer.u32(cmd);
    std::string reply, error;
    return PortalIPC::request(writer.bytes, reply, error, port);
}

bool answering(int port) { return command(port, PortalIPC::PING); }

bool waitFor(int port, bool wanted, int tenthsOfSeconds) {
    for (int i = 0; i < tenthsOfSeconds; i++) {
        if (answering(port) == wanted) return true;
        usleep(100000);
    }
    return answering(port) == wanted;
}

std::string makeRoot() {
    char dir[] = "/tmp/nsw-control-XXXXXX";
    assert(mkdtemp(dir) != nullptr);
    return dir;
}

// Starts the loop, waits until it answers, and returns the thread state.
void start(Server& server) {
    assert(pthread_create(&server.thread, nullptr, serve, &server) == 0);
    assert(waitFor(server.port, true, 50));
}

// Waits for the loop to end (it ends within about a second of the exit command).
bool finished(Server& server) {
    for (int i = 0; i < 100 && !server.done; i++) usleep(100000);
    if (!server.done) return false;
    pthread_join(server.thread, nullptr);
    return true;
}

bool queueLockFree(const std::string& root) {
    const int fd = open((root + "/queue-owner.lock").c_str(), O_RDWR);
    if (fd < 0) return false;
    const bool free = flock(fd, LOCK_EX | LOCK_NB) == 0;
    if (free) flock(fd, LOCK_UN);
    close(fd);
    return free;
}

void pauseResumeExit() {
    Server server;
    server.root = makeRoot();
    server.port = 17951;
    start(server);

    // PAUSE: the reply arrives, and the process still answers afterwards (listener and heartbeat kept).
    assert(command(server.port, PortalIPC::WORKER_PAUSE));
    assert(waitFor(server.port, true, 20));
    assert(!server.done);

    // A second PAUSE is accepted too; the worker stays up.
    assert(command(server.port, PortalIPC::WORKER_PAUSE));
    assert(answering(server.port));

    // RESUME: accepted, and the worker still answers.
    assert(command(server.port, PortalIPC::WORKER_RESUME));
    assert(answering(server.port));
    assert(!server.done);

    // EXIT: the reply arrives first; then the loop ends and returns 0.
    assert(command(server.port, PortalIPC::WORKER_EXIT));
    assert(finished(server));
    assert(server.result == 0);
    assert(!answering(server.port));                      // the listener is closed
    assert(queueLockFree(server.root));                   // the queue lock is released

    // The exit marker holds the current boot time.
    WorkerBoot::Marker recorded;
    WorkerBoot::BootReadings now;
    std::string error;
    assert(WorkerBoot::readMarker(server.root + "/worker-boot-exit.txt", recorded));
    assert(WorkerBoot::readBootClocks(0, now, error));
    assert(WorkerBoot::sameBoot(recorded.boot, now.boot));
    assert(recorded.uptime >= 0);                         // this build records the uptime at exit
    unlink((server.root + "/worker-boot-exit.txt").c_str());
    unlink((server.root + "/queue-owner.lock").c_str());
    rmdir(server.root.c_str());
    std::puts("  pause, resume and exit: ok");
}

void legacyStopEndsLoop() {
    Server server;
    server.root = makeRoot();
    server.port = 17952;
    start(server);
    // STOP (9) is still sent by the PRTS00001 path; it ends the loop like EXIT.
    assert(command(server.port, PortalIPC::STOP));
    assert(finished(server));
    assert(server.result == 0);
    WorkerBoot::Marker recorded;
    assert(WorkerBoot::readMarker(server.root + "/worker-boot-exit.txt", recorded));
    unlink((server.root + "/worker-boot-exit.txt").c_str());
    unlink((server.root + "/queue-owner.lock").c_str());
    rmdir(server.root.c_str());
    std::puts("  legacy STOP: ok");
}

}  // namespace

int main() {
    pauseResumeExit();
    legacyStopEndsLoop();
    std::puts("test_worker_control: all checks passed");
    return 0;
}
