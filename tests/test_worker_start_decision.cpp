// Start decision and boot identity for the packaged worker (src/worker_boot_state.h).
// Host-only logic: the PS4 clocks are checked on the console, not here. Clock readings are simulated.
#include "worker_boot_state.h"
// assert() carries side effects in these tests: keep it live even when a build defines NDEBUG.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace WorkerBoot;

namespace {

// A reading taken at `wall` seconds, `uptime` seconds after boot, in a process that is `age` seconds old.
BootReadings reading(long long wall, long long uptime, long long age) {
    return bootFromReadings(wall, uptime, uptime, age);
}

// The marker written by the same boot a little earlier.
Marker markerFrom(const BootReadings& writer) {
    Marker marker;
    marker.boot = writer.boot;
    marker.uptime = writer.uptime;
    marker.wall = writer.wall;
    return marker;
}

}  // namespace

static void decisionTable() {
    // Answering: always resume, whatever the boot records say.
    for (int launched = 0; launched < 2; launched++)
        for (int exited = 0; exited < 2; exited++)
            assert(decideStart(true, launched, exited) == StartDecision::Resume);
    // Not answering, nothing recorded in this boot: the first launch.
    assert(decideStart(false, false, false) == StartDecision::Launch);
    // Not answering after a launch or an exit in this boot: refused until the PS4 restarts.
    assert(decideStart(false, true, false) == StartDecision::RefuseUntilReboot);
    assert(decideStart(false, false, true) == StartDecision::RefuseUntilReboot);
    assert(decideStart(false, true, true) == StartDecision::RefuseUntilReboot);
}

static void sameBootWindow() {
    const long long boot = 1798729000;
    assert(sameBoot(boot, boot));
    assert(sameBoot(boot, boot + kSameBootToleranceSeconds));
    assert(sameBoot(boot + kSameBootToleranceSeconds, boot));
    assert(!sameBoot(boot, boot + kSameBootToleranceSeconds + 1));
    assert(!sameBoot(boot + kSameBootToleranceSeconds + 1, boot));
    // A later boot (a reboot takes minutes at least) is a different boot.
    assert(!sameBoot(boot, boot + 3600));
}

static void markerParsing() {
    Marker marker;
    // Full record, one field per line.
    assert(parseMarker("boot=1798729000\nuptime=500\nwall=1798729500\n", marker));
    assert(marker.boot == 1798729000 && marker.uptime == 500 && marker.wall == 1798729500);
    // Older build: boot only. The uptime is unknown (-1).
    assert(parseMarker("boot=1798729000\n", marker) && marker.boot == 1798729000 && marker.uptime == -1);
    assert(parseMarker("boot=1798729000", marker) && marker.boot == 1798729000);
    assert(!parseMarker("", marker));
    assert(!parseMarker("boot=", marker));
    assert(!parseMarker("boot=12x\n", marker));
    assert(!parseMarker("launch=1798729000\n", marker));
    assert(!parseMarker("uptime=500\n", marker));                    // no boot line
    assert(!parseMarker("boot=1\nuptime=x\n", marker));
    assert(!parseMarker("boot=1\nsomething=2\n", marker));
    // The text written is the text read back.
    BootReadings written = reading(1798729500, 500, 10);
    assert(markerText(written) == "boot=1798729000\nuptime=500\nwall=1798729500\n");
}

static void markerFiles() {
    char dir[] = "/tmp/nsw-decision-XXXXXX";
    assert(mkdtemp(dir) != nullptr);
    const std::string path = std::string(dir) + "/worker-boot-launch.txt";
    std::string error;
    Marker marker;
    assert(!readMarker(path, marker));                                 // missing: no record
    assert(writeMarker(path, reading(1798729500, 500, 10), error));    // written and synced
    assert(readMarker(path, marker) && marker.boot == 1798729000 && marker.uptime == 500);
    assert(writeMarker(path, reading(1798800000, 1200, 10), error));   // overwritten, not appended
    assert(readMarker(path, marker) && marker.uptime == 1200);
    FILE* bad = fopen(path.c_str(), "w");                              // unreadable content: no record
    assert(bad);
    fputs("garbage\n", bad);
    fclose(bad);
    assert(!readMarker(path, marker));
    unlink(path.c_str());
    rmdir(dir);
}

