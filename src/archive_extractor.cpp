#include "archive_extractor.h"

#include "archive_path.h"
#include "download_paths.h"
#include "install_log.h"
#include "native_storage.h"
#include "path_info.h"
#include "shared_dir.h"

#include <archive.h>
#include <archive_entry.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#ifndef PORTAL_HOST
#include <orbis/libkernel.h>
#include <orbis/_types/kernel.h>
extern "C" int32_t sceKernelGetModuleList(uint32_t*,size_t,size_t*);
extern "C" int32_t sceKernelGetModuleInfo(uint32_t,OrbisKernelModuleInfo*);
extern "C" int32_t sceKernelDlsym(int32_t,const char*,void**);
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <utility>

namespace ns {
namespace {

const char* const kStateFile = ".nullstore-extraction.tsv";
constexpr size_t kMaxEntries = 8192;
constexpr size_t kMaxStateBytes = 8 * 1024 * 1024;
constexpr size_t kBufferBytes = 128 * 1024;
// Extra passes for archives found inside extracted archives (a RAR in a RAR).
constexpr int kMaxNestedPasses = 3;

struct ArchiveSet {
    std::string key;
    std::vector<std::string> files;
    std::vector<unsigned> volumeNumbers;
};

struct SavedState {
    std::set<std::string> completedEntries;
    bool complete = false;
    bool cancelled = false;
};

bool markerExists(const SavedState& state, const std::string& archiveKey, const std::string& entryPath);

std::string lower(std::string value)
{
    for (char& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

bool regularFile(const std::string& path, struct stat& info)
{
    if (portalPathInfo(path.c_str(), &info) != 0) return false;
    return S_ISREG(info.st_mode);
}

bool pathExists(const std::string& path)
{
    struct stat info {};
    return portalPathInfo(path.c_str(), &info) == 0;
}

// A .pkg in a job folder that cannot be installed: empty, or cut short of the size its header
// declares. A file that a download still writes has a ".parts" record beside it, so it is kept.
bool unfinishedPackage(const std::string& path)
{
    const std::string suffix = ".pkg";
    if (path.size() < suffix.size() || lower(path.substr(path.size() - suffix.size())) != suffix) return false;
    if (pathExists(path + ".parts") || pathExists(path + ".parts.resume")) return false;
    struct stat info {};
    if (!regularFile(path, info)) return false;
    if (info.st_size == 0) return true;
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return false;
    unsigned char header[0x438];
    const size_t count = fread(header, 1, sizeof header, file);
    fclose(file);
    if (count < sizeof header) return false;
    const uint32_t magic = (uint32_t(header[0]) << 24) | (uint32_t(header[1]) << 16) |
                           (uint32_t(header[2]) << 8) | uint32_t(header[3]);
    if (magic != 0x7f434e54u) return false; // not a PKG: not ours to remove
    uint64_t declared = 0;
    for (size_t i = 0; i < 8; ++i) declared = (declared << 8) | header[0x430 + i];
    return declared > static_cast<uint64_t>(info.st_size);
}

// Removes the unfinished packages under `directory`, subfolders included. Returns their paths.
void removeUnfinishedPackages(const std::string& directory, int depth, std::vector<std::string>& removed)
{
    if (depth > 8) return;
    DIR* stream = opendir(directory.c_str());
    if (!stream) return;
    while (dirent* entry = readdir(stream)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string path = directory + "/" + name;
        struct stat info {};
        if (portalPathInfo(path.c_str(), &info) != 0) continue;
        if (S_ISDIR(info.st_mode)) {
            removeUnfinishedPackages(path, depth + 1, removed);
        } else if (unfinishedPackage(path) && unlink(path.c_str()) == 0) {
            removed.push_back(path);
        }
    }
    closedir(stream);
}

bool readState(const std::string& path, SavedState& state)
{
    int fd = open(path.c_str(), O_RDONLY
#ifdef O_NOFOLLOW
                  | O_NOFOLLOW
#endif
    );
    if (fd < 0) return errno == ENOENT;

    struct stat info {};
    if (portalDescriptorInfo(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 ||
        static_cast<uint64_t>(info.st_size) > kMaxStateBytes) {
        close(fd);
        return false;
    }

    std::string text;
    text.resize(static_cast<size_t>(info.st_size));
    size_t done = 0;
    while (done < text.size()) {
        const ssize_t count = read(fd, &text[done], text.size() - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            close(fd);
            return false;
        }
        done += static_cast<size_t>(count);
    }
    close(fd);

    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        if (line == "COMPLETE") {
            state.complete = true;
        } else if (line == "CANCELLED") {
            state.cancelled = true;
        } else if (line.compare(0, 5, "DONE\t") == 0) {
            state.completedEntries.insert(line.substr(5));
        }
        start = end + 1;
    }
    return true;
}

bool appendState(const std::string& path, const std::string& record)
{
    int fd = open(path.c_str(), O_WRONLY | O_APPEND | O_CREAT
#ifdef O_NOFOLLOW
                  | O_NOFOLLOW
#endif
                  , 0600);
    if (fd < 0) return false;
    struct stat info {};
    bool ok = portalDescriptorInfo(fd, &info) == 0 && S_ISREG(info.st_mode);
    size_t done = 0;
    while (ok && done < record.size()) {
        const ssize_t count = write(fd, record.data() + done, record.size() - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            ok = false;
            break;
        }
        done += static_cast<size_t>(count);
    }
    if (ok && fsync(fd) != 0) ok = false;
    const int saved = errno;
    close(fd);
    errno = saved;
    return ok;
}

bool relativeArchivePart(const std::string& relative, std::string& group, unsigned& part)
{
    const std::string name = lower(relative);
    const size_t suffix = name.rfind(".part");
    if (suffix == std::string::npos || name.size() < suffix + 10 || name.substr(name.size() - 4) != ".rar")
        return false;
    const size_t digitsStart = suffix + 5;
    const size_t digitsEnd = name.size() - 4;
    if (digitsEnd <= digitsStart) return false;
    unsigned value = 0;
    for (size_t i = digitsStart; i < digitsEnd; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i]))) return false;
        const unsigned digit = static_cast<unsigned>(name[i] - '0');
        if (value > (std::numeric_limits<unsigned>::max() - digit) / 10) return false;
        value = value * 10 + digit;
    }
    group = relative.substr(0, suffix) + ".part";
    part = value;
    return true;
}

