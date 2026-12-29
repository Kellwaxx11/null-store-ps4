#include "debrid.h"

#include "catalog.h"
#include "source_model.h"
#include "json_lite.h"
#include "path_info.h"
#include "shared_dir.h"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <thread>
#else
#include <pthread.h>
#include <unistd.h>
#endif

namespace {

const char* const kNames[] = { "Off", "Real-Debrid", "AllDebrid", "Premiumize", "TorBox", "Debrid-Link" };
constexpr int kServices = 6;
constexpr const char* kAgent = "NULL_store";
constexpr int kPollMs = 5000;
constexpr int kAttempts = 6; // per file, before the download fails

enum Service { REAL_DEBRID = 1, ALL_DEBRID = 2, PREMIUMIZE = 3, TORBOX = 4, DEBRID_LINK = 5 };

double secondsNow()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string urlEncode(const std::string& text)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// ---- The torrent: name, trackers, magnet link ------------------------------

// Skips one bencoded value at `i`; false when malformed.
bool skipValue(const std::string& s, size_t& i, int depth = 0)
{
    if (i >= s.size() || depth > 32) return false;
    const char c = s[i];
    if (c == 'i') {
        const size_t end = s.find('e', i);
        if (end == std::string::npos) return false;
        i = end + 1;
        return true;
    }
    if (c == 'l' || c == 'd') {
        ++i;
        while (i < s.size() && s[i] != 'e') {
            if (!skipValue(s, i, depth + 1)) return false;
        }
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    if (isdigit(static_cast<unsigned char>(c))) {
        const size_t colon = s.find(':', i);
        if (colon == std::string::npos) return false;
        const size_t length = strtoul(s.c_str() + i, nullptr, 10);
        if (colon + 1 + length > s.size()) return false;
        i = colon + 1 + length;
        return true;
    }
    return false;
}

bool readString(const std::string& s, size_t& i, std::string& out)
{
    if (i >= s.size() || !isdigit(static_cast<unsigned char>(s[i]))) return false;
    const size_t colon = s.find(':', i);
    if (colon == std::string::npos) return false;
    const size_t length = strtoul(s.c_str() + i, nullptr, 10);
    if (colon + 1 + length > s.size()) return false;
    out = s.substr(colon + 1, length);
    i = colon + 1 + length;
    return true;
}

// Every string inside the value at `i` (a list of lists of trackers).
void collectStrings(const std::string& s, size_t& i, std::vector<std::string>& out, int depth = 0)
{
    if (i >= s.size() || depth > 4) return;
    if (s[i] == 'l') {
        ++i;
        while (i < s.size() && s[i] != 'e') {
            const size_t before = i;
            collectStrings(s, i, out, depth + 1);
            if (i == before && !skipValue(s, i)) return;
        }
        ++i;
        return;
    }
    std::string text;
    if (readString(s, i, text)) {
        out.push_back(text);
    } else {
        skipValue(s, i);
    }
}

struct TorrentFacts {
    std::string name;
    std::vector<std::string> trackers;
};

TorrentFacts torrentFacts(const std::string& meta)
{
    TorrentFacts facts;
    if (meta.empty() || meta[0] != 'd') return facts;
    size_t i = 1;
    while (i < meta.size() && meta[i] != 'e') {
        std::string key;
        if (!readString(meta, i, key)) break;
        if (key == "announce") {
            std::string tracker;
            if (readString(meta, i, tracker)) facts.trackers.push_back(tracker);
            else if (!skipValue(meta, i)) break;
        } else if (key == "announce-list") {
            collectStrings(meta, i, facts.trackers);
        } else if (key == "info" && i < meta.size() && meta[i] == 'd') {
            size_t j = i + 1;
            while (j < meta.size() && meta[j] != 'e') {
                std::string field;
                if (!readString(meta, j, field)) break;
                if (field == "name") {
                    readString(meta, j, facts.name);
                } else if (!skipValue(meta, j)) {
                    break;
                }
            }
            if (!skipValue(meta, i)) break;
        } else if (!skipValue(meta, i)) {
            break;
        }
    }
    std::vector<std::string> unique;
    for (const std::string& tracker : facts.trackers) {
        if (tracker.size() < 400 && std::find(unique.begin(), unique.end(), tracker) == unique.end() &&
            unique.size() < 20) {
            unique.push_back(tracker);
        }
    }
    facts.trackers.swap(unique);
    return facts;
}

// A file name of the transfer as it is saved: its last part, without
// characters the console's file system refuses.
std::string safeName(const std::string& path)
{
    std::string name = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
    for (char& c : name) {
        if (static_cast<unsigned char>(c) < 32 || strchr(":*?\"<>|", c)) c = '_';
    }
    if (name.empty() || name == "." || name == "..") name = "file";
    return name.size() > 200 ? name.substr(name.size() - 200) : name;
}

// ---- One service ------------------------------------------------------------

struct RemoteFile {
    std::string name;
    uint64_t size = 0;
    std::string ref; // what link() turns into an address: a link, an id
};

struct Remote {
    enum State { Waiting, Ready, Failed, Missing } state = Waiting;
    std::string message; // the service's own words, for the queue
    double progress = 0; // 0..1 of the service's own download
    uint64_t size = 0;
    std::vector<RemoteFile> files;
};

class Client {
public:
    Client(const DebridNet& net, const DebridConfig& config) : net_(net), config_(config) {}

    const char* name() const { return kNames[config_.service]; }

    // Hands the torrent to the service; false with `why`.
    bool add(const std::string& meta, std::string& id, std::string& why, bool fromMagnet = false);
    // Where the transfer is.
    bool status(const std::string& id, Remote& remote, std::string& why);
    // The download address of one file.
    bool link(const std::string& id, const RemoteFile& file, std::string& url, std::string& why);

private:
    const DebridNet& net_;
    const DebridConfig& config_;

    std::vector<std::string> auth() const
    {
        return { "Authorization: Bearer " + config_.key };
    }

    // A request whose answer is JSON. False when nothing usable came back.
    bool call(const std::string& method, const std::string& url, std::vector<std::string> headers,
              const std::string& body, json::Value& answer, int& status, std::string& why) const
    {
        std::string text;
        status = 0;
        if (!net_.request(method, url, headers, body, text, status)) {
            why = std::string("Could not reach ") + name() + ". Check the internet connection.";
            return false;
        }
        answer = json::parse(text);
        if (status == 401 || status == 403) {
            why = std::string(name()) + " refused the API key. Check it in Settings.";
            return false;
        }
        if (answer.isNull() && status != 204) {
            why = std::string(name()) + " sent an answer that could not be read (HTTP " + std::to_string(status) + ").";
            return false;
        }
        return true;
    }

    static std::string multipart(const std::string& boundary, const std::vector<std::pair<std::string, std::string>>& fields,
                                 const std::string& fileField, const std::string& meta)
    {
        std::string body;
        for (const auto& field : fields) {
            body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + field.first + "\"\r\n\r\n" +
                    field.second + "\r\n";
        }
        if (!fileField.empty()) {
            body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + fileField +
                    "\"; filename=\"game.torrent\"\r\nContent-Type: application/x-bittorrent\r\n\r\n" + meta + "\r\n";
        }
        body += "--" + boundary + "--\r\n";
        return body;
    }

    static std::string boundary()
    {
        char text[48];
        snprintf(text, sizeof text, "----NULLstore%08lx%04x", static_cast<unsigned long>(time(nullptr)),
                 static_cast<unsigned>(rand() & 0xFFFF));
        return text;
    }

    std::string serviceError(const json::Value& answer) const
    {
        // Each service names its errors its own way.
        const json::Value& error = answer["error"];
        std::string text = error.isObject() ? error["message"].str() : error.str();
        if (text.empty()) text = answer["detail"].str();
        if (text.empty()) text = answer["message"].str();
        if (text.empty()) text = answer["error_description"].str();
        return std::string(name()) + ": " + (text.empty() ? "the request was refused" : text);
    }

    void flattenAllDebrid(const json::Value& entries, const std::string& folder, std::vector<RemoteFile>& out, int depth) const;
    bool premiumizeFolder(const std::string& folder, std::vector<RemoteFile>& out, std::string& why, int depth) const;
};

bool Client::add(const std::string& meta, std::string& id, std::string& why, bool fromMagnet)
{
    json::Value answer;
    int status = 0;
    switch (config_.service) {
    case REAL_DEBRID: {
        std::vector<std::string> headers = auth();
        if (fromMagnet) {
            // A magnet source is added as the magnet. The torrent built from the
            // peers' metadata is not sent: Real-Debrid answers torrent_file_invalid to it.
            headers.push_back("Content-Type: application/x-www-form-urlencoded");
            const std::string magnet = debridMagnet(meta);
            if (magnet.empty()) {
                why = "the torrent details are not usable";
                return false;
            }
            if (!call("POST", "https://api.real-debrid.com/rest/1.0/torrents/addMagnet", headers,
                      "magnet=" + urlEncode(magnet), answer, status, why))
                return false;
        } else {
            headers.push_back("Content-Type: application/x-bittorrent");
            if (!call("PUT", "https://api.real-debrid.com/rest/1.0/torrents/addTorrent", headers, meta, answer, status, why))
                return false;
        }
        id = answer["id"].str();
        break;
    }
    case ALL_DEBRID: {
        const std::string b = boundary();
        std::vector<std::string> headers = auth();
        headers.push_back("Content-Type: multipart/form-data; boundary=" + b);
        if (!call("POST", std::string("https://api.alldebrid.com/v4/magnet/upload/file?agent=") + kAgent, headers,
                  multipart(b, {}, "files[0]", meta), answer, status, why))
            return false;
        const json::Value& file = answer["data"]["files"].at(0);
        if (!file["error"].isNull()) {
            why = std::string(name()) + ": " + file["error"]["message"].str();
            return false;
        }
        id = file["id"].str();
        break;
    }
    case PREMIUMIZE: {
        const std::string b = boundary();
        // The key goes in the Authorization header, not the URL: URLs reach logs and proxies.
        auto headers = auth();
        headers.push_back("Content-Type: multipart/form-data; boundary=" + b);
        if (!call("POST", "https://www.premiumize.me/api/transfer/create", headers, multipart(b, {}, "file", meta), answer,
                  status, why))
            return false;
        if (answer["status"].str() != "success") {
            why = serviceError(answer);
            return false;
        }
        id = answer["id"].str();
        break;
    }
    case TORBOX: {
        const std::string b = boundary();
        std::vector<std::string> headers = auth();
        headers.push_back("Content-Type: multipart/form-data; boundary=" + b);
        if (!call("POST", "https://api.torbox.app/v1/api/torrents/createtorrent", headers,
                  multipart(b, { { "allow_zip", "false" } }, "file", meta), answer, status, why))
            return false;
        if (!answer["success"].truthy()) {
            why = serviceError(answer);
            return false;
        }
        id = answer["data"]["torrent_id"].str();
        break;
    }
    case DEBRID_LINK: {
        std::vector<std::string> headers = auth();
        headers.push_back("Content-Type: application/x-www-form-urlencoded");
        if (!call("POST", "https://debrid-link.com/api/v2/seedbox/add", headers,
                  "url=" + urlEncode(debridMagnet(meta)) + "&async=true", answer, status, why))
            return false;
        if (!answer["success"].truthy()) {
            why = serviceError(answer);
            return false;
        }
        id = answer["value"]["id"].str();
        break;
    }
    default:
        why = "No Debrid service is chosen.";
        return false;
    }
    if (id.empty()) {
        why = serviceError(answer);
        return false;
    }
    return true;
}

void Client::flattenAllDebrid(const json::Value& entries, const std::string& folder, std::vector<RemoteFile>& out,
                              int depth) const
{
    if (depth > 8) return;
    for (size_t i = 0; i < entries.size(); i++) {
        const json::Value& entry = entries.at(i);
        const std::string path = folder.empty() ? entry["n"].str() : folder + "/" + entry["n"].str();
        if (entry["e"].isArray()) {
            flattenAllDebrid(entry["e"], path, out, depth + 1);
        } else if (!entry["l"].str().empty()) {
            out.push_back({ path, entry["s"].u64(), entry["l"].str() });
        }
    }
}

bool Client::premiumizeFolder(const std::string& folder, std::vector<RemoteFile>& out, std::string& why, int depth) const
{
    if (depth > 6) return true;
    json::Value answer;
    int status = 0;
    if (!call("GET", "https://www.premiumize.me/api/folder/list?id=" + urlEncode(folder),
              auth(), "", answer, status, why))
        return false;
    if (answer["status"].str() != "success") {
        why = serviceError(answer);
        return false;
    }
    const json::Value& content = answer["content"];
    for (size_t i = 0; i < content.size(); i++) {
        const json::Value& item = content.at(i);
        if (item["type"].str() == "folder") {
            if (!premiumizeFolder(item["id"].str(), out, why, depth + 1)) return false;
        } else if (!item["link"].str().empty()) {
            out.push_back({ item["name"].str(), item["size"].u64(), item["link"].str() });
        }
    }
    return true;
}

bool Client::status(const std::string& id, Remote& remote, std::string& why)
{
    remote = Remote();
    json::Value answer;
    int status = 0;
    switch (config_.service) {
    case REAL_DEBRID: {
        const std::string base = "https://api.real-debrid.com/rest/1.0/torrents/";
        if (!call("GET", base + "info/" + id, auth(), "", answer, status, why)) return false;
        if (status == 404) {
            remote.state = Remote::Missing;
            return true;
        }
        const std::string state = answer["status"].str();
        remote.message = state;
        remote.progress = answer["progress"].num() / 100.0;
        remote.size = answer["bytes"].u64();
        if (state == "waiting_files_selection") {
            std::vector<std::string> headers = auth();
            headers.push_back("Content-Type: application/x-www-form-urlencoded");
            json::Value ignored;
            if (!call("POST", base + "selectFiles/" + id, headers, "files=all", ignored, status, why)) return false;
            remote.message = "files selected";
        } else if (state == "magnet_error" || state == "error" || state == "virus" || state == "dead") {
            remote.state = Remote::Failed;
            remote.message = std::string(name()) + " could not download this torrent (" + state + ").";
        } else if (state == "downloaded") {
            // The links follow the selected files, in order.
            const json::Value& files = answer["files"];
            const json::Value& links = answer["links"];
            size_t link = 0;
            for (size_t i = 0; i < files.size(); i++) {
                const json::Value& file = files.at(i);
                if (!file["selected"].truthy()) continue;
                remote.files.push_back({ file["path"].str(), file["bytes"].u64(), links.at(link++).str() });
            }
            if (remote.files.size() != links.size()) {
                // Several files packed into one link (an archive): take the links as they are.
                remote.files.clear();
                for (size_t i = 0; i < links.size(); i++) remote.files.push_back({ "", 0, links.at(i).str() });
            }
            remote.state = Remote::Ready;
        }
        return true;
    }
    case ALL_DEBRID: {
        if (!call("GET", std::string("https://api.alldebrid.com/v4.1/magnet/status?agent=") + kAgent + "&id=" + id, auth(),
                  "", answer, status, why))
            return false;
        if (answer["status"].str() != "success") {
            const std::string code = answer["error"]["code"].str();
            if (code.find("NOT_FOUND") != std::string::npos || code == "MAGNET_INVALID_ID") {
                remote.state = Remote::Missing;
                return true;
            }
            why = serviceError(answer);
            return false;
        }
        const json::Value& magnets = answer["data"]["magnets"];
        const json::Value& magnet = magnets.isArray() ? magnets.at(0) : magnets;
        const int code = static_cast<int>(magnet["statusCode"].num());
        remote.message = magnet["status"].str();
        remote.size = magnet["size"].u64();
        remote.progress = remote.size ? static_cast<double>(magnet["downloaded"].u64()) / remote.size : 0;
        if (code >= 5) {
            remote.state = Remote::Failed;
            remote.message = std::string(name()) + ": " + remote.message;
        } else if (code == 4) {
            std::vector<std::string> headers = auth();
            headers.push_back("Content-Type: application/x-www-form-urlencoded");
            json::Value files;
            if (!call("POST", std::string("https://api.alldebrid.com/v4/magnet/files?agent=") + kAgent, headers,
                      "id[]=" + urlEncode(id), files, status, why))
                return false;
            flattenAllDebrid(files["data"]["magnets"].at(0)["files"], "", remote.files, 0);
            remote.state = remote.files.empty() ? Remote::Failed : Remote::Ready;
            if (remote.files.empty()) remote.message = std::string(name()) + " lists no files for this torrent.";
        }
        return true;
    }
    case PREMIUMIZE: {
        if (!call("GET", "https://www.premiumize.me/api/transfer/list", auth(), "", answer,
                  status, why))
            return false;
        if (answer["status"].str() != "success") {
            why = serviceError(answer);
            return false;
        }
        const json::Value& transfers = answer["transfers"];
        const json::Value* transfer = nullptr;
        for (size_t i = 0; i < transfers.size(); i++) {
            if (transfers.at(i)["id"].str() == id) transfer = &transfers.at(i);
        }
        if (!transfer) {
            remote.state = Remote::Missing;
            return true;
        }
        const std::string state = (*transfer)["status"].str();
        remote.message = (*transfer)["message"].str().empty() ? state : (*transfer)["message"].str();
        remote.progress = (*transfer)["progress"].num();
        if (state == "error" || state == "deleted" || state == "banned" || state == "timeout") {
            remote.state = Remote::Failed;
            remote.message = std::string(name()) + ": " + remote.message;
        } else if (state == "finished" || state == "seeding") {
            const std::string file = (*transfer)["file_id"].str();
            if (!file.empty()) {
                json::Value item;
                if (!call("GET", "https://www.premiumize.me/api/item/details?id=" + urlEncode(file),
                          auth(), "", item, status, why))
                    return false;
                remote.files.push_back({ item["name"].str(), item["size"].u64(), item["link"].str() });
            } else if (!premiumizeFolder((*transfer)["folder_id"].str(), remote.files, why, 0)) {
                return false;
            }
            remote.state = remote.files.empty() ? Remote::Failed : Remote::Ready;
            if (remote.files.empty()) remote.message = std::string(name()) + " lists no files for this torrent.";
        }
        return true;
    }
    case TORBOX: {
        if (!call("GET", "https://api.torbox.app/v1/api/torrents/mylist?bypass_cache=true&id=" + urlEncode(id), auth(), "",
                  answer, status, why))
            return false;
        // With an id the answer is that transfer; some answers list several:
        // only the one with this id counts (never the first of the account's).
        const json::Value& data = answer["data"];
        const json::Value* found = nullptr;
        if (data.isArray()) {
            for (size_t i = 0; i < data.size(); i++) {
                if (data.at(i)["id"].str() == id) found = &data.at(i);
            }
        } else if (data.isObject() && data["id"].str() == id) {
            found = &data;
        }
        if (!found) {
            if (status == 404 || answer["success"].truthy() || data.isNull()) {
                remote.state = Remote::Missing; // not listed (yet)
                return true;
            }
            why = serviceError(answer);
            return false;
        }
        const json::Value& torrent = *found;
        const std::string state = torrent["download_state"].str();
        remote.message = state;
        remote.progress = torrent["progress"].num();
        remote.size = torrent["size"].u64();
        if (state.find("error") != std::string::npos || state.find("failed") != std::string::npos) {
            remote.state = Remote::Failed;
            remote.message = std::string(name()) + " could not download this torrent (" + state + ").";
        } else if (torrent["download_present"].truthy() || torrent["download_finished"].truthy()) {
            const json::Value& files = torrent["files"];
            for (size_t i = 0; i < files.size(); i++) {
                remote.files.push_back({ files.at(i)["name"].str(), files.at(i)["size"].u64(), files.at(i)["id"].str() });
            }
            remote.state = remote.files.empty() ? Remote::Waiting : Remote::Ready;
        }
        return true;
    }
    case DEBRID_LINK: {
        if (!call("GET", "https://debrid-link.com/api/v2/seedbox/list?ids=" + urlEncode(id), auth(), "", answer, status,
                  why))
            return false;
        if (!answer["success"].truthy()) {
            why = serviceError(answer);
            return false;
        }
        const json::Value& torrent = answer["value"].at(0);
        if (!torrent.isObject()) {
            remote.state = Remote::Missing;
            return true;
        }
        remote.progress = torrent["downloadPercent"].num() / 100.0;
        remote.size = torrent["totalSize"].u64();
        remote.message = "downloading";
        if (torrent["errorId"].truthy()) {
            remote.state = Remote::Failed;
            remote.message = std::string(name()) + " could not download this torrent.";
        } else if (remote.progress >= 1.0) {
            const json::Value& files = torrent["files"];
            for (size_t i = 0; i < files.size(); i++) {
                remote.files.push_back(
                    { files.at(i)["name"].str(), files.at(i)["size"].u64(), files.at(i)["downloadUrl"].str() });
            }
            remote.state = remote.files.empty() ? Remote::Waiting : Remote::Ready;
        }
        return true;
    }
    default:
        why = "No Debrid service is chosen.";
        return false;
    }
}

bool Client::link(const std::string& id, const RemoteFile& file, std::string& url, std::string& why)
{
    json::Value answer;
    int status = 0;
    switch (config_.service) {
    case REAL_DEBRID: {
        std::vector<std::string> headers = auth();
        headers.push_back("Content-Type: application/x-www-form-urlencoded");
        if (!call("POST", "https://api.real-debrid.com/rest/1.0/unrestrict/link", headers, "link=" + urlEncode(file.ref),
                  answer, status, why))
            return false;
        url = answer["download"].str();
        break;
    }
    case ALL_DEBRID:
        if (!call("GET", std::string("https://api.alldebrid.com/v4/link/unlock?agent=") + kAgent + "&link=" + urlEncode(file.ref),
                  auth(), "", answer, status, why))
            return false;
        url = answer["data"]["link"].str();
        break;
    case TORBOX:
        if (!call("GET", "https://api.torbox.app/v1/api/torrents/requestdl?token=" + urlEncode(config_.key) +
                             "&torrent_id=" + urlEncode(id) + "&file_id=" + urlEncode(file.ref) + "&zip_link=false",
                  auth(), "", answer, status, why))
            return false;
        url = answer["data"].str();
        break;
    default: // Premiumize and Debrid-Link list direct addresses
        url = file.ref;
        return !url.empty();
    }
    if (url.compare(0, 8, "https://") != 0 && url.compare(0, 7, "http://") != 0) {
        why = serviceError(answer);
        url.clear();
        return false;
    }
    return true;
}

// ---- The transfer -------------------------------------------------------------

struct Run {
    const DebridNet& net;
    const torrent_callbacks* cb;
    double lastReport = 0;

    bool stopped() const { return cb->stopped && cb->stopped(cb->user); }
    void report(const std::string& phase, uint64_t done, uint64_t total, bool force = false)
    {
        const double now = secondsNow();
        if (force || now - lastReport >= 0.5) {
            lastReport = now;
            if (cb->progress) cb->progress(cb->user, phase.c_str(), done, total, 0);
        }
    }
    void fail(const std::string& why) const
    {
        if (cb->error) cb->error(cb->user, why.c_str());
    }
    // Waits, checking for a pause; false when stopped.
    bool wait(int milliseconds) const
    {
        for (int waited = 0; waited < milliseconds; waited += 250) {
            if (stopped()) return false;
            if (net.sleep) net.sleep(250);
        }
        return !stopped();
    }
};

uint64_t fileSize(const std::string& path)
{
    struct stat st;
    return portalPathInfo(path.c_str(), &st) == 0 ? static_cast<uint64_t>(st.st_size) : 0;
}

// ---- Downloading the files ----------------------------------------------------

constexpr uint64_t kPart = 32ull * 1024 * 1024; // a large file comes in parts of this size...
constexpr int kDefaultStreams = 6;
constexpr int kMaxStreams = 16;
constexpr size_t kDiskWriteBuffer = 4 * 1024 * 1024;
constexpr uint32_t kSslOutOfMemory = 0x809517D5u;
constexpr uint32_t kHttpOutOfMemory = 0x80431022u;

bool nativeResourceFailure(const std::string& reason, uint32_t& nativeCode)
{
    const auto codeAfter = [&reason](const char* marker, uint32_t& value) {
        const size_t found = reason.find(marker);
        if (found == std::string::npos) return false;
        const char* begin = reason.c_str() + found + strlen(marker);
        char* end = nullptr;
        errno = 0;
        const unsigned long parsed = strtoul(begin, &end, 0);
        if (errno || end == begin) return false;
        value = static_cast<uint32_t>(parsed);
        return true;
    };
    uint32_t code = 0;
    if ((codeAfter("ssl=", code) || codeAfter("result=", code)) &&
        (code == kSslOutOfMemory || code == kHttpOutOfMemory)) {
        nativeCode = code;
        return true;
    }
    if (codeAfter("errno=", code) && code == static_cast<uint32_t>(ENOMEM)) {
        nativeCode = code;
        return true;
    }
    if (reason.find("out of memory") != std::string::npos ||
        reason.find("allocation failure") != std::string::npos) {
        nativeCode = 0;
        return true;
    }
    return false;
}

void appendBigEndian(std::string& data, uint64_t value, size_t bytes)
{
    for (size_t i = 0; i < bytes; ++i)
        data.push_back(static_cast<char>(value >> ((bytes - i - 1) * 8)));
}

uint64_t readBigEndian(const std::string& data, size_t offset, size_t bytes)
{
    uint64_t value = 0;
    for (size_t i = 0; i < bytes; ++i)
        value = (value << 8) | static_cast<unsigned char>(data[offset + i]);
    return value;
}

std::string encodePartProgress(uint64_t total, const std::vector<uint64_t>& offsets)
{
    std::string data("NDP1", 4);
    appendBigEndian(data, total, 8);
    appendBigEndian(data, offsets.size(), 4);
    for (uint64_t offset : offsets) appendBigEndian(data, offset, 8);
    return data;
}

bool decodePartProgress(const std::string& data, uint64_t total, size_t count,
                        std::vector<uint64_t>& offsets)
{
    if (data.size() != 16 + count * 8 || data.compare(0, 4, "NDP1") != 0 ||
        readBigEndian(data, 4, 8) != total || readBigEndian(data, 12, 4) != count)
        return false;
    offsets.resize(count);
    for (size_t i = 0; i < count; ++i)
        offsets[i] = readBigEndian(data, 16 + i * 8, 8);
    return true;
}

bool writeAt(int fd, const unsigned char* data, size_t size, uint64_t offset)
{
    size_t written = 0;
    while (written < size) {
#ifdef _WIN32
        if (_lseeki64(fd, static_cast<__int64>(offset + written), SEEK_SET) < 0) return false;
        const unsigned int request = static_cast<unsigned int>(
            std::min<size_t>(size - written, static_cast<size_t>(INT_MAX)));
        const int n = _write(fd, data + written, request);
#else
        const ssize_t n = pwrite(fd, data + written, size - written, static_cast<off_t>(offset + written));
#endif
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        written += static_cast<size_t>(n);
    }
    return true;
}

bool exists(const std::string& path)
{
    if (FILE* f = fopen(path.c_str(), "rb")) {
        fclose(f);
        return true;
    }
    return false;
}

std::string lowerText(std::string text)
{
    for (char& c : text) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return text;
}

void debridLog(const DebridNet& net, const std::string& message)
{
    if (net.log) net.log(message);
}

std::string logField(std::string text)
{
    for (char& c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    }
    return text;
}

std::string percentDecode(const std::string& text)
{
    std::string decoded;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            };
            const int hi = hex(text[i + 1]), lo = hex(text[i + 2]);
            if (hi >= 0 && lo >= 0) {
                decoded += static_cast<char>((hi << 4) | lo);
                i += 2;
                continue;
            }
        }
        decoded += text[i];
    }
    return decoded;
}

