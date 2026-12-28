#pragma once

#include <sys/stat.h>

#include <cstddef>
#include <cstring>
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

// Archives the install picker lists and the extractor opens. Each suffix is
// length-checked first: comparing from size() - 4 on a 3-character name such
// as "a.b" would throw std::out_of_range and hide every archive in the folder.
inline bool isArchiveFileName(const std::string& name)
{
    std::string lowered = name;
    for (char& ch : lowered)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    const auto endsWith = [&lowered](const char* suffix) {
        const size_t length = std::strlen(suffix);
        return lowered.size() >= length && lowered.compare(lowered.size() - length, length, suffix) == 0;
    };
    return endsWith(".rar") || endsWith(".zip") || endsWith(".7z");
}