static void clocksAreRead() {
    // The real clocks must read without error; the values are only checked for plausibility here.
    BootReadings now;
    std::string error;
    assert(readBootClocks(0, now, error));
    assert(now.wall > 0);
    assert(now.uptime >= 0 && now.monotonic >= 0);
}

static void sanityRule() {
    // Uptime counts time since boot, so it cannot be below the process age (a small slack allows rounding).
    assert(bootFromReadings(1000, 500, 500, 300).trusted);
    assert(bootFromReadings(1000, 302, 302, 300).trusted);
    assert(bootFromReadings(1000, 298, 298, 300).trusted);             // within the 2 s slack
    // Wrong clock: a CPU-time clock stays far below the wall time a process has existed.
    assert(!bootFromReadings(1000, 9, 9, 140).trusted);
    assert(!bootFromReadings(1000, 0, 0, 0).trusted);                   // uptime must be positive
}

static void wallClockStep() {
    // Marker written 150 s into a boot.
    const BootReadings writer = reading(1798729500, 500, 100);
    const Marker marker = markerFrom(writer);
    // Same boot, 150 s later, clock unchanged: this boot.
    assert(markerState(true, marker, reading(1798729650, 650, 250)) == MarkerState::ThisBoot);
    // The wall clock steps forward by 145 s while the uptime keeps counting: the boot estimate moves, so the
    // marker is read as an earlier boot. This is the residual risk noted in TESTING.md.
    assert(markerState(true, marker, reading(1798729650 + 145, 650, 250)) == MarkerState::EarlierBoot);
    // A step inside the 30 s window is absorbed.
    assert(markerState(true, marker, reading(1798729650 + 25, 650, 250)) == MarkerState::ThisBoot);
    // The step is backward too.
    assert(markerState(true, marker, reading(1798729650 - 145, 650, 250)) == MarkerState::EarlierBoot);
}

static void wrongClock() {
    const BootReadings writer = reading(1798729500, 500, 100);
    const Marker marker = markerFrom(writer);
    // A CPU-time clock reads far below the process age: the marker cannot be placed, so it fails closed.
    const BootReadings wrong = reading(1798729800, 40, 300);
    assert(!wrong.trusted);
    assert(markerState(true, marker, wrong) == MarkerState::Untrusted);
    // Fail closed: with a marker the launch is refused.
    assert(decideStart(false, markerState(true, marker, wrong) != MarkerState::Missing, false) ==
           StartDecision::RefuseUntilReboot);
    // No marker: nothing to fail closed on, so the first launch goes ahead.
    assert(markerState(false, marker, wrong) == MarkerState::Missing);
    assert(decideStart(false, false, false) == StartDecision::Launch);
}

static void rebootScenario() {
    // The marker is written 500 s into the first boot.
    const BootReadings writer = reading(1798729500, 500, 100);
    const Marker marker = markerFrom(writer);
    // A reboot: the uptime restarts, so the new uptime (50 s) is below the marker's uptime (500 s).
    const BootReadings afterReboot = reading(1798729500 + 86400, 50, 40);
    assert(afterReboot.trusted);
    assert(markerState(true, marker, afterReboot) == MarkerState::EarlierBoot);
    assert(decideStart(false, false, false) == StartDecision::Launch);
    // The refusal does not persist across the reboot, even when the new uptime climbs past the old one.
    const BootReadings later = reading(1798729500 + 86400 + 900, 600, 500);
    assert(later.trusted);
    assert(markerState(true, marker, later) == MarkerState::EarlierBoot);
}

static void oldFormatMarker() {
    // An older build wrote the boot time alone (uptime -1). It is compared by boot time only.
    Marker old;
    old.boot = 1798729000;
    old.uptime = -1;
    assert(markerState(true, old, reading(1798729650, 650, 250)) == MarkerState::ThisBoot);
    assert(markerState(true, old, reading(1798800000, 100, 50)) == MarkerState::EarlierBoot);
}

int main() {
    decisionTable();
    sameBootWindow();
    markerParsing();
    markerFiles();
    clocksAreRead();
    sanityRule();
    wallClockStep();
    wrongClock();
    rebootScenario();
    oldFormatMarker();
    std::puts("test_worker_start_decision: all checks passed");
    return 0;
}