std::string fileNameOnly(std::string name)
{
    const size_t query = name.find_first_of("?#");
    if (query != std::string::npos) name.resize(query);
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name.erase(0, slash + 1);
    return percentDecode(name);
}

std::string urlFileName(const std::string& url)
{
    const size_t scheme = url.find("://");
    const size_t path = scheme == std::string::npos ? std::string::npos : url.find('/', scheme + 3);
    return path == std::string::npos ? std::string() : fileNameOnly(url.substr(path + 1));
}

std::string dispositionFileName(const std::string& disposition)
{
    const auto parameter = [&](const std::string& wanted) {
        size_t at = 0;
        const std::string lower = lowerText(disposition);
        while ((at = lower.find(wanted, at)) != std::string::npos) {
            if (at && lower[at - 1] != ';' && !isspace(static_cast<unsigned char>(lower[at - 1]))) {
                at += wanted.size();
                continue;
            }
            size_t value = at + wanted.size();
            while (value < disposition.size() && isspace(static_cast<unsigned char>(disposition[value]))) ++value;
            if (value >= disposition.size() || disposition[value] != '=') {
                at += wanted.size();
                continue;
            }
            ++value;
            while (value < disposition.size() && isspace(static_cast<unsigned char>(disposition[value]))) ++value;
            if (value < disposition.size() && disposition[value] == '"') {
                const size_t end = disposition.find('"', value + 1);
                return end == std::string::npos ? disposition.substr(value + 1) :
                                                  disposition.substr(value + 1, end - value - 1);
            }
            const size_t end = disposition.find(';', value);
            return disposition.substr(value, end == std::string::npos ? end : end - value);
        }
        return std::string();
    };
    std::string name = parameter("filename*");
    if (!name.empty()) {
        const size_t encoded = name.find("''");
        if (encoded != std::string::npos) name.erase(0, encoded + 2);
    } else {
        name = parameter("filename");
    }
    return fileNameOnly(name);
}

