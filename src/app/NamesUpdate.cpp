#include "app/NamesUpdate.h"

#include "names_model.h"
#include "network_bypass.h"
#include "network_ps4.h"

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

namespace ns {

namespace {

// The names come from andshrew/PlayStation-Titles (MIT licence), the same data the bundled
// list was made from. The file is converted here, checked, and saved in the data folder.
const char* const kTitleDataURL = "https://raw.githubusercontent.com/andshrew/PlayStation-Titles/main/PS4_Titles.tsv";
const uint64_t kTitleDataLimit = 8u * 1024u * 1024u; // the file is about 5 MB

} // namespace

NamesUpdate::NamesUpdate(std::string dataPath) : data_(std::move(dataPath)) {
    pthread_mutex_init(&lock_, nullptr);
}

NamesUpdate::~NamesUpdate() {
    pthread_mutex_lock(&lock_);
    quitting_ = true;
    const bool join = joinable_;
    pthread_mutex_unlock(&lock_);
    if (join) pthread_join(thread_, nullptr);
    pthread_mutex_destroy(&lock_);
}

void NamesUpdate::start() {
    pthread_mutex_lock(&lock_);
    if (working_) {
        pthread_mutex_unlock(&lock_);
        return;
    }
    const bool join = joinable_;
    joinable_ = false;
    pthread_mutex_unlock(&lock_);
    if (join) pthread_join(thread_, nullptr);
    pthread_mutex_lock(&lock_);
    working_ = true;
    status_ = "Checking\xE2\x80\xA6";
    joinable_ = pthread_create(&thread_, nullptr, entry, this) == 0;
    if (!joinable_) {
        working_ = false;
        status_ = "Could not update the names list. Retry.";
    }
    pthread_mutex_unlock(&lock_);
}

void NamesUpdate::poll(std::string& status) {
    pthread_mutex_lock(&lock_);
    // Only a change is written, so the caller's own label (set after a reload) is kept.
    if (!status_.empty() && status_ != shown_) {
        shown_ = status_;
        status = status_;
    }
    pthread_mutex_unlock(&lock_);
}

bool NamesUpdate::takeReload() {
    pthread_mutex_lock(&lock_);
    const bool reload = reload_;
    reload_ = false;
    pthread_mutex_unlock(&lock_);
    return reload;
}

void* NamesUpdate::entry(void* self) {
    static_cast<NamesUpdate*>(self)->run();
    return nullptr;
}

void NamesUpdate::set(const std::string& status) {
    pthread_mutex_lock(&lock_);
    status_ = status;
    pthread_mutex_unlock(&lock_);
}

void NamesUpdate::finish(const std::string& status, bool reload) {
    pthread_mutex_lock(&lock_);
    status_ = status;
    if (reload) reload_ = true;
    working_ = false;
    pthread_mutex_unlock(&lock_);
}

void NamesUpdate::run() {
    std::string titles, error;
    uint64_t done = 0;
    PortalStream stream;
    stream.begin = [](uint64_t start, uint64_t) { return start == 0; };
    stream.write = [&](const unsigned char* bytes, size_t count) {
        if (done + count > kTitleDataLimit) return false;
        titles.append(reinterpret_cast<const char*>(bytes), count);
        done += count;
        return true;
    };
    stream.stopped = [this] {
        pthread_mutex_lock(&lock_);
        const bool stop = quitting_;
        pthread_mutex_unlock(&lock_);
        return stop;
    };
    set("Downloading names\xE2\x80\xA6");
    const bool fetched = portalSocketDownload(kTitleDataURL, stream, error);
    portalNetworkTrace("names download: ok=%d bytes=%llu reason=%s", fetched ? 1 : 0,
                       static_cast<unsigned long long>(done), error.c_str());
    if (!fetched) {
        finish("Could not reach the names list. Retry.", false);
        return;
    }

    set("Checking\xE2\x80\xA6");
    std::string list;
    size_t games = 0;
    if (!namesListFromTitleData(titles, list, games, error)) {
        portalNetworkTrace("names update: rejected: %s", error.c_str());
        finish("The names list is not valid. Retry.", false);
        return;
    }
    titles.clear();

    // The list is written beside the saved copy and only then takes its place.
    const std::string target = data_ + "/ps4-names.tsv", part = target + ".part";
    FILE* file = fopen(part.c_str(), "wb");
    if (!file) {
        finish("Could not save the names list. Check internal storage.", false);
        return;
    }
    const bool saved = fwrite(list.data(), 1, list.size(), file) == list.size() && fflush(file) == 0 &&
                       fsync(fileno(file)) == 0;
    fclose(file);
    if (!saved || rename(part.c_str(), target.c_str()) != 0) {
        unlink(part.c_str());
        finish("Could not save the names list. Check internal storage.", false);
        return;
    }
    portalNetworkTrace("names saved: %s games=%zu", target.c_str(), games);
    finish("Names list updated", true);
}

} // namespace ns
