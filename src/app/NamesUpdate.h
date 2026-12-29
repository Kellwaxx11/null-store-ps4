#pragma once

#include <pthread.h>
#include <string>

namespace ns {

// Downloads the PS4 names from andshrew/PlayStation-Titles in the background, converts them,
// and checks the result before it is saved in the data folder, where it takes the place of
// the bundled copy the next time the list is loaded.
class NamesUpdate {
public:
    explicit NamesUpdate(std::string dataPath);
    ~NamesUpdate();

    void start();
    // The text of the Settings row while a download runs or after it ends (empty: none yet).
    void poll(std::string& status);
    // True once after a list was saved, so the caller reloads it.
    bool takeReload();

private:
    static void* entry(void*);
    void run();
    void set(const std::string& status);
    void finish(const std::string& status, bool reload);

    std::string data_;
    pthread_mutex_t lock_;
    pthread_t thread_{};
    bool joinable_ = false, working_ = false, quitting_ = false, reload_ = false;
    std::string status_, shown_;
};

} // namespace ns
