#pragma once
// Record of the worker build this store verified on the console: content ID, worker build ID (build-id.txt) and
// bundled package size, in <data>/worker-verified.txt.
//
// Why it exists: after a PS4 restart the store sandbox cannot read /user/app/NULL00003/app.pkg or app.json
// (installer.log: "package errno=2 manifest errno=2"), and the session flag that confirmed an install is gone.
// The record is written only after either a confirmed BGFT install of this build or a BUILD_ID match over IPC,
// and it is checked against the bundled build on every start.
#include <cerrno>
#include <cstdio>
#include <string>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace WorkerRecord {

inline constexpr char kContent[] = "IV0000-NULL00003_00-NULLSTOREWORKER0";

struct Record {
    std::string content;
    std::string build;     // 64 lowercase hex characters from build-id.txt
    long long size = -1;   // bundled package size in bytes
};

enum class Match { Absent, Matches, Mismatch };

inline const char* matchName(Match match) {
    return match == Match::Matches ? "matches" : match == Match::Mismatch ? "mismatch" : "absent";
}

inline std::string format(const Record& record) {
    return "content=" + record.content + "\nbuild=" + record.build + "\nsize=" + std::to_string(record.size) + "\n";
}

// Strict parse: every field must be present, and the size must be a plain decimal number.
inline bool parse(const std::string& text, Record& out) {
    Record record;
    bool haveContent = false, haveBuild = false, haveSize = false;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) return false;
        const std::string key = line.substr(0, equals), value = line.substr(equals + 1);
        if (key == "content") {
            record.content = value;
            haveContent = true;
        } else if (key == "build") {
            record.build = value;
            haveBuild = true;
        } else if (key == "size") {
            if (value.empty() || value.size() > 18 || value.find_first_not_of("0123456789") != std::string::npos)
                return false;
            record.size = std::stoll(value);
            haveSize = true;
        } else {
            return false;
        }
    }
    if (!haveContent || !haveBuild || !haveSize) return false;
    out = record;
    return true;
}

// The record the bundled worker would produce: the build ID and the size of the bundled package.
inline bool bundledRecord(const std::string& build, const char* packagePath, Record& out) {
    struct stat info {};
    if (build.size() != 64 || stat(packagePath, &info) != 0 || info.st_size <= 0) return false;
    out.content = kContent;
    out.build = build;
    out.size = static_cast<long long>(info.st_size);
    return true;
}

// Absent when the file is missing or unreadable; an unparsable record is treated the same way.
inline Match matchRecord(const std::string& path, const Record& expected) {
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return Match::Absent;
    char bytes[512];
    const size_t size = fread(bytes, 1, sizeof bytes, file);
    const bool complete = feof(file) && !ferror(file);
    fclose(file);
    Record stored;
    if (!complete || !parse(std::string(bytes, size), stored)) return Match::Absent;
    return stored.content == expected.content && stored.build == expected.build && stored.size == expected.size ?
        Match::Matches : Match::Mismatch;
}

// Writes through a temporary file, synced before the rename, then syncs the directory.
inline bool save(const std::string& path, const Record& record, std::string& error) {
    const std::string temp = path + ".tmp";
    const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
    if (fd < 0) {
        error = "could not create the worker record (errno " + std::to_string(errno) + ")";
        return false;
    }
    const std::string text = format(record);
    bool ok = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
    if (ok) ok = fsync(fd) == 0;
    if (close(fd) != 0) ok = false;
    if (ok && rename(temp.c_str(), path.c_str()) != 0) ok = false;
    if (!ok) {
        unlink(temp.c_str());
        error = "could not save the worker record (errno " + std::to_string(errno) + ")";
        return false;
    }
    const size_t slash = path.rfind('/');
    const int dir = open(slash == std::string::npos ? "." : path.substr(0, slash).c_str(), O_RDONLY | O_DIRECTORY);
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
    return true;
}

// <data>/worker-verified.txt
inline std::string recordPath(const std::string& root) { return root + "/worker-verified.txt"; }

inline void clear(const std::string& path) {
    unlink(path.c_str());
}

}  // namespace WorkerRecord
