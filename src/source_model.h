#pragma once
// The store and download worker use the same catalogue source definitions.
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <cstdlib>
#include <cctype>

struct SourceShape {
    // Selector for one repeated card. "tag", ".class", "tag.class" or "#id".
    std::string item;
    // Selectors for text inside the card, resolved with the same syntax.
    std::string title;
    std::string size;
    // Where a card's artwork lives: attribute names tried in order.
    std::vector<std::string> imageAttributes;
    // A card anchor is a download when it carries one of these classes...
    std::vector<std::string> linkClasses;
    // ...or when the resolved URL contains one of these markers.
    std::vector<std::string> linkMarkers;
    // "attr=value" pairs that mark a gated, paid or delayed link.
    std::vector<std::string> blocked;
};

// Listed: a built-in site read by its shape, like a custom source.
// Api: a built-in index that answers with JSON rows (name, info_hash, size).
// Rss: a built-in index that answers with an RSS feed of magnet links.
enum class SourceKind { Custom, PS4Torrent, GameTorrent, LoveGames, Listed, Api, Rss };

struct Source {
    std::string id;                        // slug, used for cache file names
    std::string label;                     // shown in the UI
    std::string base;                      // "https://host", optionally with a port
    std::string listing;                   // path for page 1
    std::string pageListing;               // path template for page N, "{page}"
    int maxPages = 20;
    bool enabled = true;
    // A torrent index: its game pages hold no picture, title ID or size
    // that the listing does not have, so the store does not read them.
    bool index = false;
    int pageDelayMs = 350;                 // pause between two listing pages
    // Searches to run instead of pages: page N puts queries[N-1] in the
    // "{query}" token of the listing path.
    std::vector<std::string> queries;
    SourceShape shape;
    SourceKind kind = SourceKind::Custom;
};

class SourceTable {
public:
    std::vector<Source> items;
    // 1-based index of the source owning this URL, 0 when unowned.
    int indexForURL(const std::string& url) const;
    int indexForId(const std::string& id) const;
    const Source* at(int index) const;
    std::string origin(int index) const;
    std::string label(int index) const;
    std::string listingURL(int index, int page) const;
    std::string resolve(int index, const std::string& reference) const;
    bool owns(int index, const std::string& url) const;
    bool empty() const { return items.empty(); }
};

inline const SourceTable& builtInSources() {
    static const SourceTable defaults = [] {
        SourceTable table;
        auto add = [&](SourceKind kind, const char* id, const char* label, const char* base,
                       const char* first, const char* later) {
            Source s;
            s.kind = kind;
            s.id = id;
            s.label = label;
            s.base = base;
            s.listing = first;
            s.pageListing = later;
            s.maxPages = 500;
            s.shape.imageAttributes = {"data-src", "src"};
            s.shape.linkClasses = {"dl__btn", "download_button_like_stat"};
            s.shape.linkMarkers = {"do=download", ".torrent"};
            s.shape.blocked = {"data-gt-gated=1", "data-gt-allowed=0"};
            table.items.push_back(s);
        };
        add(SourceKind::PS4Torrent, "ps4torrent", "PS4 Torrent", "https://ps4torrent.net",
            "/", "/page/{page}/");
        add(SourceKind::GameTorrent, "gametorrent", "GameTorrent", "https://gametorrent.org",
            "/category/playstation-4/", "/category/playstation-4/page/{page}/");
        add(SourceKind::LoveGames, "love-games", "Love Games", "https://love-games1.net",
            "/load/igry_dlja_konsolej/igry_dlja_playstation_4/42",
            "/load/igry_dlja_konsolej/igry_dlja_playstation_4/42-{page}");
        {
            // Public torrent index. Its game pages carry a magnet link.
            Source s;
            s.kind = SourceKind::Listed;
            s.id = "bitsearch";
            s.label = "BitSearch";
            s.base = "https://bitsearch.eu";
            s.listing = "/search?q=ps4&category=6";
            s.pageListing = "/search?q=ps4&category=6&page={page}";
            s.maxPages = 20;  // the site serves no more than 20 result pages
            s.shape.item = "div.torrent-result-card";
            s.shape.title = "h3";
            table.items.push_back(s);
        }
        {
            // The Pirate Bay through its JSON API. It has no PS4 category:
            // the store searches the PlayStation category (403) for "ps4".
            // The API returns one result set without pages.
            Source s;
            s.kind = SourceKind::Api;
            s.id = "piratebay";
            s.index = true;
            s.label = "The Pirate Bay";
            s.base = "https://apibay.org";
            s.listing = "/q.php?q=ps4&cat=403";
            s.maxPages = 1;
            table.items.push_back(s);
        }
        {
            // Torrents-CSV: an open torrent database with a JSON search API.
            // Each answer names the cursor of the next page ("next").
            Source s;
            s.kind = SourceKind::Api;
            s.id = "torrentscsv";
            s.index = true;
            s.label = "Torrents-CSV";
            s.base = "https://torrents-csv.com";
            s.listing = "/service/search?q=ps4&size=25";
            s.pageListing = "/service/search?q=ps4&size=25&after={cursor}";
            s.maxPages = 20;
            table.items.push_back(s);
        }
        {
            // BTDigg: a DHT search engine. It counts result pages from 0 and
            // its torrent pages carry the magnet link. It knows no seeder counts.
            Source s;
            s.kind = SourceKind::Listed;
            s.id = "btdigg";
            s.label = "BTDigg";
            s.base = "https://btdig.com";
            s.listing = "/search?q=ps4+pkg&p=0&order=0";
            s.pageListing = "/search?q=ps4+pkg&p={page0}&order=0";
            // The site answers with a CAPTCHA page (HTTP 200) after about 60
            // requests in a short time: few pages, read slowly.
            s.maxPages = 10;
            s.pageDelayMs = 1500;
            s.index = true;
            s.shape.item = "div.one_result";
            s.shape.title = "div.torrent_name";
            s.shape.size = "span.torrent_size";
            table.items.push_back(s);
        }
        {
            // BT4G: a DHT search engine. Only its RSS feed is open to the
            // console; each item is a release name with its magnet link.
            Source s;
            s.kind = SourceKind::Rss;
            s.id = "bt4g";
            s.label = "BT4G";
            s.base = "https://bt4gprx.com";
            // The feed has one page of 15 items per search, so the store
            // runs several searches.
            s.listing = "/search?q={query}&page=rss";
            s.queries = {"ps4+pkg", "ps4+pkg&orderby=seeders", "ps4+cusa", "PS4-DUPLEX", "PS4-PRELUDE",
                         "PS4-UNLiMiTED", "SuperPSX+ps4"};
            s.maxPages = static_cast<int>(s.queries.size());
            s.pageDelayMs = 1000;
            s.index = true;
            table.items.push_back(s);
        }
        return table;
    }();
    return defaults;
}

