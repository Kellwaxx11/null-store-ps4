#pragma once
#include "sources.h"

#include <algorithm>
#include <map>
#include <set>
#include "title_names.h"
#include <string>
#include <vector>

#include "download_model.h"
#include "download_paths.h"
#include "installer.h"
#include "archive_extractor.h"
#include "game_details.h"
#ifdef _WIN32
#include <filesystem>
#else
#include <dirent.h>
#endif
#include "ui/GameText.h"
#include "sony_art.h"
#include "ui/I18n.h"
#include "qr.h"
#include "torrent_settings.h"
#include "../debrid_keys.h"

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
    GROUPING, // R3: group or separate the listings of a game, on the grid and in the source picker
    PAGE_PREV,
    PAGE_NEXT,
    MANAGE,
    SETTINGS  // OPTIONS on the catalogue
};

enum class WorkerAction { Start, Pause, Exit, Install, Replace, Reinstall, Uninstall, Test };
enum class DetailFocus { Version, Download, Media };

inline const char* workerActionLabel(WorkerAction action) {
    switch (action) {
        case WorkerAction::Start: return "Start worker";
        case WorkerAction::Pause: return "Pause worker";
        case WorkerAction::Exit: return "Stop worker and exit";
        case WorkerAction::Install:
        case WorkerAction::Replace: return "Install included worker";
        case WorkerAction::Reinstall: return "Reinstall worker";
        case WorkerAction::Uninstall: return "Uninstall worker";
        case WorkerAction::Test: return "Test torrent connection";
    }
    return "";
}

