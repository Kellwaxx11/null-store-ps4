#pragma once

#include "catalog.h"

// The method a download was started with: 0 direct torrent, 1 to 5 a Debrid service, -1 not recorded.
inline int savedDownloadMethod(const std::string& metadataPath)
{
    const auto method = readFile(metadataPath + ".transport");
    if (method.size() == 2 && method[1] == '\n' && method[0] >= '0' && method[0] <= '5')
        return method[0] - '0';
    const auto transfer = readFile(metadataPath + ".debrid");
    if (transfer.size() >= 3 && transfer[0] >= '1' && transfer[0] <= '5' && transfer[1] == '\n')
        return transfer[0] - '0';
    return -1;
}

inline bool savedDebridDownload(const std::string& metadataPath)
{
    return savedDownloadMethod(metadataPath) > 0;
}

inline bool readDebridReceipt(const std::string& metadataPath, std::string& hash,
                              std::map<std::string, uint64_t>& files)
{
    const auto receipt = readFile(metadataPath + ".verified");
    if (receipt.size() < 42 || receipt[40] != '\n') return false;
    hash = receipt.substr(0, 40);
    if (hash.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    for (size_t start = 41; start < receipt.size();) {
        const auto end = receipt.find('\n', start);
        const auto tab = receipt.find('\t', start);
        if (end == std::string::npos || tab >= end || tab == start) return false;
        const auto name = receipt.substr(start, tab - start);
        if (name == "." || name == ".." || name.find_first_of("/\\\r") != std::string::npos) return false;
        const auto size = receipt.substr(tab + 1, end - tab - 1);
        if (size.empty() || size.size() > 13 || size.find_first_not_of("0123456789") != std::string::npos)
            return false;
        if (!files.emplace(name, strtoull(size.c_str(), nullptr, 10)).second) return false;
        start = end + 1;
    }
    return !files.empty();
}
