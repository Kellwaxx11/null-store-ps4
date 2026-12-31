#pragma once
#include "download_model.h"
#include "download_paths.h"
#include "queue_store.h"
#include "torrent.h"
#include <algorithm>
#include <climits>
#include <dirent.h>
#include <functional>
#include <map>
#include <set>

namespace downloadQueue {
inline bool number(const std::string& text, uint64_t max, uint64_t& value) {
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) return false;
    char* end;
    errno = 0;
    value = strtoull(text.c_str(), &end, 10);
    return errno != ERANGE && *end == 0 && value <= max;
}
inline bool hashValid(const std::string& hash) {
    return hash.size() == 40 && hash.find_first_not_of("0123456789abcdef") == std::string::npos;
}
inline bool localTorrent(const DownloadRow& row) {
    return row.gameId == 0 && hashValid(row.infoHash) && row.url == "urn:btih:" + row.infoHash;
}

inline bool parseRow(const std::string& root, const std::string& line, DownloadRow& row) {
    if (line.find('\0') != std::string::npos || line.find('\r') != std::string::npos) return false;
    std::vector<std::string> f;
    size_t from = 0;
    for (;;) {
        auto end = line.find('\t', from);
        f.push_back(line.substr(from, end - from));
        if (end == std::string::npos) break;
        if (f.size() >= 13) return false;
        from = end + 1;
    }
    uint64_t id, game, state;
    if (f.size() < 8 || !number(f[0], 1000000, id) || !id || !number(f[1], INT_MAX, game) ||
        !number(f[4], 6, state) || !number(f[5], UINT64_MAX, row.done) || !number(f[6], UINT64_MAX, row.total)) return false;
    row.id = static_cast<int>(id);
    row.gameId = static_cast<int>(game);
    row.title = f[2];
    row.url = f[3];
    row.infoHash = f.size() > 9 ? f[9] : "";
    if (!row.infoHash.empty() && !hashValid(row.infoHash)) return false;
    if (!localTorrent(row) && (!game || row.url.compare(0, 8, "https://") || urlHost(row.url).empty() ||
                               row.url.find_first_of("\r\n\t ") != std::string::npos)) return false;
    for (size_t i = 10; i < std::min<size_t>(12, f.size()); ++i)
        if (f[i] != "0" && f[i] != "1") return false;
    row.error = f[7];
    if (f.size() > 8 && sourceURL(f[8])) row.page = f[8];
    row.removed = f.size() > 10 && f[10] == "1";
    row.deleteFiles = f.size() > 11 && f[11] == "1";
    row.outputDir = f.size() > 12 && !f[12].empty() ? migratedDownloadPath(root, f[12]) : defaultDownloadDir(root, row.id);
    if (localTorrent(row) && f.size() == 13 && f[12].empty()) row.outputDir.clear();
    else if (!validDownloadDir(root, row.id, row.outputDir)) return false;
    if (row.done > row.total) row.done = 0;
    row.state = DownloadState(state);
    if (row.state == DownloadState::Active) row.state = DownloadState::Queued;
    if (row.state == DownloadState::Pausing) row.state = DownloadState::Paused;
    if (row.deleteFiles || (row.removed && row.state != DownloadState::Complete)) row.state = DownloadState::Cancelled;
    row.phase = row.deleteFiles ? "Delete pending; waiting for worker" :
        row.state == DownloadState::Queued ? "Resuming saved download; checking existing pieces" :
        row.state == DownloadState::Paused ? "Paused by you. Press X to resume." : stateName(row.state);
    return true;
}

inline std::string serialize(const std::vector<DownloadRow>& jobs) {
    auto field = [](std::string s) {
        for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        return s;
    };
    std::string s;
    for (const auto& j : jobs) {
        s += std::to_string(j.id)+"\t"+std::to_string(j.gameId)+"\t"+field(j.title)+"\t"+field(j.url)+"\t"+
            std::to_string(int(j.verify ? DownloadState::Complete : j.state))+"\t"+std::to_string(j.done)+"\t"+std::to_string(j.total)+"\t"+
            field(j.error)+"\t"+field(j.page)+"\t"+field(j.infoHash)+"\t"+(j.removed?"1":"0")+"\t"+
            (j.deleteFiles?"1":"0")+"\t"+field(j.outputDir)+"\n";
    }
    return s;
}

using Rows = std::map<int, DownloadRow>;
// Keep only complete lines. A crash can leave any prefix of the final row.
inline bool parseRows(const std::string& root, const std::string& payload, Rows& rows) {
    bool clean = true;
    for (size_t from = 0; from < payload.size();) {
        auto end = payload.find('\n', from);
        if (end == std::string::npos) return false;
        DownloadRow row;
        if (!parseRow(root, payload.substr(from, end - from), row) || rows.size() >= 512 ||
            !rows.emplace(row.id, row).second) clean = false;
        from = end + 1;
    }
    return clean;
}
inline bool snapshot(const std::string& root, const std::string& bytes, Rows& rows) {
    std::string payload;
    return decodeQueue(bytes, payload) && parseRows(root, payload, rows);
}

