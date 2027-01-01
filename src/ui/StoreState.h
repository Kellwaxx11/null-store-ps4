#pragma once
#include "sources.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "debrid_receipt.h"
#include "download_model.h"
#include "download_paths.h"
#include "download_queue_state.h"
#include "installer.h"
#include "game_details.h"
#ifdef _WIN32
#include <filesystem>
#else
#include <dirent.h>
#endif
#include "ui/GameText.h"
#include "qr.h"
#include "torrent_settings.h"

// -----------------------------------------------------------------------------
// Everything the store shows and how the controller changes it: the catalogue
// with its filters, the download queue and the pickers that open on top.
//
// This is state only. StoreView (src/ui/StoreView.h) draws it and the
// Application (src/app/Application.h) carries out the *Request flags the
// actions raise (start a download, install a package, ...).
// -----------------------------------------------------------------------------
namespace ns {

enum Action {
    UP,
    DOWN,
    LEFT,
    RIGHT,
    CONFIRM,
    BACK,
    SEARCH,   // Triangle: search the catalogue, install a finished download
    FAVORITE, // Square: save a game, cancel and delete a download
    TAB_PREV,
    TAB_NEXT,
    SORT,
    PAGE_PREV,
    PAGE_NEXT,
    MANAGE,
    SETTINGS, // OPTIONS on the catalogue
    JOB_OPTIONS // R3: what can be done with the selected download
};

enum class WorkerAction {
    Start, UpdateAndStart, RepairAndStart, Stop, Install, Replace, Reinstall, Uninstall, Test,
    InstallReplacement, StartReplacement
};
enum class DownloadOption { Verify, Direct, Debrid };
enum class DetailFocus { Version, Download, Media };

inline const char* workerActionLabel(WorkerAction action) {
    switch (action) {
        case WorkerAction::Start:
        case WorkerAction::StartReplacement: return "Start BG worker";
        case WorkerAction::UpdateAndStart: return "Update and start BG worker";
        case WorkerAction::RepairAndStart: return "Repair and start BG worker";
        case WorkerAction::Stop: return "Stop BG worker";
        case WorkerAction::Install:
        case WorkerAction::InstallReplacement: return "Install BG worker";
        case WorkerAction::Replace: return "Update BG worker";
        case WorkerAction::Reinstall: return "Reinstall BG worker";
        case WorkerAction::Uninstall: return "Uninstall BG worker";
        case WorkerAction::Test: return "Test torrent connection";
    }
    return "";
}

// The rows of Settings, top to bottom.
enum SettingsRow {
    SETTING_SOURCE,
    SETTING_SORT,
    SETTING_LOCATION,
    SETTING_DOWNLOAD_METHOD,
    SETTING_DEBRID,
    SETTING_DEBRID_KEY,
    SETTING_TORRENT,
    SETTING_ARTWORK,
    SETTING_REFRESH,
    SETTING_UPDATE,
    SETTING_COUNT
};

enum DownloadPolicy { DOWNLOAD_DIRECT, DOWNLOAD_DEBRID, DOWNLOAD_ASK };
inline const char* downloadPolicyName(int policy)
{
    const char* names[] = { "Direct torrent", "Always use Debrid", "Ask each time" };
    return names[policy];
}

// Debrid services: they fetch a torrent on their own servers and hand it out
// as direct downloads. 0 is none.
constexpr int kDebridCount = 6;
inline const char* debridName(int service)
{
    static const char* const names[kDebridCount] = { "Off", "Real-Debrid", "AllDebrid", "Premiumize", "TorBox",
                                                     "Debrid-Link" };
    return names[service >= 0 && service < kDebridCount ? service : 0];
}
// Where the account's API key is found.
inline const char* debridKeyPage(int service)
{
    static const char* const pages[kDebridCount] = { "Torrents download directly", "real-debrid.com/apitoken",
                                                     "alldebrid.com/apikeys", "premiumize.me/account",
                                                     "torbox.app/settings", "debrid-link.com/webapp/apikey" };
    return pages[service >= 0 && service < kDebridCount ? service : 0];
}

inline const char* sortName(int sort)
{
    static const char* const kSorts[] = { "Recently added", "Title A-Z", "Release year", "Smallest first" };
    return kSorts[std::max(0, std::min(3, sort))];
}

// Collections of the side bar; Downloads is a screen of its own.
enum Tab { TAB_ALL = 0, TAB_FAVORITES = 1, TAB_RECENT = 2, TAB_DOWNLOADS = 3 };

struct StoreState {
    // The catalogue grid: eight tiles per row, three rows in view.
    static constexpr int kGridColumns = 8;
    static constexpr int kGridPage = 24;

    std::string base, data;
    bool refreshing = false;
    std::string status = "Bundled catalogue"; // what the catalogue refresh is doing
    std::string query;
    std::string notice;

    // Catalogue -------------------------------------------------------------------
    std::vector<Game> games;
    // One tile per game: the entries of every source and version of a game
    // (same title ID, or the same name) form a group. groups[i] lists them,
    // newest version first; visible[i] is groups[i][0], the one the tile shows.
    std::vector<int> visible;
    std::vector<std::vector<int>> groups;
    std::vector<std::string> gameKeys;     // per game: what groups it
    std::vector<std::string> gameVersions; // per game: the version its entry names
    int variantSelected = 0;               // the entry chosen on the game page
    std::set<int> favorites;
    // game id -> title ID, for the entries that do not carry one: read from the
    // game's page on its source, or taken from the same game in another source.
    std::map<int, std::string> titleIds, displayTitleIds;
    // title ID -> the title's official name (orbispatches.com, the PlayStation Store).
    std::map<std::string, std::string> officialNames;
    int selected = 0, tab = 0, sort = 0, key = 0;
    bool detail = false, keyboard = false, dirty = true;
    int sourceFilter = 0;

    // Settings (OPTIONS on the catalogue) -------------------------------------------
    bool settings = false;
    int settingsSelected = 0;
    bool sourceFilterPicker = false, sortPicker = false;
    std::string setupURL;
    QrSymbol setupCode;
    QrSymbol trailerCode;
    std::string trailerURL;
    bool trailerOpen = false;
    bool screenshotOpen = false, versionPicker = false;
    bool versionConfirmed = false;
    int mediaGame = 0, screenshotCount = 0, mediaSelected = 0, versionChoice = 0;
    DetailFocus detailFocus = DetailFocus::Download;

    int mediaCount() const { return screenshotCount + (!trailerURL.empty() ? 1 : 0); }
    void setGameMedia(int gameId, int screenshots, const std::string& url) {
        if (mediaGame != gameId) mediaSelected = 0;
        mediaGame = gameId;
        screenshotCount = screenshots;
        mediaSelected = std::clamp(mediaSelected, 0, std::max(0, screenshots + (!url.empty() ? 1 : 0) - 1));
        if (detailFocus == DetailFocus::Media && screenshots == 0 && url.empty())
            detailFocus = canDownloadVersion() ? DetailFocus::Download : DetailFocus::Version;
        if (url == trailerURL) return;
        trailerURL = url;
        trailerCode = {};
        if (!url.empty()) makeQrSymbol(url, trailerCode);
    }
    void setSetupURL(const std::string& url) {
        setupURL = url;
        setupCode = {};
        if (!url.empty()) makeQrSymbol(url, setupCode);
    }
    std::map<std::string, ListingDetails> listingDetails;
    std::string searchDraft, browseFolder;
    std::vector<std::pair<std::string,std::string>> folderChoices;
    bool separateListings = false;
    bool confirmWorkerRemoval = false, uninstallWorker = false, workerRemovalBusy = false;
    bool workerMenu = false, removeMenu = false, removeFiles = false;
    bool startWorker = false, startReplacementWorker = false, stopWorker = false, probeTorrent = false;
    bool workerRunning = false, workerStarting = false, startAfterWorkerUpdate = false;
    bool showWorkerWarning = false;
    WorkerAction confirmedWorkerAction = WorkerAction::Uninstall;
    WorkerInstallState workerInstall = WorkerInstallState::Unchecked;
    std::vector<WorkerAction> workerActions{WorkerAction::Test};

