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
    };

    std::string root_;
    pthread_mutex_t mutex_;
    pthread_cond_t changed_;
    pthread_t worker_;
    bool started_ = false;
    bool quitting_ = false;
    std::map<int, std::shared_ptr<Job>> jobs_;
    std::vector<int> pending_;

    static void* entry(void*);
    void loop();

public:
    explicit ArchiveExtractor(std::string root);
    ~ArchiveExtractor();
    ArchiveExtractor(const ArchiveExtractor&) = delete;
    ArchiveExtractor& operator=(const ArchiveExtractor&) = delete;

    bool start();
    // retryFailed: start again a job that failed or was cancelled.
    bool enqueue(int jobId, const std::string& directory, int mode, bool retryFailed = false);
    void setPaused(int jobId, bool paused);
    void cancel(int jobId);
    bool snapshot(int jobId, ArchiveProgress& progress);
};

} // namespace ns
