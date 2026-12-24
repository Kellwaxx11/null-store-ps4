#pragma once

#include "catalog.h"
#include "torrent.h"

#include <algorithm>
#include <cstdlib>
#include <string>

// -----------------------------------------------------------------------------
// The torrent client's settings: "<name>=<index>" lines in <data>/torrent.txt.
// Each setting is a short list of choices (index 0 is the default). The store
// writes the file; the download worker reads it when a transfer starts.
// -----------------------------------------------------------------------------
namespace ns {

enum TorrentRow {
    TORRENT_ACTIVE, // a number (1..99), not a list: see torrentNumeric()
    TORRENT_UPLOAD,
    TORRENT_SEED,
    TORRENT_DOWN_LIMIT,
    TORRENT_UP_LIMIT,
    TORRENT_CONNECTIONS,
    TORRENT_DHT,
    TORRENT_PORT_FORWARD,
    TORRENT_ENCRYPTION,
    TORRENT_NO_PEERS,
    TORRENT_STALL,
    TORRENT_DIRECT_STREAMS,
    TORRENT_EXTRACT_ARCHIVES,
    TORRENT_PACKAGE_SOURCE,
    TORRENT_INSTALL_CLEANUP,
    TORRENT_COUNT
};

struct TorrentChoice {
    const char* label;
    uint32_t value;
};

struct TorrentSetting {
    const char* key;
    const char* title;
    int count;
    TorrentChoice choices[6];
};

constexpr uint32_t kKiB = 1024, kMiB = 1024 * 1024;

// Downloads running at once: a number from kActiveMin to kActiveMax. Cross jumps to the next preset, the D-pad steps by one.
constexpr int kActiveMin = 1, kActiveMax = 99, kActiveDefault = 2;
constexpr int kActivePresets[] = { 1, 2, 3, 5, 10, 20, 50, 99 };
inline bool torrentNumeric(int row)
{
    return row == TORRENT_ACTIVE;
}

inline const TorrentSetting& torrentSetting(int row)
{
    static const TorrentSetting table[TORRENT_COUNT] = {
        { "active", "Active downloads", 0, {} },
        { "upload", "Upload to peers", 2, { { "On", 1 }, { "Off  \xC2\xB7  download only", 0 } } },
        { "seed", "Seed when finished", 5,
          { { "Off", 0 }, { "Until ratio 1.0", 100 }, { "Until ratio 2.0", 200 }, { "For 30 minutes", 30 },
            { "For 2 hours", 120 } } },
        { "down-limit", "Download speed limit", 6,
          { { "Unlimited", 0 }, { "1 MB/s", kMiB }, { "2 MB/s", 2 * kMiB }, { "5 MB/s", 5 * kMiB },
            { "10 MB/s", 10 * kMiB }, { "20 MB/s", 20 * kMiB } } },
        { "up-limit", "Upload speed limit", 5,
          { { "Unlimited", 0 }, { "128 KB/s", 128 * kKiB }, { "512 KB/s", 512 * kKiB }, { "1 MB/s", kMiB },
            { "5 MB/s", 5 * kMiB } } },
        { "max-conn", "Peer connections", 6,
          { { "60", 60 }, { "100", 100 }, { "40", 40 }, { "20", 20 }, { "10", 10 }, { "Unlimited", 0 } } },
        { "dht", "DHT peer lookup", 2, { { "On", 1 }, { "Off", 0 } } },
        { "port-forward", "Port forwarding (NAT-PMP / UPnP)", 2, { { "On", 1 }, { "Off", 0 } } },
        { "encryption", "Encryption", 4,
          { { "Plain first", 0 }, { "Encrypted first", 1 }, { "Encrypted only", 2 }, { "Off", 3 } } },
        { "no-peers", "Give up when no peers found", 5,
          { { "10 min", 10 }, { "5 min", 5 }, { "20 min", 20 }, { "30 min", 30 }, { "1 hour", 60 } } },
        { "stall", "Give up when no data arrives", 4,
          { { "30 min", 30 }, { "10 min", 10 }, { "1 hour", 60 }, { "2 hours", 120 } } },
        { "debrid-streams", "Direct connections", 4,
          { { "6", 6 }, { "8", 8 }, { "12", 12 }, { "16", 16 } } },
        { "extract-archives", "Extract archives", 3,
          { { "Off", 0 }, { "Extract", 1 }, { "Extract and delete the archive", 2 } } },
        { "package-source", "Package downloads", 2,
          { { "NULL_store downloader", 0 }, { "PS4 system downloader (SceBgft)", 1 } } },
        { "install-cleanup", "After install", 2,
          { { "Keep files", 0 }, { "Delete package and download folder", 1 } } },
    };
    return table[std::max(0, std::min(TORRENT_COUNT - 1, row))];
}

// The chosen index of every setting (the value itself for a numeric one).
struct TorrentSettings {
    int choice[TORRENT_COUNT] = {};

