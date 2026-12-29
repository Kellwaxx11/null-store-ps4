#pragma once
// Self-update: reads the newest release of this repository and tells whether
// it is newer than the running build. A release is tagged "build-<number>",
// where the number is the commit count the package was built from, and it
// carries one .pkg asset.
#include "json_min.h"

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
    std::string tag, url, sha256; // sha256: 64 lowercase hex digits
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

// Reads the answer of the GitHub "latest release" endpoint. The package must
// come from this repository's own release downloads and name its SHA-256.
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
    const JValue* assets = root.get("assets");
    if (assets && assets->type == JValue::Array) {
        for (const JValue& asset : assets->items) {
            if (asset.type != JValue::Object) continue;
            const std::string name = asset.str("name");
            if (name.size() < 5 || name.compare(name.size() - 4, 4, ".pkg") != 0) continue;
            const std::string url = asset.str("browser_download_url");
            const std::string prefix = updateAssetPrefix();
            if (url.compare(0, prefix.size(), prefix) != 0 || url.find_first_of(" \t\r\n") != std::string::npos) continue;
            const std::string digest = asset.str("digest");
            if (digest.size() != 71 || digest.compare(0, 7, "sha256:") != 0) continue;
            std::string hex = digest.substr(7);
            bool valid = true;
            for (char& c : hex) {
                if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) valid = false;
            }
            const JValue* size = asset.get("size");
            const double bytes = size && size->type == JValue::Number ? size->number : 0;
            if (!valid || bytes < 1024.0 * 1024.0 || bytes > 1024.0 * 1024.0 * 1024.0) continue;
            release.url = url;
            release.sha256 = hex;
            release.bytes = static_cast<uint64_t>(bytes);
            break;
        }
    }
    if (release.url.empty()) {
        error = "The newest release has no verifiable package.";
        return false;
    }
    out = release;
    return true;
}
