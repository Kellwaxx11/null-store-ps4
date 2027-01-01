#include "app/Application.h"

#include "debrid_keys.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <orbis/SystemService.h>

#include "ui/I18n.h"
#include <orbis/libkernel.h>

#include "core/Log.h"
#include "data_root.h"
#include "data_migration.h"
#include "firmware_version.h"
#include "service_start_ps4.h"
#include "install_log.h"
#include "network_ps4.h"
#include "sources.h"
#include "path_info.h"
#include "startup_ps4.h"
#include "worker_launch_attempt.h"
#include "worker_package.h"
#include "ui/Theme.h"

namespace ns {

namespace {

const char* const kAssets = "/app0/assets";
const char* const kNoController = "Connect a controller to browse the catalog.";
constexpr int kWidth = 1920;
constexpr int kHeight = 1080;
constexpr uint64_t kFrameMicros = 1000000 / 60;
constexpr uint64_t kDisplayFailureLimit = 3000000;

// Makes sure `base` can hold downloads: creates its folders and writes a probe
// file. `why` receives the result either way.
bool checkDownloadLocation(const std::string& data, const std::string& base, std::string& why)
{
    if (!validDownloadBase(data, base)) {
        why = "Invalid download location.";
        return false;
    }
    const auto mount = downloadVolume(data, base);
    if ((mount != data && !mountedUsbVolume(mount)) || !downloadDirectoryChain(base)) {
        why = "USB destination is unavailable or read-only (mkdir errno " + std::to_string(errno) + ").";
        return false;
    }
    const std::string downloads = base + "/downloads";
    if (mkdir(downloads.c_str(), 0777) && errno != EEXIST) {
        why = "Cannot create the downloads folder here (errno " + std::to_string(errno) + ").";
        return false;
    }
    struct stat info;
    if (portalPathInfo(downloads.c_str(), &info) || !S_ISDIR(info.st_mode)) {
        why = "The selected downloads path is not a readable directory.";
        return false;
    }

    const std::string probe = downloads + "/.nullstore-write-test-" + std::to_string(getpid());
    const int fd = open(probe.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        why = "Cannot write to this location (errno " + std::to_string(errno) + "). Choose another drive.";
        return false;
    }
    const char mark[] = "NULL_store";
    bool wrote = write(fd, mark, sizeof(mark) - 1) == static_cast<ssize_t>(sizeof(mark) - 1);
    int saved = errno;
    if (close(fd) && wrote) {
        wrote = false;
        saved = errno;
    }
    unlink(probe.c_str());
    if (!wrote) {
        why = "Cannot write to this location (errno " + std::to_string(saved) + "). Choose another drive.";
        return false;
    }

    struct statvfs volume;
    if (statvfs(base.c_str(), &volume) == 0) {
        const uint64_t unit = volume.f_frsize ? volume.f_frsize : volume.f_bsize;
        why = "Writable. " + bytesText(static_cast<uint64_t>(volume.f_bavail) * unit) + " free.";
    } else {
        why = "Writable. Free-space details unavailable (errno " + std::to_string(errno) + ").";
    }
    return true;
}

} // namespace

namespace {

// UTF-8 to the UTF-16 the console's keyboard takes.
std::u16string utf16(const std::string& text)
{
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        uint32_t code = c;
        size_t length = 1;
        if (c >= 0xF0 && i + 3 < text.size()) {
            code = ((c & 0x07) << 18) | ((text[i + 1] & 0x3F) << 12) | ((text[i + 2] & 0x3F) << 6) | (text[i + 3] & 0x3F);
            length = 4;
        } else if (c >= 0xE0 && i + 2 < text.size()) {
            code = ((c & 0x0F) << 12) | ((text[i + 1] & 0x3F) << 6) | (text[i + 2] & 0x3F);
            length = 3;
        } else if (c >= 0xC0 && i + 1 < text.size()) {
            code = ((c & 0x1F) << 6) | (text[i + 1] & 0x3F);
            length = 2;
        }
        if (code >= 0x10000) {
            code -= 0x10000;
            out += static_cast<char16_t>(0xD800 + (code >> 10));
            out += static_cast<char16_t>(0xDC00 + (code & 0x3FF));
        } else {
            out += static_cast<char16_t>(code);
        }
        i += length;
    }
    return out;
}

} // namespace

