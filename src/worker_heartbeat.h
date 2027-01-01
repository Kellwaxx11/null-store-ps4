#pragma once

#include "queue_store.h"
#include <charconv>
#include <ctime>

inline std::string workerHeartbeatPath(const std::string& root, bool probe) {
    return root + (probe ? "/worker-probe.heartbeat" : "/worker.heartbeat");
}

inline bool publishWorkerHeartbeat(const std::string& root, const char* build, unsigned sequence, bool probe) {
    const auto time = static_cast<long long>(std::time(nullptr));
    const auto payload = std::string(build) + "\t" + std::to_string(getpid()) + "\t" +
        std::to_string(sequence) + "\t" + std::to_string(time) + "\n";
    // Only a running system reads this, so it does not wake the drive every few seconds.
    return replaceFile(workerHeartbeatPath(root, probe), payload, 0644, false);
}

inline std::string currentProbeHeartbeat(const std::string& root, const std::string& build) {
    std::string record;
    if (build.empty() || readQueueFile(workerHeartbeatPath(root, true), record) != 1 ||
        record.compare(0, build.size() + 1, build + "\t") != 0) return {};
    const char* position = record.data() + build.size() + 1;
    const char* end = record.data() + record.size();
    const auto field = [&](auto& value, char delimiter) {
        const auto result = std::from_chars(position, end, value);
        if (result.ec != std::errc{} || result.ptr == end || *result.ptr != delimiter) return false;
        position = result.ptr + 1;
        return true;
    };
    unsigned pid = 0, sequence = 0;
    long long time = 0;
    if (!field(pid, '\t') || !field(sequence, '\t') || !field(time, '\n') || position != end || !pid || !sequence)
        return {};
    const auto now = static_cast<long long>(std::time(nullptr));
    return time > 0 && time <= now && now - time <= 6 ? record : std::string();
}
