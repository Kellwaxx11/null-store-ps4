#include "app/UpdateCheck.h"

#include "network_bypass.h"
#include "network_ps4.h"
#include "update_model.h"

#include <bearssl.h>

#include <cstdio>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>

namespace ns {

UpdateCheck::UpdateCheck(std::string dataPath) : data_(std::move(dataPath)) {
    pthread_mutex_init(&lock_, nullptr);
}

UpdateCheck::~UpdateCheck() {
    pthread_mutex_lock(&lock_);
    quitting_ = true;
    const bool join = joinable_;
    pthread_mutex_unlock(&lock_);
    if (join) pthread_join(thread_, nullptr);
    pthread_mutex_destroy(&lock_);
}

void UpdateCheck::start(bool install, bool announce) {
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
    install_ = install;
    announce_ = announce;
    working_ = true;
    status_ = "Checking\xE2\x80\xA6";
    joinable_ = pthread_create(&thread_, nullptr, entry, this) == 0;
    if (!joinable_) {
        working_ = false;
        status_ = "Could not start the update check.";
    }
    pthread_mutex_unlock(&lock_);
}

void UpdateCheck::poll(std::string& status, bool& available) {
    pthread_mutex_lock(&lock_);
    status = status_;
    available = available_ && !working_;
    pthread_mutex_unlock(&lock_);
}

bool UpdateCheck::savedPackage(std::string& path) {
    pthread_mutex_lock(&lock_);
    const bool saved = saved_;
    if (saved) path = savedPath_;
    pthread_mutex_unlock(&lock_);
    return saved;
}

bool UpdateCheck::takeNotice(std::string& notice) {
    pthread_mutex_lock(&lock_);
    const bool any = !notice_.empty();
    if (any) {
        notice = notice_;
        notice_.clear();
    }
    pthread_mutex_unlock(&lock_);
    return any;
}

void* UpdateCheck::entry(void* self) {
    auto* check = static_cast<UpdateCheck*>(self);
    pthread_mutex_lock(&check->lock_);
    const bool install = check->install_, announce = check->announce_;
    pthread_mutex_unlock(&check->lock_);
    check->run(install, announce);
    return nullptr;
}

void UpdateCheck::set(const std::string& status) {
    pthread_mutex_lock(&lock_);
    status_ = status;
    pthread_mutex_unlock(&lock_);
}

void UpdateCheck::finish(const std::string& status, bool available, const std::string& notice) {
    pthread_mutex_lock(&lock_);
    status_ = status;
    available_ = available;
    if (!notice.empty()) notice_ = notice;
    working_ = false;
    pthread_mutex_unlock(&lock_);
}

void UpdateCheck::run(bool install, bool announce) {
    std::string answer, error;
    if (!portalNetworkFetch(updateFeedURL(), answer, 1024 * 1024, "")) {
        portalNetworkTrace("update check: feed unreachable");
        finish("No release found, or GitHub is unreachable.", false);
        return;
    }
    UpdateRelease release;
    if (!parseUpdateRelease(answer, release, error)) {
        portalNetworkTrace("update check: %s", error.c_str());
        finish(error, false);
        return;
    }
    const std::string name = "build " + std::to_string(release.build);
    portalNetworkTrace("update check: running=%d newest=%d bytes=%llu", NULLSTORE_BUILD, release.build,
                       static_cast<unsigned long long>(release.bytes));
    if (release.build <= NULLSTORE_BUILD) {
        // The saved package of this or an older build is of no more use.
        unlink("/data/pkg/NULL_store-update.pkg");
        unlink("/data/pkg/NULL_store-update.pkg.part");
        pthread_mutex_lock(&lock_);
        saved_ = false;
        pthread_mutex_unlock(&lock_);
        finish("Up to date  \xC2\xB7  build " + std::to_string(NULLSTORE_BUILD), false);
        return;
    }
    if (!install) {
        finish("New " + name + " available", true,
               announce ? "NULL_store " + name + " is available. Open Settings to install it." : "");
        return;
    }

    // BGFT does not install a package over an installed application with the same content
    // ID. The verified package is saved where the GoldHEN Package Installer finds it, and the
    // user installs it from there. The store does not ask the system installer to replace
    // itself: on console that request is refused for the running app (0x80020012).
    // The checksum file comes first: a release without a SHA-256 line for its package is not installed.
    std::string sums, expected;
    if (!portalNetworkFetch(release.sumsUrl, sums, 64 * 1024, "") || !parseSha256Sums(sums, release.name, expected)) {
        portalNetworkTrace("update check: SHA256SUMS.txt has no single line for %s", release.name.c_str());
        finish("The release has no checksum for its package. Retry later.", true);
        return;
    }
    const std::string target = "/data/pkg/NULL_store-update.pkg", path = target + ".part";
    mkdir("/data/pkg", 0777);
    unlink((data_ + "/update/NULL_store-update.pkg").c_str()); // left by earlier builds
    rmdir((data_ + "/update").c_str());
    FILE* file = fopen(path.c_str(), "wb");
    if (!file) {
        finish("Could not save the update. Check internal storage.", true);
        return;
    }
    br_sha256_context hash;
    br_sha256_init(&hash);
    uint64_t done = 0;
    int shown = -1;
    PortalStream stream;
    stream.begin = [](uint64_t start, uint64_t) { return start == 0; };
    stream.write = [&](const unsigned char* bytes, size_t count) {
        if (done + count > release.bytes || fwrite(bytes, 1, count, file) != count) return false;
        br_sha256_update(&hash, bytes, count);
        done += count;
        const int percent = static_cast<int>(done * 100 / release.bytes);
        if (percent != shown) {
            shown = percent;
            set("Downloading " + name + "  \xC2\xB7  " + std::to_string(percent) + "%");
        }
        return true;
    };
    stream.stopped = [this] {
        pthread_mutex_lock(&lock_);
        const bool stop = quitting_;
        pthread_mutex_unlock(&lock_);
        return stop;
    };
    const bool fetched = portalSocketDownload(release.url, stream, error);
    const bool saved = fflush(file) == 0 && fsync(fileno(file)) == 0;
    fclose(file);
    unsigned char digest[32];
    br_sha256_out(&hash, digest);
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    portalNetworkTrace("update download: ok=%d bytes=%llu sha256=%s reason=%s", fetched ? 1 : 0,
                       static_cast<unsigned long long>(done), hex, error.c_str());
    if (!fetched || !saved || done != release.bytes) {
        unlink(path.c_str());
        finish("The update download stopped. Retry.", true);
        return;
    }
    if (expected != hex) {
        unlink(path.c_str());
        finish("The update failed its SHA-256 check. Retry.", true);
        return;
    }

    InstallPackage package;
    if (!inspectPackage(path, package, error) || package.contentId != updateContentId()) {
        unlink(path.c_str());
        finish("The release is not a NULL_store package.", true);
        return;
    }
    if (rename(path.c_str(), target.c_str()) != 0) {
        unlink(path.c_str());
        finish("Could not save the update. Check internal storage.", true);
        return;
    }
    portalNetworkTrace("update saved: %s", target.c_str());
    pthread_mutex_lock(&lock_);
    saved_ = true;
    savedPath_ = target;
    pthread_mutex_unlock(&lock_);
    finish("Build " + std::to_string(release.build) + " saved  \xC2\xB7  install it with Package Installer", false,
           "NULL_store " + name + " is saved as " + target +
               ". Close the store and install it with the GoldHEN Package Installer.");
}

} // namespace ns
