#pragma once

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

// What the details of a game have just read from its site, kept for the
// download that usually follows, so the same page and torrent file are not
// asked for twice. Each answer is handed out once: a second attempt always asks
// the site again.
class RecentFetches {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr size_t kMaxBytes = 8 * 1024 * 1024;
    static constexpr std::chrono::minutes kKept{5};

    void put(const std::string& url, const std::string& body, Clock::time_point now = Clock::now())
    {
        if (url.empty() || body.empty() || body.size() > kMaxBytes) return;
        std::lock_guard<std::mutex> lock(mutex_);
        drop(url, now);
        size_t used = body.size();
        for (const auto& item : items_) used += item.body.size();
        while (used > kMaxBytes) {
            used -= items_.front().body.size();
            items_.erase(items_.begin());
        }
        items_.push_back({url, body, now});
    }

    bool take(const std::string& url, std::string& body, Clock::time_point now = Clock::now())
    {
        std::lock_guard<std::mutex> lock(mutex_);
        drop("", now);
        for (auto item = items_.begin(); item != items_.end(); ++item) {
            if (item->url != url) continue;
            body.swap(item->body);
            items_.erase(item);
            return true;
        }
        return false;
    }

private:
    struct Item {
        std::string url, body;
        Clock::time_point read;
    };
    // Forgets what is too old, and what was read before from `url`.
    void drop(const std::string& url, Clock::time_point now)
    {
        for (auto item = items_.begin(); item != items_.end();)
            item = item->url == url || now - item->read > kKept ? items_.erase(item) : item + 1;
    }
    std::mutex mutex_;
    std::vector<Item> items_; // oldest first
};