    TorrentSettings()
    {
        choice[TORRENT_ACTIVE] = kActiveDefault;
    }
    std::string label(int row) const
    {
        if (torrentNumeric(row)) return std::to_string(choice[row]);
        const TorrentSetting& s = torrentSetting(row);
        return s.choices[std::max(0, std::min(s.count - 1, choice[row]))].label;
    }
    void next(int row)
    {
        if (torrentNumeric(row)) { // the next preset above the value, then round to the first
            int next = kActivePresets[0];
            for (int preset : kActivePresets) {
                if (preset > choice[row]) {
                    next = preset;
                    break;
                }
            }
            choice[row] = next;
            return;
        }
        choice[row] = (choice[row] + 1) % torrentSetting(row).count;
    }
    // One step down or up on a numeric setting; the others ignore it.
    void step(int row, int delta)
    {
        if (torrentNumeric(row)) choice[row] = std::max(kActiveMin, std::min(kActiveMax, choice[row] + delta));
    }
    int activeDownloads() const
    {
        return std::max(kActiveMin, std::min(kActiveMax, choice[TORRENT_ACTIVE]));
    }
};

inline std::string torrentSettingsText(const TorrentSettings& settings)
{
    std::string text;
    for (int i = 0; i < TORRENT_COUNT; ++i) {
        text += std::string(torrentSetting(i).key) + "=" + std::to_string(settings.choice[i]) + "\n";
    }
    return text;
}

// Unknown names are skipped and an index out of range falls back to the default.
inline TorrentSettings parseTorrentSettings(const std::string& text)
{
    TorrentSettings settings;
    for (size_t from = 0; from < text.size();) {
        size_t end = text.find('\n', from);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(from, end - from);
        const size_t equals = line.find('=');
        if (equals != std::string::npos) {
            const std::string name = line.substr(0, equals);
            const int value = atoi(line.c_str() + equals + 1);
            for (int i = 0; i < TORRENT_COUNT; ++i) {
                if (name == torrentSetting(i).key) {
                    settings.choice[i] = torrentNumeric(i)
                                             ? (value >= kActiveMin && value <= kActiveMax ? value : kActiveDefault)
                                             : (value >= 0 && value < torrentSetting(i).count ? value : 0);
                }
            }
        }
        from = end + 1;
    }
    return settings;
}

inline TorrentSettings loadTorrentSettings(const std::string& dataRoot)
{
    return parseTorrentSettings(readFile(dataRoot + "/torrent.txt"));
}

inline bool saveTorrentSettings(const std::string& dataRoot, const TorrentSettings& settings)
{
    return writeFile(dataRoot + "/torrent.txt", torrentSettingsText(settings));
}

// What the engine is given.
inline torrent_options torrentOptions(const TorrentSettings& settings)
{
    auto value = [&](int row) {
        const TorrentSetting& s = torrentSetting(row);
        return s.choices[std::max(0, std::min(s.count - 1, settings.choice[row]))].value;
    };
    torrent_options options = {};
    options.upload = static_cast<int>(value(TORRENT_UPLOAD));
    options.down_limit = value(TORRENT_DOWN_LIMIT);
    options.up_limit = value(TORRENT_UP_LIMIT);
    options.max_conn = static_cast<int>(value(TORRENT_CONNECTIONS));
    options.dht = static_cast<int>(value(TORRENT_DHT));
    options.port_forward = static_cast<int>(value(TORRENT_PORT_FORWARD));
    options.encryption = static_cast<int>(value(TORRENT_ENCRYPTION));
    options.no_peers_minutes = value(TORRENT_NO_PEERS);
    options.stall_minutes = value(TORRENT_STALL);
    options.direct_streams = value(TORRENT_DIRECT_STREAMS);
    options.package_source = value(TORRENT_PACKAGE_SOURCE);
    const int seed = settings.choice[TORRENT_SEED];
    options.seed_mode = seed == 0 ? 0 : seed <= 2 ? 1 : 2;
    options.seed_value = value(TORRENT_SEED);
    if (!options.upload) options.seed_mode = 0; // nothing to seed with uploading off
    return options;
}

} // namespace ns