struct SourceRegistry {
    std::mutex mutex;
    std::shared_ptr<const SourceTable> current = std::make_shared<SourceTable>(builtInSources());
};
inline SourceRegistry& sourceRegistry() {
    static SourceRegistry registry;
    return registry;
}
inline std::shared_ptr<const SourceTable> sourceSnapshot() {
    auto& registry = sourceRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    return registry.current;
}
inline void replaceSources(const SourceTable& next) {
    auto copy = std::make_shared<SourceTable>(next);
    auto& registry = sourceRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.current = std::move(copy);
}

// A magnet link names a torrent by hash; the engine reads its metadata from peers.
inline bool isMagnetLink(const std::string& url) {
    static const char prefix[] = "magnet:?";
    if (url.size() <= 8 || url.size() > 4096) return false;
    for (size_t i = 0; i < 8; ++i) if (tolower((unsigned char)url[i]) != prefix[i]) return false;
    return url.find("xt=urn:btih:") != std::string::npos || url.find("xt=URN:BTIH:") != std::string::npos;
}

inline std::string urlHost(const std::string& url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) return "";
    size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#", start);
    std::string host = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
    for (auto& c : host) c = (char)tolower((unsigned char)c);
    return host;
}

inline std::string urlOrigin(const std::string& url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) return "";
    size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#", start);
    return end == std::string::npos ? url : url.substr(0, end);
}

inline bool localHttpHost(std::string host) {
    for (char& c : host) c = (char)tolower((unsigned char)c);
    if (host.find('@') != std::string::npos || host.empty()) return false;
    // HTTP is accepted only for private/loopback IPv4 addresses and mDNS
    // names in the reserved .local namespace.
    const auto colon = host.rfind(':');
    if (colon != std::string::npos) {
        if (host.find(':') != colon) return false; // no unbracketed IPv6
        host.resize(colon);
    }
    if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0) {
        bool labelStart = true;
        for (char c : host) {
            if (c == '.') {
                if (labelStart) return false;
                labelStart = true;
            } else if (isalnum((unsigned char)c) || c == '-') {
                if (labelStart && c == '-') return false;
                labelStart = false;
            } else return false;
        }
        return !labelStart && host[host.size() - 7] != '-';
    }
    unsigned octets[4] = {};
    size_t pos = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= host.size() || !isdigit((unsigned char)host[pos])) return false;
        unsigned value = 0;
        while (pos < host.size() && isdigit((unsigned char)host[pos])) {
            value = value * 10 + (unsigned)(host[pos++] - '0');
            if (value > 255) return false;
        }
        octets[i] = value;
        if (i < 3) {
            if (pos >= host.size() || host[pos++] != '.') return false;
        }
    }
    if (pos != host.size()) return false;
    return octets[0] == 10 || octets[0] == 127 ||
           (octets[0] == 172 && octets[1] >= 16 && octets[1] <= 31) ||
           (octets[0] == 192 && octets[1] == 168) ||
           (octets[0] == 169 && octets[1] == 254);
}

inline bool supportedSourceOrigin(const std::string& origin) {
    if (origin.compare(0, 8, "https://") == 0) return !urlHost(origin).empty();
    return origin.compare(0, 7, "http://") == 0 && localHttpHost(urlHost(origin));
}

