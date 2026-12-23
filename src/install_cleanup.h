#pragma once

#include "download_paths.h"
#include "path_info.h"

#include <cctype>
#include <sys/stat.h>

inline bool validInstallCleanupPath(const std::string& root, int jobId, const std::string& jobDir,
                                   const std::string& packagePath)
{
    if (jobId <= 0 || !validDownloadDir(root, jobId, jobDir) ||
        !pathInsideDownloadDir(root, jobId, jobDir, packagePath) ||
        !downloadDirectoryChain(jobDir)) {
        errno = EINVAL;
        return false;
    }
    const size_t slash = packagePath.find_last_of('/');
    if (slash == std::string::npos ||
        !downloadDirectoryChain(packagePath.substr(0, slash))) {
        errno = EINVAL;
        return false;
    }
    std::string name = packagePath.substr(slash + 1);
    for (char& c : name) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (name.size() < 4 || name.compare(name.size() - 4, 4, ".pkg") != 0) {
        errno = EINVAL;
        return false;
    }
    struct stat info = {};
    if (portalPathInfo(packagePath.c_str(), &info) != 0) return false;
    if (!S_ISREG(info.st_mode)) {
        errno = EINVAL;
        return false;
    }
    return true;
}
