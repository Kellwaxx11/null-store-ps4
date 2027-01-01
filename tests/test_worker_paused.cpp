// The store's "Worker paused" record (src/worker_paused_state.h) and how ServiceClient reads it at start.
// A Pause record counts only in the boot that wrote it. Pure logic, temporary files, and the host ServiceClient;
// the console is not involved.
#include "worker_paused_state.h"
#include "service_client.h"
// assert() carries side effects in these tests: keep it live even when a build defines NDEBUG.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using WorkerBoot::BootReadings;

// Readings for a given moment: wall clock, uptime, and the process age, in seconds.
static BootReadings readingsAt(long long wall, long long uptime) {
    return WorkerBoot::bootFromReadings(wall, uptime, uptime, 100);
}

static bool exists(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0;
}

static bool writeText(const std::string& path, const std::string& text) {
    FILE* file = fopen(path.c_str(), "wb");
    if (!file) return false;
    const bool ok = fwrite(text.data(), 1, text.size(), file) == text.size();
    return fclose(file) == 0 && ok;
}

int main() {
    // The boot that wrote the record: uptime 500 s at wall 1000 s.
    const std::string writtenRecord = WorkerBoot::markerText(readingsAt(1000, 500));

    // Same boot, 60 s later with both clocks moving together: paused.
    assert(WorkerPausedState::pausedInThisBoot(true, writtenRecord, readingsAt(1060, 560)));

    // The reported case: a pause record from an earlier boot, with the uptime now below the record's uptime.
    // Must read as running, not paused.
    const std::string earlierBoot = WorkerBoot::markerText(readingsAt(1000, 9000));
    assert(!WorkerPausedState::pausedInThisBoot(true, earlierBoot, readingsAt(1100, 160)));

    // Uptime went down after a restart, even when the wall clock moved on a lot.
    assert(!WorkerPausedState::pausedInThisBoot(true, writtenRecord, readingsAt(9000, 40)));

    // Wall clock and uptime disagree by more than the tolerance: not paused (the launch gate fails closed;
    // the menu does not show a pause it cannot place).
    assert(!WorkerPausedState::pausedInThisBoot(true, writtenRecord, readingsAt(1000 + 500, 560)));

    // Untrusted clock (uptime not positive): not paused.
    assert(!WorkerPausedState::pausedInThisBoot(true, writtenRecord, readingsAt(1060, 0)));

    // The older text "paused" and a marker without an uptime field are not paused.
    assert(!WorkerPausedState::pausedInThisBoot(true, "paused\n", readingsAt(1060, 560)));
    assert(!WorkerPausedState::pausedInThisBoot(true, "boot=500\n", readingsAt(1060, 560)));

    // No file: not paused.
    assert(!WorkerPausedState::pausedInThisBoot(false, "", readingsAt(1060, 560)));

    // ServiceClient at start, in a temporary data root (host clocks).
    char pattern[] = "/tmp/null-store-paused-XXXXXX";
    const char* root = mkdtemp(pattern);
    assert(root);
    const std::string base = root;
    const std::string record = base + "/worker-paused.txt";

    // A record from an earlier boot: the client reads running and removes the file.
    assert(writeText(record, WorkerBoot::markerText(readingsAt(1000, 9999999999LL))));
    {
        ServiceClient client(base);
        assert(!client.workerPaused());
    }
    assert(!exists(record));

    // The old "paused" text from a build before this record: read as running, file removed.
    assert(writeText(record, "paused\n"));
    {
        ServiceClient client(base);
        assert(!client.workerPaused());
    }
    assert(!exists(record));

    // A record written in this boot (host clocks now): read as paused, and the file is kept.
    BootReadings now;
    std::string error;
    assert(WorkerBoot::readBootClocks(0, now, error));
    assert(WorkerPausedState::remember(base, now, error));
    {
        ServiceClient client(base);
        assert(client.workerPaused());
    }
    assert(exists(record));

    // Cleared on demand, as after Start, Resume or Exit.
    WorkerPausedState::clear(base);
    assert(!exists(record));
    {
        ServiceClient client(base);
        assert(!client.workerPaused());
    }

    unlink(record.c_str());
    rmdir(base.c_str());
    std::puts("worker paused record tests passed");
    return 0;
}
