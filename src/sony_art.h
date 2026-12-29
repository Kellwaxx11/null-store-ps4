#pragma once

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "catalog.h"
#include "json_lite.h"

// -----------------------------------------------------------------------------
// The official pictures of a title, as the PlayStation Store publishes them.
//
// When orbispatches.com has no icon for a title, the cover cache asks Sony's
// store API for it instead:
//
//   https://store.playstation.com/store/api/chihiro/00_09_000/titlecontainer/<country>/<lang>/999/<TITLEID>_00
//
// The answer is JSON whose "images" array names the title's pictures:
//
//   type 10  the product art, 1024x1024      -> the square icon
//   type 12  the background art, 1920x1080   -> the game page's background
//
// The pictures themselves live on the Sony picture servers
// (vulcan.dl.playstation.net and image.api.playstation.com). Fetching them may
// need the DNS bypass of src/network_bypass.cpp: the hosts of the store API and
// of these picture servers are the only ones portalNetworkFetch sends there.
// -----------------------------------------------------------------------------
namespace ns::sony {

constexpr const char* kApi = "https://store.playstation.com/store/api/chihiro/00_09_000/titlecontainer/";
constexpr const char* kStore = "https://store.playstation.com/";

// The store API and picture hosts whose files the DNS bypass fetches.
inline bool isBypassHost(const std::string& url)
{
    size_t p = url.compare(0, 8, "https://") == 0 ? 8 : 0;
    if (!p) {
        return false;
    }
    const auto end = url.find_first_of("/?#", p);
    const std::string host = url.substr(p, end == std::string::npos ? std::string::npos : end - p);
    return host == "store.playstation.com" || host == "vulcan.dl.playstation.net" ||
           host == "apollo2.dl.playstation.net" || host == "image.api.playstation.com";
}

// True for an address of one of the title's pictures on a Sony picture
// server, made of plain characters only.
inline bool isSonyPictureAddress(const std::string& address)
{
    if (address.size() < 20 || address.size() >= 600 || !isBypassHost(address) || address.find("..") != std::string::npos) {
        return false;
    }
    for (char raw : address) {
        const unsigned char c = static_cast<unsigned char>(raw);
        if (!isalnum(c) && c != '/' && c != '.' && c != '_' && c != '-' && c != ':' && c != '%') {
            return false;
        }
    }
    return true;
}

struct Art {
    std::string name;       // the product's name, "" when the store gives none
    std::string icon;       // the square product art, "" when the store names none
    std::string background; // the 1920x1080 art, "" when the store names none
};

// The icon and background addresses of the title in a store API answer,
// validated against the picture servers. "" for either when it has none.
inline Art artFromContainer(const std::string& page)
{
    Art art;
    const std::string images = "\"images\":[";
    const auto start = page.find(images);
    if (start == std::string::npos) {
        return art;
    }
    const size_t limit = page.size() < start + images.size() + 8192 ? page.size() : start + images.size() + 8192;
    const size_t closing = page.find(']', start);
    const size_t endCap = closing == std::string::npos ? limit : (closing < limit ? closing : limit);
    for (size_t at = start + images.size(); at < endCap;) {
        const size_t entry = page.find("{\"type\":", at);
        if (entry == std::string::npos || entry >= endCap) {
            break;
        }
        const size_t end = page.find('}', entry);
        if (end == std::string::npos || end >= endCap) {
            break;
        }
        const std::string item = page.substr(entry, end - entry);
        const std::string urlMark = "\"url\":\"";
        const auto u = item.find(urlMark);
        if (u != std::string::npos) {
            const int type = atoi(item.c_str() + 8); // {"type": is 8 characters
            std::string address;
            for (size_t i = u + urlMark.size(); i < item.size(); ++i) {
                const char c = item[i];
                if (c == '"') {
                    break;
                }
                if (c != '\\') {
                    address += c;
                } else if (++i < item.size()) {
                    address += item[i]; // the only escapes a URL has: \/ and \u002F
                }
            }
            // The API answers with http:// for old /cdn/ pictures; the
            // picture servers serve those over https as well.
            if (address.compare(0, 7, "http://") == 0) {
                address.replace(0, 4, "https");
            }
            if (isSonyPictureAddress(address)) {
                if (type == 10 || (type == 0 && art.icon.empty())) {
                    art.icon = address;
                } else if (type == 12) {
                    art.background = address;
                }
            }
        }
        at = end + 1;
    }
    return art;
}

// The product's own "name" in a store API answer: the key of the outer
// object, not the "name" of the nested entries (content descriptors...).
inline std::string nameFromContainer(const std::string& page)
{
    int depth = 0;
    for (size_t i = 0; i < page.size(); ++i) {
        const char c = page[i];
        if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            --depth;
        } else if (c == '"') {
            const bool key = depth == 1 && page.compare(i, 8, "\"name\":\"") == 0;
            size_t j = i + 1;
            if (key) {
                j = i + 8;
            }
            std::string value;
            for (; j < page.size() && page[j] != '"'; ++j) {
                if (page[j] == '\\' && j + 1 < page.size()) {
                    ++j;
                    if (page[j] == 'u' && j + 4 < page.size()) {
                        const unsigned code = static_cast<unsigned>(strtoul(page.substr(j + 1, 4).c_str(), nullptr, 16));
                        value += utf8(code);
                        j += 4;
                        continue;
                    }
                }
                value += page[j];
            }
            if (key) {
                return value;
            }
            i = j; // past the closing quote of this string
        }
    }
    return std::string();
}