Application::Application() = default;

Application::~Application()
{
    // Nobody waits for a busy site any more. The queue knows first, so that the
    // download it was asked for is not saved as failed.
    if (downloads_) downloads_->quit();
    portalNetworkInterrupt();
    // The view and the covers hold textures: release them before the renderer.
    view_.reset();
    trailer_.reset();
    art_.reset();
    covers_.reset();
    renderer_.shutdown();
}

bool Application::init()
{
    migrateStoreData(NULL_STORE_LEGACY_DATA_ROOT, NULL_STORE_DATA_ROOT);
    data_ = nullStoreDataRoot();
    mkdir(data_.c_str(), 0777);
    if (!loadStartupModules()) {
        return false;
    }
    mkdir((data_ + "/game-sizes").c_str(), 0777);
    mkdir((data_ + "/covers").c_str(), 0777);
    log::setDirectory(data_.c_str());
    NS_LOG_INFO("NULL_store starting (data root %s)", data_.c_str());
    // Only now: libSceSystemService is one of the modules loaded above.
    int32_t language = 1; // English
    const int32_t languageResult = sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_LANG, &language);
    if (languageResult == 0) {
        setLanguage(languageFromConsole(language));
    }
    NS_LOG_INFO("Console language %d (result 0x%08X)", static_cast<int>(language), static_cast<unsigned>(languageResult));

    const auto config = data_ + "/sources.json";
    std::string error;
    if (access(config.c_str(), F_OK) != 0 && errno == ENOENT) {
        for (int slot = 0; slot < 8; ++slot) {
            const auto input = readFile("/mnt/usb" + std::to_string(slot) + "/NULL_store/sources.json");
            SourceTable table;
            if (parseSourcesJSON(input, table, error) && saveSources(config, table, error)) break;
        }
    }
    if (!loadSourcesIntoTable(config, error)) NS_LOG_ERROR("Source configuration: %s", error.c_str());
    ui_ = std::make_unique<StoreState>(kAssets, data_);
    OrbisKernelSwVersion firmware{};
    firmware.Size = sizeof(firmware);
    const auto firmwareResult = sceKernelGetSystemSwVersion(&firmware);
    ui_->showWorkerWarning = isFirmware1402(firmwareResult, firmware.VersionString);
    downloads_ = std::make_unique<DownloadController>(data_, fetchForDownload);


    if (!renderer_.init(createRenderBackend(), kWidth, kHeight, std::string(kAssets) + "/font.ttf")) {
        installLog("Startup display initialization failed");
        return false;
    }
    installLog("Startup display ready");
    covers_ = std::make_unique<CoverCache>(renderer_, kAssets, data_);
    covers_->setOfficialArt(ui_->officialArt);
    covers_->enableDownloads(portalNetworkFetchOnce);
    art_ = std::make_unique<GameArt>(renderer_, data_);
    art_->enableDownloads(portalNetworkFetchOnce);
    trailer_ = std::make_unique<TrailerPlayer>(data_);
    view_ = std::make_unique<StoreView>(renderer_, *covers_, *art_, kAssets);

    pad_.init();

    installer_ = std::make_unique<PackageInstaller>(data_, ps4InstallBackend());
    refresh_ = std::make_unique<CatalogRefresh>(data_);
    update_ = std::make_unique<UpdateCheck>(data_);
    displayedSources_ = sourceSnapshot();
    update_->start(false, true);
    NS_LOG_INFO("Startup ready to draw the cached catalogue");
    return true;
}

