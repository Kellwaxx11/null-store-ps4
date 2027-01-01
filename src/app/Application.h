#pragma once

#include <cstdint>
#include <memory>
#include <set>
#include <string>

#include "app/CatalogRefresh.h"
#include "app/ListingLookup.h"
#include "app/TrailerPlayer.h"
#include "app/NamesUpdate.h"
#include "app/UpdateCheck.h"
#include "sources_server.h"
#include "download_controller.h"
#include "graphics/Renderer.h"
#include "input/Gamepad.h"
#include "installer.h"
#include "archive_extractor.h"
#include "text_input_ps4.h"
#include "ui/CoverCache.h"
#include "ui/GameArt.h"
#include "ui/StoreState.h"
#include "ui/StoreView.h"

// -----------------------------------------------------------------------------
// The store application: owns the renderer, the controller, the store's state
// and the workers (catalogue refresh, downloads, package installer) and runs
// the frame loop that ties them together.
// -----------------------------------------------------------------------------
namespace ns {

class Application {
public:
    Application();
    ~Application();

    // Runs until the console closes the application. Returns non-zero when
    // start-up failed.
    int run();

private:
    bool init();
    bool frame();
    void handleInput();
    void handleKeyboard();
    void handleRequests();
    void syncWorkers();
    bool render();


    std::string data_;
    std::unique_ptr<StoreState> ui_;
    std::unique_ptr<DownloadController> downloads_;
    std::unique_ptr<PackageInstaller> installer_;
    std::unique_ptr<ArchiveExtractor> archiveExtractor_;
    std::unique_ptr<CatalogRefresh> refresh_;
    std::unique_ptr<UpdateCheck> update_;
    std::unique_ptr<NamesUpdate> names_;
    std::unique_ptr<CoverCache> covers_;
    std::unique_ptr<GameArt> art_;
    std::unique_ptr<TrailerPlayer> trailer_;
    std::unique_ptr<StoreView> view_;
    Renderer renderer_;
    input::Gamepad pad_;
    NativeTextInput textInput_;
    std::unique_ptr<SourcesServer> setup_;

    bool downloadsReady_ = false;
    bool trailerWasOpen_ = false;
    bool catalogueRefreshStarted_ = false;
    std::shared_ptr<const SourceTable> displayedSources_;
    bool resumeAttempted_ = false;
    uint64_t workerStopDeadline_ = 0, nextWorkerCheck_ = 0;
    bool reinstallAfterRemoval_ = false;
    // Set from portalWorkerNeedsRestart() every two seconds while the worker menu is open.
    bool workerRestartNeeded_ = false;
    uint64_t nextRestartCheck_ = 0;
    bool quitRequested_ = false, quitAfterWorkerStop_ = false;
    uint64_t quitDeadline_ = 0;
    bool installerReady_ = false;
    bool uninstallWaiting_ = false;
    uint64_t uninstallDeadline_ = 0, nextUninstallCheck_ = 0;
    bool archiveExtractorReady_ = false;
    std::set<int> archiveScanNotified_;
    bool keyboardFallback_ = false;
    bool keyboardForKey_ = false; // the open keyboard types the Debrid key
    std::u16string keyboardTitle_, keyboardHint_; // held while the keyboard is open
    bool splashHidden_ = false;
    uint64_t lastFrameMicros_ = 0, nextStallLog_ = 0, displayFailureSince_ = 0;
    int lastDetailGame_ = 0;
    uint64_t downloadVersion_ = 0;
    ListingLookup lookup_;
    std::set<std::string> sizeAttempts_, detailAttempts_;
    bool detailWasOpen_ = false;
    std::string detailPageUrl_;
    uint64_t nextLookup_ = 0, nextSetupAddressCheck_ = 0;
    void updateDetails(bool refreshed);
    uint64_t installVersion_ = 0;
};

} // namespace ns
