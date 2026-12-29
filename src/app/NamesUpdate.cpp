#include "app/NamesUpdate.h"

#include "names_model.h"
#include "network_bypass.h"
#include "network_ps4.h"

#include <bearssl.h>

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

namespace ns {

namespace {

// The list and its SHA-256 are kept in the repository (assets/); the store follows its main branch.
const char* const kNamesURL = "https://raw.githubusercontent.com/Kellwaxx11/null-store-ps4/main/assets/ps4-names.tsv";
const char* const kNamesDigestURL = "https://raw.githubusercontent.com/Kellwaxx11/null-store-ps4/main/assets/ps4-names.sha256";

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
    std::string digestText, error;
    if (!portalNetworkFetch(kNamesDigestURL, digestText, 4096, "")) {
        portalNetworkTrace("names update: digest unreachable");
        finish("Could not reach the names list. Retry.", false);
        return;
    }
    // The digest file is "<64 hex digits>  ps4-names.tsv".
    const std::string expected = digestText.substr(0, 64);
    if (expected.size() != 64) {
        finish("The names list is not valid. Retry.", false);
        return;
    }

    const std::string target = data_ + "/ps4-names.tsv", part = target + ".part";
    FILE* file = fopen(part.c_str(), "wb");
    if (!file) {
        finish("Could not save the names list. Check internal storage.", false);
        return;
    }
    br_sha256_context hash;
    br_sha256_init(&hash);
    uint64_t done = 0;
    const uint64_t limit = 4u * 1024u * 1024u;
    PortalStream stream;
    stream.begin = [](uint64_t start, uint64_t) { return start == 0; };
    stream.write = [&](const unsigned char* bytes, size_t count) {
        if (done + count > limit || fwrite(bytes, 1, count, file) != count) return false;
        br_sha256_update(&hash, bytes, count);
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
    const bool fetched = portalSocketDownload(kNamesURL, stream, error);
    const bool saved = fflush(file) == 0 && fsync(fileno(file)) == 0;
    fclose(file);
    unsigned char digest[32];
    br_sha256_out(&hash, digest);
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    portalNetworkTrace("names download: ok=%d bytes=%llu sha256=%s reason=%s", fetched ? 1 : 0,
                       static_cast<unsigned long long>(done), hex, error.c_str());
    if (!fetched || !saved) {
        unlink(part.c_str());
        finish("The names download stopped. Retry.", false);
        return;
    }
    if (expected != hex) {
        unlink(part.c_str());
        finish("The names list failed its SHA-256 check. Retry.", false);
        return;
    }

    // The file is read back and checked before it can replace the saved copy.
    std::string text;
    FILE* in = fopen(part.c_str(), "rb");
    if (in) {
        char chunk[16384];
        size_t count = 0;
        while ((count = fread(chunk, 1, sizeof chunk, in)) > 0) text.append(chunk, count);
        fclose(in);
    }
    size_t games = 0;
    if (!validNamesList(text, games, error)) {
        unlink(part.c_str());
        portalNetworkTrace("names update: rejected: %s", error.c_str());
        finish("The names list is not valid. Retry.", false);
        return;
    }
    if (rename(part.c_str(), target.c_str()) != 0) {
        unlink(part.c_str());
        finish("Could not save the names list. Check internal storage.", false);
        return;
    }
    portalNetworkTrace("names saved: %s games=%zu", target.c_str(), games);
    finish("Names list updated", true);
}

} // namespace ns