void collectArchiveFiles(const std::string& root, const std::string& jobDirectory, const std::string& directory, int jobId,
                         std::vector<std::string>& files, int depth, size_t& visited)
{
    if (depth > 16 || visited >= kMaxEntries) return;
    DIR* stream = opendir(directory.c_str());
    if (!stream) return;
    while (dirent* entry = readdir(stream)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        if (++visited > kMaxEntries) break;
        const std::string path = directory + "/" + name;
        if (!pathInsideDownloadDir(root, jobId, jobDirectory, path)) continue;
        struct stat info {};
        if (portalPathInfo(path.c_str(), &info) != 0) continue;
        if (S_ISDIR(info.st_mode)) {
            collectArchiveFiles(root, jobDirectory, path, jobId, files, depth + 1, visited);
        } else if (S_ISREG(info.st_mode)) {
            const std::string relative = path.substr(jobDirectory.size() + 1);
            if (safeArchiveEntryPath(relative, S_IFREG) && (isArchiveFileName(name) || isRarVolumeName(name)))
                files.push_back(path);
        }
    }
    closedir(stream);
}

std::vector<ArchiveSet> collectArchiveSets(const std::string& root, const std::string& directory, int jobId)
{
    std::vector<std::string> files;
    size_t visited = 0;
    collectArchiveFiles(root, directory, directory, jobId, files, 0, visited);

    std::map<std::string, std::string> byName; // lower-case relative path -> file
    for (const auto& file : files) byName[lower(file.substr(directory.size() + 1))] = file;

    std::map<std::string, ArchiveSet> groups;
    for (const auto& file : files) {
        const std::string relative = file.substr(directory.size() + 1);
        std::string partGroup;
        unsigned part = 0;
        if (relativeArchivePart(relative, partGroup, part)) {
            auto& set = groups[partGroup];
            set.key = partGroup;
            set.files.push_back(file);
            set.volumeNumbers.push_back(part);
        } else if (isRarVolumeName(relative)) {
            continue; // read with its first volume below; alone it is not an archive
        } else {
            ArchiveSet set;
            set.key = relative;
            set.files.push_back(file);
            // stem.rar is followed by stem.r00, stem.r01 ... in the same folder.
            if (lower(relative).size() > 4 && lower(relative).compare(lower(relative).size() - 4, 4, ".rar") == 0) {
                const std::string stem = lower(relative.substr(0, relative.size() - 4));
                for (unsigned number = 0; number < 100; ++number) {
                    char suffix[8];
                    snprintf(suffix, sizeof suffix, ".r%02u", number);
                    const auto volume = byName.find(stem + suffix);
                    if (volume == byName.end()) break;
                    set.files.push_back(volume->second);
                }
            }
            groups.emplace(set.key, std::move(set));
        }
    }

    std::vector<ArchiveSet> result;
    for (auto& pair : groups) {
        ArchiveSet& set = pair.second;
        if (!set.volumeNumbers.empty()) {
            std::vector<size_t> order(set.files.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                return set.volumeNumbers[a] < set.volumeNumbers[b];
            });
            std::vector<std::string> sortedFiles;
            std::vector<unsigned> sortedNumbers;
            for (size_t i : order) {
                sortedFiles.push_back(set.files[i]);
                sortedNumbers.push_back(set.volumeNumbers[i]);
            }
            set.files.swap(sortedFiles);
            set.volumeNumbers.swap(sortedNumbers);
            set.key = set.files.front().substr(directory.size() + 1);
        }
        result.push_back(std::move(set));
    }
    return result;
}

// One archive file read through our own descriptor. libarchive only seeks over data
// when fstat reports a regular file, and on the console it does not, so it read the
// whole archive to pass over entries. These callbacks seek directly.
struct FileSource {
    int fd = -1;
    off_t size = 0;
    std::vector<char> buffer = std::vector<char>(64 * 1024);
    ~FileSource()
    {
        if (fd >= 0) close(fd);
    }
};

int sourceOpen(archive*, void*)
{
    return ARCHIVE_OK;
}

ssize_t sourceRead(archive* a, void* client, const void** data)
{
    auto* source = static_cast<FileSource*>(client);
    ssize_t count = 0;
    do {
        count = read(source->fd, source->buffer.data(), source->buffer.size());
    } while (count < 0 && errno == EINTR);
    if (count < 0) {
        archive_set_error(a, errno, "Could not read the archive");
        return -1;
    }
    *data = source->buffer.data();
    return count;
}

int64_t sourceSkip(archive*, void* client, int64_t request)
{
    auto* source = static_cast<FileSource*>(client);
    if (request <= 0 || source->fd < 0) return 0;
    const off_t current = lseek(source->fd, 0, SEEK_CUR);
    if (current < 0 || current >= source->size) return 0;
    const off_t available = source->size - current;
    const off_t step = request < available ? static_cast<off_t>(request) : available;
    if (lseek(source->fd, current + step, SEEK_SET) < 0) return 0;
    return step;
}

int64_t sourceSeek(archive* a, void* client, int64_t offset, int whence)
{
    auto* source = static_cast<FileSource*>(client);
    const off_t target = lseek(source->fd, static_cast<off_t>(offset), whence);
    if (target < 0) {
        archive_set_error(a, errno, "Could not seek in the archive");
        return ARCHIVE_FATAL;
    }
    return target;
}

