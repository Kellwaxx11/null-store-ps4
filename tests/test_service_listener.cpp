// The worker's listener when the system keeps refusing it: it must wait between attempts and never
// hand select() a descriptor its set has no room for.
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

static std::atomic<int> attempts{0};
static int refusal = 0;
static bool highDescriptor = false;

static int testSelect(int, fd_set*, fd_set*, fd_set*, timeval*) { return 1; }
static int testAccept(int, sockaddr*, socklen_t*) {
    ++attempts;
    errno = refusal;
    return -1;
}
static int testSocket(int domain, int type, int protocol) {
    const int made = socket(domain, type, protocol);
    if (!highDescriptor || made < 0) return made;
    const int high = fcntl(made, F_DUPFD, FD_SETSIZE + 1);
    close(made);
    return high;
}
#define select testSelect
#define accept testAccept
#define socket testSocket
#include "../src/service_server.cpp"
#undef select
#undef accept
#undef socket

static bool noPage(const std::string&, std::string&, size_t, const std::string&) { return false; }

int main() {
    char pattern[] = "/tmp/null-store-listener-XXXXXX";
    const std::string root = mkdtemp(pattern);

    // Some of these errors are normal once. Repeated without an end they used to keep a core busy.
    for (const int code : {EMFILE, ECONNABORTED, EINTR}) {
        refusal = code;
        attempts = 0;
        int result = -1;
        std::thread server([&] { result = runPortalService(root, noPage, 0); });
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        serviceQuit = 1;
        server.join();
        assert(result == 0 && attempts > 1 && attempts < 20);
    }

    rlimit files{};
    assert(getrlimit(RLIMIT_NOFILE, &files) == 0);
    if (files.rlim_cur < FD_SETSIZE + 16) {
        files.rlim_cur = FD_SETSIZE + 16;
        assert(setrlimit(RLIMIT_NOFILE, &files) == 0);
    }
    highDescriptor = true;
    assert(runPortalService(root, noPage, 0) == 3);

    assert(system(("rm -rf '" + root + "'").c_str()) == 0);
    std::cout << "Listener pauses and descriptor limit passed.\n";
}
