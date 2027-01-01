#pragma once
// Debrid API keys, shared by the console keyboard and the phone setup page.
//
// The keys live in <data>/debrid-keys.txt as "<service>=<key>" lines. The UI thread
// is the only writer of that file. The phone server cannot write it, because the
// UI keeps its own copy of the keys and would overwrite a phone key on its next
// save. Instead the phone server queues the key here, and the UI thread applies it
// through the same save path as the console keyboard.
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include <cctype>
#include <cstdlib>

// Debrid services: they fetch a torrent on their own servers and hand it out
// as direct downloads. 0 is none.
constexpr int kDebridCount = 6;

inline const char* debridName(int service)
{
    static const char* const names[kDebridCount] = { "Off", "Real-Debrid", "AllDebrid", "Premiumize", "TorBox",
                                                     "Debrid-Link" };
    return names[service >= 0 && service < kDebridCount ? service : 0];
}

// "<service>=<key>" lines; unknown services and empty keys are ignored.
inline std::map<int, std::string> parseDebridKeys(const std::string& text)
{
    std::map<int, std::string> keys;
    for (size_t from = 0; from < text.size();) {
        size_t end = text.find('\n', from);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string line = text.substr(from, end - from);
        const size_t equals = line.find('=');
        const int service = atoi(line.c_str());
        if (equals != std::string::npos && service > 0 && service < kDebridCount && equals + 1 < line.size()) {
            keys[service] = line.substr(equals + 1);
        }
        from = end + 1;
    }
    return keys;
}

// Spaces and line breaks around a key go.
inline std::string trimDebridKey(std::string key)
{
    while (!key.empty() && isspace(static_cast<unsigned char>(key.back()))) key.pop_back();
    while (!key.empty() && isspace(static_cast<unsigned char>(key[0]))) key.erase(0, 1);
    return key;
}

// A key is printable ASCII without spaces, at most 512 bytes. Keys from the
// services are plain tokens, so anything else is a typing mistake or an attack on the file.
inline bool validDebridKey(const std::string& key)
{
    if (key.empty() || key.size() > 512) return false;
    for (unsigned char c : key) {
        if (c <= 32 || c >= 127) return false;
    }
    return true;
}

struct DebridKeyInbox {
    std::mutex mutex;
    std::vector<std::pair<int, std::string>> pending; // keys are never empty: removal stays on the console
};

inline DebridKeyInbox& debridKeyInbox()
{
    static DebridKeyInbox inbox;
    return inbox;
}

// Called from the phone server thread.
inline void queueDebridKey(int service, const std::string& key)
{
    DebridKeyInbox& inbox = debridKeyInbox();
    std::lock_guard<std::mutex> guard(inbox.mutex);
    inbox.pending.emplace_back(service, key);
}

// Called from the UI thread once per frame; `apply` runs without the lock held.
template <class Apply>
inline void drainDebridKeys(Apply apply)
{
    DebridKeyInbox& inbox = debridKeyInbox();
    std::vector<std::pair<int, std::string>> ready;
    {
        std::lock_guard<std::mutex> guard(inbox.mutex);
        ready.swap(inbox.pending);
    }
    for (const auto& entry : ready) {
        apply(entry.first, entry.second);
    }
}