int sourceClose(archive*, void* client)
{
    auto* source = static_cast<FileSource*>(client);
    if (source->fd >= 0) close(source->fd);
    source->fd = -1;
    return ARCHIVE_OK;
}

struct Reader {
    archive* value = archive_read_new();
    std::unique_ptr<FileSource> source;
    ~Reader()
    {
        if (value) archive_read_free(value);
    }
    bool openSingle(const std::string& path)
    {
        source.reset(new FileSource);
        source->fd = ::open(path.c_str(), O_RDONLY);
        if (source->fd < 0) return false;
        const off_t end = lseek(source->fd, 0, SEEK_END);
        if (end < 0 || lseek(source->fd, 0, SEEK_SET) < 0) return false;
        source->size = end;
        return archive_read_set_skip_callback(value, sourceSkip) == ARCHIVE_OK &&
               archive_read_set_seek_callback(value, sourceSeek) == ARCHIVE_OK &&
               archive_read_open(value, source.get(), sourceOpen, sourceRead, sourceClose) == ARCHIVE_OK;
    }
    bool open(const std::vector<std::string>& files)
    {
        if (!value || archive_read_support_filter_none(value) != ARCHIVE_OK ||
            archive_read_support_format_rar(value) != ARCHIVE_OK ||
            archive_read_support_format_rar5(value) != ARCHIVE_OK ||
            archive_read_support_format_zip(value) != ARCHIVE_OK ||
            archive_read_support_format_7zip(value) != ARCHIVE_OK)
            return false;
        if (files.size() == 1) return openSingle(files[0]);
        std::vector<const char*> names;
        names.reserve(files.size() + 1);
        for (const auto& file : files) names.push_back(file.c_str());
        names.push_back(nullptr);
        return archive_read_open_filenames(value, names.data(), 64 * 1024) == ARCHIVE_OK;
    }
};

bool addSize(uint64_t& target, uint64_t amount)
{
    if (amount > std::numeric_limits<uint64_t>::max() - target) return false;
    target += amount;
    return true;
}

bool archiveBytes(const ArchiveSet& set, uint64_t& bytes)
{
    bytes = 0;
    for (const auto& file : set.files) {
        struct stat info {};
        if (!regularFile(file, info) || info.st_size < 0 ||
            !addSize(bytes, static_cast<uint64_t>(info.st_size)))
            return false;
    }
    return true;
}

bool preflight(const ArchiveSet& set, const std::string& directory, const SavedState& saved,
               const std::set<std::string>* chosen, uint64_t& unpackedBytes, size_t& entryCount,
               const std::function<bool()>& keepGoing)
{
    unpackedBytes = 0;
    entryCount = 0;
    Reader reader;
    if (!reader.open(set.files)) return false;

    archive_entry* entry = nullptr;
    int status = ARCHIVE_OK;
    size_t headers = 0;
    while ((status = archive_read_next_header(reader.value, &entry)) == ARCHIVE_OK) {
        // Pausing waits here; a cancel or shutdown stops the pass.
        if (!keepGoing()) return false;
        if (++headers > kMaxEntries) return false;
        const char* rawPath = archive_entry_pathname(entry);
        const char* hardlink = archive_entry_hardlink(entry);
        const char* symlink = archive_entry_symlink(entry);
        const mode_t type = archive_entry_filetype(entry);
        if (!rawPath || !safeArchiveEntryPath(rawPath, type, hardlink || symlink)) return false;
        std::string relativePath = rawPath;
        while (!relativePath.empty() && relativePath.back() == '/' && type == S_IFDIR)
            relativePath.pop_back();
        if (!safeArchiveEntryPath(relativePath, type, hardlink || symlink)) return false;
        // With a selection only the chosen files count; the rest are skipped unread.
        const bool wanted = !chosen || (type == S_IFREG && chosen->count(archiveEntryKey(set.key, relativePath)) != 0);
        if (wanted && chosen) ++entryCount;
        if (type == S_IFREG && wanted) {
            if (!archive_entry_size_is_set(entry) || archive_entry_size(entry) < 0) return false;
            const int64_t expected = archive_entry_size(entry);
            struct stat outputInfo {};
            const bool alreadyExtracted = markerExists(saved, set.key, relativePath) &&
                                          regularFile(directory + "/" + relativePath, outputInfo) &&
                                          outputInfo.st_size == expected;
            if (!alreadyExtracted && !addSize(unpackedBytes, static_cast<uint64_t>(expected))) return false;
        }
        if (archive_read_data_skip(reader.value) < ARCHIVE_OK) return false;
    }
    if (!chosen) entryCount = headers;
    return status == ARCHIVE_EOF && headers != 0;
}

