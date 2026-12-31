// Exercise the PS4 socket adapter on host descriptors. The packaged BG worker
// can use SO_NBIO even when fcntl fails with EACCES before connecting.
#include <cassert>
#include <cerrno>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "net_compat.h"
#include "net/Socket.h"
#include "net/SocketErrors.h"

namespace {
enum class Mode { Native, Flags, Ioctl, Denied };
Mode mode;
std::string calls;

int enable(int fd)
{
    const int flags = fcntl(fd, F_GETFL, 0);
    assert(flags >= 0);
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int mockSet(int fd, int level, int opt, const void* value, socklen_t len)
{
    calls += 'N';
    assert(level == SOL_SOCKET && opt == 0x1200);
    assert(len == sizeof(int) && *static_cast<const int*>(value) == 1);
    if (mode == Mode::Native) return enable(fd);
    errno = ENOPROTOOPT;
    return -1;
}

int mockFlags(int fd, int cmd, int flags)
{
    assert(cmd == F_GETFL || cmd == F_SETFL);
    calls += cmd == F_GETFL ? 'G' : 'S';
    if (mode == Mode::Flags) return fcntl(fd, cmd, flags);
    errno = EACCES;
    return -1;
}

int mockIoctl(int fd, unsigned long op, int* value)
{
    calls += 'I';
    assert(op == FIONBIO && *value == 1);
    if (mode == Mode::Ioctl) return enable(fd);
    errno = EINVAL;
    return -1;
}
} // namespace

#define setsockopt mockSet
#define fcntl mockFlags
#define ioctl mockIoctl
#include "../third_party/net/Socket.cpp"
#undef ioctl
#undef fcntl
#undef setsockopt

int main()
{
    using namespace dusk::net;
    for (int code : {4, 35, 36, 37}) assert(socketerrors::connecting(code));
    assert(!socketerrors::connecting(13));

    std::string error;
    for (auto method : {Mode::Native, Mode::Flags, Mode::Ioctl}) {
        mode = method;
        calls.clear();
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        assert(fd >= 0);
        assert(setNonBlocking(fd, error) && error.empty());
        const int flags = fcntl(fd, F_GETFL, 0);
        assert(flags >= 0 && (flags & O_NONBLOCK));
        assert(calls == (mode == Mode::Native ? "N" : mode == Mode::Flags ? "NGS" : "NGI"));
        close(fd);
    }

    // Both HTTPS and DNS must stop before connect if no method works.
    mode = Mode::Denied;
    calls.clear();
    TcpSocket sock;
    assert(!sock.connect(htonl(INADDR_LOOPBACK), 443, 100, {}, error));
    assert(calls == "NGI");
    assert(error.find("SO_NBIO failed") != std::string::npos);
    assert(error.find("fcntl(O_NONBLOCK) failed (errno 13)") != std::string::npos);
    assert(error.find("FIONBIO failed") != std::string::npos);
    std::vector<uint8_t> reply;
    std::string udpError;
    calls.clear();
    assert(!udpExchange(htonl(INADDR_LOOPBACK), 53, {1}, 100, {}, reply, udpError));
    assert(calls == "NGI" && udpError == error);
}