// The API address of the title's container for one store region.
inline std::string containerURL(const std::string& titleId, const char* country, const char* language)
{
    return std::string(kApi) + country + "/" + language + "/999/" + titleId + "_00";
}

inline constexpr const char* kStoreRegions[] = {"BR/pt", "US/en", "GB/en", "HK/en", "JP/ja"};
inline std::string regionalContainerURL(const std::string& titleId, const char* region)
{
    const char* slash = strchr(region, '/');
    const std::string country(region, static_cast<size_t>(slash - region));
    return containerURL(titleId, country.c_str(), slash + 1);
}

struct Media {
    static constexpr size_t maxScreenshots = 3;
    std::vector<std::string> screenshots;
    std::string preview;
    bool empty() const { return screenshots.empty() && preview.empty(); }
};

inline bool isPreviewAddress(const std::string& url)
{
    return isSonyPictureAddress(url) && url.size() >= 4 &&
           lower(url.substr(url.size() - 4)) == ".mp4";
}

inline Media mediaFromContainer(const std::string& page)
{
    const auto document = json::parse(page);
    const auto& list = document["mediaList"];
    Media media;
    for (const auto& shot : list["screenshots"].items) {
        auto url = shot["url"].str();
        if (url.compare(0, 7, "http://") == 0) url.replace(0, 4, "https");
        if (!isSonyPictureAddress(url) ||
            std::find(media.screenshots.begin(), media.screenshots.end(), url) != media.screenshots.end()) continue;
        media.screenshots.push_back(std::move(url));
        if (media.screenshots.size() == Media::maxScreenshots) break;
    }
    for (const auto& preview : list["previews"].items) {
        auto url = preview["url"].str();
        if (url.compare(0, 7, "http://") == 0) url.replace(0, 4, "https");
        if (!isPreviewAddress(url)) continue;
        const bool isTrailer = lower(url).find("trailer") != std::string::npos;
        if (media.preview.empty() || isTrailer) media.preview = std::move(url);
        if (isTrailer) break;
    }
    return media;
}

inline Media titleMedia(bool (*fetch)(const std::string&, std::string&, size_t, const std::string&),
                        const std::string& titleId)
{
    for (const char* region : {"US/en", "GB/en", "BR/pt", "HK/en", "JP/ja"}) {
        std::string page;
        if (!fetch(regionalContainerURL(titleId, region), page, 4 * 1024 * 1024, "")) continue;
        auto media = mediaFromContainer(page);
        if (!media.empty()) return media;
    }
    return {};
}

// True when the name has no letters of another script than Latin (the
// store's font has only Latin ones).
inline bool latinName(const std::string& name)
{
    for (unsigned char c : name) {
        if ((c >= 0xCD && c <= 0xDF) || (c >= 0xE3 && c <= 0xEF) || c >= 0xF0) {
            return false;
        }
    }
    return !name.empty();
}

// Set by the app: the HTTP status of the calling thread's last fetch. A 404
// is an answer ("no such title"), not a failure to ask.
inline int (*lastStatus)() = nullptr;
inline bool notFound()
{
    const int status = lastStatus ? lastStatus() : 0;
    return status == 404 || status == 410;
}