enum class DirectFileType { Unknown, Package, Archive, Other };

DirectFileType directFileType(const std::string& name)
{
    const std::string lower = lowerText(fileNameOnly(name));
    const size_t dot = lower.find_last_of('.');
    if (dot == std::string::npos) return DirectFileType::Unknown;
    const std::string extension = lower.substr(dot);
    if (extension == ".pkg") return DirectFileType::Package;
    if (extension == ".rar" || extension == ".zip" || extension == ".7z") return DirectFileType::Archive;
    return DirectFileType::Other;
}

std::string fileExtension(const std::string& name)
{
    const std::string clean = lowerText(fileNameOnly(name));
    const size_t dot = clean.find_last_of('.');
    return dot == std::string::npos ? std::string() : clean.substr(dot);
}

bool validContentId(const std::string& id)
{
    if (id.size() != 36 || id[6] != '-' || id[16] != '_' || id[19] != '-') return false;
    for (unsigned char c : id) {
        const bool asciiAlphaNumeric = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                       (c >= '0' && c <= '9');
        if (!(asciiAlphaNumeric || c == '-' || c == '_')) return false;
    }
    return true;
}

std::string packageDisplayName(const std::string& title, const std::string& filename)
{
    std::string name = title.empty() ? fileNameOnly(filename) : title;
    if (title.empty()) {
        const size_t dot = name.find_last_of('.');
        if (dot != std::string::npos) name.resize(dot);
    }
    for (char& c : name) {
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    }
    const size_t first = name.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    name.erase(0, first);
    while (!name.empty() && isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
    if (name.size() > 255) name.resize(255);
    return name;
}

struct ResolvedHead {
    bool ok = false;
    int status = 0;
    uint64_t packageSize = 0;
    std::string urlName, headerName, reason;
};

ResolvedHead probeResolvedHead(const DebridNet& net, const std::string& url)
{
    ResolvedHead probe;
    probe.urlName = urlFileName(url);
    if (url.compare(0, 8, "https://") != 0) {
        probe.reason = "resolved link is not HTTPS";
        return probe;
    }
    if (!net.head) {
        probe.reason = "HEAD probe callback is unavailable";
        return probe;
    }
    std::map<std::string, std::string> headers;
    std::string why;
    if (!net.head(url, headers, probe.status, why) ||
        probe.status < 200 || probe.status >= 300) {
        if (why.empty()) why = "HTTP status " + std::to_string(probe.status);
        probe.reason = "HEAD probe failed: " + why;
    } else {
        probe.ok = true;
        const auto length = headers.find("content-length");
        if (length != headers.end() &&
            std::all_of(length->second.begin(), length->second.end(), [](unsigned char c) {
                return c >= '0' && c <= '9';
            })) {
            errno = 0;
            char* end = nullptr;
            const unsigned long long parsedSize = strtoull(length->second.c_str(), &end, 10);
            if (!length->second.empty() && errno != ERANGE && end != length->second.c_str() &&
                !*end && parsedSize > 0) {
                probe.packageSize = static_cast<uint64_t>(parsedSize);
            }
        }
        const auto disposition = headers.find("content-disposition");
        if (disposition != headers.end()) probe.headerName = dispositionFileName(disposition->second);
    }
    debridLog(net, "Real-Debrid HEAD: status=" + std::to_string(probe.status) +
                       " content-disposition filename='" + logField(probe.headerName) +
                       "' URL extension='" + fileExtension(probe.urlName) +
                       "' Content-Length=" + std::to_string(probe.packageSize) +
                       (probe.reason.empty() ? std::string() : " reason='" + logField(probe.reason) + "'"));
    return probe;
}

bool queueResolvedPackage(const DebridNet& net, const std::string& url, const RemoteFile& file,
                          const std::string& title, const ResolvedHead& probe, uint64_t& packageSize,
                          std::string& fallbackReason, const std::function<bool()>& stopped)
{
    const auto reject = [&fallbackReason](const std::string& reason) {
        fallbackReason = reason;
        return false;
    };
    packageSize = probe.packageSize;
    debridLog(net, "Real-Debrid filename candidate: listing='" + logField(file.name) + "'");
    if (url.compare(0, 8, "https://") != 0)
        return reject("resolved link is not HTTPS");
    if (!net.head || !net.queuePackage || !net.download)
        return reject("PS4 direct-package probe or BGFT callback is unavailable");

    const DirectFileType headerType = directFileType(probe.headerName);
    const DirectFileType urlType = directFileType(probe.urlName);
    const DirectFileType listingType = directFileType(file.name);
    DirectFileType type = DirectFileType::Unknown;
    std::string packageFileName;
    if (headerType == DirectFileType::Package || headerType == DirectFileType::Archive) {
        type = headerType;
        packageFileName = probe.headerName;
    } else if (urlType == DirectFileType::Package || urlType == DirectFileType::Archive) {
        type = urlType;
        packageFileName = probe.urlName;
    } else if (listingType == DirectFileType::Package || listingType == DirectFileType::Archive) {
        type = listingType;
        packageFileName = file.name;
    } else {
        packageFileName = !probe.headerName.empty() ? probe.headerName :
                          !probe.urlName.empty() ? probe.urlName : fileNameOnly(file.name);
    }
    if (type == DirectFileType::Archive)
        return reject("resolved file is an archive; retaining NULL_store downloader/extractor");
    if (!probe.ok) return reject(probe.reason.empty() ? "HEAD probe failed" : probe.reason);
    if (packageSize < 512)
        return reject("HEAD Content-Length is invalid or smaller than the 512-byte PKG header");

    std::string header;
    const auto begin = [&stopped](uint64_t offset, uint64_t) { return offset == 0 && !stopped(); };
    const auto write = [&header, &stopped](const unsigned char* data, size_t size) {
        const size_t keep = std::min<size_t>(512 - header.size(), size);
        header.append(reinterpret_cast<const char*>(data), keep);
        return keep == size && !stopped();
    };
    std::string why;
    const bool rangeComplete = net.download(url, 0, 512, begin, write, stopped, why);
    debridLog(net, "Real-Debrid PKG range probe: bytes=" + std::to_string(header.size()) +
                       " transport-ok=" + std::to_string(rangeComplete ? 1 : 0) +
                       " reason='" + logField(why) + "'");
    if (header.size() < 4 || stopped()) {
        return reject("range probe did not provide PKG magic" +
                      (why.empty() ? std::string() : ": " + why));
    }
    const bool pkgMagic = header.compare(0, 4, std::string("\x7f" "CNT", 4)) == 0;
    debridLog(net, std::string("Real-Debrid PKG magic: ") + (pkgMagic ? "matched" : "not matched"));
    if (!pkgMagic) {
        return reject(type == DirectFileType::Package ? "PKG filename has no PS4 PKG magic" :
                   "resolved file is not a PS4 PKG");
    }
    if (header.size() < 0x40 + 36 || stopped())
        return reject("range probe did not provide the complete PKG Content-ID");
    const std::string contentId = header.substr(0x40, 36);
    if (!validContentId(contentId))
        return reject("PKG header Content-ID at offset 0x40 is invalid");

    const std::string contentName = packageDisplayName(title, packageFileName);
    if (contentName.empty()) return reject("could not derive a display name for the package");
    debridLog(net, "Real-Debrid PKG ready for SceBgft: filename='" + logField(packageFileName) +
                       "' extension=.pkg packageSize=" + std::to_string(packageSize) +
                       " Content-ID=" + contentId + " contentName='" + logField(contentName) + "'");
    why.clear();
    if (!net.queuePackage(url, contentId, contentName, packageSize, why))
        return reject("SceBgft direct-task registration/start failed" +
                      (why.empty() ? std::string() : ": " + why));
    debridLog(net, "Real-Debrid package handed to SceBgft; queued in Notifications -> Downloads");
    return true;
}

bool truncateTo(const std::string& path, uint64_t size)
{
    FILE* file = fopen(path.c_str(), "r+b");
    if (!file) return false;
#ifdef _WIN32
    const bool ok = _chsize_s(_fileno(file), static_cast<long long>(size)) == 0;
#else
    const bool ok = ftruncate(fileno(file), static_cast<off_t>(size)) == 0;
#endif
    fclose(file);
    return ok;
}

// A lock and a thread: pthreads on the console (with a stack roomy enough for
// TLS), the standard library on the PC.
class Lock {
public:
#ifdef _WIN32
    void lock() { mutex_.lock(); }
    void unlock() { mutex_.unlock(); }
private:
    std::mutex mutex_;
#else
    Lock() { pthread_mutex_init(&mutex_, nullptr); }
    ~Lock() { pthread_mutex_destroy(&mutex_); }
    void lock() { pthread_mutex_lock(&mutex_); }
    void unlock() { pthread_mutex_unlock(&mutex_); }
private:
    pthread_mutex_t mutex_;
#endif
};

class Worker {
public:
    explicit Worker(std::function<void()> body) : body_(std::move(body))
    {
#ifdef _WIN32
        thread_ = std::thread(body_);
        started_ = true;
#else
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 512 * 1024);
        started_ = pthread_create(&thread_, &attr, entry, this) == 0;
        pthread_attr_destroy(&attr);
#endif
    }
    ~Worker() { join(); }
    bool started() const { return started_; }
    void join()
    {
        if (!started_) return;
#ifdef _WIN32
        thread_.join();
#else
        pthread_join(thread_, nullptr);
#endif
        started_ = false;
    }

private:
#ifdef _WIN32
    std::thread thread_;
#else
    pthread_t thread_;
    static void* entry(void* self)
    {
        static_cast<Worker*>(self)->body_();
        return nullptr;
    }
#endif
    std::function<void()> body_;
    bool started_ = false;
};