int Application::run()
{
    if (!init()) {
        return 1;
    }
    // The application paces its own frames (see GLContextPs4.cpp).
    uint64_t deadline = sceKernelGetProcessTime() + kFrameMicros;
    for (;;) {
        if (!frame()) return quitRequested_ ? 0 : 1;
        const uint64_t now = sceKernelGetProcessTime();
        if (now < deadline) {
            sceKernelUsleep(static_cast<unsigned int>(deadline - now));
            deadline += kFrameMicros;
        } else {
            deadline = now + kFrameMicros; // a slow frame: do not try to catch up
        }
    }
}

bool Application::frame()
{
    if (splashHidden_ && !catalogueRefreshStarted_) {
        catalogueRefreshStarted_ = true;
        NS_LOG_INFO("Starting catalogue refresh after first frame");
        refresh_->start();
    }
    if (textInput_.isOpen()) {
        pad_.ignoreUntilReleased();
    }
    const uint64_t started = sceKernelGetProcessTime();
    pad_.update(static_cast<double>(started) / 1000000.0);
    handleInput();
    handleKeyboard();
    handleRequests();
    const Game* detail = ui_->detail ? ui_->variant() : nullptr;
    const int gameId = detail ? detail->id : 0;
    if (gameId != lastDetailGame_) {
        if (gameId) NS_LOG_INFO("Opened game details: id=%d", gameId);
        lastDetailGame_ = gameId;
    }
    const uint64_t requestsDone = sceKernelGetProcessTime();
    syncWorkers();
    const uint64_t renderStart = sceKernelGetProcessTime();
    const bool displayReady = render();
    const uint64_t finished = sceKernelGetProcessTime();
    const uint64_t slowFrame = ui_->trailerOpen ? 120000 : 1000000;
    if (finished - started >= slowFrame && finished >= nextStallLog_) {
        nextStallLog_ = finished + 5000000;
        NS_LOG_WARN("Slow frame: input/requests=%llu ms updates=%llu ms render=%llu ms",
                    static_cast<unsigned long long>((requestsDone - started) / 1000),
                    static_cast<unsigned long long>((renderStart - requestsDone) / 1000),
                    static_cast<unsigned long long>((finished - renderStart) / 1000));
    }
    if (displayReady) {
        displayFailureSince_ = 0;
    } else if (!displayFailureSince_) {
        displayFailureSince_ = renderStart;
    } else if (finished - displayFailureSince_ >= kDisplayFailureLimit) {
        NS_LOG_ERROR("Display unavailable for three seconds. Closing NULL_store.");
        return false;
    }
    if (quitRequested_) return false;
    return true;
}

void Application::handleInput()
{
    using namespace input;
    StoreState& ui = *ui_;

    if (!pad_.connected()) {
        if (ui.notice.empty()) {
            ui.notice = kNoController;
            ui.noticeStays = true;
        }
        return;
    }
    if (ui.notice == kNoController) {
        ui.notice.clear();
        ui.noticeStays = false;
    }

    struct Binding {
        Button button;
        Action action;
    };
    // Square saves a game, or cancels a download; OPTIONS opens Settings from
    // the catalogue and does nothing on the download queue.
    const Binding bindings[] = {
        { BtnUp, UP },          { BtnDown, DOWN },       { BtnLeft, LEFT },       { BtnRight, RIGHT },
        { BtnCircle, BACK },    { BtnTriangle, SEARCH }, { BtnSquare, FAVORITE }, { BtnL1, TAB_PREV },
        { BtnL3, MANAGE }, { BtnR1, TAB_NEXT },    { BtnTouchpad, SORT },   { BtnL2, PAGE_PREV },    { BtnR2, PAGE_NEXT },
    };
    for (const Binding& binding : bindings) {
        if (pad_.pressed(binding.button)) {
            ui.action(binding.action);
        }
    }

    // Cross pauses or resumes the download under the cursor, and confirms
    // everywhere else.
    if (pad_.pressed(BtnCross)) {
        if (ui.tab == TAB_DOWNLOADS && !ui.dialogOpen()) {
            if (ui.canEditQueue() && ui.selectedJob() && !ui.askDownloadMethod()) {
                ui.seedRequested(sceKernelGetProcessTime());
                downloads_->toggle(ui.selectedJob());
            }
        } else {
            ui.action(CONFIRM);
        }
    }
    // R3 opens the options of the download under the cursor.
    if (pad_.pressed(BtnR3) && ui.tab == TAB_DOWNLOADS && !ui.dialogOpen()) {
        ui.action(JOB_OPTIONS);
    }
    if (pad_.pressed(BtnOptions)) {
        ui.action(SETTINGS); // Settings on the catalogue, the torrent client on the Downloads tab
    }
}

