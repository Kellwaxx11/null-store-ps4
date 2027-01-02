#pragma once
// Self-update: reads the newest release of this repository and tells whether
// it is newer than the running build. A release is tagged "build-<number>",
// where the number is the commit count the package was built from. It carries
// one .pkg asset and SHA256SUMS.txt, which names the package's SHA-256.
#include "json_min.h"

#include <cstdlib>
#include <cstdint>
#include <string>

#ifndef NULLSTORE_BUILD
#define NULLSTORE_BUILD 0 // a build made outside git; any release is newer
#endif

inline const char* updateFeedURL() { return "https://api.github.com/repos/Kellwaxx11/null-store-ps4/releases/latest"; }
inline const char* updateAssetPrefix() { return "https://github.com/Kellwaxx11/null-store-ps4/releases/download/"; }
inline const char* updateContentId() { return "IV0000-NULL00001_00-NULLSTOR00000000"; }

struct UpdateRelease {
    int build = 0;
    std::string tag, url, sumsUrl, name; // name: the package's file name, as SHA256SUMS.txt lists it
    uint64_t bytes = 0;
};

// "build-123" -> 123; anything else -> 0.
inline int updateBuildNumber(const std::string& tag) {
    const std::string prefix = "build-";
    if (tag.compare(0, prefix.size(), prefix) != 0) return 0;
    const std::string digits = tag.substr(prefix.size());
    if (digits.empty() || digits.size() > 7 || digits.find_first_not_of("0123456789") != std::string::npos) return 0;
    return atoi(digits.c_str());
}

// The SHA-256 that SHA256SUMS.txt gives for one file. Each line reads "<64 hex digits>  <name>"
// (sha256sum's text mode, or " *<name>" in binary mode). A name listed twice is refused.
inline bool parseSha256Sums(const std::string& text, const std::string& name, std::string& hex) {
    bool found = false;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() < 67) continue;
        std::string digits = line.substr(0, 64);
        bool valid = true;
        for (char& c : digits) {
            if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) valid = false;
        }
        const std::string rest = line.substr(64);
        if (!valid || !(rest.compare(0, 2, "  ") == 0 || rest.compare(0, 2, " *") == 0)) continue;
        if (rest.substr(2) != name) continue;
        if (found) return false;
        found = true;
        hex = digits;
    }
    return found;
}

// Reads the answer of the GitHub "latest release" endpoint. The package and the checksum
// file must come from this repository's own release downloads.
inline bool parseUpdateRelease(const std::string& json, UpdateRelease& out, std::string& error) {
    JValue root;
    if (!jsonParse(json, root) || root.type != JValue::Object) {
        error = "The update feed sent an unreadable answer.";
        return false;
    }
    UpdateRelease release;
    release.tag = root.str("tag_name");
    release.build = updateBuildNumber(release.tag);
    if (release.build <= 0) {
        error = "The newest release has no build number.";
        return false;
    }
    const std::string prefix = updateAssetPrefix();
    const JValue* assets = root.get("assets");
    if (assets && assets->type == JValue::Array) {
        for (const JValue& asset : assets->items) {
            if (asset.type != JValue::Object) continue;
            const std::string name = asset.str("name");
            const std::string url = asset.str("browser_download_url");
            if (url.compare(0, prefix.size(), prefix) != 0 || url.find_first_of(" \t\r\n") != std::string::npos) continue;
            if (name == "SHA256SUMS.txt") {
                release.sumsUrl = url;
                continue;
            }
            if (name.size() < 5 || name.compare(name.size() - 4, 4, ".pkg") != 0 || !release.url.empty()) continue;
            const JValue* size = asset.get("size");
            const double bytes = size && size->type == JValue::Number ? size->number : 0;
            if (bytes < 1024.0 * 1024.0 || bytes > 1024.0 * 1024.0 * 1024.0) continue;
            release.url = url;
            release.name = name;
            release.bytes = static_cast<uint64_t>(bytes);
        }
    }
    if (release.url.empty()) {
        error = "The newest release has no verifiable package.";
        return false;
    }
    if (release.sumsUrl.empty()) {
        error = "The newest release has no SHA256SUMS.txt.";
        return false;
    }
    out = release;
    return true;
}