struct Transfer {
    const DebridNet& net;
    Client& client;
    Run& run;
    const std::string& id;
    const std::string& service;
    const torrent_callbacks* cb;
    int directStreams;
    uint64_t received = 0; // bytes this run, for the speed shown

    // One connection after the other, resumed from the file's end.
    // 0 done, 1 stopped, -1 failed.
    int sequential(const RemoteFile& file, std::string& path, const std::string& destination, const std::string& phase,
                   uint64_t done, uint64_t& total)
    {
        uint64_t have = path.empty() ? 0 : fileSize(path);
        if (!path.empty() && file.size && have == file.size && !exists(path + ".parts")) return 0;
        if (file.size && have > file.size) {
            remove(path.c_str());
            have = 0;
        }
        std::string why;
        int ignoredRanges = 0;
        for (int attempt = 0; attempt < kAttempts; attempt++) {
            const uint64_t before = have;
            if (run.stopped()) return 1;
            std::string url;
            if (!client.link(id, file, url, why)) {
                if (attempt + 1 >= kAttempts) break;
                run.report(why, 0, 0, true);
                if (!run.wait(kPollMs)) return 1;
                continue;
            }
            if (path.empty()) {
                // A link without a known name: the last part of its address.
                path = destination + "/" + safeName(url.substr(0, url.find('?')));
                have = fileSize(path);
            }
            FILE* out = nullptr;
            uint64_t written = have, skip = 0;
            bool oversized = false;
            const auto begin = [&](uint64_t start, uint64_t size) {
                if (start != 0 && start != have) return false;
                if (start == 0 && have > 0) {
                    // The server sends the whole file again: first ask another
                    // server; then keep what is here and skip the file's start.
                    if (++ignoredRanges <= 2) return false;
                    skip = have;
                }
                out = fopen(path.c_str(), have > 0 ? "ab" : "wb");
                if (out) setvbuf(out, nullptr, _IOFBF, kDiskWriteBuffer);
                written = have;
                if (size && !file.size && start == 0) total += size; // a size learnt only now
                return out != nullptr;
            };
            const auto write = [&](const unsigned char* data, size_t size) {
                if (skip) {
                    const size_t dropped = static_cast<size_t>(std::min<uint64_t>(skip, size));
                    skip -= dropped;
                    data += dropped;
                    size -= dropped;
                    if (!size) return !run.stopped();
                }
                if (file.size && written + size > file.size) {
                    oversized = true; // not the file the service listed
                    return false;
                }
                if (!out || fwrite(data, 1, size, out) != size) return false;
                written += size;
                received += size;
                if (cb->traffic) cb->traffic(cb->user, received);
                run.report(phase, done + written, std::max(total, done + written));
                return !run.stopped();
            };
            const auto stopped = [this] { return run.stopped(); };
            std::string failure;
            const bool ok = net.download(url, have, 0, begin, write, stopped, failure);
            const bool closed = out ? fclose(out) == 0 : true;
            if (run.stopped()) return 1;
            have = fileSize(path);
            if (ok && closed && (!file.size || have >= file.size)) {
                run.report(phase, done + have, std::max(total, done + have), true);
                return 0;
            }
            if (oversized) {
                remove(path.c_str());
                run.fail(service + " sent a file larger than it listed: " + safeName(path) + ".");
                return -1;
            }
            if (have > before) {
                attempt = -1; // it moved on: ask for the rest at once
                continue;
            }
            why = "The download from " + service + " was interrupted (" + failure + "); retrying.";
            run.report(why, 0, 0, true);
            if (!run.wait(3000 * (attempt + 1))) return 1;
        }
        run.fail(why.empty() ? "Could not download " + safeName(file.name) + " from " + service + "." : why);
        return -1;
    }