// Search uses the console's own keyboard; the on-screen grid of the store is
// the fallback when that dialog cannot open.
void Application::handleKeyboard()
{
    StoreState& ui = *ui_;
    if (!ui.keyboard) {
        keyboardFallback_ = false;
    }
    if (ui.debridKeyRequest && !textInput_.isOpen()) {
        ui.debridKeyRequest = false;
        std::string error;
        keyboardTitle_ = utf16(tr("Debrid API key"));
        keyboardHint_ = utf16(tr("Paste or type the key"));
        if (textInput_.begin(pad_.userId(), ui.debridKey(), error, keyboardTitle_.c_str(), keyboardHint_.c_str(),
                             false)) {
            keyboardForKey_ = true;
        } else {
            ui.notice = error;
        }
    }
    if (ui.keyboard && !keyboardFallback_ && !textInput_.isOpen()) {
        std::string error;
        ui.keyboard = false;
        keyboardForKey_ = false;
        keyboardTitle_ = utf16(tr("Search games"));
        keyboardHint_ = utf16(tr("Game title"));
        if (!textInput_.begin(pad_.userId(), ui.query, error, keyboardTitle_.c_str(), keyboardHint_.c_str())) {
            ui.keyboard = true;
            keyboardFallback_ = true;
            ui.notice = error;
        }
    }
    if (textInput_.isOpen()) {
        std::string text, error;
        const NativeTextInput::Result result = textInput_.poll(text, error);
        if (result != NativeTextInput::Pending) {
            pad_.ignoreUntilReleased();
            if (keyboardForKey_) {
                keyboardForKey_ = false;
                if (result == NativeTextInput::Accepted) {
                    ui.setDebridKey(text);
                } else if (result == NativeTextInput::Failed) {
                    ui.notice = error;
                }
            } else if (result == NativeTextInput::Accepted) {
                ui.query = text;
                ui.selected = 0;
                ui.filter();
            } else if (result == NativeTextInput::Failed) {
                ui.notice = error;
            }
        }
    }
}