inline std::string trimmedOrigin(std::string base) {
    while (!base.empty() && base.back() == '/') base.pop_back();
    for (char& c : base) c = (char)tolower((unsigned char)c);
    return base;
}

inline bool sameHost(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    if (a == b) return true;
    if (a.size() > 4 && a.compare(0, 4, "www.") == 0) return a.substr(4) == b;
    if (b.size() > 4 && b.compare(0, 4, "www.") == 0) return a == b.substr(4);
    return false;
}

inline std::string sourceSlug(const std::string& raw) {
    std::string out;
    for (size_t i = 0; i < raw.size() && out.size() < 32; ++i) {
        unsigned char c = (unsigned char)raw[i];
        if (isalnum(c)) out += (char)tolower(c);
        else if (c == '-' || c == '_' || c == ' ') { if (!out.empty() && out.back() != '-') out += '-'; }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

// Stable identity for a game that has no numeric id in its URL. FNV-1a, 31 bits,
// never zero so it can be used as a map/favourite key.
inline int stableGameId(const std::string& url) {
    unsigned hash = 2166136261u;
    for (size_t i = 0; i < url.size(); ++i) {
        hash ^= (unsigned char)url[i];
        hash *= 16777619u;
    }
    unsigned value = hash & 0x7fffffffu;
    return value ? (int)value : 1;
}

inline int SourceTable::indexForURL(const std::string& url) const {
    const bool https = url.compare(0, 8, "https://") == 0;
    const bool http = url.compare(0, 7, "http://") == 0;
    if (!https && !http) return 0;
    std::string host = urlHost(url);
    for (size_t i = 0; i < items.size(); ++i) {
        if (!items[i].enabled) continue;
        const bool sourceHttps = items[i].base.compare(0, 8, "https://") == 0;
        if (sourceHttps != https) continue;
        if (sameHost(host, urlHost(items[i].base))) return (int)i + 1;
    }
    return 0;
}

inline int SourceTable::indexForId(const std::string& id) const {
    for (size_t i = 0; i < items.size(); ++i) if (items[i].id == id) return (int)i + 1;
    return 0;
}

inline const Source* SourceTable::at(int index) const {
    if (index < 1 || index > (int)items.size()) return 0;
    return &items[index - 1];
}

inline std::string SourceTable::origin(int index) const {
    const Source* source = at(index);
    return source ? trimmedOrigin(source->base) : "";
}

inline std::string SourceTable::label(int index) const {
    const Source* source = at(index);
    if (!source) return "";
    return source->label.empty() ? source->id : source->label;
}

inline std::string SourceTable::listingURL(int index, int page) const {
    const Source* source = at(index);
    if (!source) return "";
    std::string origin = trimmedOrigin(source->base);
    std::string path = source->listing.empty() ? "/" : source->listing;
    if (!source->queries.empty()) {
        const size_t at = path.find("{query}");
        if (page < 1 || page > static_cast<int>(source->queries.size()) || at == std::string::npos) return "";
        path.replace(at, 7, source->queries[page - 1]);
    } else if (page > 1) {
        if (source->pageListing.empty()) return "";
        path = source->pageListing;
        std::string token = "{page}";
        size_t at = path.find(token);
        // A "{cursor}" template stays as it is: the refresh fills it from
        // the previous answer.
        // "{page0}" counts from 0: page 2 is 1.
        const std::string zero = "{page0}";
        const size_t at0 = path.find(zero);
        if (at0 != std::string::npos) {
            path.replace(at0, zero.size(), std::to_string(page - 1));
        } else {
            if (at == std::string::npos && path.find("{cursor}") == std::string::npos) return "";
            if (at != std::string::npos) path.replace(at, token.size(), std::to_string(page));
        }
    }
    if (!path.empty() && path[0] == '/') return origin + path;
    return origin + "/" + path;
}

inline std::string SourceTable::resolve(int index, const std::string& reference) const {
    if (reference.empty()) return "";
    if (reference.compare(0, 2, "//") == 0) {
        const auto origin = this->origin(index);
        const auto colon = origin.find(':');
        return colon == std::string::npos ? std::string() : origin.substr(0, colon + 1) + reference;
    }
    if (reference.find("://") != std::string::npos) return reference;
    std::string origin = this->origin(index);
    if (origin.empty()) return "";
    if (reference[0] == '/') return origin + reference;
    if (reference[0] == '?' || reference[0] == '#') return origin + "/" + reference;
    return origin + "/" + reference;
}

inline bool SourceTable::owns(int index, const std::string& url) const {
    return index >= 1 && indexForURL(url) == index;
}

// Compatibility shims used across the app and the service.
inline int sourceForURL(const std::string& url) { return sourceSnapshot()->indexForURL(url); }
inline bool sourceURL(const std::string& url) { return sourceForURL(url) != 0; }
inline std::string sourceOrigin(int source) { return sourceSnapshot()->origin(source); }
inline std::string sourceName(int source) { return source ? sourceSnapshot()->label(source) : "All sources"; }