#ifndef PORTAL_HOST
// Free bytes from the console's native _fstatfs record. Used only when statvfs()
// reports no block size. Two calls must agree on the volume geometry; the
// smaller free figure is returned. Returns false on any doubt.
bool nativeAvailableBytes(const std::string& directory, uint64_t& bytes)
{
    static_assert(sizeof(OrbisKernelModuleInfo) == 352, "PS4 module-info ABI");
    typedef int (*native_fstatfs_fn)(int, void*);
    uint32_t handles[256] = {};
    size_t count = 0;
    if (sceKernelGetModuleList(handles, 256, &count) != 0) return false;
    void* symbol = nullptr;
    for (size_t i = 0; i < count && i < 256 && !symbol; ++i) {
        OrbisKernelModuleInfo info = {};
        info.size = sizeof info;
        if (sceKernelGetModuleInfo(handles[i], &info) != 0) continue;
        info.name[sizeof info.name - 1] = 0;
        const char* name = strrchr(info.name, '/');
        name = name ? name + 1 : info.name;
        if (strncmp(name, "libkernel", 9) != 0) continue;
        if (sceKernelDlsym(handles[i], "_fstatfs", &symbol) != 0) symbol = nullptr;
    }
    if (!symbol) return false;
    const native_fstatfs_fn call = reinterpret_cast<native_fstatfs_fn>(symbol);

    const int fd = open(directory.c_str(), O_RDONLY);
    if (fd < 0) return false;
    native_storage_info sample[2];
    size_t extent[2] = {0, 0};
    bool ok = true;
    for (unsigned pass = 0; pass < 2 && ok; ++pass) {
        // Oversized, sentinel-filled output: the bytes the call really wrote
        // give the record length, and the guards show any overrun.
        const unsigned char pattern = pass ? 0x5a : 0xa5;
        struct { uint64_t before[8]; uint64_t raw[512]; uint64_t after[8]; } p;
        memset(&p, pattern, sizeof p);
        const int rc = call(fd, p.raw);
        const unsigned char* bytesOut = reinterpret_cast<const unsigned char*>(p.raw);
        size_t changed = 0, last = 0;
        for (size_t i = 0; i < sizeof p.raw; ++i)
            if (bytesOut[i] != pattern) {
                ++changed;
                last = i + 1;
            }
        bool guardsIntact = true;
        for (size_t i = 0; i < sizeof p.before; ++i)
            if (reinterpret_cast<const unsigned char*>(p.before)[i] != pattern) guardsIntact = false;
        for (size_t i = 0; i < sizeof p.after; ++i)
            if (reinterpret_cast<const unsigned char*>(p.after)[i] != pattern) guardsIntact = false;
        ok = rc == 0 && guardsIntact && changed >= 56 &&
             native_storage_decode(bytesOut, sizeof p.raw, last, &sample[pass]) == 0;
        extent[pass] = last;
    }
    close(fd);
    if (!ok || native_storage_combine(&sample[0], &sample[1], extent[0], extent[1], &bytes) != 0) return false;
    installLog("Free space read from the native statfs record: %llu bytes", static_cast<unsigned long long>(bytes));
    return true;
}
#endif

// Bytes free to a non-privileged writer on the volume holding the folder.
// Returns false when the volume cannot be measured; `error` then holds errno
// (or 0 when statvfs succeeded but reported no block size).
bool availableSpace(const std::string& directory, uint64_t& bytes, int& error, struct statvfs& raw)
{
    raw = {};
    error = 0;
    if (statvfs(directory.c_str(), &raw) != 0) {
        error = errno;
        return false;
    }
    const uint64_t unit = raw.f_frsize ? raw.f_frsize : raw.f_bsize;
    if (unit == 0) {
#ifndef PORTAL_HOST
        // Some firmware reports no block size here; the native record has the geometry.
        return nativeAvailableBytes(directory, bytes);
#else
        return false;
#endif
    }
    bytes = raw.f_bavail > std::numeric_limits<uint64_t>::max() / unit
                ? std::numeric_limits<uint64_t>::max()
                : static_cast<uint64_t>(raw.f_bavail) * unit;
    return true;
}