// Carries out what the state asked for during this frame's actions.
void Application::handleRequests()
{
    StoreState& ui = *ui_;

    // Keys sent from the phone page are written here, on the UI thread, like the console keyboard.
    drainDebridKeys([&ui](int service, const std::string& key) { ui.setDebridKeyFor(service, key); });

    if (ui.trailerOpen != trailerWasOpen_) {
        trailerWasOpen_ = ui.trailerOpen;
        if (ui.trailerOpen) trailer_->open(ui.trailerURL, pad_.userId());
        else trailer_->stop();
    }
    if (!downloadsReady_ && ((splashHidden_ && !resumeAttempted_) || ui.downloadRequest || ui.enqueueRequest || ui.startWorker)) {
        resumeAttempted_ = true;
        downloadsReady_ = downloads_->start();
    }
    if (ui.startWorker) {
        ui.startWorker = false;
        const bool replacement = ui.startReplacementWorker;
        ui.startReplacementWorker = false;
        const auto guard = workerLaunchHistory(data_, bundledWorkerBuildId()).guard;
        if (downloadsReady_ && canLaunchWorker(guard, replacement, ui.notice)) {
            downloads_->setup(replacement);
            ui.workerStarting = true;
        } else if (!downloadsReady_) {
            ui.notice = "Could not start the download controller. Reopen NULL_store to retry.";
        }
    }
    if (ui.uninstallWorker) {
        ui.uninstallWorker = false;
        if (!installerReady_) installerReady_ = installer_->start();
        if (!installerReady_ || !downloadsReady_) ui.notice = "Download or installer thread unavailable. Reopen the store.";
        else if (installer_->canRemoveWorker(ui.notice) && downloads_->stopForMaintenance(ui.notice)) {
            ui.workerRemovalBusy = true;
            workerStopDeadline_ = sceKernelGetProcessTime() + 30000000;
            ui.notice = "Stopping BG worker…";
        }
    }
    if (ui.stopWorker) { ui.stopWorker = false; downloads_->stopService(); }
    if (ui.probeTorrent) {
        ui.probeTorrent = false;
        Game game;
        game.id = 1999000001;
        game.title = "Big Buck Bunny connection test";
        game.url = "https://webtorrent.io/torrents/big-buck-bunny.torrent";
        downloads_->enqueue(game, {"One verified piece", game.url}, ui.notice);
    }
    if (ui.cancelRequest) {
        ui.cancelRequest = false;
        downloads_->remove(ui.cancelJob, ui.removeFiles);
    }
    if (ui.verifyRequest) {
        ui.verifyRequest = false;
        downloads_->verify(ui.optionsJob);
    }
    if (ui.methodRequest) {
        ui.methodRequest = false;
        downloads_->setMethod(ui.optionsJob, ui.methodProvider);
    }
    if (ui.retryRequest) {
        ui.retryRequest = false;
        downloads_->toggle(ui.optionsJob);
    }

    if (ui.updateRequest) {
        ui.updateRequest = false;
        update_->start(ui.updateAvailable); // a second press downloads what the first one found
    }

    if (ui.quitRequest) {
        ui.quitRequest = false;
        NS_LOG_INFO("Closing NULL_store from the Install update dialog");
        quitRequested_ = true;
    }

    if (ui.refreshRequest) {
        ui.refreshRequest = false;
        refresh_->start(ui.sourceFilter, true);
        ui.notice = "Refreshing the catalogue.";
    }

    if (ui.artworkChanged) {
        ui.artworkChanged = false;
        covers_->setOfficialArt(ui.officialArt);
    }

    if (ui.downloadLocationRequest) {
        ui.downloadLocationRequest = false;
        std::string why;
        if (checkDownloadLocation(data_, ui.requestedDownloadBase, why)) {
            if (writeFile(data_ + "/download-location.txt", ui.requestedDownloadBase + "\n")) {
                ui.downloadBase = ui.requestedDownloadBase;
                ui.notice = "Download location saved. " + why;
            } else {
                ui.notice = "Could not save download location; check internal storage.";
            }
        } else {
            ui.notice = why;
        }

    }

    if (ui.installScanRequest) {
        ui.installScanRequest = false;
        if (!installerReady_) installerReady_ = installer_->start();
        if (installerReady_) {
            installer_->scan(ui.installJob, ui.installPath);
        } else {
            ui.installLoading = false;
            ui.installError = "Could not start the installer. Restart NULL_store.";
        }
    }
    if (ui.installSubmitRequest) {
        ui.installSubmitRequest = false;
        if (ui.installSelected >= 0 && ui.installSelected < int(ui.packages.size())) {
            if (ui.installJob == 0 && ui.startAfterWorkerUpdate && portalWorkerRunning()) {
                ui.installError.clear();
                if (installer_->canRemoveWorker(ui.installError) && downloads_->stopForMaintenance(ui.installError)) {
                    ui.updateWorkerPath = ui.packages[ui.installSelected].path;
                    ui.updateStopDeadline = sceKernelGetProcessTime() + 30000000;
                }
            } else if (ui.installJob == 0 && (downloads_->startingWorker() || portalWorkerRunning()))
                ui.installError = "Stop the BG worker before updating it.";
            else
                installer_->submit(ui.packages[ui.installSelected].path, ui.installAsNew);
        }
        ui.installAsNew = false;
    }

    if (ui.downloadRequest) {
        ui.downloadRequest = false;
        if (downloadsReady_) {
            downloads_->discover(ui.downloadGame);
        } else {
            ui.sourceLoading = false;
            ui.sourceError = "Download service could not start. Restart NULL_store and retry.";
        }
    }
}