// The rows of Settings, top to bottom.
enum SettingsRow {
    SETTING_SOURCE,
    SETTING_SORT,
    SETTING_LOCATION,
    SETTING_DEBRID,
    SETTING_DEBRID_KEY,
    SETTING_TORRENT,
    SETTING_ARTWORK,
    SETTING_REFRESH,
    SETTING_UPDATE,
    SETTING_NAMES,
    SETTING_LANGUAGE,
    SETTING_COUNT
};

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
enum Tab { TAB_ALL = 0, TAB_FAVORITES = 1, TAB_DOWNLOADS = 2 };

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
    TitleNames titleNames; // assets/ps4-names.tsv: one ID per game, and a name to its ID
    int selected = 0, tab = 0, sort = 0, key = 0;
    bool detail = false, keyboard = false, dirty = true;
    int sourceFilter = 0;                // the one source shown, 0 for all (kept for refresh and the label)
    std::set<std::string> sourceIds;     // multi-select: the source ids ticked in the picker; empty for all
    bool sourceEnabled(const std::string& id) const { return sourceIds.empty() || sourceIds.count(id) != 0; }

    // Settings (OPTIONS on the catalogue) -------------------------------------------
    bool settings = false;
    int settingsSelected = 0;
    // 0: the console's language; otherwise a Language value plus one.
    int language = 0;
    Language consoleLanguage = Language::English;
    void applyLanguage()
    {
        setLanguage(language > 0 ? static_cast<Language>(language - 1) : consoleLanguage);
    }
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
    void toggleGrouping()
    {
        separateListings = !separateListings;
        writeFile(data + "/catalog-display.txt", separateListings ? "separate" : "grouped");
        filter();
    }
    bool confirmWorkerRemoval = false, uninstallWorker = false, workerRemovalBusy = false;
    bool workerMenu = false, removeMenu = false, removeFiles = false;
    bool startWorker = false, pauseWorker = false, exitWorker = false, probeTorrent = false;
    // Circle on the main screen: the exit menu, and the requests it makes of the application.
    bool exitMenu = false, exitRequest = false, quitRequest = false, stopAndQuitRequest = false;
    bool workerRunning = false, workerStarting = false, reinstallWorker = false;
    WorkerAction confirmedWorkerAction = WorkerAction::Uninstall;
    WorkerInstallState workerInstall = WorkerInstallState::Unchecked;
    std::vector<WorkerAction> workerActions{WorkerAction::Test};

    void updateWorkerOptions(WorkerInstallState installed, bool running) {
        workerInstall = installed;
        workerRunning = running;
        const bool hadOptions = workerActions.size() > 1;
        const int previous = std::clamp(menuChoice, 0, static_cast<int>(workerActions.size()) - 1);
        const WorkerAction selectedAction = workerActions[previous];
        workerActions.clear();
        if (!workerRemovalBusy) {
            // Start is offered while the worker runs too: it resumes a paused worker and changes nothing otherwise.
            if (running) {
                workerActions.push_back(WorkerAction::Pause);
                if (installed != WorkerInstallState::Different) workerActions.push_back(WorkerAction::Start);
                workerActions.push_back(WorkerAction::Exit);
            }
            if (installed == WorkerInstallState::Current) {
                if (!running) workerActions.push_back(WorkerAction::Start);
                workerActions.push_back(WorkerAction::Reinstall);
                workerActions.push_back(WorkerAction::Uninstall);
            } else if (installed == WorkerInstallState::Installed || installed == WorkerInstallState::Different) {
                // Installed but not verified after a restart: the store still offers Start, as for a Current worker.
                if (!running && installed == WorkerInstallState::Installed) workerActions.push_back(WorkerAction::Start);
                workerActions.push_back(WorkerAction::Replace);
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

    void openWorkerInstaller() {
        installJob = installSelected = 0;
        installPath.clear();
        packages.clear();
        installError.clear();
        installPicker = installLoading = installScanRequest = true;
    }
    int menuChoice = 0;
    int sourceChoice = 0, sortChoice = 0;
    static constexpr int kChooserRows = 6; // rows shown in the archive chooser
    int debrid = 0, debridChoice = 0;        // the Debrid service (0: none)
    std::map<int, std::string> debridKeys;   // API key per service, in <data>/debrid-keys.txt
    bool debridPicker = false;
    TorrentSettings torrent;                 // the torrent client, in <data>/torrent.txt
    bool torrentSettings = false;            // its screen, opened from Settings
    int torrentSelected = 0;
    int torrentPage = 0;                     // 0: torrent engine, 1: direct downloads
    bool debridKeyRequest = false;           // the console's keyboard asks for the key
    bool noticeStays = false;                // the notice stays until it is cleared
    bool officialArt = true; // game tiles from orbispatches.com when it has the title
    bool refreshRequest = false, artworkChanged = false;

    // Starting a download ----------------------------------------------------------
    std::vector<TorrentLink> sources;
    int sourceSelected = 0;
    bool sourcePicker = false, sourceLoading = false, downloadRequest = false, enqueueRequest = false;
    Game downloadGame;
    std::string sourceError;

    // Download queue ---------------------------------------------------------------
    std::vector<DownloadRow> jobs;
    int jobSelected = 0;
    std::set<int> deletingJobs; // cancelled: hidden while their files are deleted
    bool cancelRequest = false;
    int cancelJob = 0;
    bool archivePauseRequest = false, archiveCancelRequest = false;
    int archiveRequestJob = 0;
    std::map<int, ArchiveProgress> archiveProgress;
    std::string serviceStatus = "Connecting to background service...";

    // Download location -----------------------------------------------------------
    bool downloadLocationPicker = false, downloadLocationRequest = false;
    int downloadLocationSelected = 0;
    std::string downloadBase, requestedDownloadBase;

    // Installing downloaded packages ------------------------------------------------
    // Self-update: the Settings row asks, the application answers (src/app/UpdateCheck.cpp).
    bool updateRequest = false, updateAvailable = false;
    // After a package is saved, Install update opens a dialog: close the store, open Settings once, or cancel.
    bool updateSaved = false;
    std::string updateSavedPath;
    bool updateInstallDialog = false, updateSettingsRequest = false, updateSettingsTried = false;
    int updateInstallChoice = 0;
    // What the one Settings launch left to say: nothing, refused (raw code in updateSettingsCode),
    // no foreground user (no call made), or pressed again (the call is never repeated).
    enum class SettingsNote { None, Refused, Blocked, Repeat };
    SettingsNote updateSettingsNote = SettingsNote::None;
    std::string updateSettingsCode;
    // Names list: the Settings row asks, the application downloads it (src/app/NamesUpdate.cpp).
    bool namesRequest = false;
    std::string namesStatus = "Bundled list";
    std::string updateStatus;
    bool installPicker = false, installLoading = false, installScanRequest = false, installSubmitRequest = false;
    // Archive chooser (R1 on the install picker): the files of the folder's archives,
    // listed before extraction, ticked to extract. Application runs the listing and extraction.
    struct ArchiveChoice {
        std::string archive, path;
        uint64_t bytes = 0;
        bool on = true;
    };
    bool archiveChooser = false, archiveChooserLoading = false;
    bool archiveListRequest = false, archiveChooseRequest = false;
    int archiveChooserJob = 0, archiveChooserCursor = 0, archiveChooserTop = 0;
    std::vector<ArchiveChoice> archiveChoices;
    std::string archiveChooserError;
    bool installAllRequest=false,installContinueRequest=false,installCancelRemainingRequest=false;
    int installJob = 0, installSelected = 0;
    std::string installPath, installError;
    std::vector<InstallPackage> packages;
    std::vector<ArchiveFile> archiveFiles;
    InstallBatchProgress installBatch;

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
        namesStatus = loadNamesList() ? "Updated list" : "Bundled list";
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

    // The names list: the copy downloaded into the data folder when it loads, else the bundled one.
    // True when the downloaded copy is in use.
    bool loadNamesList()
    {
        titleNames.load(data + "/ps4-names.tsv");
        if (titleNames.loaded) return true;
        titleNames.load(base + "/ps4-names.tsv");
        return false;
    }

    // Called after a new names list is saved: regroup the cards with it.
    void reloadTitleNames()
    {
        namesStatus = loadNamesList() ? "Updated list" : "Bundled list";
        if (shareTitleIds()) filter();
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
            // A release name may hold the title ID ("God.of.War.III.Remastered-CUSA01623")
            // and its game name with the release words and the edition cut off.
            const auto queries = ns::sony::searchQueries(texts[i].title);
            names[i] = titleKey(queries.empty() ? texts[i].title : queries.back());
            if (texts[i].titleId.empty()) {
                const auto learnt = titleIds.find(games[i].id);
                if (learnt != titleIds.end()) texts[i].titleId = learnt->second;
            }
            if (texts[i].titleId.empty()) texts[i].titleId = ns::sony::releaseTitleId(texts[i].title);
            // One ID per game: another region's ID maps to the game's canonical ID, and a card
            // with no ID takes the ID of the game its name names.
            texts[i].titleId = texts[i].titleId.empty() ? titleNames.idForName(queries.empty() ? texts[i].title : queries.back())
                                                        : titleNames.canonicalId(texts[i].titleId);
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
        const auto table = sourceSnapshot();
        consoleLanguage = currentLanguage(); // set from the console before the settings are read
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
                if (name == "source-ids") {
                    sourceIds.clear();
                    std::string list = line.substr(equals + 1);
                    size_t start = 0;
                    while (start <= list.size()) {
                        const size_t comma = list.find(',', start);
                        const std::string id = list.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                        if (!id.empty() && table->indexForId(id)) sourceIds.insert(id);
                        if (comma == std::string::npos) break;
                        start = comma + 1;
                    }
                }
                if (name == "sort") sort = std::max(0, std::min(3, value));
                if (name == "official-art") officialArt = value != 0;
                if (name == "debrid") debrid = std::max(0, std::min(kDebridCount - 1, value));
                if (name == "language") language = std::max(0, std::min(static_cast<int>(Language::Count), value));
            }
            at = end + 1;
        }
        applyLanguage();
        debridKeys = parseDebridKeys(readFile(data + "/debrid-keys.txt"));
    }

    const std::string& debridKey() const
    {
        static const std::string none;
        const auto found = debridKeys.find(debrid);
        return found == debridKeys.end() ? none : found->second;
    }

    // The key typed for the chosen service on the console.
    void setDebridKey(std::string key)
    {
        if (debrid <= 0) {
            return;
        }
        setDebridKeyFor(debrid, std::move(key));
    }

    // Stores the key for any service and saves the file. The phone setup page hands
    // its keys to the UI thread, which calls this, so the file keeps one writer.
    void setDebridKeyFor(int service, std::string key)
    {
        if (service <= 0 || service >= kDebridCount) {
            return;
        }
        key = trimDebridKey(std::move(key));
        if (key.empty()) {
            debridKeys.erase(service);
        } else {
            debridKeys[service] = key;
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
        std::string ids;
        for (const auto& id : sourceIds) ids += (ids.empty() ? "" : ",") + id;
        const std::string text = "source-id=" + (source ? source->id : std::string()) + "\nsource-ids=" + ids + "\nsort=" + std::to_string(sort) +
                                 "\nofficial-art=" + (officialArt ? "1" : "0") + "\ndebrid=" + std::to_string(debrid) +
                                 "\nlanguage=" + std::to_string(language) + "\n";
        if (!writeFile(data + "/settings.txt", text)) {
            notice = "Could not save settings. Check storage permissions.";
        }
    }

    // Any dialog is open: the controller talks to it, not to the screen below.
    bool dialogOpen() const
    {
        return workerStarting || exitMenu || updateInstallDialog || confirmWorkerRemoval || removeMenu || workerMenu || settings || torrentSettings || archiveChooser || sourceFilterPicker || sortPicker || debridPicker || downloadLocationPicker || installPicker || trailerOpen || screenshotOpen || versionPicker ||
               sourcePicker || keyboard;
    }

    // Leaves out the jobs whose files are being deleted, unless deleting them
    // failed. Call after every new snapshot of the queue.
    void hideDeletedJobs()
    {
        for (auto it = deletingJobs.begin(); it != deletingJobs.end();) {
            const int id = *it;
            const bool listed =
                std::any_of(jobs.begin(), jobs.end(), [id](const DownloadRow& job) { return job.id == id; });
            it = listed ? std::next(it) : deletingJobs.erase(it);
        }
        jobs.erase(std::remove_if(jobs.begin(), jobs.end(),
                                  [this](const DownloadRow& job) {
                                      return deletingJobs.count(job.id) && job.error.find("delete") == std::string::npos;
                                  }),
                   jobs.end());
        clampSelections();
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
            if (sourceFilter && sourceFilter != source)
                continue;
            if (!sourceIds.empty() && !sourceFilter && (source <= 0 || !sourceEnabled(table->at(source) ? table->at(source)->id : std::string())))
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

    // Keeps the list cursors inside lists that shrank since the last frame.
    void clampSelections()
    {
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

        if (updateInstallDialog) {
            if (a == UP) updateInstallChoice = std::max(0, updateInstallChoice - 1);
            if (a == DOWN) updateInstallChoice = std::min(2, updateInstallChoice + 1);
            if (a == BACK) { updateInstallDialog = false; return; }
            if (a == CONFIRM) {
                if (updateInstallChoice == 0) {
                    updateInstallDialog = false;
                    quitRequest = true; // a clean close, as Exit NULL_store does
                } else if (updateInstallChoice == 1) {
                    if (updateSettingsTried)
                        updateSettingsNote = SettingsNote::Repeat;
                    else
                        updateSettingsRequest = true; // Application makes the single launch call
                } else {
                    updateInstallDialog = false;
                }
            }
            return;
        }
        if (exitMenu) {
            if (a == UP) menuChoice = std::max(0, menuChoice - 1);
            if (a == DOWN) menuChoice = std::min(2, menuChoice + 1);
            if (a == BACK) { exitMenu = false; return; }
            if (a == CONFIRM) {
                exitMenu = false;
                if (menuChoice == 0) quitRequest = true;
                else if (menuChoice == 1) stopAndQuitRequest = true;
            }
            return;
        }
        // The dialogs of Settings: closing one goes back to Settings.
        if (confirmWorkerRemoval) {
            if (a == UP || a == DOWN) menuChoice = 1 - menuChoice;
            if (a == BACK || a == CONFIRM) {
                uninstallWorker = a == CONFIRM && menuChoice == 1;
                reinstallWorker = uninstallWorker && confirmedWorkerAction != WorkerAction::Uninstall;
                confirmWorkerRemoval = false;
                workerMenu = !uninstallWorker;
                const auto found = std::find(workerActions.begin(), workerActions.end(), confirmedWorkerAction);
                menuChoice = found == workerActions.end() ? 0 : static_cast<int>(found - workerActions.begin());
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
                    cancelRequest = true;
                    removeFiles = menuChoice == 1;
                    deletingJobs.insert(cancelJob);
                    hideDeletedJobs();
                } else if (workerMenu) {
                    switch (workerActions[menuChoice]) {
                        case WorkerAction::Start: startWorker = true; break;
                        case WorkerAction::Pause: pauseWorker = true; break;
                        case WorkerAction::Exit: exitWorker = true; break;
                        case WorkerAction::Install: openWorkerInstaller(); break;
                        case WorkerAction::Test: probeTorrent = true; break;
                        case WorkerAction::Replace:
                        case WorkerAction::Reinstall:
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
                toggleGrouping();
                return;
            }
            if (a == BACK) {
                sourceFilterPicker = false;
                return;
            }
            if (a == UP) sourceChoice = std::max(0, sourceChoice - 1);
            if (a == DOWN) sourceChoice = std::min(int(sourceSnapshot()->items.size()), sourceChoice + 1);
            if (a == CONFIRM) {
                // Row 0 clears the ticks (all sources); any other row ticks or unticks that source.
                const auto table = sourceSnapshot();
                if (sourceChoice == 0) {
                    sourceIds.clear();
                } else if (const auto* source = table->at(sourceChoice)) {
                    if (sourceIds.count(source->id)) sourceIds.erase(source->id);
                    else sourceIds.insert(source->id);
                }
                sourceFilter = sourceIds.size() == 1 ? table->indexForId(*sourceIds.begin()) : 0;
                selected = 0;
                saveSettings();
                filter();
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
            if (a == TAB_PREV || a == TAB_NEXT) {
                torrentPage = a == TAB_NEXT ? 1 : 0;
                torrentSelected = torrentPage == 0 ? std::min(torrentSelected, int(TORRENT_NO_PEERS)) :
                                                      std::max(int(TORRENT_DIRECT_STREAMS), torrentSelected);
                return;
            }
            if (a == BACK || a == SETTINGS) {
                torrentSettings = false;
                return;
            }
            const int first = torrentPage == 0 ? TORRENT_ACTIVE : TORRENT_DIRECT_STREAMS;
            const int last = torrentPage == 0 ? TORRENT_NO_PEERS : TORRENT_COUNT - 1;
            if (a == UP) torrentSelected = std::max(first, torrentSelected - 1);
            if (a == DOWN) torrentSelected = std::min(last, torrentSelected + 1);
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
                    torrentPage = 0;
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
                        updateSettingsNote = SettingsNote::None;
                    } else {
                        updateRequest = true;
                    }
                    break;
                case SETTING_NAMES:
                    namesRequest = true;
                    break;
                case SETTING_LANGUAGE:
                    language = (language + 1) % (static_cast<int>(Language::Count) + 1);
                    applyLanguage();
                    saveSettings();
                    break;
                default:
                    break;
                }
            }
            return;
        }
        if (archiveChooser) {
            if (a == BACK) {
                archiveChooser = false;
                archiveChoices.clear();
                return;
            }
            if (archiveChooserLoading) return;
            const int count = int(archiveChoices.size());
            if (a == UP && count) archiveChooserCursor = std::max(0, archiveChooserCursor - 1);
            if (a == DOWN && count) archiveChooserCursor = std::min(count - 1, archiveChooserCursor + 1);
            if (a == CONFIRM && count) archiveChoices[archiveChooserCursor].on = !archiveChoices[archiveChooserCursor].on;
            if (a == FAVORITE) { // all on, or all off when all are on
                bool anyOff = false;
                for (const auto& choice : archiveChoices) anyOff = anyOff || !choice.on;
                for (auto& choice : archiveChoices) choice.on = anyOff;
            }
            // Keep the cursor row in the window of kChooserRows rows.
            if (archiveChooserCursor < archiveChooserTop) archiveChooserTop = archiveChooserCursor;
            if (archiveChooserCursor >= archiveChooserTop + kChooserRows) archiveChooserTop = archiveChooserCursor - kChooserRows + 1;
            if (a == SEARCH && count) { // Triangle extracts the ticked files
                bool any = false;
                for (const auto& choice : archiveChoices) any = any || choice.on;
                if (!any) {
                    archiveChooserError = "Tick at least one file.";
                } else {
                    archiveChooser = false;
                    archiveChooseRequest = true;
                }
            }
            return;
        }
        if (installPicker) {
            if (a == BACK) {
                installPicker = false;
                return;
            }
            if (a == TAB_NEXT && installJob > 0 && !installLoading && !installBatch.active && !installBatch.paused) {
                // List the archives first; the chooser extracts only what is ticked.
                archiveChooser = true;
                archiveChooserLoading = true;
                archiveListRequest = true;
                archiveChooserJob = installJob;
                archiveChooserCursor = archiveChooserTop = 0;
                archiveChoices.clear();
                archiveChooserError.clear();
                return;
            }
            if (!packages.empty()) {
                if (a == UP) installSelected = std::max(0, installSelected - 1);
                if (a == DOWN) installSelected = std::min(int(packages.size()) - 1, installSelected + 1);
                if (!installLoading&&installBatch.paused&&a==SEARCH)installContinueRequest=true;
                else if (!installLoading&&!installBatch.active&&!installBatch.paused&&installJob>0&&a==SEARCH)installAllRequest=true;
                else if (installBatch.active&&a==FAVORITE)installCancelRemainingRequest=true;
                else if (installBatch.paused&&a==FAVORITE)installCancelRemainingRequest=true;
                else if (a == CONFIRM && !installLoading&&!installBatch.active) installSubmitRequest = true;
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
                if (a == CONFIRM) enqueueRequest = true;
            }
            return;
        }
        if (tab == TAB_DOWNLOADS) {
            if (a == MANAGE) { workerMenu = true; menuChoice = 0; return; }
            if (a == SETTINGS) { torrentSettings = true; torrentPage = 0; torrentSelected = 0; return; } // OPTIONS: advanced settings
            const DownloadRow* job = jobs.empty() ? nullptr : &jobs[std::min(jobSelected, int(jobs.size()) - 1)];
            const auto archive = job ? archiveProgress.find(job->id) : archiveProgress.end();
            const bool extracting = archive != archiveProgress.end() &&
                                    (archive->second.state == ArchiveState::Queued ||
                                     archive->second.state == ArchiveState::Extracting ||
                                     archive->second.state == ArchiveState::Paused);
            if (extracting && a == CONFIRM) {
                archiveRequestJob = job->id;
                archivePauseRequest = true;
                return;
            }
            if (extracting && a == FAVORITE) {
                archiveRequestJob = job->id;
                archiveCancelRequest = true;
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
                archiveFiles.clear();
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
                tab = (tab + (a == TAB_NEXT ? 1 : 2)) % 3;
                selected = 0;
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
            } else if (!query.empty() || tab != TAB_ALL) {
                query.clear();
                tab = TAB_ALL;
                filter();
            } else {
                exitRequest = true; // main screen: the application opens the exit menu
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
            tab = (tab + (a == TAB_NEXT ? 1 : 2)) % 3;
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
        if (a == GROUPING) {
            toggleGrouping();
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