    void setDownloadNotice(const std::string& message) {
        notice = showWorkerWarning && message == "BG worker started. You can close NULL_store."
            ? "BG worker started." : message;
    }

    const char* workerStatusLabel() const {
        if (workerRemovalBusy) return "Uninstalling BG worker…";
        if (workerRunning) {
            if (workerInstall == WorkerInstallState::RepairRequired) return "Repair the BG worker to resume background downloads.";
            if (workerInstall == WorkerInstallState::Different || workerInstall == WorkerInstallState::Installed)
                return "An update is available.";
            return showWorkerWarning ? "Running." : "Running. You can close NULL_store.";
        }
        switch (workerInstall) {
        case WorkerInstallState::Unchecked: return "Checking BG worker…";
        case WorkerInstallState::Unknown: return "Could not check the BG worker.";
        case WorkerInstallState::Missing: return showWorkerWarning ? "Not installed." : "Keep downloads running after closing NULL_store.";
        case WorkerInstallState::Installing: return "Installing BG worker…";
        case WorkerInstallState::Installed: return "Could not verify the installed version.";
        case WorkerInstallState::Different: return "An update is available.";
        case WorkerInstallState::RepairRequired: return "Repair the BG worker to resume background downloads.";
        case WorkerInstallState::LaunchBlocked: return "Startup failed. Update NULL_store to try again.";
        case WorkerInstallState::ReplacementAvailable: return "Install the BG worker to try again.";
        case WorkerInstallState::Current:
        case WorkerInstallState::ReplacementReady: return "Ready to start.";
        }
        return "";
    }

    void updateWorkerOptions(WorkerInstallState installed, bool running) {
        workerInstall = installed;
        workerRunning = running;
        const bool hadOptions = workerActions.size() > 1;
        const int previous = std::clamp(menuChoice, 0, static_cast<int>(workerActions.size()) - 1);
        const WorkerAction selectedAction = workerActions[previous];
        workerActions.clear();
        if (!workerRemovalBusy) {
            if (running) {
                if (installed == WorkerInstallState::Installed || installed == WorkerInstallState::Different)
                    workerActions.push_back(WorkerAction::UpdateAndStart);
                else if (installed == WorkerInstallState::RepairRequired)
                    workerActions.push_back(WorkerAction::RepairAndStart);
                workerActions.push_back(WorkerAction::Stop);
            }
            if (installed == WorkerInstallState::Current) {
                if (!running) {
                    workerActions.push_back(WorkerAction::Start);
                    workerActions.push_back(WorkerAction::Reinstall);
                }
                workerActions.push_back(WorkerAction::Uninstall);
            } else if (installed == WorkerInstallState::Installed || installed == WorkerInstallState::Different) {
                if (!running) {
                    workerActions.push_back(WorkerAction::UpdateAndStart);
                    workerActions.push_back(WorkerAction::Replace);
                }
                workerActions.push_back(WorkerAction::Uninstall);
            } else if (installed == WorkerInstallState::RepairRequired) {
                if (!running) workerActions.push_back(WorkerAction::RepairAndStart);
                workerActions.push_back(WorkerAction::Uninstall);
            } else if (installed == WorkerInstallState::LaunchBlocked) {
                workerActions.push_back(WorkerAction::Uninstall);
            } else if (installed == WorkerInstallState::ReplacementAvailable || installed == WorkerInstallState::ReplacementReady) {
                if (!running) workerActions.push_back(installed == WorkerInstallState::ReplacementReady
                    ? WorkerAction::StartReplacement : WorkerAction::InstallReplacement);
                workerActions.push_back(WorkerAction::Uninstall);
            } else if (!running && installed == WorkerInstallState::Missing) {
                workerActions.push_back(WorkerAction::Install);
            }
        }
        workerActions.push_back(WorkerAction::Test);
        if (workerMenu) {
            const auto found = std::find(workerActions.begin(), workerActions.end(), selectedAction);
            menuChoice = !hadOptions || found == workerActions.end() ? 0 : static_cast<int>(found - workerActions.begin());
        }
    }

    void openWorkerInstaller(bool thenStart = false) {
        startAfterWorkerUpdate = thenStart;
        installJob = installSelected = 0;
        installPath.clear();
        packages.clear();
        installError.clear();
        installPicker = installLoading = installScanRequest = true;
    }
    int menuChoice = 0;
    int sourceChoice = 0, sortChoice = 0;
    int debrid = 0, debridChoice = 0;        // the Debrid service (0: none)
    std::map<int, std::string> debridKeys;   // API key per service, in <data>/debrid-keys.txt
    bool debridPicker = false;
    TorrentSettings torrent;                 // the torrent client, in <data>/torrent.txt
    bool torrentSettings = false;            // its screen, opened from Settings
    int torrentSelected = 0;
    bool debridKeyRequest = false;           // the console's keyboard asks for the key
    int downloadPolicy = DOWNLOAD_DIRECT, downloadPolicyChoice = DOWNLOAD_DIRECT;
    bool downloadPolicyPicker = false, downloadMethodPrompt = false;
    int downloadMethodChoice = 0, enqueueProvider = 0;
    // The menu and the method prompt of a download that is already in the queue.
    bool downloadMenu = false, methodForJob = false;
    std::vector<DownloadOption> downloadOptions;
    int optionsJob = 0, methodProvider = 0;
    bool verifyRequest = false, methodRequest = false, retryRequest = false;
    bool noticeStays = false;                // the notice stays until it is cleared
    bool officialArt = true; // game tiles from orbispatches.com when it has the title
    bool refreshRequest = false, artworkChanged = false;
    // Self-update: the Settings row asks, the application answers (src/app/UpdateCheck.cpp).
    bool updateRequest = false, updateAvailable = false;
    // After a package is saved, Install update opens a dialog: close the store, or cancel.
    bool updateSaved = false;
    std::string updateSavedPath;
    bool updateInstallDialog = false;
    int updateInstallChoice = 0;
    std::string updateStatus;
    bool quitRequest = false; // Close NULL_store: the application closes the store cleanly

    // Starting a download ----------------------------------------------------------
    std::vector<TorrentLink> sources;
    int sourceSelected = 0;
    bool sourcePicker = false, sourceLoading = false, downloadRequest = false, enqueueRequest = false;
    Game downloadGame;
    std::string sourceError;

    // Download queue ---------------------------------------------------------------
    DownloadQueueState queueState = DownloadQueueState::Loading;
    std::vector<DownloadRow> jobs;
    int jobSelected = 0;
    bool cancelRequest = false;
    int cancelJob = 0;
    std::string serviceStatus = "Connecting to BG worker…";

    bool canEditQueue() const {
        return queueState == DownloadQueueState::Ready || queueState == DownloadQueueState::WorkerUpdate;
    }