// Brings what the workers produced into the state the view draws.
void Application::syncWorkers()
{
    StoreState& ui = *ui_;

    if (ui.sourceFilterPicker && ui.setupURL.empty()) {
        const auto now = sceKernelGetProcessTime();
        if (now >= nextSetupAddressCheck_) {
            nextSetupAddressCheck_ = now + 5000000;
            if (!setup_) setup_ = std::make_unique<SourcesServer>(data_, portalNetworkFetch);
            std::string error;
            if (!portalNetworkInit()) {
                error = "Could not initialize networking for phone setup.";
            } else if (setup_->port() > 0 || setup_->start(8090, error) || setup_->start(0, error)) {
                const auto address = localLanAddress();
                if (!address.empty()) ui.setSetupURL(setup_->urlFor(address));
            }
            if (!error.empty()) NS_LOG_WARN("Phone setup: %s", error.c_str());
        }
    }
    const auto table = sourceSnapshot();
    if (table != displayedSources_) {
        const auto* previous = displayedSources_->at(ui.sourceFilter);
        ui.sourceFilter = previous ? table->indexForId(previous->id) : 0;
        ui.sourceChoice = ui.sourceFilter;
        for (const auto& item : table->items) {
            if (item.kind != SourceKind::Custom) continue;
            const auto* old = displayedSources_->at(displayedSources_->indexForId(item.id));
            if (!old || sourceToJSON(*old) != sourceToJSON(item)) {
                const auto path = providerCachePath(data_, table->indexForId(item.id), *table);
                unlink((path + ".time").c_str());
            }
        }
        displayedSources_ = table;
        ui.games = mergedCatalog(data_ + "/catalog.tsv", *sourceSnapshot(), std::string(kAssets) + "/catalog.tsv");
        ui.shareTitleIds();
        ui.filter();
        sizeAttempts_.clear();
        detailAttempts_.clear();
        refresh_->start(0, false, true);
    }
    ui.workerStarting = downloadsReady_ && downloads_->startingWorker();
    if (ui.workerMenu) {
        if (!installerReady_) installerReady_ = installer_->start();
        const uint64_t now = sceKernelGetProcessTime();
        if (installerReady_ && now >= nextWorkerCheck_) {
            nextWorkerCheck_ = now + 2000000;
            installer_->checkWorker();
        }
        auto installed = installer_->workerInstallState();
        bool running = false, verified = false;
        downloads_->workerStatus(running, verified);
        if (verified && running) installed = WorkerInstallState::Current;
        else if (running && installed == WorkerInstallState::Current) installed = WorkerInstallState::Different;
        if (ui.workerInstall != installed || ui.workerRunning != running ||
            ui.workerRemovalBusy != workerMenuWasBusy_) {
            ui.updateWorkerOptions(installed, running);
            workerMenuWasBusy_ = ui.workerRemovalBusy;
        }
    } else {
        nextWorkerCheck_ = 0;
    }
    const std::string connection = downloads_->connectionStatus();
    if (connection != ui.serviceStatus) {
        ui.serviceStatus = connection;
    }
    std::string downloadNotice;
    if (downloads_->takeNotice(downloadNotice)) ui.setDownloadNotice(downloadNotice);
    if (ui.workerRemovalBusy) {
        std::string error;
        bool running = false, verified = false;
        downloads_->workerStatus(running, verified);
        if (workerStopDeadline_ && !running && downloads_->ownsQueue()) {
            workerStopDeadline_ = 0;
            ui.notice = "Uninstalling BG worker…";
            installer_->removeWorker();
        } else if (workerStopDeadline_ && sceKernelGetProcessTime() >= workerStopDeadline_) {
            workerStopDeadline_ = 0;
            ui.workerRemovalBusy = false;
            ui.notice = "Could not resume downloads in NULL_store. BG worker removal cancelled.";
        } else if (installer_->takeWorkerRemoval(error)) {
            ui.workerRemovalBusy = false;
            ui.notice = error.empty() ? "BG worker removed. Your downloads are saved." : error;
        }
    }
    if (installerReady_) installer_->snapshot(installVersion_, ui.packages, ui.installLoading, ui.installError);
    if (ui.updateStopDeadline) {
        bool running = false, verified = false;
        downloads_->workerStatus(running, verified);
        if (ui.workerUpdateReady(running, downloads_->ownsQueue(), sceKernelGetProcessTime()))
            installer_->submit(ui.updateWorkerPath);
    }
    if (ui.confirmInstallTask >= 0 && (!ui.canRestartInstallation() ||
        ui.packages[ui.installSelected].taskId != ui.confirmInstallTask))
        ui.confirmInstallTask = -1;
    if (ui.installPicker && ui.installJob == 0 && ui.startAfterWorkerUpdate && !ui.installLoading &&
        !ui.packages.empty() && ui.packages.front().state == InstallState::Complete) {
        ui.startAfterWorkerUpdate = false;
        ui.installPicker = false;
        ui.startWorker = true;
    }

    std::vector<TorrentLink> found;
    std::string sourceTitle, sourceError;
    if (downloads_->takeSources(found, sourceTitle, sourceError) && ui.sourcePicker) {
        ui.sources = found;
        ui.sourceLoading = false;
        ui.sourceError = sourceError;
        if (found.size() == 1 && sourceError.empty()) {
            ui.chooseDownloadMethod();
        }
    }
    if (ui.enqueueRequest) {
        ui.enqueueRequest = false;
        if (ui.sourceSelected >= 0 && ui.sourceSelected < int(ui.sources.size())) {
            downloads_->enqueue(ui.downloadGame, ui.sources[ui.sourceSelected], ui.notice, ui.enqueueProvider);
            ui.sourcePicker = false;
        }
    }
    const auto previousQueueState = ui.queueState;
    const bool newSnapshot = downloads_->snapshot(downloadVersion_, ui.jobs, &ui.queueState);
    if (!downloadsReady_ && resumeAttempted_) ui.queueState = DownloadQueueState::Unavailable;
    if (newSnapshot || ui.queueState != previousQueueState) {
        ui.clampSelections();
        if (ui.queueState != previousQueueState)
            portalNetworkTrace("queue view: state=%d visible=%zu", int(ui.queueState), ui.jobs.size());
    }
    ui.updateSeedRequest(sceKernelGetProcessTime());

    // Title IDs the cover cache read from the sources' game pages, passed on
    // to the same games in the other sources.
    const bool learnt = covers_->pollTitleIds(ui.titleIds);
    covers_->pollNames(ui.officialNames);

    refresh_->pollStatus(ui.status, ui.refreshing);
    update_->poll(ui.updateStatus, ui.updateAvailable);
    ui.updateSaved = update_->savedPackage(ui.updateSavedPath);
    update_->takeNotice(ui.notice);
    const Game* selected = ui.current();
    const int selectedId = selected ? selected->id : -1;
    const Game* variant = ui.detail ? ui.variant() : nullptr;
    const int variantId = variant ? variant->id : -1;
    const bool refreshed = !ui.trailerOpen && refresh_->pollCatalogue(ui.games);
    // Title IDs learnt in the background regroup the catalogue the next time
    // the list is rebuilt (search, sort, tab...): applying them now would move
    // tiles, and the cursor, while the user is browsing.
    if (learnt || refreshed) {
        ui.shareTitleIds();
    }
    if (refreshed) {
        ui.filter(false, variantId > 0 ? variantId : selectedId);
        if (ui.detail) {
            const auto* group = ui.currentGroup();
            bool keptVersion = false;
            ui.variantSelected = 0;
            if (group) {
                for (size_t i = 0; i < group->size(); ++i) {
                    if (ui.games[(*group)[i]].id != variantId) continue;
                    ui.variantSelected = static_cast<int>(i);
                    keptVersion = true;
                    break;
                }
            }
            if (!keptVersion && group && group->size() > 1) {
                ui.versionConfirmed = false;
                ui.versionPicker = false;
                ui.detailFocus = DetailFocus::Version;
            }
        }
    }
    updateDetails(refreshed);
}

