#pragma once

#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <string>
#include <string_view>
#include <vector>

inline std::string workerLaunchRecord(const std::string& root) {
    return root + "/worker-launch.pending";
}

inline bool isWorkerBuildId(std::string_view id) {
    return id.size() == 64 && id.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

inline std::string readWorkerLaunchBuild(const std::string& root) {
    const int fd = open(workerLaunchRecord(root).c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return {};
    char bytes[65];
    size_t used = 0;
    while (used < sizeof bytes) {
        const auto count = read(fd, bytes + used, sizeof bytes - used);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) used = 0;
        if (count <= 0) break;
        used += static_cast<size_t>(count);
    }
    close(fd);
    const std::string_view build(bytes, used);
    return isWorkerBuildId(build) ? std::string(build) : std::string();
}

enum class WorkerLaunchGuard { Clear, Blocked, Unavailable, PreviousBuild };

struct WorkerLaunchHistory {
    WorkerLaunchGuard guard = WorkerLaunchGuard::Clear;
    std::string pendingBuild;
    std::vector<std::string> failedBuilds;
};

inline WorkerLaunchHistory workerLaunchHistory(const std::string& root, std::string_view expected = {}) {
    WorkerLaunchHistory history;
    DIR* dir = opendir(root.c_str());
    if (!dir) {
        history.guard = WorkerLaunchGuard::Unavailable;
        return history;
    }
    constexpr std::string_view prefix = "worker-launch-";
    constexpr std::string_view suffix = ".pending";
    for (;;) {
        errno = 0;
        const auto* entry = readdir(dir);
        if (!entry) {
            if (errno) history.guard = WorkerLaunchGuard::Unavailable;
            break;
        }
        const std::string_view name = entry->d_name;
        std::string_view build;
        if (name == "worker-launch.pending") {
            history.pendingBuild = readWorkerLaunchBuild(root);
            build = history.pendingBuild;
        } else {
            if (name.size() != prefix.size() + 64 + suffix.size() ||
                name.substr(0, prefix.size()) != prefix || name.substr(prefix.size() + 64) != suffix) continue;
            build = name.substr(prefix.size(), 64);
            if (!isWorkerBuildId(build)) continue;
        }
        if (expected.empty() || build.empty() || build == expected) {
            history.guard = WorkerLaunchGuard::Blocked;
            break;
        }
        history.failedBuilds.emplace_back(build);
        history.guard = WorkerLaunchGuard::PreviousBuild;
    }
    closedir(dir);
    return history;
}

inline WorkerLaunchGuard workerLaunchGuard(const std::string& root) {
    return workerLaunchHistory(root).guard;
}

inline bool canLaunchWorker(WorkerLaunchGuard guard, bool replacement, std::string& error) {
    if (guard == WorkerLaunchGuard::Clear || (replacement && guard == WorkerLaunchGuard::PreviousBuild)) return true;
    if (guard == WorkerLaunchGuard::PreviousBuild)
        error = "Open Downloads and press L3 to set up the BG worker.";
    else if (guard == WorkerLaunchGuard::Blocked)
        error = "The last worker start did not finish. Try again, or reinstall the worker from this menu.";
    else
        error = "Could not read the worker start history. Restart the PS4 and try again.";
    return false;
}

inline bool canLaunchWorker(const std::string& root, std::string& error) {
    return canLaunchWorker(workerLaunchGuard(root), false, error);
}

inline std::string workerLaunchRepairRecord(const std::string& root, const std::string& build) {
    return root + "/worker-launch-" + build + ".repair";
}

inline bool workerLaunchNeedsRepair(const std::string& root, const std::string& build) {
    return !build.empty() && access(workerLaunchRepairRecord(root, build).c_str(), F_OK) == 0;
}

inline bool recordWorkerLaunchRejection(const std::string& root, const std::string& build, uint32_t result) {
    // A missing BGFT task is a definite rejection. Other errors and startup
    // timeouts retain the crash guard.
    return result == 0x80990019u && rename(workerLaunchRecord(root).c_str(),
                                           workerLaunchRepairRecord(root, build).c_str()) == 0;
}

inline bool clearWorkerLaunchRepair(const std::string& root, const std::string& build) {
    return unlink(workerLaunchRepairRecord(root, build).c_str()) == 0 || errno == ENOENT;
}

class WorkerLaunchLock {
    int fd = -1;
public:
    WorkerLaunchLock(const std::string& root, std::string& error) {
        fd = open((root + "/worker-lifecycle.lock").c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0) return;
        if (fd >= 0) close(fd);
        fd = -1;
        error = "Another worker operation is in progress or its lock is unavailable.";
    }
    WorkerLaunchLock(const WorkerLaunchLock&) = delete;
    WorkerLaunchLock& operator=(const WorkerLaunchLock&) = delete;
    ~WorkerLaunchLock() { if (fd >= 0) close(fd); }
    explicit operator bool() const { return fd >= 0; }
};

inline bool recordWorkerLaunch(const std::string& root, const std::string& path, std::string& error,
                               std::string_view build = {}) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (fd < 0) {
        error = errno == EEXIST ?
            "The last worker start did not finish. Try again, or reinstall the worker from this menu." :
            "Could not save the worker start record (errno " + std::to_string(errno) + ").";
        return false;
    }
    int syncError = 0;
    while (!build.empty()) {
        const auto count = write(fd, build.data(), build.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            syncError = count == 0 ? EIO : errno;
            break;
        }
        build.remove_prefix(static_cast<size_t>(count));
    }
    if (fsync(fd) != 0 && !syncError) syncError = errno;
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

inline bool beginWorkerLaunch(const std::string& root, const std::string& build,
                              const WorkerLaunchHistory& history, std::string& error) {
    const auto pending = workerLaunchRecord(root);
    if (!history.pendingBuild.empty()) {
        const auto previous = root + "/worker-launch-" + history.pendingBuild + ".pending";
        if (rename(pending.c_str(), previous.c_str()) != 0) {
            error = "Could not retain the previous worker launch record.";
            return false;
        }
    }
    return recordWorkerLaunch(root, pending, error, build);
}

inline bool finishWorkerLaunch(const std::string& root, const WorkerLaunchHistory& history) {
    for (const auto& build : history.failedBuilds) {
        const auto previous = root + "/worker-launch-" + build;
        if (rename((previous + ".pending").c_str(), (previous + ".recovered").c_str()) != 0 && errno != ENOENT)
            return false;
    }
    return unlink(workerLaunchRecord(root).c_str()) == 0;
}
