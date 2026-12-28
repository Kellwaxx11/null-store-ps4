// Start records for the packaged download worker: stale ones are removed, the
// record for the build being started is kept when asked.
#include "worker_launch_attempt.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

static void touch(const std::string& path) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT, 0644);
    assert(fd >= 0);
    close(fd);
}

static bool exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

int main() {
    char folder[] = "/tmp/nullstore-launch-records-XXXXXX";
    assert(mkdtemp(folder) != nullptr);
    const std::string root = folder;
    const std::string current = root + "/worker-launch-" + std::string(64, 'a') + ".pending";
    const std::string old = root + "/worker-launch-" + std::string(64, 'b') + ".pending";
    const std::string other = root + "/downloads.tsv";
    const std::string lookalike = root + "/worker-launch-notes.txt";

    // Keeping one record removes the others but leaves unrelated files alone.
    touch(current); touch(old); touch(other); touch(lookalike);
    removeWorkerLaunchRecords(root, current);
    assert(exists(current));
    assert(!exists(old));
    assert(exists(other));
    assert(exists(lookalike));

    // With nothing to keep, every record goes.
    removeWorkerLaunchRecords(root, "");
    assert(!exists(current));
    assert(exists(other));
    assert(exists(lookalike));

    // A missing folder is not an error.
    removeWorkerLaunchRecords(root + "/missing", "");

    unlink(other.c_str());
    unlink(lookalike.c_str());
    rmdir(folder);
    std::puts("Worker start records: stale records removed, the current one kept when asked, unrelated files untouched.");
    return 0;
}
