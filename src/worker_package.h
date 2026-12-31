#pragma once

#include "json_lite.h"
#include "catalog.h"
#include "queue_store.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>

#ifdef PORTAL_HOST
inline constexpr char kIncludedWorkerPkg[] = "assets/worker/download-worker.pkg";
#else
inline constexpr char kIncludedWorkerPkg[] = "/app0/assets/worker/download-worker.pkg";
#endif
inline constexpr char kInstalledWorkerPkg[] = "/user/app/NULL00003/app.pkg";
inline constexpr char kInstalledWorkerManifest[] = "/user/app/NULL00003/app.json";

enum class WorkerPackageMatch { Unverified, Different, Current };

// A verified, completed system task can identify the worker even when the
// store cannot read the installed files directly.
inline std::atomic<bool> workerInstallConfirmedThisSession{false};

inline std::string bundledWorkerBuildId() {
#ifdef PORTAL_HOST
    auto build = readFile("assets/worker/build-id.txt");
#else
    auto build = readFile("/app0/assets/worker/build-id.txt");
#endif
    if (build.size() != 64 || build.find_first_not_of("0123456789abcdef") != std::string::npos) return {};
    return build;
}

inline std::string workerInstallReceiptPath(const std::string& root) {
    return root + "/worker-managed-install.txt";
}

inline bool forgetWorkerInstallReceipt(const std::string& root) {
    workerInstallConfirmedThisSession = false;
    return unlink(workerInstallReceiptPath(root).c_str()) == 0 || errno == ENOENT;
}

inline bool readWorkerPackageDigest(const char* path, unsigned char (&digest)[32], long offset = 0x440) {
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    unsigned char magic[4];
    // PS4 packages have a PFS image digest at 0x440. A display version can be
    // shared by several builds, so only a matching digest allows a launch.
    const bool read = fread(magic, 1, sizeof magic, file) == sizeof magic &&
        memcmp(magic, "\x7f" "CNT", sizeof magic) == 0 && fseek(file, offset, SEEK_SET) == 0 &&
        fread(digest, 1, sizeof digest, file) == sizeof digest;
    fclose(file);
    return read && std::any_of(digest, digest + sizeof digest, [](unsigned char byte) { return byte != 0; });
}

