// Start decision and boot markers for the packaged worker (src/worker_boot_state.h).
// Host-only logic: the PS4 clocks are checked on the console, not here.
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
    long long value = 0;
    assert(parseMarker("boot=1798729000\n", value) && value == 1798729000);
    assert(parseMarker("boot=1798729000", value) && value == 1798729000);
    assert(!parseMarker("", value));
    assert(!parseMarker("boot=", value));
    assert(!parseMarker("boot=12x\n", value));
    assert(!parseMarker("launch=1798729000\n", value));
    assert(markerText(1798729000) == "boot=1798729000\n");
}

static void markerFiles() {
    char dir[] = "/tmp/nsw-decision-XXXXXX";
    assert(mkdtemp(dir) != nullptr);
    const std::string path = std::string(dir) + "/worker-boot-launch.txt";
    std::string error;
    long long value = 0;
    assert(!readMarker(path, value));                     // missing: no record
    assert(writeMarker(path, 1798729000, error));         // written and synced
    assert(readMarker(path, value) && value == 1798729000);
    assert(writeMarker(path, 1798800000, error));         // overwritten, not appended
    assert(readMarker(path, value) && value == 1798800000);
    FILE* bad = fopen(path.c_str(), "w");                 // unreadable content: no record
    assert(bad);
    fputs("garbage\n", bad);
    fclose(bad);
    assert(!readMarker(path, value));
    unlink(path.c_str());
    rmdir(dir);
}

static void bootTimeFromClocks() {
    // Two reads in the same boot agree; a boot time is never zero or negative.
    long long first = 0, second = 0;
    std::string error;
    assert(currentBootTime(first, error));
    assert(currentBootTime(second, error));
    assert(first > 0 && sameBoot(first, second));
}

static void rebootScenario() {
    // The record written before the call blocks a second launch in the same boot only.
    char dir[] = "/tmp/nsw-reboot-XXXXXX";
    assert(mkdtemp(dir) != nullptr);
    const std::string launch = std::string(dir) + "/worker-boot-launch.txt";
    std::string error;
    const long long bootA = 1798729000;
    assert(writeMarker(launch, bootA, error));
    long long recorded = 0;
    assert(readMarker(launch, recorded));
    const bool sameBootA = sameBoot(recorded, bootA);
    assert(decideStart(false, sameBootA, false) == StartDecision::RefuseUntilReboot);
    const long long bootB = bootA + 86400;                // after a reboot the boot time moves
    assert(decideStart(false, sameBoot(recorded, bootB), false) == StartDecision::Launch);
    unlink(launch.c_str());
    rmdir(dir);
}

int main() {
    decisionTable();
    sameBootWindow();
    markerParsing();
    markerFiles();
    bootTimeFromClocks();
    rebootScenario();
    std::puts("test_worker_start_decision: all checks passed");
    return 0;
}
