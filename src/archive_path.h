#pragma once

#include <sys/stat.h>

#include <cstddef>
#include <string>

inline bool safeArchiveEntryPath(const std::string& path, mode_t type, bool hasLink = false)
{
    if (path.empty() || path.size() > 512 || path[0] == '/' || path[0] == '\\' ||
        (path.size() >= 2 && path[1] == ':') || hasLink ||
        (type != S_IFREG && type != S_IFDIR))
        return false;

    size_t componentStart = 0;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i < path.size()) {
            const unsigned char ch = static_cast<unsigned char>(path[i]);
            if (ch < 32 || ch == 127 || ch == '\\') return false;
        }
        if (i != path.size() && path[i] != '/') continue;

        const std::string component = path.substr(componentStart, i - componentStart);
        const bool trailingDirectorySlash = i == path.size() && i > 0 && path[i - 1] == '/' && type == S_IFDIR;
        if (trailingDirectorySlash) break;
        if (component.empty() || component == "." || component == "..") return false;
        componentStart = i + 1;
    }
    return true;
}