void Application::updateDetails(bool refreshed)
{
    auto& ui = *ui_;
    std::string url;
    ListingDetails facts;
    if (lookup_.take(url, facts) && !facts.empty()) {
        auto& previous = ui.listingDetails[url];
        if (facts.size.empty()) facts.size = previous.size;
        previous = std::move(facts);
        refreshed = true;
    }
    if (refreshed) {
        for (auto& game : ui.games) {
            auto it = ui.listingDetails.find(game.url);
            if (it != ui.listingDetails.end() && !it->second.size.empty()) game.size = it->second.size;
        }
    }
    const auto now = sceKernelGetProcessTime();
    if (lookup_.busy() || now < nextLookup_ || ui.tab == TAB_DOWNLOADS || ui.dialogOpen()) return;
    nextLookup_ = now + 500000;
    if (ui.detail) {
        const auto* game = ui.variant();
        if (game && !detailAttempts_.count(game->url) && lookup_.start(*game, true, data_ + "/game-sizes"))
            detailAttempts_.insert(game->url);
        return;
    }
    const int start = ui.selected / StoreState::kGridPage * StoreState::kGridPage;
    for (int i = start; i < std::min(start + StoreState::kGridPage, int(ui.visible.size())); ++i) {
        const Game& game = ui.games[ui.visible[i]];
        if (!sizeMB(game.size) && !sizeAttempts_.count(game.url)) {
            if (lookup_.start(game, false, data_ + "/game-sizes")) sizeAttempts_.insert(game.url);
            break;
        }
    }
}

