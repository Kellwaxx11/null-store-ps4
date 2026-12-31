#pragma once
// Boot identity and the start decision for the packaged worker. Pure logic plus small POSIX file helpers, so the
// host suite can compile it. The PS4 clock ids were checked against FreeBSD (sys/sys/time.h, releng/9.0):
// CLOCK_MONOTONIC = 4, CLOCK_UPTIME = 5. The SDK headers do not declare them; the console log line
// "boot clocks:" shows the raw values, and TESTING.md says what to look for.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <string>
#include <unistd.h>

namespace WorkerBoot {

// Two readings of (wall - uptime) inside this window are the same boot. The window absorbs a clock step of a few
// seconds. A larger wall-clock step is treated as a different boot (see TESTING.md).
static const long long kSameBootToleranceSeconds = 30;
// Whole-second rounding allowance for the sanity checks below.
static const long long kClockSlackSeconds = 2;
// FreeBSD clock ids. Clock 5 is the boot identity source; clock 4 is logged for comparison on the console.
static const int kClockMonotonicId = 4;
static const int kClockUptimeId = 5;

enum class StartDecision { Resume, RefuseUntilReboot, Launch };

// `answering` is true when the worker answers PING. A worker that was launched or exited in this boot is never
// launched again in the same boot: a second launch crashed the console.
inline StartDecision decideStart(bool answering, bool launchedThisBoot, bool exitedThisBoot) {
    if (answering) return StartDecision::Resume;
    if (launchedThisBoot || exitedThisBoot) return StartDecision::RefuseUntilReboot;
    return StartDecision::Launch;
}

// One set of readings and what they imply.
struct BootReadings {
    long long wall = 0;        // CLOCK_REALTIME, seconds
    long long uptime = 0;      // clock 5, seconds
    long long monotonic = 0;   // clock 4, seconds (logged only)
    long long processAge = 0;  // seconds since this process started
    long long boot = 0;        // wall - uptime
    bool trusted = false;      // uptime is positive and not below the process age: it counts time since boot
};

// Builds the readings from raw values. Host tests feed simulated values through here.
inline BootReadings bootFromReadings(long long wall, long long uptime, long long monotonic, long long processAge) {
    BootReadings r;
    r.wall = wall;
    r.uptime = uptime;
    r.monotonic = monotonic;
    r.processAge = processAge;
    r.boot = wall - uptime;
    // Uptime counts time since boot, so it cannot be smaller than the age of this process. CPU time can be.
    r.trusted = uptime > 0 && uptime + kClockSlackSeconds >= processAge;
    return r;
}

// Reads the clocks. The process age is supplied by the caller (sceKernelGetProcessTime on the PS4).
inline bool readBootClocks(long long processAge, BootReadings& out, std::string& error) {
    timespec wall{};
    timespec uptime{};
    timespec monotonic{};
    if (clock_gettime(CLOCK_REALTIME, &wall) != 0 ||
        clock_gettime(static_cast<clockid_t>(kClockUptimeId), &uptime) != 0 ||
        clock_gettime(static_cast<clockid_t>(kClockMonotonicId), &monotonic) != 0) {
        error = "clock unavailable (errno " + std::to_string(errno) + ")";
        return false;
    }
    out = bootFromReadings(wall.tv_sec, uptime.tv_sec, monotonic.tv_sec, processAge);
    return true;
}

inline std::string describeBootReadings(const BootReadings& r) {
    char text[256];
    snprintf(text, sizeof text, "wall=%lld uptime5=%lld monotonic4=%lld process_age=%lld boot=%lld trusted=%d",
             r.wall, r.uptime, r.monotonic, r.processAge, r.boot, r.trusted ? 1 : 0);
    return text;
}

inline bool sameBoot(long long a, long long b) {
    const long long difference = a > b ? a - b : b - a;
    return difference <= kSameBootToleranceSeconds;
}

// A marker records the boot time, and the uptime and wall time at the moment it was written.
struct Marker {
    long long boot = 0;
    long long uptime = -1;  // -1: written by an older build, which did not record it
    long long wall = 0;
};

inline std::string markerText(const BootReadings& r) {
    return "boot=" + std::to_string(r.boot) + "\nuptime=" + std::to_string(r.uptime) +
           "\nwall=" + std::to_string(r.wall) + "\n";
}

inline bool parseNumber(const char* digits, long long& value) {
    char* end = nullptr;
    errno = 0;
    const long long parsed = std::strtoll(digits, &end, 10);
    if (errno != 0 || end == digits || (*end != '\n' && *end != '\0')) return false;
    value = parsed;
    return true;
}

// Accepts "boot=N" alone (older build) or "boot=N", "uptime=N", "wall=N" one per line.
inline bool parseMarker(const std::string& text, Marker& marker) {
    if (text.compare(0, 5, "boot=") != 0) return false;
    Marker parsed;
    bool haveBoot = false;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        if (line.empty()) continue;
        if (line.compare(0, 5, "boot=") == 0) {
            if (!parseNumber(line.c_str() + 5, parsed.boot)) return false;
            haveBoot = true;
        } else if (line.compare(0, 7, "uptime=") == 0) {
            if (!parseNumber(line.c_str() + 7, parsed.uptime)) return false;
        } else if (line.compare(0, 5, "wall=") == 0) {
            if (!parseNumber(line.c_str() + 5, parsed.wall)) return false;
        } else {
            return false;
        }
    }
    if (!haveBoot) return false;
    marker = parsed;
    return true;
}

