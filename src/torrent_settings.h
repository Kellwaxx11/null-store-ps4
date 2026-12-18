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
    TORRENT_UPLOAD,
    TORRENT_SEED,
    TORRENT_DOWN_LIMIT,
    TORRENT_UP_LIMIT,
    TORRENT_CONNECTIONS,
    TORRENT_DHT,
    TORRENT_PORT_FORWARD,
    TORRENT_ENCRYPTION,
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

inline const TorrentSetting& torrentSetting(int row)
{
    static const TorrentSetting table[TORRENT_COUNT] = {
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
        { "max-conn", "Peer connections", 4, { { "60", 60 }, { "40", 40 }, { "20", 20 }, { "10", 10 } } },
        { "dht", "DHT peer lookup", 2, { { "On", 1 }, { "Off", 0 } } },
        { "port-forward", "Port forwarding (NAT-PMP / UPnP)", 2, { { "On", 1 }, { "Off", 0 } } },
        { "encryption", "Encryption", 4,
          { { "Plain first", 0 }, { "Encrypted first", 1 }, { "Encrypted only", 2 }, { "Off", 3 } } },
    };
    return table[std::max(0, std::min(TORRENT_COUNT - 1, row))];
}

// The chosen index of every setting.
struct TorrentSettings {
    int choice[TORRENT_COUNT] = {};

    const char* label(int row) const
    {
        const TorrentSetting& s = torrentSetting(row);
        return s.choices[std::max(0, std::min(s.count - 1, choice[row]))].label;
    }
    void next(int row)
    {
        choice[row] = (choice[row] + 1) % torrentSetting(row).count;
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
                    settings.choice[i] = value >= 0 && value < torrentSetting(i).count ? value : 0;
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
    const int seed = settings.choice[TORRENT_SEED];
    options.seed_mode = seed == 0 ? 0 : seed <= 2 ? 1 : 2;
    options.seed_value = value(TORRENT_SEED);
    if (!options.upload) options.seed_mode = 0; // nothing to seed with uploading off
    return options;
}

} // namespace ns
