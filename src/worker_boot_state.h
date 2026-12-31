#pragma once
// Boot identity and the start decision for the packaged worker. Pure logic plus small POSIX file helpers, so the
// host suite can compile it. The clocks used (CLOCK_REALTIME, CLOCK_MONOTONIC) are unverified on the console:
// see TESTING.md for the check that confirms them.
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace WorkerBoot {

// Two boots cannot start at the same wall-clock second, so a difference inside this window means the same boot.
// The window absorbs a clock step (NTP or a manual change) of a few seconds.
static const long long kSameBootToleranceSeconds = 30;

enum class StartDecision { Resume, RefuseUntilReboot, Launch };

// `answering` is true when the worker answers PING. A worker that was launched or exited in this boot is never
// launched again in the same boot: a second launch crashed the console.
inline StartDecision decideStart(bool answering, bool launchedThisBoot, bool exitedThisBoot) {
    if (answering) return StartDecision::Resume;
    if (launchedThisBoot || exitedThisBoot) return StartDecision::RefuseUntilReboot;
    return StartDecision::Launch;
}

// Boot time in whole seconds: wall clock minus monotonic uptime.
inline bool currentBootTime(long long& boot, std::string& error) {
    timespec wall{};
    timespec uptime{};
    if (clock_gettime(CLOCK_REALTIME, &wall) != 0 || clock_gettime(CLOCK_MONOTONIC, &uptime) != 0) {
        error = "clock unavailable (errno " + std::to_string(errno) + ")";
        return false;
    }
    boot = static_cast<long long>(wall.tv_sec) - static_cast<long long>(uptime.tv_sec);
    return true;
}

inline bool sameBoot(long long a, long long b) {
    const long long difference = a > b ? a - b : b - a;
    return difference <= kSameBootToleranceSeconds;
}

inline std::string markerText(long long boot) { return "boot=" + std::to_string(boot) + "\n"; }

inline bool parseMarker(const std::string& text, long long& boot) {
    if (text.compare(0, 5, "boot=") != 0) return false;
    const char* digits = text.c_str() + 5;
    char* end = nullptr;
    errno = 0;
    const long long value = std::strtoll(digits, &end, 10);
    if (errno != 0 || end == digits || (*end != '\n' && *end != '\0')) return false;
    boot = value;
    return true;
}

// Reads a marker file. Returns false when it is missing or does not parse.
inline bool readMarker(const std::string& path, long long& boot) {
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return false;
    char buffer[64];
    const ssize_t count = read(fd, buffer, sizeof buffer - 1);
    close(fd);
    if (count <= 0) return false;
    buffer[count] = '\0';
    return parseMarker(buffer, boot);
}

// Writes a marker and syncs it to disk before returning, so the record survives a crash right after.
inline bool writeMarker(const std::string& path, long long boot, std::string& error) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
    if (fd < 0) {
        error = "open failed (errno " + std::to_string(errno) + ")";
        return false;
    }
    const std::string text = markerText(boot);
    const ssize_t written = write(fd, text.data(), text.size());
    int failure = written == static_cast<ssize_t>(text.size()) ? 0 : errno;
    if (!failure && fsync(fd) != 0) failure = errno;
    if (close(fd) != 0 && !failure) failure = errno;
    if (failure) {
        error = "write failed (errno " + std::to_string(failure) + ")";
        return false;
    }
    return true;
}

}  // namespace WorkerBoot