// Reads a marker file. Returns false when it is missing or does not parse.
inline bool readMarker(const std::string& path, Marker& marker) {
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return false;
    char buffer[256];
    const ssize_t count = read(fd, buffer, sizeof buffer - 1);
    close(fd);
    if (count <= 0) return false;
    buffer[count] = '\0';
    return parseMarker(buffer, marker);
}

// Writes a marker and syncs it to disk before returning, so the record survives a crash right after.
inline bool writeMarker(const std::string& path, const BootReadings& readings, std::string& error) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
    if (fd < 0) {
        error = "open failed (errno " + std::to_string(errno) + ")";
        return false;
    }
    const std::string text = markerText(readings);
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

enum class MarkerState { Missing, ThisBoot, EarlierBoot, Untrusted };

// The decision for one marker, with the numbers behind it. The deltas are since the marker was written.
struct MarkerCheck {
    MarkerState state = MarkerState::Missing;
    long long wallDelta = 0;
    long long uptimeDelta = 0;
    // The wall clock and the uptime moved apart by more than the tolerance: a wall-clock step or a reboot
    // that the uptime cannot show. The marker counts as this boot (fail closed).
    bool disagrees = false;
};

// Whether a marker belongs to the current boot.
//  - No marker: Missing. An untrusted clock with a marker: Untrusted (the caller fails closed).
//  - Uptime went down since the marker: the PS4 restarted, so the marker is from an earlier boot.
//  - Otherwise: this boot. When the wall-clock delta and the uptime delta differ by more than the tolerance,
//    the marker still counts as this boot, and `disagrees` says so.
// Markers written by older builds carry no uptime; those are compared by boot time alone.
inline MarkerCheck checkMarker(bool present, const Marker& marker, const BootReadings& now) {
    MarkerCheck check;
    if (!present) return check;
    if (!now.trusted) {
        check.state = MarkerState::Untrusted;
        return check;
    }
    if (marker.uptime < 0) {
        check.state = sameBoot(marker.boot, now.boot) ? MarkerState::ThisBoot : MarkerState::EarlierBoot;
        return check;
    }
    check.wallDelta = now.wall - marker.wall;
    check.uptimeDelta = now.uptime - marker.uptime;
    if (check.uptimeDelta < -kClockSlackSeconds) {
        check.state = MarkerState::EarlierBoot;
        return check;
    }
    const long long gap = check.wallDelta > check.uptimeDelta ? check.wallDelta - check.uptimeDelta
                                                              : check.uptimeDelta - check.wallDelta;
    check.disagrees = gap > kSameBootToleranceSeconds;
    check.state = MarkerState::ThisBoot;
    return check;
}

inline MarkerState markerState(bool present, const Marker& marker, const BootReadings& now) {
    return checkMarker(present, marker, now).state;
}

inline const char* markerStateName(MarkerState state) {
    switch (state) {
        case MarkerState::Missing: return "none";
        case MarkerState::ThisBoot: return "this boot";
        case MarkerState::EarlierBoot: return "earlier boot";
        case MarkerState::Untrusted: return "untrusted clock";
    }
    return "unknown";
}

}  // namespace WorkerBoot
