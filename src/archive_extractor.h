#pragma once

#include <pthread.h>
#include <cstdint>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace ns {

enum class ArchiveState { Queued, Extracting, Paused, Complete, Cancelled, Failed };

struct ArchiveProgress {
    int jobId = 0;
    ArchiveState state = ArchiveState::Queued;
    size_t entriesDone = 0;
    size_t entriesTotal = 0;
    // Bytes written to extracted files this run, out of the unpacked size of the files still to extract.
    uint64_t bytesDone = 0;
    uint64_t bytesTotal = 0;
    std::string error;
};

struct ArchiveFile {
    std::string path, name;
    uint64_t bytes = 0;
};

std::vector<ArchiveFile> scanArchiveFiles(const std::string& root, int jobId, const std::string& directory);

// One file inside an archive, as listed before extraction. archive is the archive's
// key (its name, or the stem of a multi-volume set); path is the file's path inside it.
struct ArchiveEntryInfo {
    std::string archive, path;
    uint64_t bytes = 0;
};

// The result of a listing request: ready once the worker has read the headers.
struct ArchiveListing {
    bool ready = false;
    std::vector<ArchiveEntryInfo> entries;
    std::string error;
};

// Names one file for a selection: the value passed to enqueue in chosen.
inline std::string archiveEntryKey(const std::string& archive, const std::string& path) {
    return archive + "\t" + path;
}

class ArchiveExtractor {
    struct Job {
        ArchiveProgress progress;
        std::string directory;
        int mode = 1;
        bool pauseRequested = false;
        bool cancelRequested = false;
        // Archives already extracted by earlier passes, and their files.
        int depth = 0;
        std::set<std::string> processedKeys;
        std::vector<std::string> processedFiles;
        // A listing request reads the headers only; the result goes to listings_.
        bool listOnly = false;
        // A selection extracts only the files in chosen; the rest are skipped.
        bool selective = false;
        std::set<std::string> chosen;
    };

    std::string root_;
    pthread_mutex_t mutex_;
    pthread_cond_t changed_;
    pthread_t worker_;
    bool started_ = false;
    bool quitting_ = false;
    std::map<int, std::shared_ptr<Job>> jobs_;
    std::map<int, ArchiveListing> listings_;
    std::vector<int> pending_;

    static void* entry(void*);
    void loop();
    void list(int jobId, const std::shared_ptr<Job>& job);

public:
    explicit ArchiveExtractor(std::string root);
    ~ArchiveExtractor();
    ArchiveExtractor(const ArchiveExtractor&) = delete;
    ArchiveExtractor& operator=(const ArchiveExtractor&) = delete;

    bool start();
    // retryFailed: start again a job that failed or was cancelled.
    // chosen: archiveEntryKey() names of the files to extract; null extracts everything.
    bool enqueue(int jobId, const std::string& directory, int mode, bool retryFailed = false,
                 const std::vector<std::string>* chosen = nullptr);
    // Reads the file list of the folder's archives on the worker thread. Refused while
    // the job is extracting. Read the answer with listing().
    bool requestListing(int jobId, const std::string& directory);
    // Returns false until a listing was requested for jobId.
    bool listing(int jobId, ArchiveListing& out);
    void forgetListing(int jobId);
    void setPaused(int jobId, bool paused);
    void cancel(int jobId);
    bool snapshot(int jobId, ArchiveProgress& progress);
};

} // namespace ns