inline bool listDirectory(const std::string& path, const std::function<void(const std::string&)>& visit) {
    DIR* dir = opendir(path.c_str());
    if (!dir) return errno == ENOENT;
    for (;;) {
        errno = 0;
        auto* entry = readdir(dir);
        if (!entry) {
            const bool ok = errno == 0;
            closedir(dir);
            return ok;
        }
        visit(entry->d_name);
    }
}
inline std::string existingDestination(const std::string& root, int id, bool useSelectedFolder = false) {
    std::string base;
    std::set<std::string> dirs{defaultDownloadDir(root,id)};
    if (readQueueFile(root + "/download-location.txt", base) == 1) {
        while (!base.empty() && (base.back() == '\r' || base.back() == '\n')) base.pop_back();
        base = migratedDownloadPath(root, base);
        if (validDownloadBase(root,base)) {
            const auto selected = base + "/downloads/" + std::to_string(id);
            if (useSelectedFolder && downloadDirectoryChain(selected)) return selected;
            dirs.insert(selected);
        }
    }
    std::string result;
    for (const auto& dir : dirs) {
        if (!downloadDirectoryChain(dir)) continue;
        if (!result.empty()) return {};
        result = dir;
    }
    return result;
}
inline int manifestEntry(void* opaque, const char* path, uint64_t size) {
    auto& row = *static_cast<DownloadRow*>(opaque);
    if (row.title.empty()) row.title = std::string(path).substr(0, std::string(path).find('/'));
    row.total += size;
    return 0;
}
inline bool archiveQueues(const std::string& root, int primary, const std::string& mainBytes,
                          int backup, const std::string& backupBytes) {
    if (!primary && !backup) return true;
    // A failed repair can be retried by either queue owner. Reuse an exact
    // archive and never overwrite a different original.
    auto tag = [](int present, const std::string& bytes) {
        return present ? std::to_string(bytes.size()) + "-" + std::to_string(queueChecksum(bytes)) : "absent";
    };
    const auto dir = root + "/queue-recovery-" + tag(primary,mainBytes) + "-" + tag(backup,backupBytes);
    if (mkdir(dir.c_str(), 0755) && errno != EEXIST) return false;
    if (!downloadDirectoryChain(dir)) return false;
    auto keep = [&](const char* name, const std::string& bytes) {
        const auto file = dir + "/" + name;
        std::string existing;
        const int found = readQueueFile(file, existing);
        return found == 1 ? existing == bytes : found == 0 && durableReplace(file, bytes, 0644);
    };
    return (!primary || keep("downloads.tsv", mainBytes)) && (!backup || keep("downloads.tsv.bak", backupBytes));
}