    struct QueueMessage { const char* title; const char* detail; };
    QueueMessage queueMessage() const {
        switch (queueState) {
        case DownloadQueueState::Ready:
            if (jobs.empty()) return {"Your download queue is empty", "Open a game and select Download to add its torrent."};
            return {"TRANSFER QUEUE", "UP TO 2 ACTIVE DOWNLOADS"};
        case DownloadQueueState::WorkerUpdate:
            return {"BG worker update available", "Press L3 to update."};
        case DownloadQueueState::Saved:
            return {"Saved download history", "Reconnecting… Progress may have changed."};
        case DownloadQueueState::Unavailable:
            return {"Download queue unavailable", "Check the download drive and try again."};
        case DownloadQueueState::Loading:
            return {"Checking the download queue…", ""};
        }
        return {"", ""};
    }

    // Download location -----------------------------------------------------------
    bool downloadLocationPicker = false, downloadLocationRequest = false;
    int downloadLocationSelected = 0;
    std::string downloadBase, requestedDownloadBase;

    // Installing downloaded packages ------------------------------------------------
    bool installPicker = false, installLoading = false, installScanRequest = false, installSubmitRequest = false;
    bool installAsNew = false;
    int confirmInstallTask = -1;
    int installJob = 0, installSelected = 0;
    std::string installPath, installError;
    std::vector<InstallPackage> packages;
    uint64_t updateStopDeadline = 0;
    std::string updateWorkerPath;

    // The user confirmed the update. Only submit the same package and
    // only after the open store has taken ownership of the saved queue.
    bool workerUpdateReady(bool running, bool ownsQueue, uint64_t now) {
        if (!updateStopDeadline) return false;
        if (!installPicker || installJob != 0 || !startAfterWorkerUpdate ||
            packages.size() != 1 || packages.front().path != updateWorkerPath) {
            updateStopDeadline = 0;
            return false;
        }
        if (now >= updateStopDeadline) {
            updateStopDeadline = 0;
            installError = "Could not stop the BG worker. Update cancelled.";
            return false;
        }
        if (running || !ownsQueue) return false;
        updateStopDeadline = 0;
        workerRunning = false;
        return true;
    }

    bool canRestartInstallation() const {
        return installJob > 0 && !installLoading && installSelected >= 0 && installSelected < int(packages.size()) &&
               packages[installSelected].jobId == installJob && canRetryInstallAsNew(packages[installSelected]);
    }

    StoreState(std::string basePath, std::string dataPath) : base(std::move(basePath)), data(std::move(dataPath))
    {
        downloadBase = readFile(data + "/download-location.txt");
        while (!downloadBase.empty() && (downloadBase.back() == '\n' || downloadBase.back() == '\r')) {
            downloadBase.pop_back();
        }
        downloadBase = migratedDownloadPath(data, downloadBase);
        if (!validDownloadBase(data, downloadBase)) {
            downloadBase = data;
        }
        separateListings = readFile(data + "/catalog-display.txt") == "separate";
        loadSettings();
        torrent = loadTorrentSettings(data);
        games = mergedCatalog(data + "/catalog.tsv", *sourceSnapshot(), base + "/catalog.tsv");
        shareTitleIds();

        const std::string saved = readFile(data + "/favorites.txt");
        size_t p = 0;
        while (p < saved.size()) {
            favorites.insert(atoi(saved.c_str() + p));
            const auto end = saved.find('\n', p);
            if (end == std::string::npos) {
                break;
            }
            p = end + 1;
        }
        filter();
    }

    // One source writes the title ID into its titles; the others do not. A
    // game listed by both gets the ID from the entry that has it. Then every
    // entry gets the key that groups it with the other entries of its game.
    // Call again when the catalogue changes or more IDs become known; true
    // when the grouping changed (filter() then has to run again).
    bool shareTitleIds()
    {
        std::vector<GameText> texts(games.size());
        std::vector<std::string> names(games.size());
        std::vector<Game> candidates(games.size());
        std::vector<std::string> keys(games.size()), versions(games.size());
        displayTitleIds.clear();
        for (size_t i = 0; i < games.size(); ++i) {
            texts[i] = describe(games[i]);
            names[i] = titleKey(texts[i].title);
            if (texts[i].titleId.empty()) {
                const auto learnt = titleIds.find(games[i].id);
                if (learnt != titleIds.end()) texts[i].titleId = learnt->second;
            }
            candidates[i].title = names[i];
            candidates[i].year = games[i].year;
            if (!texts[i].titleId.empty()) candidates[i].title += " (" + texts[i].titleId + ")";
            versions[i] = texts[i].version;
        }
        for (const auto& group : groupCatalogListings(candidates)) {
            std::string product;
            for (int index : group)
                if (!texts[index].titleId.empty()) product = texts[index].titleId;
            for (int index : group) {
                if (!product.empty()) displayTitleIds[games[index].id] = product;
                keys[index] = !product.empty() ? "id:" + product :
                              group.size() > 1 ? "name:" + names[index] :
                                                 "game:" + std::to_string(games[index].id);
            }
        }
        const bool changed = keys != gameKeys;
        gameKeys.swap(keys);
        gameVersions.swap(versions);
        return changed;
    }

    // "1.10" is newer than "1.9"; a named version beats none.
    static bool newerVersion(const std::string& a, const std::string& b)
    {
        if (a.empty() || b.empty()) {
            return !a.empty() && b.empty();
        }
        size_t i = 0, j = 0;
        while (i < a.size() || j < b.size()) {
            const long x = i < a.size() ? strtol(a.c_str() + i, nullptr, 10) : 0;
            const long y = j < b.size() ? strtol(b.c_str() + j, nullptr, 10) : 0;
            if (x != y) {
                return x > y;
            }
            i = a.find('.', i);
            j = b.find('.', j);
            i = i == std::string::npos ? a.size() : i + 1;
            j = j == std::string::npos ? b.size() : j + 1;
        }
        return false;
    }