    // Several connections, each on a part of its own. Which parts arrived is
    // kept in <file>.parts ('1' per part), so a resumed download asks only
    // for the rest. 0 done, 1 stopped, -1 failed, 2 the server does not send
    // parts (the caller downloads the file in one piece).
    int parallel(const RemoteFile& file, const std::string& path, const std::string& phase, uint64_t done,
                 uint64_t total)
    {
        const size_t count = static_cast<size_t>((file.size + kPart - 1) / kPart);
        const std::string partsPath = path + ".parts";
        const std::string progressPath = partsPath + ".resume";
        std::string parts = readFile(partsPath);
        uint64_t have = fileSize(path);
        const bool validParts = parts.size() == count &&
            std::all_of(parts.begin(), parts.end(), [](char value) { return value == '0' || value == '1'; });
        if (!validParts) {
            if (have == file.size && !exists(partsPath) && !exists(progressPath)) return 0;
            if (have > file.size) {
                remove(path.c_str());
                have = 0;
            }
            parts.assign(count, '0');
        }

        std::vector<uint64_t> offsets(count, 0);
        if (validParts) {
            for (size_t i = 0; i < count; ++i) {
                if (parts[i] == '1')
                    offsets[i] = std::min<uint64_t>(kPart, file.size - i * kPart);
            }
        } else if (!exists(partsPath) && !exists(progressPath)) {
            for (size_t i = 0; i < count && have > i * kPart; ++i)
                offsets[i] = std::min<uint64_t>(kPart, std::min<uint64_t>(file.size, have) - i * kPart);
        }
        std::vector<uint64_t> savedOffsets;
        if (decodePartProgress(readFile(progressPath), file.size, count, savedOffsets)) {
            bool validProgress = true;
            for (size_t i = 0; i < count; ++i) {
                const uint64_t partSize = std::min<uint64_t>(kPart, file.size - i * kPart);
                if (savedOffsets[i] > partSize) {
                    validProgress = false;
                    break;
                }
            }
            if (validProgress) {
                for (size_t i = 0; i < count; ++i) {
                    offsets[i] = std::max(offsets[i], savedOffsets[i]);
                }
            }
        }
        for (size_t i = 0; i < count; ++i) {
            const uint64_t partSize = std::min<uint64_t>(kPart, file.size - i * kPart);
            if (offsets[i] == partSize) parts[i] = '1';
        }
        if (!exists(path)) {
            if (FILE* create = fopen(path.c_str(), "wb")) fclose(create);
        }
        if (!writeFile(partsPath, parts)) return 2;

        std::string url, why;
        if (!client.link(id, file, url, why)) {
            run.report(why, 0, 0, true);
            return 2; // the one-piece path asks again, and waits
        }

        Lock lock;
        Lock fileWriteLock;
        std::vector<char> taken(count, 0);
        std::vector<int> failures(count, 0);
        int streamLimit = std::max(1, std::min(kMaxStreams, directStreams));
        std::vector<uint64_t> inFlight(static_cast<size_t>(streamLimit), 0);
        bool stop = false, refused = false, failed = false;
        int running = 0, linkGeneration = 0;

        const auto stream = [&](int slot) {
#ifdef _WIN32
            const int out = _open(path.c_str(), _O_RDWR | _O_BINARY);
#else
            const int out = open(path.c_str(), O_RDWR);
#endif
            std::vector<unsigned char> diskBuffer;
            diskBuffer.reserve(kDiskWriteBuffer);
            uint64_t diskOffset = 0;
            for (;;) {
                size_t part = count;
                std::string address;
                int generation = 0;
                {
                    std::lock_guard<Lock> guard(lock);
                    if (out < 0) {
                        failed = true;
                        why = "Cannot open " + safeName(path) + " for writing.";
                    }
                    if (stop || failed || refused || slot >= streamLimit) break;
                    for (size_t i = 0; i < count && part == count; i++) {
                        if (offsets[i] < std::min<uint64_t>(kPart, file.size - i * kPart) && !taken[i])
                            part = i;
                    }
                    if (part == count) break; // the rest is with the other connections
                    taken[part] = 1;
                    address = url;
                    generation = linkGeneration;
                }
                const uint64_t from = part * kPart;
                const uint64_t to = std::min<uint64_t>(file.size, from + kPart);
                uint64_t at = from + offsets[part];
                const uint64_t startingOffset = offsets[part];
                const double partStarted = secondsNow();
                {
                    std::lock_guard<Lock> guard(lock);
                    inFlight[slot] = 0;
                }
                const auto flush = [&]() {
                    if (diskBuffer.empty()) return true;
                    const size_t buffered = diskBuffer.size();
                    const uint64_t flushedThrough = diskOffset + buffered;
                    {
                        std::lock_guard<Lock> writeGuard(fileWriteLock);
                        if (!writeAt(out, diskBuffer.data(), buffered, diskOffset)) return false;
                    }
                    diskOffset = flushedThrough;
                    diskBuffer.clear();
                    std::lock_guard<Lock> guard(lock);
                    offsets[part] = std::max(offsets[part], flushedThrough - from);
                    inFlight[slot] = at > from + offsets[part] ? at - from - offsets[part] : 0;
                    return true;
                };
                bool diskError = false;
                while (at < to) {
                    const uint64_t before = at;
                    const auto begin = [&](uint64_t start, uint64_t) {
                        if (start != at) {
                            std::lock_guard<Lock> guard(lock);
                            refused = true; // the whole file instead of the part
                            return false;
                        }
                        return true;
                    };
                    const auto write = [&](const unsigned char* data, size_t size) {
                        if (at + size > to) {
                            // More than the part: the server ignored the range.
                            std::lock_guard<Lock> guard(lock);
                            refused = true;
                            return false;
                        }
                        size_t copied = 0;
                        while (copied < size) {
                            if (diskBuffer.empty()) diskOffset = at + copied;
                            const size_t amount = std::min(kDiskWriteBuffer - diskBuffer.size(), size - copied);
                            diskBuffer.insert(diskBuffer.end(), data + copied, data + copied + amount);
                            copied += amount;
                            if (diskBuffer.size() == kDiskWriteBuffer && !flush()) {
                                diskError = true;
                                return false;
                            }
                        }
                        at += size;
                        std::lock_guard<Lock> guard(lock);
                        inFlight[slot] = at > from + offsets[part] ? at - from - offsets[part] : 0;
                        received += size;
                        return !stop && slot < streamLimit;
                    };
                    const auto stopped = [&] {
                        std::lock_guard<Lock> guard(lock);
                        return stop || slot >= streamLimit;
                    };
                    std::string failure;
                    const bool downloaded = net.download(address, at, to, begin, write, stopped, failure);
                    if (!flush()) diskError = true;
                    std::unique_lock<Lock> guard(lock);
                    if (stop || refused || diskError || slot >= streamLimit) break;
                    uint32_t resourceCode = 0;
                    if (!downloaded && nativeResourceFailure(failure, resourceCode)) {
                        const int previousLimit = streamLimit;
                        if (streamLimit > 1) --streamLimit;
                        const int reducedLimit = streamLimit;
                        guard.unlock();
                        char message[160];
                        if (resourceCode) {
                            snprintf(message, sizeof message,
                                     "native resource error code=0x%08X; stream limit %d -> %d",
                                     resourceCode, previousLimit, reducedLimit);
                        } else {
                            snprintf(message, sizeof message,
                                     "native resource allocation failure; stream limit %d -> %d",
                                     previousLimit, reducedLimit);
                        }
                        debridLog(net, message);
                        guard.lock();
                        break;
                    }
                    if (at > before) continue; // the server sends parts of parts: ask for the rest
                    // Nothing came: maybe the address expired. Ask for a new one.
                    if (++failures[part] >= kAttempts) {
                        failed = true;
                        why = "The download from " + service + " keeps failing (" + failure + ").";
                        break;
                    }
                    if (generation == linkGeneration) {
                        guard.unlock();
                        std::string fresh, error;
                        const bool got = client.link(id, file, fresh, error);
                        guard.lock();
                        if (got && generation == linkGeneration) {
                            url = fresh;
                            ++linkGeneration;
                        }
                    }
                    address = url;
                    generation = linkGeneration;
                    guard.unlock();
                    if (net.sleep) net.sleep(1000);
                }
                {
                    std::lock_guard<Lock> guard(lock);
                    inFlight[slot] = 0;
                    taken[part] = 0;
                    if (diskError) {
                        failed = true;
                        why = "Disk write failed. Check free space.";
                    }
                    if (at == to) {
                        parts[part] = '1';
                        offsets[part] = to - from;
                        if (!writeFile(partsPath, parts)) {
                            failed = true;
                            why = "Could not save download resume state.";
                        }
                    }
                }
                if (at == to) {
                    const double elapsed = std::max(0.001, secondsNow() - partStarted);
                    const double megabytesPerSecond =
                        static_cast<double>(to - from - startingOffset) / (1024.0 * 1024.0) / elapsed;
                    char message[128];
                    snprintf(message, sizeof message, "Debrid: stream %d part %zu %.2f MB/s",
                             slot + 1, part + 1, megabytesPerSecond);
                    debridLog(net, message);
                }
            }
            if (out >= 0) {
#ifdef _WIN32
                _close(out);
#else
                close(out);
#endif
            }
            std::lock_guard<Lock> guard(lock);
            --running;
        };

        std::vector<std::unique_ptr<Worker>> workers;
        const int workerCount = streamLimit;
        {
            std::lock_guard<Lock> guard(lock);
            running = workerCount;
        }
        for (int slot = 0; slot < workerCount; slot++) {
            workers.emplace_back(new Worker([&stream, slot] { stream(slot); }));
            if (!workers.back()->started()) {
                std::lock_guard<Lock> guard(lock);
                --running;
            }
        }
        uint64_t lastReceived = 0;
        uint64_t lastTotalBytes = received;
        double lastTotalAt = secondsNow();
        bool complete = false;
        for (;;) {
            uint64_t arrived = 0, moved = 0;
            bool over = false;
            {
                std::lock_guard<Lock> guard(lock);
                size_t whole = 0;
                for (size_t i = 0; i < count; i++) {
                    arrived += offsets[i];
                    if (parts[i] == '1')
                        whole++;
                }
                for (uint64_t bytes : inFlight) arrived += bytes;
                moved = received;
                complete = whole == count;
                over = running == 0;
            }
            if (moved != lastReceived && cb->traffic) cb->traffic(cb->user, moved);
            lastReceived = moved;
            const double now = secondsNow();
            if (now - lastTotalAt >= 5.0) {
                const double elapsed = now - lastTotalAt;
                const double megabytesPerSecond =
                    static_cast<double>(moved - lastTotalBytes) / (1024.0 * 1024.0) / elapsed;
                char message[96];
                snprintf(message, sizeof message, "Debrid: total %.2f MB/s", megabytesPerSecond);
                debridLog(net, message);
                lastTotalBytes = moved;
                lastTotalAt = now;
            }
            run.report(phase, done + arrived, std::max(total, done + file.size));
            if (over) break;
            if (run.stopped()) {
                std::lock_guard<Lock> guard(lock);
                stop = true;
            }
            if (net.sleep) net.sleep(250);
        }
        workers.clear(); // joins
        const auto saveProgress = [&]() {
            return writeFile(progressPath, encodePartProgress(file.size, offsets)) &&
                   writeFile(partsPath, parts);
        };
        if (run.stopped()) {
            if (!saveProgress()) {
                run.fail("Could not save download resume state.");
                return -1;
            }
            return 1;
        }
        if (complete) {
            remove(partsPath.c_str());
            remove(progressPath.c_str());
            return 0;
        }
        if (refused) {
            uint64_t keep = 0;
            for (size_t i = 0; i < count; ++i) {
                const uint64_t partSize = std::min<uint64_t>(kPart, file.size - i * kPart);
                keep += offsets[i];
                if (offsets[i] != partSize) break;
            }
            if (keep == 0) {
                remove(path.c_str());
            } else if (!truncateTo(path, keep)) {
                run.fail("Could not truncate an unsupported range response for resume.");
                return -1;
            }
            remove(partsPath.c_str());
            remove(progressPath.c_str());
            return 2;
        }
        if (!saveProgress()) {
            run.fail("Could not save download resume state.");
            return -1;
        }
        run.fail(why.empty() ? "Could not download " + safeName(path) + " from " + service + "." : why);
        return -1;
    }
};


} // namespace