inline std::string bundledWorkerPackageDigest() {
    unsigned char digest[32];
    if (!readWorkerPackageDigest(kIncludedWorkerPkg, digest)) return {};
    char hex[65];
    for (size_t i = 0; i < sizeof digest; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return hex;
}

inline std::string workerInstallReceipt(const std::string& build) {
    const auto digest = bundledWorkerPackageDigest();
    return build.empty() || digest.empty() ? "" : build + "\n" + digest + "\n";
}

inline bool workerInstallReceiptMatches(const std::string& root, const std::string& build) {
    const auto expected = workerInstallReceipt(build);
    std::string receipt;
    return !expected.empty() && readQueueFile(workerInstallReceiptPath(root), receipt) == 1 && receipt == expected;
}

inline WorkerPackageMatch workerPackageMatch(const char* installedPath = kInstalledWorkerPkg,
                                              const char* includedPath = kIncludedWorkerPkg) {
    unsigned char installed[32], included[32];
    if (!readWorkerPackageDigest(installedPath, installed) || !readWorkerPackageDigest(includedPath, included))
        return WorkerPackageMatch::Unverified;
    return memcmp(installed, included, sizeof installed) == 0 ?
        WorkerPackageMatch::Current : WorkerPackageMatch::Different;
}


// The system writes this manifest when it installs a package. Its digest
// matches the signed package header, including when the PFS file is unreadable.
inline WorkerPackageMatch workerManifestMatch(const char* installedManifest, const char* includedPkg) {
    FILE* file = fopen(installedManifest, "rb");
    if (!file) return WorkerPackageMatch::Unverified;
    char bytes[8192];
    const size_t size = fread(bytes, 1, sizeof bytes, file);
    const bool complete = feof(file) && !ferror(file);
    fclose(file);
    if (!complete || size == 0) return WorkerPackageMatch::Unverified;

    const auto parsed = json::parse(std::string(bytes, size));
    const auto& digest = parsed["packageDigest"];
    if (digest.type != json::Value::String || digest.text.size() != 64 ||
        digest.text.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos)
        return WorkerPackageMatch::Unverified;
    unsigned char bundled[32];
    if (!readWorkerPackageDigest(includedPkg, bundled, 0xFE0)) return WorkerPackageMatch::Unverified;
    char expected[65];
    for (size_t i = 0; i < sizeof bundled; ++i) snprintf(expected + 2 * i, 3, "%02X", bundled[i]);
    const auto upperHex = [](char digit) {
        return digit >= 'a' && digit <= 'f' ? static_cast<char>(digit - 'a' + 'A') : digit;
    };
    return std::equal(digest.text.begin(), digest.text.end(), expected,
                      [&](char left, char right) { return upperHex(left) == right; }) ?
        WorkerPackageMatch::Current : WorkerPackageMatch::Different;
}

// The system's exported title metadata can be visible even when app.pkg is hidden.
inline WorkerPackageMatch workerMetadataMatch(const char* path, const std::string& expected) {
    if (expected.size() != 64 || expected.find_first_not_of("0123456789abcdef") != std::string::npos)
        return WorkerPackageMatch::Unverified;
    FILE* file = fopen(path, "rb");
    if (!file) return WorkerPackageMatch::Unverified;
    unsigned char data[8192];
    const size_t size = fread(data, 1, sizeof data, file);
    const bool ok = feof(file) && !ferror(file);
    fclose(file);
    if (!ok || size < 20 || memcmp(data, "\0PSF", 4)) return WorkerPackageMatch::Unverified;
    auto u16 = [&](size_t at) { return unsigned(data[at]) | (unsigned(data[at+1]) << 8); };
    auto u32 = [&](size_t at) { return uint32_t(u16(at)) | (uint32_t(u16(at+2)) << 16); };
    const size_t keys = u32(8), values = u32(12), count = u32(16);
    if (count > (size-20)/16 || keys < 20+16*count || keys > values || values > size) return WorkerPackageMatch::Unverified;
    for (size_t i = 0; i < count; ++i) {
        const size_t entry = 20 + 16*i, key = keys + u16(entry);
        if (key > values || values-key < sizeof("NULL_BUILD") || memcmp(data+key, "NULL_BUILD", sizeof("NULL_BUILD"))) continue;
        const size_t offset = u32(entry+12);
        if (u16(entry+2) != 0x204 || u32(entry+4) != 65 || offset > size-values || size-values-offset < 65)
            return WorkerPackageMatch::Unverified;
        const char* value = reinterpret_cast<const char*>(data+values+offset);
        if (value[64] || std::string(value,64).find_first_not_of("0123456789abcdef") != std::string::npos)
            return WorkerPackageMatch::Unverified;
        return expected.compare(0,64,value,64) ? WorkerPackageMatch::Different : WorkerPackageMatch::Current;
    }
    return WorkerPackageMatch::Unverified;
}

inline WorkerPackageMatch installedWorkerPackageMatch(int& packageError, int& manifestError) {
    errno = 0;
    const auto package = workerPackageMatch();
    packageError = errno;
    manifestError = 0;
    if (package != WorkerPackageMatch::Unverified) return package;
    errno = 0;
    const auto match = workerManifestMatch(kInstalledWorkerManifest, kIncludedWorkerPkg);
    manifestError = errno;
    if (match != WorkerPackageMatch::Unverified) return match;
    const auto expected = bundledWorkerBuildId();
    for (auto path : {"/user/appmeta/NULL00003/param.sfo", "/system_data/priv/appmeta/NULL00003/param.sfo"}) {
        const auto metadata = workerMetadataMatch(path, expected);
        if (metadata != WorkerPackageMatch::Unverified) return metadata;
    }
    return WorkerPackageMatch::Unverified;
}
