#pragma once

#include "installer.h"

#include <pthread.h>
#include <string>

namespace ns {

// Looks for a newer NULL_store release in the background; on request it
// downloads the package, checks its SHA-256 and identity, and hands it to the
// PS4 installer.
class UpdateCheck {
public:
    UpdateCheck(std::string dataPath, InstallBackend backend);
    ~UpdateCheck();

    // install: also download and install when a newer build exists.
    // announce: raise a notice when a newer build is found.
    void start(bool install, bool announce = false);
    // The text of the Settings row, and whether a newer build waits for installation.
    void poll(std::string& status, bool& available);
    bool takeNotice(std::string& notice);

private:
    static void* entry(void*);
    void run(bool install, bool announce);
    void set(const std::string& status);
    void finish(const std::string& status, bool available, const std::string& notice = "");

    std::string data_;
    InstallBackend backend_;
    pthread_mutex_t lock_;
    pthread_t thread_{};
    bool joinable_ = false, working_ = false, quitting_ = false;
    bool install_ = false, announce_ = false, available_ = false;
    std::string status_, notice_;
};

} // namespace ns