const char* debridServiceName(int service)
{
    return kNames[service >= 0 && service < kServices ? service : 0];
}

DebridConfig debridConfig(const std::string& dataRoot)
{
    DebridConfig config;
    const std::string settings = readFile(dataRoot + "/settings.txt");
    const size_t at = settings.find("debrid=");
    if (at != std::string::npos && (at == 0 || settings[at - 1] == '\n')) {
        config.service = atoi(settings.c_str() + at + 7);
    }
    if (config.service <= 0 || config.service >= kServices) {
        config.service = 0;
        return config;
    }
    const std::string keys = readFile(dataRoot + "/debrid-keys.txt");
    const std::string prefix = std::to_string(config.service) + "=";
    for (size_t from = 0; from < keys.size();) {
        size_t end = keys.find('\n', from);
        if (end == std::string::npos) end = keys.size();
        if (keys.compare(from, prefix.size(), prefix) == 0) {
            config.key = keys.substr(from + prefix.size(), end - from - prefix.size());
            while (!config.key.empty() && (config.key.back() == '\r' || config.key.back() == ' ')) config.key.pop_back();
        }
        from = end + 1;
    }
    return config;
}

std::string debridMagnet(const std::string& metainfo)
{
    if (isMagnetLink(metainfo)) {
        const auto end = metainfo.find_last_not_of(" \t\r\n");
        return metainfo.substr(0, end + 1);
    }
    char hash[41];
    if (torrent_identity(reinterpret_cast<const unsigned char*>(metainfo.data()), metainfo.size(), hash) != 0) {
        return std::string();
    }
    const TorrentFacts facts = torrentFacts(metainfo);
    std::string magnet = std::string("magnet:?xt=urn:btih:") + hash;
    if (!facts.name.empty()) magnet += "&dn=" + urlEncode(facts.name);
    for (const std::string& tracker : facts.trackers) magnet += "&tr=" + urlEncode(tracker);
    return magnet;
}

