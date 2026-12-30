#pragma once

#include <cerrno>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

// Deletes worker-launch-*.pending records in `root`, except `keep` (a full path, or empty).
// A record only blocks starting the worker build it names, so stale ones are safe to remove.
inline void removeWorkerLaunchRecords(const std::string& root, const std::string& keep) {
    DIR* dir = opendir(root.c_str());
    if (!dir) return;
    const std::string prefix = "worker-launch-";
    const std::string suffix = ".pending";
    while (const dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name.size() <= prefix.size() + suffix.size()) continue;
        if (name.compare(0, prefix.size(), prefix) != 0) continue;
        if (name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
        const std::string path = root + "/" + name;
        if (!keep.empty() && path == keep) continue;
        unlink(path.c_str());
    }
    closedir(dir);
}

// A start record older than `maxAge` seconds belongs to a start that has already ended
// (the worker never answered), so it no longer blocks a new attempt.
inline bool workerLaunchRecordStale(const std::string& path, time_t maxAge, time_t now) {
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) return false;
    return now - info.st_mtime >= maxAge;
}

inline bool recordWorkerLaunch(const std::string& root, const std::string& path, std::string& error) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd < 0) {
        error = errno == EEXIST ?
            "This worker's previous start failed or was interrupted. Keep NULL_store open to download." :
            "Could not save the worker start record (errno " + std::to_string(errno) + ").";
        return false;
    }
    int syncError = fsync(fd) == 0 ? 0 : errno;
    if (close(fd) != 0 && !syncError) syncError = errno;
    const int dir = open(root.c_str(), O_RDONLY | O_DIRECTORY);
    if (dir < 0 && !syncError) syncError = errno;
    if (dir >= 0) {
        if (fsync(dir) != 0 && !syncError) syncError = errno;
        close(dir);
    }
    if (!syncError) return true;
    unlink(path.c_str());
    error = "Could not sync the worker start record (errno " + std::to_string(syncError) + ").";
    return false;
}