// Asks the store for the title's pictures: the user's own region first, then
// the US, European, Asian and Japanese stores (a title ID belongs to one
// region; a European or Asian release is not in the American store). True when the store answered (with or without
// pictures, leaving ""); false when it could not be asked at all, so the
// caller retries later instead of giving up.
inline bool titleArt(bool (*fetch)(const std::string&, std::string&, size_t, const std::string&),
                     const std::string& titleId, Art& art)
{
    art = Art();
    if (titleId.size() != 9) {
        return false;
    }
    bool answered = false;
    for (const char* region : kStoreRegions) {
        const std::string url = regionalContainerURL(titleId, region);
        std::string page;
        if (fetch(url, page, 4 * 1024 * 1024, "")) {
            answered = true;
            std::string name = art.name;
            if (name.empty()) {
                name = nameFromContainer(page);
                if (!latinName(name)) {
                    name.clear(); // a later region may name it in Latin letters
                }
            }
            art = artFromContainer(page);
            art.name = name;
            if (!art.icon.empty() || !art.background.empty()) {
                return true;
            }
            // The store answered and named no usable picture: try the other
            // region before telling the caller there is none.
        } else if (notFound()) {
            answered = true;
        }
    }
    return answered;
}

// --- Search by name ------------------------------------------------------------
// A torrent index names a release, not a title ID: "Shadow.of.the.Colossus.
// iNTERNAL.PS4-PRELUDE". The store's search turns the game's name into the
// title ID that titleArt() needs.

// The game's name inside a release name: tags in brackets go, dots and
// underscores become spaces, and the name ends where the release notes start.
inline std::string searchQuery(const std::string& release)
{
    std::string text;
    int depth = 0;
    for (size_t i = 0; i < release.size(); ++i) {
        const char c = release[i];
        // "2.0" keeps its dot; the dots between words are spaces.
        const bool decimal = c == '.' && i > 0 && i + 1 < release.size() &&
                             isdigit(static_cast<unsigned char>(release[i - 1])) &&
                             isdigit(static_cast<unsigned char>(release[i + 1]));
        if (c == '[' || c == '(' || c == '{') ++depth;
        else if (c == ']' || c == ')' || c == '}') { if (depth > 0) --depth; text += ' '; }
        // "Remastered-CUSA01623": a hyphen before a title ID separates it, so the ID ends the name.
        else if (depth == 0 && c == '-' && (release.compare(i + 1, 4, "CUSA") == 0 || release.compare(i + 1, 4, "PPSA") == 0)) text += ' ';
        else if (depth == 0) text += (c == '.' && !decimal) || c == '_' ? ' ' : c;
    }
    static const char* const kStops[] = { "PS5", "PKG", "FPKG", "INTERNAL", "PROPER", "READNFO", "REPACK", "UPDATE",
                                          "DLC", "DLCS", "FW", "EUR", "USA", "JPN", "ASIA", "RUS", "ENG", "BACKPORT",
                                          "DUPLEX", "PRELUDE", "UNLOCKER", "INCL", "+", "/", "|" };
    std::string out;
    for (size_t at = 0; at < text.size();) {
        while (at < text.size() && text[at] == ' ') ++at;
        size_t end = at;
        while (end < text.size() && text[end] != ' ') ++end;
        if (end == at) break;
        const std::string word = text.substr(at, end - at);
        std::string upper;
        for (const char c : word) upper += static_cast<char>(toupper(static_cast<unsigned char>(c)));
        bool stop = upper.compare(0, 3, "PS4") == 0 || upper.compare(0, 4, "CUSA") == 0 || upper.compare(0, 5, "MULTI") == 0 ||
                    (upper.size() > 1 && upper[0] == 'V' && isdigit(static_cast<unsigned char>(upper[1])));
        for (const char* mark : kStops) stop = stop || upper == mark;
        if (stop) break;
        if (!out.empty()) out += ' ';
        out += word;
        at = end;
    }
    while (!out.empty() && (out.back() == '-' || out.back() == ':' || out.back() == ',' || out.back() == ' ')) out.pop_back();
    return out.size() > 80 ? std::string() : out;
}

// The query as it is, then without the edition it ends with ("... Game of
// the Year Edition"): the store may list only the game itself.
inline std::vector<std::string> searchQueries(const std::string& release)
{
    std::vector<std::string> queries;
    const std::string full = searchQuery(release);
    if (full.empty()) return queries;
    queries.push_back(full);
    std::string upper;
    for (const char c : full) upper += static_cast<char>(toupper(static_cast<unsigned char>(c)));
    size_t cut = std::string::npos;
    for (const char* mark : { " GAME OF THE YEAR", " GOTY", " DEFINITIVE", " COMPLETE", " DELUXE", " GOLD", " ULTIMATE",
                              " LEGENDARY", " PREMIUM", " STANDARD", " DIGITAL", " EDITION" }) {
        const size_t at = upper.find(mark);
        if (at != std::string::npos && at > 0 && at < cut) cut = at;
    }
    if (cut != std::string::npos) queries.push_back(full.substr(0, cut));
    return queries;
}

