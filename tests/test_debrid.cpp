// Debrid transfers against scripted services: TorBox, Real-Debrid and
// AllDebrid answer as their documentation and probes show; the files are
// "downloaded" from memory, interrupted once to check the resume.
#include "../src/debrid.h"
#include "../src/catalog.h"
#include "../src/json_lite.h"
#include "../src/net_policy.h"

#include <algorithm>
#include <cassert>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

extern "C" int torrent_identity(const unsigned char*, size_t, char out[41])
{
    strcpy(out, "0123456789abcdef0123456789abcdef01234567");
    return 0;
}

namespace {

struct Call {
    std::string method, url, body;
    std::vector<std::string> headers;
};

struct Script {
    std::vector<Call> calls;
    std::map<std::string, std::string> files; // address -> contents
    std::map<std::string, std::string> responseHeaders;
    std::function<std::string(const Call&, int&)> answer;
    bool headOk = true, queueOk = true;
    int headStatus = 200, headReads = 0, rangeReads = 0;
    std::string queuedUrl, queuedContentId, queuedContentName;
    uint64_t queuedSize = 0;
    std::vector<std::string> logs;
    int interruptions = 1; // the first download stops half way
    size_t chunk = 0;      // > 0: every answer carries at most this many bytes, then ends normally
    bool ignoreRange = false; // the server always sends the whole file
    bool cancelFirstRange = false, cancelTriggered = false;
    uint64_t resourceFailureOffset = UINT64_MAX;
    bool resourceFailureTriggered = false;
    std::atomic<bool> stopRequested{false};
    std::vector<std::pair<uint64_t, uint64_t>> requestedRanges;
    std::mutex lock;          // the parallel download calls from several threads
    std::string phase, error;
    uint64_t done = 0, total = 0;
};

Script* script = nullptr;

DebridNet network()
{
    DebridNet net;
    net.request = [](const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                     const std::string& body, std::string& out, int& status) {
        Call call{ method, url, body, headers };
        std::lock_guard<std::mutex> guard(script->lock);
        script->calls.push_back(call);
        status = 200;
        out = script->answer(call, status);
        return true;
    };
    net.head = [](const std::string& url, std::map<std::string, std::string>& headers, int& status, std::string& why) {
        std::lock_guard<std::mutex> guard(script->lock);
        ++script->headReads;
        script->calls.push_back({"HEAD", url, "", {}});
        headers = script->responseHeaders;
        status = script->headStatus;
        if (!script->headOk) why = "scripted HEAD failure";
        return script->headOk;
    };
    net.download = [](const std::string& url, uint64_t offset, uint64_t last,
                      const std::function<bool(uint64_t, uint64_t)>& begin,
                      const std::function<bool(const unsigned char*, size_t)>& write,
                      const std::function<bool()>& stopped,
                      std::string& why) {
        std::unique_lock<std::mutex> guard(script->lock);
        const auto found = script->files.find(url);
        if (found == script->files.end()) {
            why = "http 404";
            return false;
        }
        const std::string& data = found->second;
        script->requestedRanges.emplace_back(offset, last);
        if (offset == 0 && last == 512) ++script->rangeReads;
        const bool resourceFailure = offset == script->resourceFailureOffset &&
                                     last != 512 && !script->resourceFailureTriggered;
        if (resourceFailure) script->resourceFailureTriggered = true;
        const bool cancelThis = script->cancelFirstRange && !script->cancelTriggered;
        if (cancelThis) script->cancelTriggered = true;
        if (script->ignoreRange) {
            offset = 0;
            last = 0;
        }
        const size_t stop = last ? static_cast<size_t>(last) : data.size();
        bool interrupted = false;
        if (script->interruptions > 0) {
            script->interruptions--;
            interrupted = true;
        }
        const size_t chunk = script->chunk;
        guard.unlock();
        if (stopped && stopped()) {
            why = "cancelled";
            return false;
        }
        if (!begin(offset, data.size())) return false;
        if (resourceFailure) {
            why = "send_request result=0x80950000 errno=12 ssl=0x809517D5";
            return false;
        }
        if (cancelThis) {
            const size_t partial = std::min<size_t>(1024 * 1024, stop - static_cast<size_t>(offset));
            if (partial && !write(reinterpret_cast<const unsigned char*>(data.data() + offset), partial))
                return false;
            script->stopRequested = true;
            // A real cancel reaches the workers through the shared stop flag, which the main loop sets after it
            // polls. Wait for that here, so the part is stopped (and kept partly done) and not retried.
            for (int waited = 0; stopped && !stopped() && waited < 10000; ++waited) usleep(1000);
            why = "cancelled";
            return false;
        }
        size_t end = stop;
        if (interrupted) {
            end = offset + (stop - offset) / 2;
        } else if (chunk && offset + chunk < stop) {
            if (!write(reinterpret_cast<const unsigned char*>(data.data() + offset), chunk)) return false;
            return true; // a whole answer, but only part of the file
        }
        if (!write(reinterpret_cast<const unsigned char*>(data.data() + offset), end - offset)) return false;
        if (end < stop) {
            why = "body_read";
            return false;
        }
        return true;
    };
    net.queuePackage = [](const std::string& url, const std::string& contentId, const std::string& contentName,
                          uint64_t packageSize, std::string& why) {
        std::lock_guard<std::mutex> guard(script->lock);
        script->queuedUrl = url;
        script->queuedContentId = contentId;
        script->queuedContentName = contentName;
        script->queuedSize = packageSize;
        if (!script->queueOk) why = "scripted BGFT registration failure (0x80990001)";
        return script->queueOk;
    };
    net.log = [](const std::string& message) {
        std::lock_guard<std::mutex> guard(script->lock);
        script->logs.push_back(message);
    };
    net.sleep = [](int) {};
    return net;
}

torrent_callbacks callbacks()
{
    torrent_callbacks cb = {};
    cb.user = nullptr;
    cb.stopped = [](void*) { return script->stopRequested.load() ? 1 : 0; };
    cb.progress = [](void*, const char* phase, uint64_t done, uint64_t total, unsigned) {
        script->phase = phase;
        script->done = done;
        script->total = total;
    };
    cb.error = [](void*, const char* why) { script->error = why; };
    return cb;
}

bool has(const Call& call, const char* text)
{
    return call.url.find(text) != std::string::npos;
}

void clean(const std::string& dir)
{
    remove((dir + "/game.pkg").c_str());
    remove((dir + "/update.pkg").c_str());
    remove("build/debrid-test/state");
}

} // namespace