inline bool load(const std::string& root, std::vector<DownloadRow>& jobs, int& nextId, std::string& error) {
    const std::string path = root + "/downloads.tsv";
    std::string mainBytes, backupBytes;
    int primary = readQueueFile(path, mainBytes);
    Rows records;
    if (primary < 0) { error = "Cannot read saved queue. Check access to the download folder."; return false; }
    bool healthy = primary && snapshot(root, mainBytes, records);

    // Reserve orphaned IDs even after a partial recovery and a later restart.
    // A new enqueue writes metadata before it first saves the queue.
    std::set<int> torrents;
    const std::string metadataDir = root + "/torrents";
    if (!listDirectory(metadataDir, [&](const std::string& name) {
        size_t at = name.find(".torrent");
        uint64_t id;
        if (at == std::string::npos || !number(name.substr(0, at), 1000000, id) || !id ||
            std::to_string(id) != name.substr(0, at)) return;
        nextId = std::max(nextId, static_cast<int>(id + 1));
        if (name.size() == at + 8) torrents.insert(static_cast<int>(id));
    })) { error = "Cannot read the saved torrent directory."; return false; }

    if (!healthy) {
        records.clear();
        int backup = readQueueFile(path + ".bak", backupBytes);
        if (backup < 0) { error = "Cannot read queue backup. Check access to the download folder."; return false; }
        struct Candidate { std::string name; int64_t seconds, nanos; };
        std::vector<Candidate> candidates;
        if (!listDirectory(root, [&](const std::string& name) {
            if (name != "downloads.tsv.bak" && name != "downloads.tsv.tmp" && name != "downloads.tsv.bak.tmp" &&
                name.find("downloads.tsv.tmp-") != 0 && name.find("downloads.tsv.bak.tmp-") != 0) return;
            struct stat st{};
            if (portalPathInfo((root+"/"+name).c_str(), &st) || !S_ISREG(st.st_mode)) return;
#if defined(__APPLE__) && defined(PORTAL_HOST)
            candidates.push_back({name, st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec});
#elif defined(_WIN32)
            candidates.push_back({name, st.st_mtime, 0});
#else
            candidates.push_back({name, st.st_mtim.tv_sec, st.st_mtim.tv_nsec});
#endif
        })) { error = "Cannot inspect download queue snapshots."; return false; }
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
            if (a.seconds != b.seconds) return a.seconds > b.seconds;
            if (a.nanos != b.nanos) return a.nanos > b.nanos;
            return a.name < b.name;
        });
        bool validSnapshot = false;
        for (const auto& candidate : candidates) {
            std::string bytes;
            if (candidate.name == "downloads.tsv.bak") bytes = backupBytes;
            else if (readQueueFile(root+"/"+candidate.name, bytes) != 1 || bytes.compare(0,16,"PORTAL_QUEUE_V2\t")) continue;
            Rows found;
            if (snapshot(root, bytes, found)) {
                records.swap(found);
                validSnapshot = true;
                break;
            }
        }
        if (!primary && !backup && candidates.empty() && torrents.empty()) return true;

        Rows fragments, backupFragments;
        parseRows(root, mainBytes, fragments);
        parseRows(root, backupBytes, backupFragments);
        // Two independent snapshots can also establish the identity and folder
        // of a queued item whose torrent had not yet been fetched.
        for (const auto& item : fragments) {
            const auto other = backupFragments.find(item.first);
            if (records.count(item.first) || torrents.count(item.first) || other == backupFragments.end()) continue;
            const auto& row = item.second;
            if (row.url == other->second.url && row.gameId == other->second.gameId && row.infoHash == other->second.infoHash &&
                row.outputDir == other->second.outputDir && (sourceURL(row.url) || isDiagnosticTorrent(row.url)))
                records.emplace(item.first, row);
        }
        fragments.insert(backupFragments.begin(), backupFragments.end());
        for (int id : torrents) {
            if (records.count(id)) continue;
            std::string bytes;
            if (readQueueFile(metadataDir+"/"+std::to_string(id)+".torrent", bytes) != 1 || bytes.size() > 8*1024*1024) continue;
            const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
            char hash[41];
            DownloadRow row;
            if (torrent_identity(data, bytes.size(), hash) || torrent_list_files(data, bytes.size(), manifestEntry, &row)) continue;
            const auto fragment = fragments.find(id);
            if (fragment != fragments.end() && fragment->second.infoHash == hash &&
                (downloadDirectoryChain(fragment->second.outputDir) ||
                 (backupFragments.count(id) && backupFragments.at(id).outputDir == fragment->second.outputDir &&
                  backupFragments.at(id).infoHash == hash))) {
                row = fragment->second;
            } else {
                row.id = id;
                row.infoHash = hash;
                row.url = "urn:btih:" + row.infoHash;
                row.outputDir = existingDestination(root,id);
            }
            records.emplace(id, std::move(row));
        }
        if (records.empty() && !validSnapshot) {
            error = "Cannot reconstruct the download queue. Keep the queue files, torrents and original download folders; reconnect the download drive and reopen the store.";
            return false;
        }
        if (records.size() > 512 || std::count_if(records.begin(), records.end(),
                [](const auto& item) { return !item.second.removed; }) > 128) {
            error = "Recovered queue exceeds the supported size. The original files have been preserved.";
            return false;
        }
        if (!archiveQueues(root, primary, mainBytes, backup, backupBytes)) {
            error = "Could not back up the damaged queue. Check free space and permissions.";
            return false;
        }
    }
    for (auto& item : records) {
        auto& row = item.second;
        if (!healthy) {
            row.deleteFiles = false;
            // Every piece of a finished download was hashed before it was saved as
            // Complete. Keep it installable; the user can verify its files by hand.
            if (!row.removed && row.state == DownloadState::Complete && row.total && row.done == row.total &&
                !row.infoHash.empty() && !row.outputDir.empty()) {
                nextId = std::max(nextId, row.id + 1);
                jobs.push_back(std::move(row));
                continue;
            }
            row.state = row.removed ? DownloadState::Cancelled : DownloadState::Paused;
            // A count from a damaged queue proves nothing: only a new check may finish the download.
            if (row.total && row.done >= row.total) row.done = row.total - 1;
            row.error = row.outputDir.empty() ? "Recovered torrent. Select its original download location in Settings, then press X." :
                "Recovered saved queue. Press X to check the files and resume.";
            row.phase = "Recovered download";
        }
        nextId = std::max(nextId, row.id + 1);
        jobs.push_back(std::move(row));
    }
    if (!healthy && !saveQueue(path, serialize(jobs), 0644)) {
        jobs.clear();
        error = "Could not save the recovered download queue. Check free space and permissions.";
        return false;
    }
    return true;
}
} // namespace downloadQueue