inline std::string searchURL(const std::string& query, const char* region)
{
    std::string url = "https://store.playstation.com/store/api/chihiro/00_09_000/tumbler/";
    url += region;
    url += "/999/";
    for (const char c : query) {
        if (isalnum(static_cast<unsigned char>(c))) {
            url += c;
        } else {
            char hex[4];
            snprintf(hex, sizeof hex, "%%%02X", static_cast<unsigned char>(c));
            url += hex;
        }
    }
    return url + "?suggested_size=10&mode=game";
}

// The words of a name: lower-case runs of ASCII letters and digits.
inline std::vector<std::string> nameWords(const std::string& name)
{
    std::vector<std::string> words;
    std::string word;
    for (const char c : name + " ") {
        if (isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 128) {
            word += static_cast<char>(tolower(static_cast<unsigned char>(c)));
        } else if (!word.empty()) {
            words.push_back(word);
            word.clear();
        }
    }
    return words;
}

// The title ID of the first PS4 game in a search answer whose name agrees with
// the query: every word of the shorter name is in the longer one.
inline std::string titleIdFromSearch(const std::string& page, const std::string& query)
{
    const auto wanted = nameWords(query);
    if (wanted.empty()) return std::string();
    const auto document = json::parse(page);
    for (const auto& link : document["links"].items) {
        if (link["top_category"].str() != "downloadable_game") continue;
        bool ps4 = false;
        for (const auto& platform : link["playable_platform"].items) ps4 = ps4 || platform.str().compare(0, 3, "PS4") == 0;
        if (!ps4) continue;
        const std::string id = link["id"].str();
        const size_t at = id.find("-CUSA");
        if (at == std::string::npos || id.size() < at + 10) continue;
        const std::string titleId = id.substr(at + 1, 9);
        if (titleId.find_first_not_of("0123456789", 4) != std::string::npos) continue;
        const auto found = nameWords(link["name"].str());
        if (found.empty()) continue;
        const auto& fewer = found.size() < wanted.size() ? found : wanted;
        const auto& more = found.size() < wanted.size() ? wanted : found;
        bool agrees = true;
        for (const auto& word : fewer) agrees = agrees && std::find(more.begin(), more.end(), word) != more.end();
        if (agrees) return titleId;
    }
    return std::string();
}

// A release may name its title ID itself: "God.of.War.III.Remastered-CUSA01623".
// The store's search cannot read such a name, so the ID is taken as it is.
inline std::string releaseTitleId(const std::string& release)
{
    for (size_t at = 0; at + 9 <= release.size(); ++at) {
        if (release.compare(at, 4, "CUSA") != 0 && release.compare(at, 4, "PPSA") != 0) continue;
        if (at > 0 && isalnum(static_cast<unsigned char>(release[at - 1]))) continue;
        bool digits = true;
        for (size_t i = at + 4; i < at + 9; ++i) digits = digits && isdigit(static_cast<unsigned char>(release[i]));
        if (digits && (at + 9 == release.size() || !isalnum(static_cast<unsigned char>(release[at + 9]))))
            return release.substr(at, 9);
    }
    return std::string();
}

// Asks the store for the title ID of a release. `answered` tells whether the
// store was reached at all: "" with answered means it knows no such game.
inline std::string searchTitleId(bool (*fetch)(const std::string&, std::string&, size_t, const std::string&),
                                 const std::string& release, bool& answered)
{
    answered = false;
    if (const std::string named = releaseTitleId(release); !named.empty()) {
        answered = true;
        return named;
    }
    for (const std::string& query : searchQueries(release)) {
        for (const char* region : { "US/en", "GB/en" }) {
            std::string page;
            if (!fetch(searchURL(query, region), page, 1024 * 1024, kStore)) {
                answered = answered || notFound();
                continue;
            }
            answered = true;
            const std::string titleId = titleIdFromSearch(page, query);
            if (!titleId.empty()) return titleId;
        }
    }
    return std::string();
}

} // namespace ns::sony
