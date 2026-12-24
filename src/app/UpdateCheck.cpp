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

UpdateCheck::UpdateCheck(std::string dataPath, InstallBackend backend) : data_(std::move(dataPath)), backend_(backend) {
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
        finish("Up to date  \xC2\xB7  build " + std::to_string(NULLSTORE_BUILD), false);
        return;
    }
    if (!install) {
        finish("New " + name + " available", true,
               announce ? "NULL_store " + name + " is available. Open Settings to install it." : "");
        return;
    }

    const std::string dir = data_ + "/update", path = dir + "/NULL_store-update.pkg";
    mkdir(dir.c_str(), 0777);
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
    if (release.sha256 != hex) {
        unlink(path.c_str());
        finish("The update failed its SHA-256 check. Retry.", true);
        return;
    }

    set("Installing " + name + "\xE2\x80\xA6");
    InstallPackage package;
    if (!inspectPackage(path, package, error) || package.contentId != updateContentId()) {
        unlink(path.c_str());
        finish("The release is not a NULL_store package.", true);
        return;
    }
    package.name = "NULL_store " + name;
    int task = -1;
    bool registered = backend_.registerTask && backend_.registerTask(package, task, error) && task >= 0;
    if (!registered && error.find("0x80990088") != std::string::npos) {
        // The PS4 refuses a package whose content ID is installed. Keep a copy where the
        // GoldHEN Package Installer finds it, remove the installed store, then register again.
        const std::string rescue = "/data/pkg/NULL_store-update.pkg";
        const std::string manual = "Install " + rescue + " with the GoldHEN Package Installer.";
        mkdir("/data/pkg", 0777);
        bool copied = false;
        if (FILE* in = fopen(path.c_str(), "rb")) {
            if (FILE* out = fopen(rescue.c_str(), "wb")) {
                static unsigned char block[1 << 16];
                copied = true;
                for (size_t n; (n = fread(block, 1, sizeof block, in)) > 0;)
                    if (fwrite(block, 1, n, out) != n) { copied = false; break; }
                if (ferror(in) || fflush(out) != 0 || fsync(fileno(out)) != 0) copied = false;
                fclose(out);
            }
            fclose(in);
        }
        portalNetworkTrace("update install: already installed; rescue copy ok=%d", copied ? 1 : 0);
        if (!copied) {
            unlink(rescue.c_str());
            finish("Could not save a rescue copy of the update; nothing was changed.", true);
            return;
        }
        set("Removing the old build\xE2\x80\xA6");
        std::string removal;
        const bool removed = ps4UninstallStore(removal);
        portalNetworkTrace("update install: store removal ok=%d %s", removed ? 1 : 0, removal.c_str());
        if (!removed) {
            finish(removal + " " + manual, true);
            return;
        }
        for (int attempt = 0; attempt < 20 && !registered; ++attempt) {
            if (attempt) { // the removal may still be settling
                const timespec pause{0, 500000000};
                nanosleep(&pause, nullptr);
            }
            error.clear();
            task = -1;
            registered = backend_.registerTask(package, task, error) && task >= 0;
            portalNetworkTrace("update install: register after removal attempt=%d ok=%d %s", attempt, registered ? 1 : 0,
                               error.c_str());
        }
        if (!registered) {
            finish("The old build is removed, but the installer refused the new one. " + manual, false, manual);
            return;
        }
    }
    if (!registered || !backend_.startTask || !backend_.startTask(task, error)) {
        portalNetworkTrace("update install failed: %s", error.c_str());
        finish(error.empty() ? "The PS4 installer refused the update." : error, true);
        return;
    }
    const std::string handed = "NULL_store " + name + " handed to the PS4 installer. Check Notifications, then reopen the store.";
    finish("Installing " + name + "  \xC2\xB7  check Notifications", false, handed);
}

} // namespace ns