bool makeDirectories(const std::string& root, const std::string& relative, bool includeLeaf)
{
    std::string current = root;
    size_t start = 0;
    while (start < relative.size()) {
        const size_t slash = relative.find('/', start);
        const size_t end = slash == std::string::npos ? relative.size() : slash;
        if (slash == std::string::npos && !includeLeaf) break;
        current += "/" + relative.substr(start, end - start);
        if (makeSharedDirectory(current.c_str()) != 0 && errno != EEXIST) return false;
        struct stat info {};
        if (portalPathInfo(current.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) {
            errno = ENOTDIR;
            return false;
        }
        start = end + 1;
    }
    return true;
}

bool writeAll(int fd, const char* data, size_t size)
{
    size_t done = 0;
    while (done < size) {
        const ssize_t count = write(fd, data + done, size - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        done += static_cast<size_t>(count);
    }
    return true;
}

bool markerExists(const SavedState& state, const std::string& archiveKey, const std::string& entryPath)
{
    return state.completedEntries.count(archiveKey + "\t" + entryPath) != 0;
}

} // namespace

std::vector<ArchiveFile> scanArchiveFiles(const std::string& root, int jobId, const std::string& directory)
{
    std::vector<ArchiveFile> result;
    if (jobId <= 0 || !validDownloadDir(root, jobId, directory) || !downloadDirectoryChain(directory)) return result;
    // One entry per archive: a multi-volume set is listed once, with all its volumes' bytes.
    for (const auto& set : collectArchiveSets(root, directory, jobId)) {
        uint64_t bytes = 0;
        bool readable = true;
        for (const auto& path : set.files) {
            struct stat info {};
            if (portalPathInfo(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0) {
                readable = false;
                break;
            }
            bytes += static_cast<uint64_t>(info.st_size);
        }
        if (readable) result.push_back({set.files.front(), set.key, bytes});
    }
    return result;
}

ArchiveExtractor::ArchiveExtractor(std::string root) : root_(std::move(root))
{
    pthread_mutex_init(&mutex_, nullptr);
    pthread_cond_init(&changed_, nullptr);
}

ArchiveExtractor::~ArchiveExtractor()
{
    pthread_mutex_lock(&mutex_);
    quitting_ = true;
    pthread_cond_broadcast(&changed_);
    pthread_mutex_unlock(&mutex_);
    if (started_) pthread_join(worker_, nullptr);
    pthread_cond_destroy(&changed_);
    pthread_mutex_destroy(&mutex_);
}

bool ArchiveExtractor::start()
{
    if (started_) return true;
    started_ = pthread_create(&worker_, nullptr, entry, this) == 0;
    return started_;
}

void* ArchiveExtractor::entry(void* context)
{
    static_cast<ArchiveExtractor*>(context)->loop();
    return nullptr;
}

bool ArchiveExtractor::enqueue(int jobId, const std::string& directory, int mode, bool retryFailed,
                               const std::vector<std::string>* chosen)
{
    if (jobId <= 0 || mode < 1 || mode > 2 || !validDownloadDir(root_, jobId, directory) ||
        !downloadDirectoryChain(directory))
        return false;

    const bool archivesPresent = !collectArchiveSets(root_, directory, jobId).empty();
    pthread_mutex_lock(&mutex_);
    auto existing = jobs_.find(jobId);
    if (existing != jobs_.end()) {
        const ArchiveProgress& progress = existing->second->progress;
        const bool running = progress.state == ArchiveState::Queued || progress.state == ArchiveState::Extracting ||
                             progress.state == ArchiveState::Paused;
        // Failed and cancelled jobs stay that way until the user asks again. The app
        // calls enqueue every frame for finished downloads, so a retry here would
        // run a broken archive over and over.
        const bool stopped = progress.state == ArchiveState::Failed || progress.state == ArchiveState::Cancelled;
        if (running ||
            (progress.state == ArchiveState::Complete && (progress.entriesTotal != 0 || !archivesPresent)) ||
            !archivesPresent || (stopped && !retryFailed)) {
            pthread_mutex_unlock(&mutex_);
            return true;
        }
        jobs_.erase(existing);
    }

    auto job = std::make_shared<Job>();
    job->progress.jobId = jobId;
    job->directory = directory;
    job->mode = mode;
    if (chosen) {
        job->selective = true;
        job->chosen.insert(chosen->begin(), chosen->end());
    }
    SavedState saved;
    if (!readState(directory + "/" + kStateFile, saved)) {
        job->progress.state = ArchiveState::Failed;
        job->progress.error = "Could not read extraction progress.";
    } else if (saved.complete) {
        if (archivesPresent && saved.completedEntries.empty()) {
            job->progress.state = ArchiveState::Queued;
            pending_.push_back(jobId);
        } else {
            job->progress.state = ArchiveState::Complete;
        }
    } else if (saved.cancelled) {
        job->progress.state = ArchiveState::Cancelled;
    } else {
        job->progress.state = ArchiveState::Queued;
        pending_.push_back(jobId);
    }
    jobs_[jobId] = std::move(job);
    pthread_cond_signal(&changed_);
    pthread_mutex_unlock(&mutex_);
    return true;
}

bool ArchiveExtractor::requestListing(int jobId, const std::string& directory)
{
    if (jobId <= 0 || !validDownloadDir(root_, jobId, directory) || !downloadDirectoryChain(directory)) return false;
    pthread_mutex_lock(&mutex_);
    const auto existing = jobs_.find(jobId);
    if (existing != jobs_.end()) {
        const ArchiveState state = existing->second->progress.state;
        if (state == ArchiveState::Queued || state == ArchiveState::Extracting || state == ArchiveState::Paused) {
            pthread_mutex_unlock(&mutex_);
            return false;
        }
        jobs_.erase(existing);
    }
    listings_.erase(jobId);
    auto job = std::make_shared<Job>();
    job->progress.jobId = jobId;
    job->directory = directory;
    job->listOnly = true;
    jobs_[jobId] = std::move(job);
    pending_.push_back(jobId);
    pthread_cond_signal(&changed_);
    pthread_mutex_unlock(&mutex_);
    return true;
}

bool ArchiveExtractor::listing(int jobId, ArchiveListing& out)
{
    pthread_mutex_lock(&mutex_);
    const auto found = listings_.find(jobId);
    const bool exists = found != listings_.end();
    if (exists) out = found->second;
    pthread_mutex_unlock(&mutex_);
    return exists;
}

void ArchiveExtractor::forgetListing(int jobId)
{
    pthread_mutex_lock(&mutex_);
    listings_.erase(jobId);
    pthread_mutex_unlock(&mutex_);
}

// Reads the headers of every archive in the folder and records the files in them.
// Nothing is extracted. Runs on the worker thread, so extraction waits its turn.
void ArchiveExtractor::list(int jobId, const std::shared_ptr<Job>& job)
{
    ArchiveListing result;
    result.ready = true;
    for (const auto& set : collectArchiveSets(root_, job->directory, jobId)) {
        Reader reader;
        if (!reader.open(set.files)) {
            result.ready = false;
            result.error = "Could not open or decode an archive.";
            break;
        }
        archive_entry* entry = nullptr;
        int status = ARCHIVE_OK;
        bool bad = false;
        while ((status = archive_read_next_header(reader.value, &entry)) == ARCHIVE_OK) {
            pthread_mutex_lock(&mutex_);
            const bool stop = quitting_;
            pthread_mutex_unlock(&mutex_);
            if (stop) {
                bad = true;
                break;
            }
            const char* rawPath = archive_entry_pathname(entry);
            const char* hardlink = archive_entry_hardlink(entry);
            const char* symlink = archive_entry_symlink(entry);
            const mode_t type = archive_entry_filetype(entry);
            if (!rawPath || !safeArchiveEntryPath(rawPath, type, hardlink || symlink)) {
                result.error = "Archive contains an unsafe path, link, or special file.";
                bad = true;
                break;
            }
            std::string relative = rawPath;
            while (!relative.empty() && relative.back() == '/' && type == S_IFDIR) relative.pop_back();
            if (type == S_IFREG) {
                ArchiveEntryInfo info;
                info.archive = set.key;
                info.path = relative;
                info.bytes = archive_entry_size_is_set(entry) && archive_entry_size(entry) > 0
                                 ? static_cast<uint64_t>(archive_entry_size(entry)) : 0;
                result.entries.push_back(std::move(info));
                if (result.entries.size() > kMaxEntries) {
                    result.error = "The archive holds too many files to list.";
                    bad = true;
                    break;
                }
            }
            if (archive_read_data_skip(reader.value) < ARCHIVE_OK) {
                result.error = "Could not read an archive entry.";
                bad = true;
                break;
            }
        }
        if (!bad && status != ARCHIVE_EOF) result.error = "Could not read the archive contents.";
        if (!result.error.empty() || bad) {
            result.ready = false;
            break;
        }
    }
    if (result.ready && result.entries.empty()) {
        result.ready = false;
        result.error = "No archive files were found in this folder.";
    }
    installLog("Archive listing: job=%d files=%zu ready=%d", jobId, result.entries.size(), result.ready ? 1 : 0);
    pthread_mutex_lock(&mutex_);
    listings_[jobId] = std::move(result);
    if (jobs_.count(jobId) && jobs_[jobId] == job) jobs_.erase(jobId);
    pthread_mutex_unlock(&mutex_);
}

void ArchiveExtractor::setPaused(int jobId, bool paused)
{
    pthread_mutex_lock(&mutex_);
    const auto found = jobs_.find(jobId);
    if (found != jobs_.end() &&
        (found->second->progress.state == ArchiveState::Queued ||
         found->second->progress.state == ArchiveState::Extracting ||
         found->second->progress.state == ArchiveState::Paused)) {
        found->second->pauseRequested = paused;
        found->second->progress.state = paused ? ArchiveState::Paused : ArchiveState::Queued;
        pthread_cond_broadcast(&changed_);
    }
    pthread_mutex_unlock(&mutex_);
}

void ArchiveExtractor::cancel(int jobId)
{
    pthread_mutex_lock(&mutex_);
    const auto found = jobs_.find(jobId);
    if (found != jobs_.end() && found->second->progress.state != ArchiveState::Complete) {
        found->second->cancelRequested = true;
        pthread_cond_broadcast(&changed_);
    }
    pthread_mutex_unlock(&mutex_);
}

bool ArchiveExtractor::snapshot(int jobId, ArchiveProgress& progress)
{
    pthread_mutex_lock(&mutex_);
    const auto found = jobs_.find(jobId);
    const bool exists = found != jobs_.end();
    if (exists) progress = found->second->progress;
    pthread_mutex_unlock(&mutex_);
    return exists;
}

void ArchiveExtractor::loop()
{
    for (;;) {
        pthread_mutex_lock(&mutex_);
        while (!quitting_ && pending_.empty()) pthread_cond_wait(&changed_, &mutex_);
        if (quitting_) {
            pthread_mutex_unlock(&mutex_);
            return;
        }
        const int jobId = pending_.front();
        pending_.erase(pending_.begin());
        const auto job = jobs_[jobId];
        pthread_mutex_unlock(&mutex_);

        if (job->listOnly) {
            list(jobId, job);
            continue;
        }
        installLog("Archive extraction start: job=%d", jobId);
        // Per-entry timing in the install log: elapsed seconds and bytes written so far.
        const auto extractStart = std::chrono::steady_clock::now();
        // Archives an earlier pass already extracted are not read again.
        std::vector<ArchiveSet> sets;
        for (auto& set : collectArchiveSets(root_, job->directory, jobId))
            if (!job->processedKeys.count(set.key)) sets.push_back(std::move(set));
        if (sets.empty()) {
            pthread_mutex_lock(&mutex_);
            job->progress.state = ArchiveState::Complete;
            pthread_mutex_unlock(&mutex_);
            if (!appendState(job->directory + "/" + kStateFile, "COMPLETE\n"))
                installLog("Archive extraction state save failed: job=%d reason=filesystem", jobId);
            installLog("Archive extraction complete: job=%d archives=0", jobId);
            continue;
        }

        installLog("Archive extraction preflight: job=%d archives=%zu", jobId, sets.size());
        // Pause and cancel also apply while the archives are being read.
        auto cancelled = [&]() {
            pthread_mutex_lock(&mutex_);
            const bool value = job->cancelRequested;
            pthread_mutex_unlock(&mutex_);
            return value;
        };
        auto waitIfPaused = [&]() {
            pthread_mutex_lock(&mutex_);
            while (!quitting_ && job->pauseRequested && !job->cancelRequested) {
                job->progress.state = ArchiveState::Paused;
                pthread_cond_wait(&changed_, &mutex_);
            }
            const bool stop = quitting_ || job->cancelRequested;
            if (!stop) job->progress.state = ArchiveState::Extracting;
            pthread_mutex_unlock(&mutex_);
            return !stop;
        };

        SavedState saved;
        bool ok = readState(job->directory + "/" + kStateFile, saved);
        bool stopped = false;
        auto keepGoing = [&]() {
            if (waitIfPaused()) return true;
            stopped = true;
            return false;
        };
        std::string failureReason = ok ? "" : "Could not read the extraction progress record.";
        size_t totalEntries = 0;
        uint64_t totalRequired = 0;
        for (const auto& set : sets) {
            if (!ok) break;
            uint64_t unpacked = 0;
            size_t entries = 0;
            uint64_t sourceBytes = 0; // checked to exist; not new space, see below
            if (!preflight(set, job->directory, saved, job->selective ? &job->chosen : nullptr, unpacked, entries, keepGoing)) {
                if (stopped) break;
                failureReason = "Archive is invalid or contains an unsafe entry.";
                ok = false;
                break;
            }
            if (!archiveBytes(set, sourceBytes)) {
                failureReason = "Could not inspect an archive file.";
                ok = false;
                break;
            }
            // The archives already occupy their space and it stays allocated until the
            // run ends, so only the extracted files need new space.
            if (!addSize(totalRequired, unpacked) ||
                entries > kMaxEntries - totalEntries) {
                failureReason = "Archive size totals exceed supported limits.";
                ok = false;
                break;
            }
            totalEntries += entries;
        }
        // A stop during the pass is not an error unless it was a shutdown.
        if (stopped && !cancelled()) {
            ok = false;
            failureReason = "Extraction stopped before completion.";
        }
        const bool halted = stopped || cancelled();
        if (ok && !halted && totalEntries == 0) {
            failureReason = "No supported files were found in the archives.";
            ok = false;
        }
        if (ok && !halted) {
            // An unmeasurable volume is not a full one: the writes still fail with
            // ENOSPC if the disk really runs out, so only a measured shortfall stops here.
            uint64_t available = 0;
            int statError = 0;
            struct statvfs raw {};
            if (!availableSpace(job->directory, available, statError, raw)) {
                installLog("Archive extraction space check unavailable: job=%d statvfs errno=%d required=%llu; continuing",
                           jobId, statError, static_cast<unsigned long long>(totalRequired));
            } else if (available < totalRequired) {
                failureReason = "Not enough free space for the extracted files.";
                ok = false;
                installLog("Archive extraction space check failed: job=%d required=%llu available=%llu bavail=%llu frsize=%llu bsize=%llu",
                           jobId, static_cast<unsigned long long>(totalRequired),
                           static_cast<unsigned long long>(available),
                           static_cast<unsigned long long>(raw.f_bavail),
                           static_cast<unsigned long long>(raw.f_frsize),
                           static_cast<unsigned long long>(raw.f_bsize));
            }
        }
        if (ok && !halted)
            installLog("Archive extraction space check passed: job=%d entries=%zu required=%llu",
                       jobId, totalEntries, static_cast<unsigned long long>(totalRequired));

        pthread_mutex_lock(&mutex_);
        job->progress.entriesTotal += totalEntries;
        job->progress.bytesTotal += totalRequired;
        if (!job->cancelRequested) job->progress.state = ArchiveState::Extracting;
        pthread_mutex_unlock(&mutex_);

        size_t archiveIndex = 0;
        for (const auto& set : sets) {
            if (!ok || cancelled()) break;
            ++archiveIndex;
            installLog("Archive extraction archive start: job=%d archive=%zu/%zu volumes=%zu",
                       jobId, archiveIndex, sets.size(), set.files.size());
            Reader reader;
            if (!reader.open(set.files)) {
                failureReason = "Could not open or decode an archive.";
                ok = false;
                break;
            }

            archive_entry* entry = nullptr;
            int status = ARCHIVE_OK;
            while ((status = archive_read_next_header(reader.value, &entry)) == ARCHIVE_OK) {
                if (!waitIfPaused()) break;
                const char* rawPath = archive_entry_pathname(entry);
                const char* hardlink = archive_entry_hardlink(entry);
                const char* symlink = archive_entry_symlink(entry);
                const mode_t type = archive_entry_filetype(entry);
                if (!rawPath || !safeArchiveEntryPath(rawPath, type, hardlink || symlink)) {
                    failureReason = "Archive contains an unsafe path, link, or special file.";
                    ok = false;
                    break;
                }
                std::string relative = rawPath;
                while (!relative.empty() && relative.back() == '/' && type == S_IFDIR)
                    relative.pop_back();
                // A selection extracts only the chosen files; the rest are passed over unread.
                if (job->selective && (type != S_IFREG || !job->chosen.count(archiveEntryKey(set.key, relative)))) {
                    if (archive_read_data_skip(reader.value) < ARCHIVE_OK) {
                        failureReason = "Could not read an archive entry.";
                        ok = false;
                        break;
                    }
                    continue;
                }
                if (!pathInsideDownloadDir(root_, jobId, job->directory,
                                           job->directory + "/" + relative)) {
                    failureReason = "Archive entry escapes its download folder.";
                    ok = false;
                    break;
                }
                const std::string marker = set.key + "\t" + relative;
                const std::string output = job->directory + "/" + relative;
                const bool isDirectory = type == S_IFDIR;
                if (std::find_if(sets.begin(), sets.end(), [&](const ArchiveSet& set) {
                        return std::find(set.files.begin(), set.files.end(), output) != set.files.end();
                    }) != sets.end() ||
                    relative == kStateFile) {
                    failureReason = "Archive entry conflicts with an archive or extraction record.";
                    ok = false;
                    break;
                }
                if (isDirectory) {
                    if (!makeDirectories(job->directory, relative, true)) {
                        failureReason = "Could not create an extracted folder.";
                        ok = false;
                        break;
                    }
                } else {
                    const size_t slash = relative.find_last_of('/');
                    if (slash != std::string::npos &&
                        !makeDirectories(job->directory, relative.substr(0, slash), true)) {
                        failureReason = "Could not create an extracted folder.";
                        ok = false;
                        break;
                    }
                    const int64_t expected = archive_entry_size(entry);
                    if (expected < 0) {
                        failureReason = "Archive entry has an invalid size.";
                        ok = false;
                        break;
                    }
                    struct stat existing {};
                    const bool alreadyPresent = markerExists(saved, set.key, relative);
                    if (regularFile(output, existing) && existing.st_size == expected) {
                        if (!alreadyPresent &&
                            !appendState(job->directory + "/" + kStateFile, "DONE\t" + marker + "\n")) {
                            failureReason = "Could not save extraction progress.";
                            ok = false;
                            break;
                        }
                        saved.completedEntries.insert(marker);
                        if (archive_read_data_skip(reader.value) < ARCHIVE_OK) {
                            failureReason = "Could not read an archive entry.";
                            ok = false;
                            break;
                        }
                    } else {
                        if (alreadyPresent) {
                            saved.completedEntries.erase(marker);
                        }
                        const std::string temporary = output + ".nullstore-partial";
                        if (temporary.size() > 700) {
                            failureReason = "An extracted path is too long.";
                            ok = false;
                            break;
                        }
                        struct stat temporaryInfo {};
                        if (portalPathInfo(temporary.c_str(), &temporaryInfo) == 0) {
                            if (!S_ISREG(temporaryInfo.st_mode) || unlink(temporary.c_str()) != 0) {
                                failureReason = "Could not remove an incomplete temporary file.";
                                ok = false;
                                break;
                            }
                        }
                        int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL
#ifdef O_NOFOLLOW
                                      | O_NOFOLLOW
#endif
                                      , 0600);
                        if (fd < 0) {
                            failureReason = "Could not create an extracted temporary file.";
                            ok = false;
                            break;
                        }
                        char buffer[kBufferBytes];
                        uint64_t written = 0;
                        while (ok) {
                            if (!waitIfPaused()) {
                                ok = false;
                                break;
                            }
                            const la_ssize_t count = archive_read_data(reader.value, buffer, sizeof buffer);
                            if (count < 0) {
                                failureReason = "Could not decode an archive entry.";
                                ok = false;
                                break;
                            }
                            if (count == 0) break;
                            if (!writeAll(fd, buffer, static_cast<size_t>(count)) ||
                                !addSize(written, static_cast<uint64_t>(count))) {
                                failureReason = "Could not write an extracted file.";
                                ok = false;
                                break;
                            }
                            pthread_mutex_lock(&mutex_);
                            job->progress.bytesDone += static_cast<uint64_t>(count);
                            pthread_mutex_unlock(&mutex_);
                        }
                        if (ok && written != static_cast<uint64_t>(expected)) {
                            failureReason = "Extracted file size does not match the archive.";
                            ok = false;
                        }
                        if (ok && fchmod(fd, 0644) != 0) {
                            failureReason = "Could not set extracted file permissions.";
                            ok = false;
                        }
                        if (ok && fsync(fd) != 0) {
                            failureReason = "Could not flush an extracted file.";
                            ok = false;
                        }
                        const int closeResult = close(fd);
                        if (closeResult != 0) {
                            failureReason = "Could not close an extracted file.";
                            ok = false;
                        }
                        if (ok && rename(temporary.c_str(), output.c_str()) != 0) {
                            failureReason = "Could not finish an extracted file.";
                            ok = false;
                        }
                        if (!ok) unlink(temporary.c_str());
                        if (ok) {
                            if (!appendState(job->directory + "/" + kStateFile, "DONE\t" + marker + "\n")) {
                                failureReason = "Could not save extraction progress.";
                                ok = false;
                                break;
                            }
                            saved.completedEntries.insert(marker);
                        }
                    }
                }

                pthread_mutex_lock(&mutex_);
                ++job->progress.entriesDone;
                const size_t entryProgress = job->progress.entriesDone;
                const uint64_t bytesWritten = job->progress.bytesDone;
                pthread_mutex_unlock(&mutex_);
                const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                           std::chrono::steady_clock::now() - extractStart).count();
                installLog("Archive extraction entry: job=%d item=%zu/%zu elapsed_ms=%lld bytes=%llu",
                           jobId, entryProgress, totalEntries, static_cast<long long>(elapsedMs),
                           static_cast<unsigned long long>(bytesWritten));
                if (cancelled()) break;
            }
            if (status != ARCHIVE_EOF && ok && !cancelled()) {
                failureReason = "Archive ended before all entries were read.";
                ok = false;
            }
            if (ok) installLog("Archive extraction archive complete: job=%d archive=%zu/%zu",
                               jobId, archiveIndex, sets.size());
        }

        bool wasCancelled = cancelled();
        if (ok && !wasCancelled) {
            for (const auto& set : sets) {
                job->processedKeys.insert(set.key);
                job->processedFiles.insert(job->processedFiles.end(), set.files.begin(), set.files.end());
            }
            // An extracted archive can hold more archives: they get a pass of their own.
            bool more = false;
            for (const auto& set : collectArchiveSets(root_, job->directory, jobId))
                more = more || !job->processedKeys.count(set.key);
            if (more && job->depth < kMaxNestedPasses) {
                ++job->depth;
                installLog("Archive extraction nested archives found: job=%d pass=%d", jobId, job->depth + 1);
                pthread_mutex_lock(&mutex_);
                job->progress.state = ArchiveState::Queued;
                pending_.push_back(jobId);
                pthread_mutex_unlock(&mutex_);
                continue;
            }
            if (more) installLog("Archive extraction nesting limit reached: job=%d passes=%d", jobId, job->depth + 1);
            if (job->mode == 2) {
                for (const auto& file : job->processedFiles) {
                    struct stat info {};
                    if (!regularFile(file, info) || unlink(file.c_str()) != 0) {
                        failureReason = "Could not remove an archive after extraction.";
                        ok = false;
                        break;
                    }
                }
            }
            if (ok) {
                // A download that was cut short, or an empty file, left by an earlier attempt
                // is removed; a complete package is kept.
                std::vector<std::string> removed;
                removeUnfinishedPackages(job->directory, 0, removed);
                for (const auto& path : removed) installLog("Unfinished package removed: job=%d path=%s", jobId, path.c_str());
            }
            if (ok && !appendState(job->directory + "/" + kStateFile, "COMPLETE\n")) {
                failureReason = "Could not save extraction completion.";
                ok = false;
            }
        }
        if (wasCancelled && !appendState(job->directory + "/" + kStateFile, "CANCELLED\n"))
            installLog("Archive extraction state save failed: job=%d reason=cancelled record", jobId);

        pthread_mutex_lock(&mutex_);
        if (wasCancelled) {
            job->progress.state = ArchiveState::Cancelled;
        } else if (ok) {
            job->progress.state = ArchiveState::Complete;
        } else {
            job->progress.state = ArchiveState::Failed;
            if (failureReason.empty()) failureReason = "Extraction stopped before completion.";
            job->progress.error = "Archive extraction failed: " + failureReason;
        }
        pthread_mutex_unlock(&mutex_);

        installLog("Archive extraction %s: job=%d entries=%zu/%zu archives=%zu",
                   wasCancelled ? "cancelled" : ok ? "complete" : "failed", jobId,
                   job->progress.entriesDone, job->progress.entriesTotal, sets.size());
        if (!ok && !wasCancelled)
            installLog("Archive extraction failure: job=%d reason=%s", jobId, failureReason.c_str());
    }
}

} // namespace ns