bool Application::render()
{
    // Animations advance by the time that really passed, capped so a long
    // stall does not make them jump.
    const uint64_t now = sceKernelGetProcessTime();
    const float dt = lastFrameMicros_ ? std::min(0.1f, static_cast<float>(now - lastFrameMicros_) / 1000000.0f)
                                      : 1.0f / 60.0f;
    lastFrameMicros_ = now;

    const bool firstFrame = !splashHidden_ && !displayFailureSince_;
    if (firstFrame) NS_LOG_INFO("Drawing first catalogue frame");
    if (ui_->trailerOpen) {
        trailer_->pump(renderer_.backend());
    } else {
        covers_->pump(static_cast<double>(now) / 1000000.0);
        art_->pump(static_cast<double>(now) / 1000000.0);
    }
    renderer_.beginFrame(theme::kBackground);
    if (ui_->trailerOpen) view_->draw(*ui_, dt, trailer_->frame(), trailer_->status(), trailer_->progress());
    else view_->draw(*ui_, dt);
    if (firstFrame) NS_LOG_INFO("Submitting first catalogue frame");
    if (!renderer_.endFrame()) return false;

    if (!splashHidden_) {
        const int32_t result = sceSystemServiceHideSplashScreen();
        if (!displayFailureSince_ || result == 0)
            NS_LOG_INFO("First frame accepted (hide splash: 0x%08X)", static_cast<unsigned>(result));
        splashHidden_ = result == 0;
    }
    return splashHidden_;
}

} // namespace ns