    // Settings kept between runs: "<name>=<value>" lines in <data>/settings.txt.
    // The download location has a file of its own (download-location.txt).
    void loadSettings()
    {
        const std::string text = readFile(data + "/settings.txt");
        bool savedDownloadPolicy = false;
        const auto table = sourceSnapshot();
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) {
                end = text.size();
            }
            const std::string line = text.substr(at, end - at);
            const size_t equals = line.find('=');
            if (equals != std::string::npos) {
                const std::string name = line.substr(0, equals);
                const int value = atoi(line.c_str() + equals + 1);
                if (name == "source") {
                    // A custom-only installation recorded the index within sources.json.
                    SourceTable old;
                    std::string error;
                    if (value > 0 && loadSources(data + "/sources.json", old, error) && old.at(value))
                        sourceFilter = table->indexForURL(old.at(value)->base);
                    else
                        sourceFilter = table->at(value) ? value : 0;
                }
                if (name == "source-id") sourceFilter = table->indexForId(line.substr(equals + 1));
                if (name == "sort") sort = std::max(0, std::min(3, value));
                if (name == "official-art") officialArt = value != 0;
                if (name == "debrid") debrid = std::max(0, std::min(kDebridCount - 1, value));
                if (name == "download-method" && value >= DOWNLOAD_DIRECT && value <= DOWNLOAD_ASK) {
                    downloadPolicy = value;
                    savedDownloadPolicy = true;
                }
            }
            at = end + 1;
        }
        if (!savedDownloadPolicy && debrid > 0) downloadPolicy = DOWNLOAD_DEBRID;
        // "<service>=<key>" lines.
        const std::string keys = readFile(data + "/debrid-keys.txt");
        for (size_t from = 0; from < keys.size();) {
            size_t end = keys.find('\n', from);
            if (end == std::string::npos) {
                end = keys.size();
            }
            const std::string line = keys.substr(from, end - from);
            const size_t equals = line.find('=');
            const int service = atoi(line.c_str());
            if (equals != std::string::npos && service > 0 && service < kDebridCount && equals + 1 < line.size()) {
                debridKeys[service] = line.substr(equals + 1);
            }
            from = end + 1;
        }
    }

    const std::string& debridKey() const
    {
        static const std::string none;
        const auto found = debridKeys.find(debrid);
        return found == debridKeys.end() ? none : found->second;
    }

    bool debridConfigured() const { return debrid > 0 && !debridKey().empty(); }

    void chooseDownloadMethod()
    {
        if (downloadPolicy == DOWNLOAD_DIRECT || (downloadPolicy == DOWNLOAD_DEBRID && debridConfigured())) {
            enqueueProvider = downloadPolicy == DOWNLOAD_DIRECT ? 0 : debrid;
            enqueueRequest = true;
        } else {
            downloadMethodPrompt = true;
            methodForJob = false;
            downloadMethodChoice = downloadPolicy == DOWNLOAD_DEBRID ? 1 : 0;
        }
    }

    // How a queued download gets its data: 0 from peers, otherwise the Debrid service.
    int downloadMethod(const DownloadRow& job) const
    {
        const int saved = savedDownloadMethod(data + "/torrents/" + std::to_string(job.id) + ".torrent");
        return saved >= 0 ? saved : job.done > 0 || !debridConfigured() ? 0 : debrid;
    }

    static bool stopped(const DownloadRow& job)
    {
        return job.state == DownloadState::Failed || job.state == DownloadState::Paused || job.state == DownloadState::Cancelled;
    }

    static bool canChangeMethod(const DownloadRow& job)
    {
        return job.state != DownloadState::Complete && !(job.total && job.done == job.total && !job.infoHash.empty());
    }

    std::vector<DownloadOption> optionsFor(const DownloadRow& job, int method) const
    {
        std::vector<DownloadOption> options;
        if (job.state == DownloadState::Complete) options.push_back(DownloadOption::Verify);
        if (!canChangeMethod(job)) return options;
        if (method > 0) options.push_back(DownloadOption::Direct);
        if (debridConfigured() && method != debrid) options.push_back(DownloadOption::Debrid);
        return options;
    }

    // For the hint below the list, which is drawn all the time. Reading a file can wait for a transfer
    // that is writing, so the method is read again only when the download changes its state.
    std::map<int, std::pair<DownloadState, int>> knownMethods;
    bool hasOptions(const DownloadRow& job)
    {
        if (!canChangeMethod(job)) return job.state == DownloadState::Complete;
        auto known = knownMethods.find(job.id);
        if (known == knownMethods.end() || known->second.first != job.state)
            known = knownMethods.insert_or_assign(job.id, std::make_pair(job.state, downloadMethod(job))).first;
        return !optionsFor(job, known->second.second).empty();
    }

    // Cross on a stopped Debrid download. When its service failed, is switched off or has no key, the user
    // chooses how to go on. False: resume it as before.
    bool askDownloadMethod()
    {
        if (jobs.empty() || !canEditQueue()) return false;
        const DownloadRow& job = jobs[std::min(jobSelected, int(jobs.size()) - 1)];
        const bool failed = job.state == DownloadState::Failed;
        if (!stopped(job) || !canChangeMethod(job)) return false;
        const int method = downloadMethod(job);
        if (method <= 0) return false;
        const auto key = debridKeys.find(method);
        const bool usable = debrid > 0 && key != debridKeys.end() && !key->second.empty();
        if (usable && !failed) return false;
        optionsJob = job.id;
        methodForJob = downloadMethodPrompt = true;
        downloadMethodChoice = usable && debridConfigured() ? 1 : 0;
        dirty = true;
        return true;
    }

    // A download that keeps its method is only resumed, which every BG worker can do.
    void requestMethod(int provider)
    {
        const auto job = std::find_if(jobs.begin(), jobs.end(),
                                      [this](const DownloadRow& row) { return row.id == optionsJob; });
        if (job == jobs.end()) return;
        methodProvider = provider;
        methodRequest = downloadMethod(*job) != provider;
        retryRequest = !methodRequest && stopped(*job);
        knownMethods[job->id] = {job->state, provider};
    }

    // The key typed for the chosen service: spaces and line breaks around it go.
    void setDebridKey(std::string key)
    {
        while (!key.empty() && isspace(static_cast<unsigned char>(key.back()))) key.pop_back();
        while (!key.empty() && isspace(static_cast<unsigned char>(key[0]))) key.erase(0, 1);
        if (debrid <= 0) {
            return;
        }
        if (key.empty()) {
            debridKeys.erase(debrid);
        } else {
            debridKeys[debrid] = key;
        }
        std::string text;
        for (const auto& entry : debridKeys) {
            text += std::to_string(entry.first) + "=" + entry.second + "\n";
        }
        notice = !writeFile(data + "/debrid-keys.txt", text) ? "Could not save the Debrid key."
                 : key.empty()                                  ? "Debrid key removed."
                                                                : "Debrid key saved.";
    }

    void saveSettings()
    {
        const auto table = sourceSnapshot();
        const auto* source = table->at(sourceFilter);
        const std::string text = "source-id=" + (source ? source->id : std::string()) + "\nsort=" + std::to_string(sort) +
                                 "\nofficial-art=" + (officialArt ? "1" : "0") + "\ndebrid=" + std::to_string(debrid) +
                                 "\ndownload-method=" + std::to_string(downloadPolicy) + "\n";
        if (!writeFile(data + "/settings.txt", text)) {
            notice = "Could not save settings. Check storage permissions.";
        }
    }

    // Any dialog is open: the controller talks to it, not to the screen below.
    bool dialogOpen() const
    {
        return workerStarting || updateInstallDialog || confirmWorkerRemoval || removeMenu || workerMenu || settings || torrentSettings || sourceFilterPicker || sortPicker || debridPicker || downloadLocationPicker || installPicker || trailerOpen || screenshotOpen || versionPicker ||
               sourcePicker || keyboard || downloadPolicyPicker || downloadMethodPrompt || downloadMenu;
    }

    std::string downloadLocationName() const {
        return downloadBase==data?"Internal storage":englishText(downloadBase,"Selected folder");
    }
    void browseDownloadFolder(const std::string& folder){
        browseFolder=folder.empty()?"/":folder;
        downloadLocationSelected=0;
        folderChoices.clear();
        if(browseFolder=="/"){
            #ifdef PORTAL_HOST
            folderChoices.push_back({"Internal storage",data});
            #else
            folderChoices.push_back({"/data  ·  Internal storage","/data"});
            #endif
#ifndef PORTAL_HOST
            for(int port=0;port<8;++port){
                auto path="/mnt/usb"+std::to_string(port);
                if(mountedUsbVolume(path))
                    folderChoices.push_back({"USB "+std::to_string(port),path});
            }
#endif
            return;
        }
        const bool selectable=validDownloadBase(data,folder);
        if(selectable)folderChoices.push_back({"Use this folder",folder});
        if(!downloadDirectoryChain(folder))return;
#ifdef _WIN32
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            const auto name = it->path().filename().string();
#else
        DIR* dir=opendir(folder.c_str());
        if(!dir)return;
        while(auto* entry=readdir(dir)){
            const std::string name=entry->d_name;
#endif
            if(name.empty()||name[0]=='.'||name=="downloads")continue;
            const auto path=folder+"/"+name;
            struct stat info={};
            if(validDownloadBase(data,path)&&portalPathInfo(path.c_str(),&info)==0&&S_ISDIR(info.st_mode))
                folderChoices.push_back({englishText(name,"Folder with a non-English name"),path});
            if(folderChoices.size()>=1024)break;
        }
#ifndef _WIN32
        closedir(dir);
#endif
        std::sort(folderChoices.begin()+(selectable?1:0),folderChoices.end(),[](const std::pair<std::string,std::string>& a,
                                                                const std::pair<std::string,std::string>& b){
            return lower(a.first)<lower(b.first);
        });
    }
    // `follow`: the game under the cursor stays under it, wherever its tile
    // moves (when the list is regrouped in the background, not when the user
    // changes the sort, the search or the source).
    void filter(bool follow = false, int keepId = -1)
    {
        const auto table = sourceSnapshot();
        const Game* before = follow ? current() : nullptr;
        if (before) keepId = before->id;

        std::vector<int> matches;
        std::vector<int> ranks(games.size()), sources(games.size());
        std::vector<int> sourceCounts(table->items.size() + 1);
        std::vector<std::string> names(sort == 1 ? games.size() : 0);
        std::vector<double> sizes(sort == 3 ? games.size() : 0);
        const std::string search = lower(query);
        for (size_t i = 0; i < games.size(); ++i) {
            const Game& game = games[i];
            const int source = table->indexForURL(game.url);
            if ((sourceFilter && sourceFilter != source) || (tab == TAB_RECENT && atoi(game.year.c_str()) < 2024))
                continue;
            if (sort == 1 || !search.empty()) {
                auto name = lower(game.title);
                if (!search.empty() && name.find(search) == std::string::npos) continue;
                if (sort == 1) names[i] = std::move(name);
            }
            if (sort == 3) sizes[i] = sizeMB(game.size);
            sources[i] = source;
            ranks[i] = sourceCounts[source]++;
            matches.push_back(static_cast<int>(i));
        }
        std::stable_sort(matches.begin(), matches.end(), [&](int a, int b) {
            if (sort == 1) return names[a] < names[b];
            if (sort == 2) return games[a].year > games[b].year;
            if (sort == 3) return sizes[a] < sizes[b];
            return ranks[a] != ranks[b] ? ranks[a] < ranks[b] : sources[a] < sources[b];
        });

        // A game takes the place of its first entry in that order.
        const bool keyed = gameKeys.size() == games.size();
        std::map<std::string, size_t> where;
        groups.clear();
        for (int index : matches) {
            const std::string key = keyed && !separateListings ? gameKeys[index] : "game:" + std::to_string(games[index].id);
            const auto found = where.find(key);
            if (found == where.end()) {
                where.emplace(key, groups.size());
                groups.push_back({ index });
            } else {
                groups[found->second].push_back(index);
            }
        }
        for (auto& group : groups) {
            if (group.size() > 1 && keyed) {
                std::stable_sort(group.begin(), group.end(), [&](int a, int b) {
                    return newerVersion(gameVersions[a], gameVersions[b]);
                });
            }
        }
        if (tab == TAB_FAVORITES) {
            groups.erase(std::remove_if(groups.begin(), groups.end(),
                                        [&](const std::vector<int>& group) { return !favoriteGroup(group); }),
                         groups.end());
        }

        visible.clear();
        selected = std::max(0, std::min(selected, int(groups.size()) - 1));
        for (size_t g = 0; g < groups.size(); ++g) {
            visible.push_back(groups[g][0]);
            for (int index : groups[g]) {
                if (games[index].id == keepId) {
                    selected = static_cast<int>(g);
                }
            }
        }
        dirty = true;
    }

    bool favoriteGroup(const std::vector<int>& group) const
    {
        for (int index : group) {
            if (favorites.count(games[index].id)) {
                return true;
            }
        }
        return false;
    }

    // The tile under the cursor (its newest entry).
    Game* current()
    {
        if (visible.empty() || selected >= int(visible.size()) || visible[selected] >= int(games.size())) {
            return nullptr;
        }
        return &games[visible[selected]];
    }

    // Every entry of the game under the cursor.
    const std::vector<int>* currentGroup() const
    {
        return selected >= 0 && selected < int(groups.size()) ? &groups[selected] : nullptr;
    }

    bool canDownloadVersion() const
    {
        const auto* group = currentGroup();
        return versionConfirmed || !group || group->size() <= 1;
    }

    // The entry chosen on the game page.
    Game* variant()
    {
        const std::vector<int>* group = currentGroup();
        if (!group || group->empty()) {
            return current();
        }
        const int index = (*group)[std::max(0, std::min(variantSelected, int(group->size()) - 1))];
        return index < int(games.size()) ? &games[index] : nullptr;
    }

    int selectedJob() { return jobs.empty() ? 0 : jobs[std::min(jobSelected, int(jobs.size()) - 1)].id; }
    int finishedJob() const {
        if (jobs.empty()) return 0;
        const DownloadRow& job = jobs[std::min(jobSelected, int(jobs.size()) - 1)];
        return job.state == DownloadState::Complete ? job.id : 0;
    }

    // Cross on a finished download: the row shows that seeding started, a notice says why it did not.
    static constexpr uint64_t kSeedReplyMicros = 3000000;
    int seedRequestJob = 0;
    std::string seedRequestPhase;
    uint64_t seedRequestDeadline = 0;

    void seedRequested(uint64_t now)
    {
        seedRequestJob = 0;
        if (!finishedJob() || seedingDownload(jobs[std::min(jobSelected, int(jobs.size()) - 1)])) return;
        seedRequestJob = finishedJob();
        seedRequestPhase = jobs[std::min(jobSelected, int(jobs.size()) - 1)].phase;
        seedRequestDeadline = now + kSeedReplyMicros;
    }

    void updateSeedRequest(uint64_t now)
    {
        if (!seedRequestJob) return;
        const auto job = std::find_if(jobs.begin(), jobs.end(),
                                      [this](const DownloadRow& row) { return row.id == seedRequestJob; });
        if (job == jobs.end() || job->state != DownloadState::Complete || seedingDownload(*job)) {
            seedRequestJob = 0;
            return;
        }
        // The same reason as before may be an old answer, so give the worker time to change it.
        const bool late = now >= seedRequestDeadline;
        if (seedingRefused(*job) && (late || job->phase != seedRequestPhase)) notice = job->phase;
        else if (!late) return;
        else if (queueState == DownloadQueueState::WorkerUpdate)
            notice = "To seed downloads, open Downloads and press L3 to update the BG worker.";
        else notice = "Could not start seeding. Check the network and try again.";
        seedRequestJob = 0;
    }

    static bool downloadMatches(const DownloadRow& job, const Game& game)
    {
        return !job.page.empty() ? job.page == game.url : game.id > 0 && job.gameId == game.id;
    }

    Game downloadListing(const DownloadRow& job) const
    {
        const auto listing = std::find_if(games.begin(), games.end(), [&](const Game& game) {
            return downloadMatches(job, game);
        });
        if (listing != games.end()) return *listing;

        // Older queue rows save the game title and the source label together.
        Game saved;
        saved.title = job.title.substr(0, job.title.find(" / "));
        return saved;
    }

    int matchingDownload(const Game& game) const
    {
        const auto job = std::find_if(jobs.begin(), jobs.end(), [&](const DownloadRow& entry) {
            return !entry.removed && downloadMatches(entry, game);
        });
        return job == jobs.end() ? -1 : static_cast<int>(job - jobs.begin());
    }

    // The worker can disconnect with a confirmation open. Its own installer
    // stays available through L3, even when the queue is read-only.
    void dismissQueueEdits()
    {
        removeMenu = cancelRequest = false;
        downloadMenu = verifyRequest = methodRequest = retryRequest = false;
        if (methodForJob) downloadMethodPrompt = false;
        if (installJob > 0) {
            installPicker = installScanRequest = installSubmitRequest = installAsNew = false;
            confirmInstallTask = -1;
        }
    }

    // Keeps the list cursors inside lists that shrank since the last frame.
    void clampSelections()
    {
        if (!canEditQueue()) dismissQueueEdits();
        const bool jobMethod = downloadMethodPrompt && methodForJob;
        if (removeMenu || downloadMenu || jobMethod) {
            // A previous removal can finish while this dialog is open.
            const int id = removeMenu ? cancelJob : optionsJob;
            const auto target = std::find_if(jobs.begin(), jobs.end(), [id](const DownloadRow& row) { return row.id == id; });
            if (target == jobs.end()) {
                removeMenu = downloadMenu = false;
                if (jobMethod) downloadMethodPrompt = false;
            } else jobSelected = static_cast<int>(target - jobs.begin());
        }
        jobSelected = std::max(0, std::min(jobSelected, int(jobs.size()) - 1));
        installSelected = std::max(0, std::min(installSelected, int(packages.size()) - 1));
    }

    void beginDownload()
    {
        if (!canDownloadVersion()) return;
        Game* chosen = variant();
        if (!chosen) {
            return;
        }
        const int queued = matchingDownload(*chosen);
        if (queued >= 0) {
            tab = TAB_DOWNLOADS;
            detail = false;
            jobSelected = queued;
            dirty = true;
            return;
        }
        downloadGame = *chosen;
        sourcePicker = true;
        sourceLoading = true;
        sourceSelected = 0;
        sources.clear();
        sourceError.clear();
        downloadRequest = true;
        dirty = true;
    }

    // A game is a favorite as a whole, whichever of its entries was saved.
    void favorite()
    {
        Game* game = current();
        const std::vector<int>* group = currentGroup();
        if (!game || !group) {
            return;
        }
        if (favoriteGroup(*group)) {
            for (int index : *group) {
                favorites.erase(games[index].id);
            }
        } else {
            favorites.insert(game->id);
        }
        std::string text;
        for (int id : favorites) {
            text += std::to_string(id) + "\n";
        }
        if (!writeFile(data + "/favorites.txt", text)) {
            notice = "Could not save favorites. Check storage permissions.";
        }
        filter();
    }

    void action(Action a)
    {
        if (workerStarting || startWorker) return;
        if (!canEditQueue()) dismissQueueEdits();
        dirty = true;
        notice.clear();
        if (trailerOpen) {
            if (a == BACK) trailerOpen = false;
            return;
        }
        if (screenshotOpen) {
            if (a == BACK) screenshotOpen = false;
            if (a == LEFT) mediaSelected = std::max(0, mediaSelected - 1);
            if (a == RIGHT) mediaSelected = std::min(std::max(0, screenshotCount - 1), mediaSelected + 1);
            return;
        }
        if (versionPicker) {
            const auto* group = currentGroup();
            const int last = group && !group->empty() ? static_cast<int>(group->size()) - 1 : 0;
            versionChoice = std::clamp(versionChoice, 0, last);
            if (a == UP) versionChoice = std::max(0, versionChoice - 1);
            if (a == DOWN) versionChoice = std::min(last, versionChoice + 1);
            if (a == BACK || a == CONFIRM) versionPicker = false;
            if (a == CONFIRM) {
                variantSelected = versionChoice;
                versionConfirmed = true;
                detailFocus = DetailFocus::Download;
            }
            return;
        }

        // The dialogs of Settings: closing one goes back to Settings.
        if (updateInstallDialog) {
            if (a == UP) updateInstallChoice = std::max(0, updateInstallChoice - 1);
            if (a == DOWN) updateInstallChoice = std::min(1, updateInstallChoice + 1);
            if (a == BACK) { updateInstallDialog = false; return; }
            if (a == CONFIRM) {
                updateInstallDialog = false;
                if (updateInstallChoice == 0) quitRequest = true; // a clean close
            }
            return;
        }
        if (confirmWorkerRemoval) {
            if (a == UP || a == DOWN) menuChoice = 1 - menuChoice;
            if (a == BACK || a == CONFIRM) {
                uninstallWorker = a == CONFIRM && menuChoice == 1;
                confirmWorkerRemoval = false;
                workerMenu = !uninstallWorker;
                const auto found = std::find(workerActions.begin(), workerActions.end(), confirmedWorkerAction);
                menuChoice = found == workerActions.end() ? 0 : static_cast<int>(found - workerActions.begin());
            }
            return;
        }
        if (downloadMenu) {
            if (a == UP) menuChoice = std::max(0, menuChoice - 1);
            if (a == DOWN) menuChoice = std::min(static_cast<int>(downloadOptions.size()) - 1, menuChoice + 1);
            if (a == BACK || a == CONFIRM) downloadMenu = false;
            if (a == CONFIRM) {
                switch (downloadOptions[menuChoice]) {
                    case DownloadOption::Verify: verifyRequest = true; break;
                    case DownloadOption::Direct: requestMethod(0); break;
                    case DownloadOption::Debrid: requestMethod(debrid); break;
                }
            }
            return;
        }
        if (workerMenu || removeMenu) {
            const int last = removeMenu ? 2 : static_cast<int>(workerActions.size()) - 1;
            if (a == BACK) { workerMenu = removeMenu = false; return; }
            if (a == UP) menuChoice = std::max(0, menuChoice - 1);
            if (a == DOWN) menuChoice = std::min(last, menuChoice + 1);
            if (a == CONFIRM) {
                if (removeMenu && menuChoice < 2) {
                    // The queue owner publishes the result. A rejected or lost
                    // request must leave the row available for another try.
                    cancelRequest = true;
                    removeFiles = menuChoice == 1;
                } else if (workerMenu) {
                    switch (workerActions[menuChoice]) {
                        case WorkerAction::Start: startWorker = true; break;
                        case WorkerAction::StartReplacement: startWorker = startReplacementWorker = true; break;
                        case WorkerAction::Stop: stopWorker = true; break;
                        case WorkerAction::UpdateAndStart:
                        case WorkerAction::RepairAndStart: openWorkerInstaller(true); break;
                        case WorkerAction::Replace:
                        case WorkerAction::Reinstall:
                        case WorkerAction::InstallReplacement:
                        case WorkerAction::Install: openWorkerInstaller(); break;
                        case WorkerAction::Test: probeTorrent = true; break;
                        case WorkerAction::Uninstall:
                            confirmedWorkerAction = workerActions[menuChoice];
                            confirmWorkerRemoval = true;
                            menuChoice = 0;
                            break;
                    }
                }
                workerMenu = removeMenu = false;
            }
            return;
        }
        if(downloadLocationPicker){
            if(a==BACK){
                if(browseFolder=="/"){downloadLocationPicker=false;}
                else if(browseFolder=="/data"||(browseFolder==downloadVolume(data,browseFolder)&&browseFolder.compare(0,8,"/mnt/usb")==0))browseDownloadFolder("/");
                else browseDownloadFolder(browseFolder.substr(0,browseFolder.rfind('/')));
            }
            if(a==UP)downloadLocationSelected=std::max(0,downloadLocationSelected-1);
            if(a==DOWN)downloadLocationSelected=std::max(0,std::min(int(folderChoices.size())-1,downloadLocationSelected+1));
            if(a==CONFIRM&&!folderChoices.empty()){
                const auto path=folderChoices[downloadLocationSelected].second;
                if(validDownloadBase(data,browseFolder)&&downloadLocationSelected==0){
                    requestedDownloadBase=path;
                    downloadLocationRequest=true;downloadLocationPicker=false;
                }else browseDownloadFolder(path);
            }
            return;
        }
        if (sourceFilterPicker) {
            if (a == FAVORITE) {
                separateListings = !separateListings;
                writeFile(data + "/catalog-display.txt", separateListings ? "separate" : "grouped");
                filter();
                return;
            }
            if (a == BACK) {
                sourceFilterPicker = false;
                return;
            }
            if (a == UP) sourceChoice = std::max(0, sourceChoice - 1);
            if (a == DOWN) sourceChoice = std::min(int(sourceSnapshot()->items.size()), sourceChoice + 1);
            if (a == CONFIRM) {
                sourceFilterPicker = false;
                if (sourceChoice != sourceFilter) {
                    sourceFilter = sourceChoice;
                    selected = 0;
                    saveSettings();
                    filter();
                }
            }
            return;
        }
        if (sortPicker) {
            if (a == BACK) {
                sortPicker = false;
                return;
            }
            if (a == UP) sortChoice = std::max(0, sortChoice - 1);
            if (a == DOWN) sortChoice = std::min(3, sortChoice + 1);
            if (a == CONFIRM) {
                sortPicker = false;
                if (sortChoice != sort) {
                    sort = sortChoice;
                    saveSettings();
                    filter();
                }
            }
            return;
        }
        if (debridPicker) {
            if (a == BACK) {
                debridPicker = false;
                return;
            }
            if (a == UP) debridChoice = std::max(0, debridChoice - 1);
            if (a == DOWN) debridChoice = std::min(kDebridCount - 1, debridChoice + 1);
            if (a == CONFIRM) {
                debridPicker = false;
                if (debridChoice != debrid) {
                    debrid = debridChoice;
                    saveSettings();
                }
                if (debrid > 0) {
                    settingsSelected = SETTING_DEBRID_KEY;
                    debridKeyRequest = debridKey().empty(); // a new service: its key next
                }
            }
            return;
        }
        if (torrentSettings) {
            if (a == BACK || a == SETTINGS) {
                torrentSettings = false;
                return;
            }
            if (a == UP) torrentSelected = std::max(0, torrentSelected - 1);
            if (a == DOWN) torrentSelected = std::min(TORRENT_COUNT - 1, torrentSelected + 1);
            if (a == CONFIRM || ((a == LEFT || a == RIGHT) && torrentNumeric(torrentSelected))) {
                if (a == CONFIRM) {
                    torrent.next(torrentSelected);
                } else {
                    torrent.step(torrentSelected, a == RIGHT ? 1 : -1);
                }
                if (!saveTorrentSettings(data, torrent)) {
                    notice = "Could not save the torrent settings. Check storage permissions.";
                }
            }
            return;
        }
        if (downloadPolicyPicker) {
            if (a == BACK) downloadPolicyPicker = false;
            if (a == UP) downloadPolicyChoice = std::max(int(DOWNLOAD_DIRECT), downloadPolicyChoice - 1);
            if (a == DOWN) downloadPolicyChoice = std::min(int(DOWNLOAD_ASK), downloadPolicyChoice + 1);
            if (a == CONFIRM) {
                downloadPolicy = downloadPolicyChoice;
                downloadPolicyPicker = false;
                saveSettings();
            }
            return;
        }
        if (settings) {
            if (a == BACK || a == SETTINGS) {
                settings = false;
                return;
            }
            if (a == UP) settingsSelected = std::max(0, settingsSelected - 1);
            if (a == DOWN) settingsSelected = std::min(SETTING_COUNT - 1, settingsSelected + 1);
            if (a == CONFIRM) {
                switch (settingsSelected) {
                case SETTING_SOURCE:
                    sourceFilterPicker = true;
                    sourceChoice = sourceFilter;
                    break;
                case SETTING_SORT:
                    sortPicker = true;
                    sortChoice = sort;
                    break;
                case SETTING_LOCATION:
                    browseDownloadFolder("/");
                    downloadLocationPicker = true;
                    break;
                case SETTING_DOWNLOAD_METHOD:
                    downloadPolicyPicker = true;
                    downloadPolicyChoice = downloadPolicy;
                    break;
                case SETTING_DEBRID:
                    debridPicker = true;
                    debridChoice = debrid;
                    break;
                case SETTING_DEBRID_KEY:
                    if (debrid > 0) {
                        debridKeyRequest = true;
                    } else {
                        debridPicker = true; // a service first
                        debridChoice = 1;
                    }
                    break;
                case SETTING_TORRENT:
                    torrentSettings = true;
                    torrentSelected = 0;
                    break;
                case SETTING_ARTWORK:
                    officialArt = !officialArt;
                    artworkChanged = true;
                    saveSettings();
                    break;
                case SETTING_REFRESH:
                    refreshRequest = true;
                    break;
                case SETTING_UPDATE:
                    if (updateSaved && !updateAvailable) {
                        updateInstallDialog = true;
                        updateInstallChoice = 0;
                    } else {
                        updateRequest = true;
                    }
                    break;
                default:
                    break;
                }
            }
            return;
        }
        if (installPicker) {
            if (confirmInstallTask >= 0) {
                if (!canRestartInstallation() || packages[installSelected].taskId != confirmInstallTask || a == BACK) {
                    confirmInstallTask = -1;
                } else if (a == CONFIRM) {
                    confirmInstallTask = -1;
                    installAsNew = installSubmitRequest = true;
                }
                return;
            }
            if (a == BACK) {
                updateStopDeadline = 0;
                startAfterWorkerUpdate = false;
                installPicker = false;
                return;
            }
            if (updateStopDeadline) return;
            if (!packages.empty()) {
                if (a == UP) installSelected = std::max(0, installSelected - 1);
                if (a == DOWN) installSelected = std::min(int(packages.size()) - 1, installSelected + 1);
                if (a == SEARCH && canRestartInstallation()) confirmInstallTask = packages[installSelected].taskId;
                if (a == CONFIRM && !installLoading) {
                    installAsNew = false;
                    installSubmitRequest = true;
                }
            }
            return;
        }
        if (downloadMethodPrompt) {
            if (a == BACK) {
                downloadMethodPrompt = false;
                if (!methodForJob && sources.size() == 1) sourcePicker = false;
            }
            if (a == UP) downloadMethodChoice = 0;
            if (a == DOWN) downloadMethodChoice = 1;
            if (a == CONFIRM) {
                downloadMethodPrompt = false;
                if (methodForJob && (downloadMethodChoice == 0 || debridConfigured())) {
                    requestMethod(downloadMethodChoice == 0 ? 0 : debrid);
                } else if (downloadMethodChoice == 0 || debridConfigured()) {
                    enqueueProvider = downloadMethodChoice == 0 ? 0 : debrid;
                    enqueueRequest = true;
                } else {
                    sourcePicker = false;
                    settings = true;
                    settingsSelected = debrid > 0 ? SETTING_DEBRID_KEY : SETTING_DEBRID;
                }
            }
            return;
        }
        if (sourcePicker) {
            if (a == BACK) {
                sourcePicker = false;
                return;
            }
            if (!sources.empty()) {
                if (a == UP) sourceSelected = std::max(0, sourceSelected - 1);
                if (a == DOWN) sourceSelected = std::min(int(sources.size()) - 1, sourceSelected + 1);
                if (a == CONFIRM) chooseDownloadMethod();
            }
            return;
        }
        if (tab == TAB_DOWNLOADS) {
            if (a == MANAGE) { workerMenu = true; menuChoice = 0; return; }
            if (a == SETTINGS) { torrentSettings = true; torrentSelected = 0; return; } // OPTIONS: the torrent client
            if (!canEditQueue() && (a == FAVORITE || a == SEARCH || a == JOB_OPTIONS)) return;
            const DownloadRow* job = jobs.empty() ? nullptr : &jobs[std::min(jobSelected, int(jobs.size()) - 1)];
            if (a == JOB_OPTIONS) {
                if (!job) return;
                const int method = canChangeMethod(*job) ? downloadMethod(*job) : 0;
                knownMethods[job->id] = {job->state, method};
                downloadOptions = optionsFor(*job, method);
                downloadMenu = !downloadOptions.empty();
                optionsJob = job->id;
                menuChoice = 0;
                return;
            }
            if (a == SEARCH) { // Triangle installs the packages of a finished download
                if (!job || job->state != DownloadState::Complete) {
                    return;
                }
                installJob = job->id;
                installPath = validDownloadDir(data, installJob, job->outputDir) ? job->outputDir
                                                                                  : defaultDownloadDir(data, installJob);
                installSelected = 0;
                packages.clear();
                installPicker = installLoading = installScanRequest = true;
                installError.clear();
                return;
            }
            if (a == FAVORITE) { // Square cancels the download and deletes its files
                if (!job) {
                    return;
                }
                cancelJob = job->id;
                removeMenu = true;
                menuChoice = 2;
                return;
            }
            if (a == BACK) {
                tab = TAB_ALL;
                filter();
                return;
            }
            if (a == TAB_PREV || a == TAB_NEXT) {
                tab = a == TAB_NEXT ? TAB_ALL : TAB_RECENT;
                filter();
                return;
            }
            if (a == UP) jobSelected = std::max(0, jobSelected - 1);
            if (a == DOWN) jobSelected = std::min(std::max(0, int(jobs.size()) - 1), jobSelected + 1);
            return;
        }
        if (a == SETTINGS) {
            if (!detail && !keyboard) {
                settings = true;
                settingsSelected = 0;
            }
            return;
        }
        if (a == FAVORITE && !keyboard) {
            favorite();
            return;
        }
        if (a == BACK) {
            if (keyboard) {
                keyboard = false;
            } else if (detail) {
                detail = false;
            } else {
                query.clear();
                tab = TAB_ALL;
                filter();
            }
            return;
        }
        if (keyboard) { // on-screen fallback when the system keyboard is unavailable
            if (a == LEFT) key = (key + 39) % 40;
            if (a == RIGHT) key = (key + 1) % 40;
            if (a == UP) key = (key + 30) % 40;
            if (a == DOWN) key = (key + 10) % 40;
            if (a == CONFIRM) {
                const std::string keys = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 <OK";
                if (key < 36 && searchDraft.size() < 64) searchDraft += keys[key];
                if (key == 36 && searchDraft.size() < 64) searchDraft += ' ';
                if (key == 37 && !searchDraft.empty()) searchDraft.pop_back();
                if (key == 38) searchDraft.clear();
                if (key == 39) { keyboard = false; query = searchDraft; selected = 0; filter(); }
            }
            return;
        }
        if (a == SEARCH) {
            searchDraft = query;
            keyboard = true;
            detail = false;
            key = 0;
            return;
        }
        if (detail) {
            const std::vector<int>* group = currentGroup();
            const bool several = group && group->size() > 1;
            const bool downloadReady = canDownloadVersion();
            if (detailFocus == DetailFocus::Version && !several) detailFocus = DetailFocus::Download;
            if ((detailFocus == DetailFocus::Download && !downloadReady) ||
                (detailFocus == DetailFocus::Media && mediaCount() == 0))
                detailFocus = downloadReady ? DetailFocus::Download : DetailFocus::Version;
            if (a == UP && detailFocus != DetailFocus::Version) {
                detailFocus = (detailFocus == DetailFocus::Download && several) || !downloadReady ?
                    DetailFocus::Version : DetailFocus::Download;
            }
            if (a == DOWN) {
                if (detailFocus == DetailFocus::Version && downloadReady) detailFocus = DetailFocus::Download;
                else if (mediaCount() > 0) detailFocus = DetailFocus::Media;
            }
            if (a == LEFT && detailFocus == DetailFocus::Media) mediaSelected = std::max(0, mediaSelected - 1);
            if (a == RIGHT && detailFocus == DetailFocus::Media) mediaSelected = std::min(mediaCount() - 1, mediaSelected + 1);
            if (a == MANAGE && current() && mediaGame == current()->id && !trailerURL.empty()) trailerOpen = true;
            if (a == CONFIRM) {
                switch (detailFocus) {
                    case DetailFocus::Version:
                        versionChoice = variantSelected;
                        versionPicker = true;
                        break;
                    case DetailFocus::Download:
                        beginDownload();
                        break;
                    case DetailFocus::Media:
                        if (mediaSelected < screenshotCount) screenshotOpen = true;
                        else if (!trailerURL.empty()) trailerOpen = true;
                        break;
                }
            }
            return;
        }
        if (a == TAB_PREV || a == TAB_NEXT) {
            tab = (tab + (a == TAB_NEXT ? 1 : 3)) % 4;
            selected = 0;
            filter();
            return;
        }
        if (a == SORT) {
            sort = (sort + 1) % 4;
            saveSettings();
            filter();
            return;
        }
        const int count = static_cast<int>(visible.size());
        if (!count) {
            return;
        }
        if (a == LEFT) selected = std::max(0, selected - 1);
        if (a == RIGHT) selected = std::min(count - 1, selected + 1);
        if (a == UP) selected = std::max(0, selected - kGridColumns);
        if (a == DOWN) selected = std::min(count - 1, selected + kGridColumns);
        if (a == PAGE_PREV && selected >= kGridPage) selected -= kGridPage;
        if (a == PAGE_NEXT && selected / kGridPage < (count - 1) / kGridPage) selected = std::min(count - 1, selected + kGridPage);
        if (a == CONFIRM) {
            detail = true;
            variantSelected = 0;
            versionConfirmed = false;
            const auto* group = currentGroup();
            detailFocus = group && group->size() > 1 ? DetailFocus::Version : DetailFocus::Download;
            if (const auto* game = current()) setGameMedia(game->id, 0, "");
        }
    }
};

} // namespace ns