int main()
{
    mkdir("build", 0777);
    mkdir("build/debrid-test", 0777);
    const std::string dir = "build/debrid-test/out";
    mkdir(dir.c_str(), 0777);
    const std::string meta = "d8:announce21:udp://tracker.test:804:infod4:name9:Game Test6:lengthi1eee";
    const DebridNet net = network();

    // JSON reader.
    {
        const json::Value v = json::parse("{\"a\":[1,{\"b\":\"x\\u00e9\\n\"}],\"c\":true,\"d\":null,\"e\":12345678901234}");
        assert(v["a"].at(1)["b"].str() == "x\xC3\xA9\n" && v["c"].truthy() && v["d"].isNull() && v["e"].u64() == 12345678901234ULL);
        assert(json::parse("{broken").isNull());
    }
    // Magnet link: hash, name and trackers.
    assert(debridMagnet(meta) == "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=Game%20Test&tr=udp%3A%2F%2Ftracker.test%3A80");

    // Settings as the store writes them.
    writeFile("build/debrid-test/settings.txt", "source=0\nsort=0\nofficial-art=1\ndebrid=4\n");
    writeFile("build/debrid-test/debrid-keys.txt", "1=rd-key\n4=tb-key\n");
    {
        const DebridConfig config = debridConfig("build/debrid-test");
        assert(config.service == 4 && config.key == "tb-key" && config.enabled());
        assert(std::string(debridServiceName(4)) == "TorBox");
    }

    // TorBox: upload the torrent file, wait while it downloads, then each file.
    {
        Script s;
        script = &s;
        int polls = 0;
        s.files["https://cdn.tb/game"] = std::string(1000, 'g');
        s.files["https://cdn.tb/update"] = std::string(300, 'u');
        s.answer = [&](const Call& call, int&) -> std::string {
            if (has(call, "/torrents/createtorrent")) {
                assert(call.method == "POST" && call.body.find("filename=\"game.torrent\"") != std::string::npos &&
                       call.body.find(meta) != std::string::npos);
                bool bearer = false;
                for (auto& h : call.headers) bearer = bearer || h == "Authorization: Bearer tb-key";
                assert(bearer);
                return "{\"success\":true,\"error\":null,\"detail\":\"ok\",\"data\":{\"torrent_id\":777,\"hash\":\"x\"}}";
            }
            if (has(call, "/torrents/mylist")) {
                assert(has(call, "id=777"));
                if (polls == 0) {
                    polls++;
                    return "{\"success\":false,\"error\":\"NOT_FOUND\",\"detail\":\"Torrent not found\",\"data\":null}";
                }
                if (polls++ < 3)
                    return "{\"success\":true,\"data\":{\"id\":777,\"download_state\":\"downloading\",\"progress\":0.5,\"size\":1300,"
                           "\"download_finished\":false,\"download_present\":false,\"files\":[]}}";
                return "{\"success\":true,\"data\":[{\"id\":5,\"download_state\":\"completed\",\"download_present\":true,"
                       "\"files\":[{\"id\":0,\"name\":\"Other/other.pkg\",\"size\":9}]},{\"id\":777,\"download_state\":\"completed\",\"progress\":1,\"size\":1300,"
                       "\"download_finished\":true,\"download_present\":true,\"files\":["
                       "{\"id\":0,\"name\":\"Game Test/game.pkg\",\"size\":1000},{\"id\":1,\"name\":\"Game Test/update.pkg\",\"size\":300}]}]}";
            }
            if (has(call, "/torrents/requestdl")) {
                assert(has(call, "token=tb-key") && has(call, "torrent_id=777"));
                return has(call, "file_id=0") ? "{\"success\":true,\"data\":\"https://cdn.tb/game\"}"
                                              : "{\"success\":true,\"data\":\"https://cdn.tb/update\"}";
            }
            assert(!"unexpected TorBox call");
            return "";
        };
        clean(dir);
        torrent_callbacks cb = callbacks();
        const int result = debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb);
        assert(result == 0);
        assert(readFile(dir + "/game.pkg") == std::string(1000, 'g') && readFile(dir + "/update.pkg") == std::string(300, 'u'));
        assert(s.done == 1300 && s.total == 1300 && polls == 4);
        assert(readFile("build/debrid-test/state") == "4\n777\n");

        // Run again: the transfer is reused and the complete files are kept.
        const size_t before = s.calls.size();
        assert(debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb) == 0);
        for (size_t i = before; i < s.calls.size(); i++) assert(!has(s.calls[i], "createtorrent") && !has(s.calls[i], "requestdl"));
    }

    // TorBox refuses the key.
    {
        Script s;
        script = &s;
        s.answer = [](const Call&, int& status) -> std::string {
            status = 403;
            return "{\"success\":false,\"error\":\"BAD_TOKEN\",\"detail\":\"Your token is invalid\",\"data\":null}";
        };
        clean(dir);
        torrent_callbacks cb = callbacks();
        assert(debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb) == -1);
        assert(s.error == "TorBox refused the API key. Check it in Settings.");
    }

    // Real-Debrid: add, select the files, unrestrict each link.
    {
        writeFile("build/debrid-test/settings.txt", "debrid=1\n");
        Script s;
        script = &s;
        s.interruptions = 0;
        s.chunk = 64; // the file comes in eight parts
        bool selected = false;
        s.files["https://dl.rd/game.pkg"] = std::string(500, 'r');
        s.answer = [&](const Call& call, int& status) -> std::string {
            if (has(call, "/torrents/addTorrent")) {
                assert(call.method == "PUT" && call.body == meta);
                status = 201;
                return "{\"id\":\"RDID\",\"uri\":\"https://api.real-debrid.com/rest/1.0/torrents/info/RDID\"}";
            }
            if (has(call, "/torrents/info/RDID")) {
                if (!selected)
                    return "{\"id\":\"RDID\",\"status\":\"waiting_files_selection\",\"progress\":0,\"bytes\":500,\"files\":[],\"links\":[]}";
                return "{\"id\":\"RDID\",\"status\":\"downloaded\",\"progress\":100,\"bytes\":500,"
                       "\"files\":[{\"id\":1,\"path\":\"/Game/game.pkg\",\"bytes\":500,\"selected\":1},"
                       "{\"id\":2,\"path\":\"/Game/readme.txt\",\"bytes\":10,\"selected\":0}],"
                       "\"links\":[\"https://real-debrid.com/d/ABC\"]}";
            }
            if (has(call, "/torrents/selectFiles/RDID")) {
                assert(call.body == "files=all");
                selected = true;
                status = 204;
                return "";
            }
            if (has(call, "/unrestrict/link")) {
                assert(call.body == "link=https%3A%2F%2Freal-debrid.com%2Fd%2FABC");
                return "{\"filename\":\"game.pkg\",\"filesize\":500,\"download\":\"https://dl.rd/game.pkg\"}";
            }
            assert(!"unexpected Real-Debrid call");
            return "";
        };
        clean(dir);
        torrent_callbacks cb = callbacks();
        assert(debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb) == 0);
        assert(readFile(dir + "/game.pkg") == std::string(500, 'r') && selected);
    }

    // Real-Debrid with a magnet source: the magnet is added, and no torrent file
    // is uploaded (Real-Debrid rejects the file built from the peers' metadata).
    {
        writeFile("build/debrid-test/settings.txt", "debrid=1\n");
        remove("build/debrid-test/state-magnet");
        Script s;
        script = &s;
        s.interruptions = 0;
        s.chunk = 64;
        bool selected = false;
        bool added = false;
        s.files["https://dl.rd/game.pkg"] = std::string(500, 'r');
        s.answer = [&](const Call& call, int& status) -> std::string {
            if (has(call, "/torrents/addTorrent")) {
                assert(!"a magnet source must not upload a torrent file");
                return "";
            }
            if (has(call, "/torrents/addMagnet")) {
                assert(call.method == "POST" && call.body.rfind("magnet=magnet%3A%3Fxt%3Durn%3Abtih%3A", 0) == 0);
                added = true;
                status = 201;
                return "{\"id\":\"RDID\",\"uri\":\"https://api.real-debrid.com/rest/1.0/torrents/info/RDID\"}";
            }
            if (has(call, "/torrents/info/RDID")) {
                if (!selected)
                    return "{\"id\":\"RDID\",\"status\":\"waiting_files_selection\",\"progress\":0,\"bytes\":500,\"files\":[],\"links\":[]}";
                return "{\"id\":\"RDID\",\"status\":\"downloaded\",\"progress\":100,\"bytes\":500,"
                       "\"files\":[{\"id\":1,\"path\":\"/Game/game.pkg\",\"bytes\":500,\"selected\":1}],"
                       "\"links\":[\"https://real-debrid.com/d/ABC\"]}";
            }
            if (has(call, "/torrents/selectFiles/RDID")) {
                assert(call.body == "files=all");
                selected = true;
                status = 204;
                return "";
            }
            if (has(call, "/unrestrict/link")) {
                return "{\"filename\":\"game.pkg\",\"filesize\":500,\"download\":\"https://dl.rd/game.pkg\"}";
            }
            assert(!"unexpected Real-Debrid call");
            return "";
        };
        clean(dir);
        torrent_callbacks cb = callbacks();
        assert(debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state-magnet", dir, &cb,
                         "", true) == 0);
        assert(added && selected);
        assert(readFile(dir + "/game.pkg") == std::string(500, 'r'));
    }

    // Resolved Real-Debrid packages are probed and handed to the native
    // downloader; a failed registration and archive files stay in the app.
    for (int scenario = 0; scenario < 6; ++scenario) {
        Script s;
        script = &s;
        s.interruptions = 0;
        s.queueOk = scenario != 1;
        const bool archive = scenario == 2;
        const bool urlOnlyName = scenario == 3;
        const bool extensionless = scenario == 4;
        const bool internalOnly = scenario == 5;
        const std::string fileName = archive ? "game.zip" : "game.pkg";
        const std::string listedName = scenario == 0 || urlOnlyName || extensionless ? "unknown" : fileName;
        const std::string url = archive ? "https://dl.rd/game.zip" :
                                scenario == 0 ? "https://dl.rd/download/opaque" :
                                urlOnlyName ? "https://dl.rd/download/game.pkg?auth=temporary" :
                                extensionless ? "https://dl.rd/d/OPAQUE" :
                                              "https://dl.rd/game.pkg";
        std::string package(1024, '\0');
        const std::string contentId = "UP9000-CUSA03220_00-GTSPORT000000000";
        if (!archive) {
            package.replace(0, 4, std::string("\x7f" "CNT", 4));
            package.replace(0x40, contentId.size(), contentId);
        }
        s.files[url] = package;
        s.responseHeaders["content-length"] = "1024";
        if (!urlOnlyName && !extensionless)
            s.responseHeaders["content-disposition"] = "attachment; filename=\"" + fileName + "\"";
        bool selected = false;
        s.answer = [&](const Call& call, int& status) -> std::string {
            if (has(call, "/torrents/addTorrent")) {
                status = 201;
                return "{\"id\":\"RDID\",\"uri\":\"https://api.real-debrid.com/rest/1.0/torrents/info/RDID\"}";
            }
            if (has(call, "/torrents/info/RDID")) {
                if (!selected)
                    return "{\"id\":\"RDID\",\"status\":\"waiting_files_selection\",\"progress\":0,\"bytes\":1024,\"files\":[],\"links\":[]}";
                return "{\"id\":\"RDID\",\"status\":\"downloaded\",\"progress\":100,\"bytes\":1024,"
                       "\"files\":[{\"id\":1,\"path\":\"/Game/" + listedName + "\",\"bytes\":1024,\"selected\":1}],"
                       "\"links\":[\"https://real-debrid.com/d/ABC\"]}";
            }
            if (has(call, "/torrents/selectFiles/RDID")) {
                selected = true;
                status = 204;
                return "";
            }
            if (has(call, "/unrestrict/link"))
                return "{\"filename\":\"" + fileName + "\",\"filesize\":1024,\"download\":\"" + url + "\"}";
            assert(!"unexpected Real-Debrid direct-PKG call");
            return "";
        };
        const std::string state = "build/debrid-test/direct-state-" + std::to_string(scenario);
        unlink(state.c_str());
        unlink((dir + "/" + fileName).c_str());
        torrent_callbacks cb = callbacks();
        torrent_options options = {};
        options.package_source = internalOnly ? 0 : 1;
        cb.options = &options;
        const int result = debridRun(net, debridConfig("build/debrid-test"), meta, state, dir, &cb, "GT Sport");
        if (scenario == 0 || urlOnlyName || extensionless) {
            assert(result == 3 && s.queuedUrl == url && s.queuedContentId == contentId);
            assert(s.queuedContentName == "GT Sport" && s.queuedSize == 1024 && s.rangeReads == 1);
            assert(s.headReads == 1);
            assert(access((dir + "/" + fileName).c_str(), F_OK) != 0);
            assert(s.phase == "Queued in PS4 Notifications -> Downloads");
            assert(std::any_of(s.logs.begin(), s.logs.end(), [&](const std::string& line) {
                return line.find("Real-Debrid PKG ready for SceBgft: filename='") != std::string::npos &&
                       line.find("' extension=.pkg packageSize=1024 Content-ID=" +
                                contentId) != std::string::npos;
            }));
        } else {
            assert(result == 0 && (archive || internalOnly ? s.queuedUrl.empty() : s.queuedUrl == url) &&
                   s.rangeReads == (archive || internalOnly ? 0 : 1));
            assert(readFile(dir + "/" + fileName) == package);
            if (scenario == 1) {
                assert(std::any_of(s.logs.begin(), s.logs.end(), [](const std::string& line) {
                    return line.find("fallback to NULL_store internal HTTPS downloader") != std::string::npos &&
                           line.find("scripted BGFT registration failure") != std::string::npos;
                }));
            }
        }
        if (internalOnly) {
            assert(s.queuedUrl.empty() && s.headReads == 1 && s.rangeReads == 0);
            assert(std::any_of(s.logs.begin(), s.logs.end(), [](const std::string& line) {
                return line == "Debrid: downloading with the NULL_store downloader";
            }));
        }
        unlink(state.c_str());
        unlink((dir + "/" + fileName).c_str());
    }

    // A Real-Debrid archive listing can omit both its name and size. Reuse
    // the URL name and HEAD size, parallelize it, and continue a legacy
    // sequential partial file from its existing byte offset.
    {
        writeFile("build/debrid-test/settings.txt", "debrid=1\n");
        writeFile("build/debrid-test/debrid-keys.txt", "1=rd-key\n");
        Script s;
        script = &s;
        s.interruptions = 0;
        s.resourceFailureOffset = 1024 * 1024;
        const uint64_t size = 70ull * 1024 * 1024 + 123;
        const uint64_t oldPartial = 1024 * 1024;
        const std::string url = "https://dl.rd/game%20archive.rar?token=do-not-log";
        std::string archive(static_cast<size_t>(size), '\0');
        for (size_t i = 0; i < archive.size(); ++i)
            archive[i] = static_cast<char>((i * 13 + i / 1024) % 251);
        s.files[url] = archive;
        s.responseHeaders["content-length"] = std::to_string(size);
        s.responseHeaders["content-disposition"] = "attachment; filename=\"game archive.rar\"";
        bool selected = false;
        s.answer = [&](const Call& call, int& status) -> std::string {
            if (has(call, "/torrents/addTorrent")) {
                status = 201;
                return "{\"id\":\"RDID\",\"uri\":\"https://api.real-debrid.com/rest/1.0/torrents/info/RDID\"}";
            }
            if (has(call, "/torrents/info/RDID")) {
                if (!selected)
                    return "{\"id\":\"RDID\",\"status\":\"waiting_files_selection\",\"progress\":0,\"bytes\":0,\"files\":[],\"links\":[]}";
                return "{\"id\":\"RDID\",\"status\":\"downloaded\",\"progress\":100,\"bytes\":0,"
                       "\"files\":[{\"id\":1,\"path\":\"\",\"bytes\":0,\"selected\":1}],"
                       "\"links\":[\"https://real-debrid.com/d/ABC\"]}";
            }
            if (has(call, "/torrents/selectFiles/RDID")) {
                selected = true;
                status = 204;
                return "";
            }
            if (has(call, "/unrestrict/link"))
                return "{\"filename\":\"game.rar\",\"filesize\":" + std::to_string(size) +
                       ",\"download\":\"" + url + "\"}";
            assert(!"unexpected empty-metadata Real-Debrid call");
            return "";
        };
        remove((dir + "/game%20archive.rar").c_str());
        remove((dir + "/game archive.rar").c_str());
        remove((dir + "/game%20archive.rar.parts").c_str());
        remove((dir + "/game%20archive.rar.parts.resume").c_str());
        assert(writeFile(dir + "/game%20archive.rar", archive.substr(0, static_cast<size_t>(oldPartial))));
        remove("build/debrid-test/state");
        torrent_callbacks cb = callbacks();
        torrent_options options = {};
        options.direct_streams = 8;
        cb.options = &options;
        assert(debridRun(net, debridConfig("build/debrid-test"), meta,
                         "build/debrid-test/state", dir, &cb) == 0);
        assert(readFile(dir + "/game%20archive.rar") == archive);
        assert(std::any_of(s.requestedRanges.begin(), s.requestedRanges.end(),
                           [oldPartial](const auto& range) {
                               return range.first == oldPartial && range.second == 32ull * 1024 * 1024;
                           }));
        const size_t parts = static_cast<size_t>((size + 32ull * 1024 * 1024 - 1) / (32ull * 1024 * 1024));
        assert(std::any_of(s.logs.begin(), s.logs.end(), [&](const std::string& line) {
            return line == "Debrid: download mode=parallel size=" + std::to_string(size) +
                           " parts=" + std::to_string(parts);
        }));
        assert(std::any_of(s.logs.begin(), s.logs.end(), [](const std::string& line) {
            return line.find("native resource error code=0x809517D5; stream limit 8 -> 7") != std::string::npos;
        }));
        assert(std::any_of(s.logs.begin(), s.logs.end(), [](const std::string& line) {
            return line.find("Debrid: stream ") == 0 && line.find(" part 1 ") != std::string::npos &&
                   line.find(" MB/s") != std::string::npos;
        }));
        assert(std::none_of(s.logs.begin(), s.logs.end(), [&](const std::string& line) {
            return line.find(url) != std::string::npos || line.find("do-not-log") != std::string::npos;
        }));
        remove((dir + "/game%20archive.rar").c_str());
        remove((dir + "/game archive.rar").c_str());
        remove((dir + "/game%20archive.rar.parts").c_str());
        remove((dir + "/game%20archive.rar.parts.resume").c_str());
        remove("build/debrid-test/state");
    }

    // AllDebrid: upload, status 4 (ready), file tree, unlock.
    {
        writeFile("build/debrid-test/settings.txt", "debrid=2\n");
        writeFile("build/debrid-test/debrid-keys.txt", "2=ad-key\n");
        Script s;
        script = &s;
        s.interruptions = 0;
        s.files["https://dl.ad/update"] = std::string(64, 'a');
        s.answer = [&](const Call& call, int&) -> std::string {
            if (has(call, "/v4/magnet/upload/file")) {
                assert(has(call, "agent=NULL_store") && call.body.find("name=\"files[0]\"") != std::string::npos);
                return "{\"status\":\"success\",\"data\":{\"files\":[{\"file\":\"game.torrent\",\"id\":42,\"ready\":true}]}}";
            }
            if (has(call, "/v4.1/magnet/status"))
                return "{\"status\":\"success\",\"data\":{\"magnets\":{\"id\":42,\"status\":\"Ready\",\"statusCode\":4,\"size\":64,\"downloaded\":64}}}";
            if (has(call, "/v4/magnet/files")) {
                assert(call.body == "id[]=42");
                return "{\"status\":\"success\",\"data\":{\"magnets\":[{\"id\":\"42\",\"files\":[{\"n\":\"Game\",\"e\":[{\"n\":\"update.pkg\",\"s\":64,\"l\":\"https://alldebrid.com/f/X\"}]}]}]}}";
            }
            if (has(call, "/v4/link/unlock"))
                return "{\"status\":\"success\",\"data\":{\"link\":\"https://dl.ad/update\",\"filename\":\"update.pkg\",\"filesize\":64}}";
            assert(!"unexpected AllDebrid call");
            return "";
        };
        clean(dir);
        torrent_callbacks cb = callbacks();
        assert(debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb) == 0);
        assert(readFile(dir + "/update.pkg") == std::string(64, 'a'));
    }

    // Premiumize: the key travels in the Authorization header, never in a URL. The first
    // call is refused on purpose; only the request itself is checked.
    {
        writeFile("build/debrid-test/settings.txt", "debrid=3\n");
        writeFile("build/debrid-test/debrid-keys.txt", "3=pm-secret-key\n");
        Script s;
        script = &s;
        s.answer = [&](const Call& call, int&) -> std::string {
            (void)call;
            return "{\"status\":\"error\",\"message\":\"refused\"}";
        };
        clean(dir);
        torrent_callbacks cb = callbacks();
        assert(debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb) != 0);
        assert(!s.calls.empty());
        for (const Call& call : s.calls) {
            assert(call.url.find("pm-secret-key") == std::string::npos);
            assert(call.url.find("apikey") == std::string::npos);
            assert(call.body.find("pm-secret-key") == std::string::npos);
        }
        bool bearer = false;
        for (const std::string& header : s.calls[0].headers) bearer = bearer || header == "Authorization: Bearer pm-secret-key";
        assert(bearer);
    }

    // The redaction and redirect policy helpers.
    {
        assert(urlForLog("https://api.torbox.app/v1/api/torrents/requestdl?token=SECRET&id=1") == "https://api.torbox.app/v1/api/torrents/requestdl?...");
        assert(urlForLog("https://plain.example/path") == "https://plain.example/path");
        assert(isSchemeDowngrade("https", "http://cdn.example/x"));
        assert(!isSchemeDowngrade("https", "https://cdn.example/x"));
        assert(!isSchemeDowngrade("http", "http://cdn.example/x"));
        assert(isSchemeDowngrade("https", "HTTP://cdn.example/x"));
        assert(!isSchemeDowngrade("https", "httpsx://cdn.example/x"));
    }

    // A large file: parallel parts, two interrupted ranges, cancellation/resume; then
    // a server that ignores ranges (the file comes in one piece instead).
    for (int mode = 0; mode < 3; mode++) {
        const bool ignore = mode == 1;
        const bool cancelAndResume = mode == 2;
        writeFile("build/debrid-test/settings.txt", "debrid=4\n");
        writeFile("build/debrid-test/debrid-keys.txt", "4=tb-key\n");
        Script s;
        script = &s;
        s.interruptions = ignore || cancelAndResume ? 0 : 2;
        s.ignoreRange = ignore != 0;
        s.cancelFirstRange = cancelAndResume;
        std::string big(70u * 1024 * 1024 + 123, '\0');
        for (size_t i = 0; i < big.size(); i++) big[i] = static_cast<char>((i * 7 + i / 4096) % 251);
        s.files["https://cdn.tb/big"] = big;
        s.answer = [&](const Call& call, int&) -> std::string {
            if (has(call, "/torrents/createtorrent")) return "{\"success\":true,\"data\":{\"torrent_id\":9}}";
            if (has(call, "/torrents/mylist"))
                return "{\"success\":true,\"data\":{\"id\":9,\"download_state\":\"cached\",\"download_present\":true,"
                       "\"size\":" + std::to_string(big.size()) + ",\"files\":[{\"id\":3,\"name\":\"Big/big.pkg\",\"size\":" +
                       std::to_string(big.size()) + "}]}}";
            if (has(call, "/torrents/requestdl")) return "{\"success\":true,\"data\":\"https://cdn.tb/big\"}";
            assert(!"unexpected call");
            return "";
        };
        remove((dir + "/big.pkg").c_str());
        remove((dir + "/big.pkg.parts").c_str());
        remove((dir + "/big.pkg.parts.resume").c_str());
        remove("build/debrid-test/state");
        torrent_callbacks cb = callbacks();
        int result = debridRun(net, debridConfig("build/debrid-test"), meta, "build/debrid-test/state", dir, &cb);
        if (cancelAndResume) {
            assert(result == 1);
            const std::string progress = readFile(dir + "/big.pkg.parts.resume");
            const size_t count = (big.size() + 32u * 1024 * 1024 - 1) / (32u * 1024 * 1024);
            assert(progress.size() == 16 + count * 8 && progress.compare(0, 4, "NDP1") == 0);
            const auto read64 = [&](size_t offset) {
                uint64_t value = 0;
                for (size_t i = 0; i < 8; ++i)
                    value = (value << 8) | static_cast<unsigned char>(progress[offset + i]);
                return value;
            };
            uint32_t savedCount = 0;
            for (size_t i = 0; i < 4; ++i)
                savedCount = (savedCount << 8) | static_cast<unsigned char>(progress[12 + i]);
            assert(read64(4) == big.size() && savedCount == count);
            bool hasPartialPart = false;
            for (size_t i = 0; i < count; ++i) {
                const uint64_t partSize = std::min<uint64_t>(32u * 1024 * 1024, big.size() - i * 32u * 1024 * 1024);
                const uint64_t offset = read64(16 + i * 8);
                hasPartialPart |= offset > 0 && offset < partSize;
            }
            assert(hasPartialPart);
            s.stopRequested = false;
            s.cancelFirstRange = false;
            result = debridRun(net, debridConfig("build/debrid-test"), meta,
                               "build/debrid-test/state", dir, &cb);
        }
        assert(result == 0);
        assert(readFile(dir + "/big.pkg") == big);
        assert(readFile(dir + "/big.pkg.parts").empty());
        assert(readFile(dir + "/big.pkg.parts.resume").empty());
        assert(s.done == big.size());
        remove((dir + "/big.pkg").c_str());
    }

    clean(dir);
    std::cout << "Debrid: JSON, magnet, settings, TorBox (wait, resume, reuse, bad key, parallel parts, ranges ignored), "
                 "Real-Debrid and AllDebrid passed.\n";
}