int debridRun(const DebridNet& net, const DebridConfig& config, const std::string& metainfo,
              const std::string& statePath, const std::string& destination, const torrent_callbacks* callbacks,
              const std::string& contentName, bool fromMagnet)
{
    Run run{ net, callbacks };
    Client client(net, config);
    const std::string service = client.name();
    if (!config.enabled() || !net.request || !net.download) {
        run.fail("Debrid is not set up. Choose a service and its API key in Settings.");
        return -1;
    }
    makeSharedDirectory(destination.c_str());

    // The transfer at the service: the one added before, or a new one.
    std::string id;
    {
        const std::string saved = readFile(statePath);
        const std::string mark = std::to_string(config.service) + "\n";
        if (saved.compare(0, mark.size(), mark) == 0) {
            id = saved.substr(mark.size());
            while (!id.empty() && (id.back() == '\n' || id.back() == '\r')) id.pop_back();
        }
    }
    std::string why;
    Remote remote;
    int misses = 0, readds = 0;
    for (int attempt = 0;; attempt++) {
        if (run.stopped()) return 1;
        if (id.empty()) {
            run.report("Sending the torrent to " + service, 0, 0, true);
            if (!client.add(metainfo, id, why, fromMagnet)) {
                run.fail(why);
                return -1;
            }
            writeFile(statePath, std::to_string(config.service) + "\n" + id + "\n");
        }
        if (!client.status(id, remote, why)) {
            // A passing network problem: wait and ask again.
            if (attempt >= 20) {
                run.fail(why);
                return -1;
            }
            run.report(why, 0, 0, true);
            if (!run.wait(kPollMs)) return 1;
            continue;
        }
        if (remote.state == Remote::Missing) {
            // Just added, a service may not list it for a while; one that
            // stays missing was removed there: add it again (twice at most).
            if (++misses < 6) {
                run.report("Sending the torrent to " + service, 0, 0, true);
                if (!run.wait(kPollMs)) return 1;
                continue;
            }
            misses = 0;
            if (++readds > 2) {
                run.fail(service + " lost the transfer.");
                return -1;
            }
            id.clear();
            continue;
        }
        misses = 0;
        if (remote.state == Remote::Failed) {
            remove(statePath.c_str());
            run.fail(remote.message);
            return -1;
        }
        if (remote.state == Remote::Ready) break;
        // Still downloading at the service.
        char percent[16];
        snprintf(percent, sizeof percent, "%.0f%%", std::max(0.0, std::min(1.0, remote.progress)) * 100);
        const uint64_t total = remote.size;
        (void)total;
        run.report(service + " is downloading the torrent: " + percent +
                       (remote.message.empty() ? std::string() : " (" + remote.message + ")"),
                   0, 0, true); // text only: the bar shows this console's own download
        attempt = 0;
        if (!run.wait(kPollMs)) return 1;
    }

    // The files, one after the other. A large file comes in parts over
    // several connections at once; any file resumes where it stopped.
    uint64_t total = 0, done = 0;
    for (const RemoteFile& file : remote.files) total += file.size;
    const uint32_t directStreams =
        callbacks && callbacks->options ? callbacks->options->direct_streams : 0;
    const int requestedStreams = directStreams > 0
                                     ? static_cast<int>(std::min<uint32_t>(directStreams, kMaxStreams))
                                     : kDefaultStreams;
    const uint32_t packageSource =
        callbacks && callbacks->options ? callbacks->options->package_source : 0;
    Transfer transfer{ net, client, run, id, service, callbacks, requestedStreams };
    bool queuedPackage = false;
    for (size_t index = 0; index < remote.files.size(); index++) {
        const RemoteFile& file = remote.files[index];
        RemoteFile downloadFile = file;
        uint64_t packageSize = 0;
        std::string url;
        bool inferredNameFromResolvedUrl = false;
        if (config.service == REAL_DEBRID) {
            std::string linkError;
            std::string fallbackReason;
            const auto stopped = [&run] { return run.stopped(); };
            const bool resolved = client.link(id, file, url, linkError);
            if (resolved) {
                const ResolvedHead head = probeResolvedHead(net, url);
                packageSize = head.packageSize;
                if (!downloadFile.size && packageSize) {
                    downloadFile.size = packageSize;
                    total += packageSize;
                }
                if (downloadFile.name.empty()) {
                    if (!head.urlName.empty()) {
                        downloadFile.name = head.urlName;
                        inferredNameFromResolvedUrl = true;
                    } else if (!head.headerName.empty()) {
                        downloadFile.name = head.headerName;
                    }
                }
                if (packageSource == 1 &&
                    queueResolvedPackage(net, url, file, contentName, head, packageSize,
                                         fallbackReason, stopped)) {
                    queuedPackage = true;
                    done += packageSize;
                    total = std::max(total, done);
                    run.report("Queued in PS4 Notifications -> Downloads", done, total, true);
                    continue;
                }
                if (packageSource == 0) {
                    debridLog(net, "Debrid: downloading with the NULL_store downloader");
                } else {
                    if (fallbackReason.empty())
                        fallbackReason = "direct package handoff was not selected";
                    debridLog(net, "Real-Debrid fallback to NULL_store internal HTTPS downloader: " +
                                       fallbackReason);
                }
            } else {
                fallbackReason = "Real-Debrid link resolution failed: " + linkError;
                debridLog(net, "Real-Debrid fallback to NULL_store internal HTTPS downloader: " +
                                   fallbackReason);
            }
        }
        std::string path = downloadFile.name.empty() ? std::string() :
                           destination + "/" + safeName(downloadFile.name);
        if (inferredNameFromResolvedUrl) {
            const std::string legacyPath =
                destination + "/" + safeName(url.substr(0, url.find('?')));
            if (legacyPath != path && fileSize(legacyPath) > 0 && fileSize(path) == 0)
                path = legacyPath;
        }
        const std::string phase = "Downloading from " + service + " (" + std::to_string(index + 1) + "/" +
                                  std::to_string(remote.files.size()) + "): " +
                                  safeName(path.empty() ? downloadFile.ref : path);
        const bool parallel = !path.empty() && downloadFile.size >= 2 * kPart;
        const size_t parts = parallel ?
            static_cast<size_t>((downloadFile.size + kPart - 1) / kPart) : 1;
        debridLog(net, "Debrid: download mode=" + std::string(parallel ? "parallel" : "sequential") +
                           " size=" + std::to_string(downloadFile.size) +
                           " parts=" + std::to_string(parts));
        int result = 2;
        if (parallel) {
            result = transfer.parallel(downloadFile, path, phase, done, total);
        }
        if (result == 2) { // small, of unknown size, or the server does not send parts
            result = transfer.sequential(downloadFile, path, destination, phase, done, total);
        }
        if (result != 0) return result;
        done += downloadFile.size ? downloadFile.size : fileSize(path);
        total = std::max(total, done);
    }
    if (queuedPackage) {
        run.report("Queued in PS4 Notifications -> Downloads", done, std::max(total, done), true);
        return 3;
    }
    run.report("Downloaded from " + service, done, std::max(total, done), true);
    return 0;
}
