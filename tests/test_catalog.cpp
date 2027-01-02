#include "../src/ui/StoreState.h"
#include "../src/firmware_version.h"
#include "test_source_setup.h"
using namespace ns;
#include <cassert>
#include <iostream>
#include <sys/stat.h>
int main(){
    {
        assert(isFirmware1402(0,"14.02") && isFirmware1402(0,"14.020.000"));
        assert(isFirmware1402(0," 14.020.001 "));
        assert(!isFirmware1402(-1,"14.020.000") && !isFirmware1402(1,"14.02"));
        assert(!isFirmware1402(0,"") && !isFirmware1402(0,"unknown"));
        assert(!isFirmware1402(0,"13.00") && !isFirmware1402(0,"14.00") && !isFirmware1402(0,"14.03"));
        assert(!isFirmware1402(0,"14.021.000") && !isFirmware1402(0,"14.020.X00"));
        assert(!isFirmware1402(0,"14.02beta") && !isFirmware1402(0,"114.020.000"));
        const char unterminated[] = {'1','4','.','0','2'};
        assert(!isFirmware1402(0,unterminated));
    }
    {
        replaceSources(builtInSources());
        char dir[] = "/tmp/null-store-catalog-XXXXXX";
        assert(mkdtemp(dir));
        auto bundled = loadCatalog(readFile("assets/catalog.tsv"));
        assert(bundled.size() > 24);
        std::vector<Game> first(bundled.begin(), bundled.begin() + 15);
        assert(saveProviderCache(dir, sourceForURL(first.front().url), first));
        StoreState offline("assets", dir);
        assert(offline.games.size() == bundled.size());
        int pairs = 0, triples = 0;
        for (const auto& group : offline.groups) {
            if (group.size() == 2) ++pairs;
            if (group.size() == 3) ++triples;
        }
        assert(pairs && triples);
        std::cout << bundled.size() << " offline listings, " << offline.groups.size() << " tiles, "
                  << pairs << " two-listing tiles, " << triples << " three-listing tiles.\n";
        offline.action(PAGE_NEXT);
        assert(offline.selected == StoreState::kGridPage);
        offline.selected = int(offline.visible.size()) - 1;
        offline.action(PAGE_NEXT);
        assert(offline.selected == int(offline.visible.size()) - 1);
        const auto cache = providerCachePath(dir, sourceForURL(first.front().url));
        unlink((cache + ".time").c_str());
        unlink(cache.c_str());
        rmdir(dir);
    }
    replaceSources({});
    registerTestSource("one", "https://one.example.org");
    registerTestSource("two", "https://two.example.org");
    std::vector<Game> games;
    for (int i = 1; i <= 2 * StoreState::kGridPage + 4; ++i) {
        Game game;
        game.title = "Game " + std::to_string(i / 2);
        game.url = sourceOrigin(1 + i % 2) + "/" + std::to_string(i);
        game.id = stableGameId(game.url);
        games.push_back(game);
    }
    {Game g;g.title="[PS4] Dying Light: Definitive Edition (CUSA02010) [1.54]";auto t=describe(g);assert(t.title=="Dying Light: Definitive Edition"&&t.titleId=="CUSA02010"&&t.version=="1.54");g.title="Assassin\xE2\x80\x99s Creed Mirage [1.11] [Repack] (\xD1\x80\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB0\xD1\x8F)";t=describe(g);assert(t.title=="Assassin\xE2\x80\x99s Creed Mirage"&&t.version=="1.11");g.title="Bubsy 4D";assert(describe(g).title=="Bubsy 4D");assert(cleanName("Romancing SaGa 2: Revenge of the Seven - PS4&PS5")=="Romancing SaGa 2: Revenge of the Seven");g.title="Red Dead Redemption (\xD0\x9F\xD0\x9A) ( )";assert(describe(g).title=="Red Dead Redemption");assert(withoutEmptyBrackets("A ( ) B []")=="A B");assert(cleanName("Assassin's Creed\xC2\xAE Mirage")=="Assassin's Creed Mirage");}
    mkdir("build",0777);mkdir("build/test-data",0777); // settings and favorites are written here
    remove("build/test-data/settings.txt");remove("build/test-data/settings.txt.tmp");remove("build/test-data/debrid-keys.txt");
    assert(writeFile("build/test-data/catalog.tsv", serialize(games)));
    StoreState ui("assets","build/test-data");auto all=[&](StoreState&u){size_t n=0;assert(u.visible.size()==u.groups.size());for(size_t g=0;g<u.groups.size();++g){assert(!u.groups[g].empty()&&u.visible[g]==u.groups[g][0]);n+=u.groups[g].size();}return n;};assert(all(ui)==games.size()&&ui.groups.size()<games.size());
    // Entries of one game share a tile, newest version first; the game page chooses one of them.
    assert(StoreState::newerVersion("1.10","1.9")&&!StoreState::newerVersion("1.9","1.10")&&StoreState::newerVersion("1.0","")&&!StoreState::newerVersion("","1.0"));
    {
        StoreState g("assets", "build/test-data");
        g.games = {
            {1, "Dying Light (CUSA02010) [1.20]", "", "", "https://one.example.org/a", ""},
            {2, "Dying Light [1.54]", "", "", "https://two.example.org/a", ""},
            {3, "Bubsy 4D", "", "", "https://one.example.org/b", ""},
        };
        assert(g.shareTitleIds());
        g.selected = 0;
        g.filter();
        assert(g.groups.size() == 2 && g.groups[0].size() == 2 && g.games[g.visible[0]].id == 2);
        g.action(CONFIRM);
        assert(g.detail && g.variantSelected == 0 && !g.canDownloadVersion());
        g.action(CONFIRM);
        g.action(DOWN);
        g.action(CONFIRM);
        assert(g.variantSelected == 1 && g.variant()->id == 1 && g.canDownloadVersion() && !g.downloadRequest);
        g.action(CONFIRM);
        assert(g.downloadGame.id == 1 && g.downloadRequest);
        g.sourcePicker = false;
        g.action(BACK);
        g.favorites.clear();
        g.action(FAVORITE);
        assert(g.favorites.count(2));
        g.favorites.clear();
        g.favorites.insert(1);
        g.action(FAVORITE);
        assert(g.favorites.empty());
    }
    {
        StoreState queue("assets", "build/test-data");
        queue.queueState = DownloadQueueState::Ready;
        queue.games = {{1, "Wrong listing", "", "", "https://one.example.org/game", ""},
                       {2, "[PS4] Game / Episode (CUSA02010) [1.54]", "", "", "https://two.example.org/game", ""}};
        DownloadRow job;
        job.gameId = 1;
        job.page = queue.games.back().url;
        job.title = "Old title / torrent label";
        auto text = describe(queue.downloadListing(job));
        assert(text.title == "Game / Episode" && text.titleId == "CUSA02010");
        job.page.clear();
        job.gameId = 2;
        assert(describe(queue.downloadListing(job)).title == "Game / Episode");
        job.page = "https://two.example.org/removed";
        job.title = "[PS4] Saved title (CUSA12345) [1.08] / Saved title.torrent";
        text = describe(queue.downloadListing(job));
        assert(text.title == "Saved title" && text.titleId == "CUSA12345");
        job.title = "Big Buck Bunny connection test";
        assert(describe(queue.downloadListing(job)).title == job.title);
    }
    {
        StoreState queue("assets", "build/test-data");
        queue.tab = TAB_DOWNLOADS;
        assert(queue.queueState == DownloadQueueState::Loading && !queue.canEditQueue());
        assert(std::string(queue.queueMessage().title) == "Checking the download queue…");
        DownloadRow active, finished;
        active.id = 7;
        active.state = DownloadState::Active;
        finished.id = 8;
        finished.state = DownloadState::Complete;
        for (auto state : {DownloadQueueState::Loading, DownloadQueueState::Saved, DownloadQueueState::Unavailable}) {
            queue.queueState = state;
            queue.jobs.clear();
            assert(!queue.canEditQueue());
            const auto message = queue.queueMessage();
            assert(std::string(message.title) != "Your download queue is empty");
            assert(std::string(message.detail).find("Open a game") == std::string::npos);
            if (state == DownloadQueueState::Saved)
                assert(std::string(message.detail).find("Reconnecting") != std::string::npos);
            queue.jobs = {active, finished};
            assert(std::string(queue.queueMessage().title) == message.title);
            queue.jobSelected = 0;
            queue.action(FAVORITE);
            queue.action(DOWN);
            assert(!queue.removeMenu && queue.selectedJob() == 8);
            queue.action(SEARCH);
            queue.action(FAVORITE);
            assert(!queue.installPicker && !queue.installScanRequest && !queue.removeMenu);
            queue.action(UP);
            assert(queue.selectedJob() == 7);
            queue.action(MANAGE);
            assert(queue.workerMenu);
            queue.action(BACK);

            // Losing control with Delete selected must never remove or hide the job.
            queue.queueState = DownloadQueueState::Ready;
            queue.action(FAVORITE);
            queue.action(UP);
            assert(queue.removeMenu && queue.menuChoice == 1);
            queue.queueState = state;
            queue.action(CONFIRM);
            assert(!queue.removeMenu && !queue.cancelRequest);
            assert(queue.jobs.size() == 2 && queue.jobs.front().id == 7);

            queue.queueState = DownloadQueueState::Ready;
            queue.action(DOWN);
            queue.action(SEARCH);
            assert(queue.installPicker && queue.installJob == 8);
            queue.queueState = state;
            queue.clampSelections();
            assert(!queue.installPicker && !queue.installScanRequest && !queue.installSubmitRequest);
            queue.openWorkerInstaller();
            queue.clampSelections();
            assert(queue.installPicker && queue.installJob == 0);
            queue.action(BACK);
            queue.installScanRequest = false;
        }
        queue.queueState = DownloadQueueState::WorkerUpdate;
        queue.jobs = {active, finished};
        queue.jobSelected = 0;
        assert(queue.canEditQueue() && std::string(queue.queueMessage().detail).find("L3") != std::string::npos);
        queue.action(FAVORITE);
        assert(queue.removeMenu);
        queue.action(BACK);
        queue.action(DOWN);
        queue.action(SEARCH);
        assert(queue.installPicker && queue.installJob == 8);
        queue.action(BACK);
        for (auto state : {DownloadQueueState::Ready, DownloadQueueState::WorkerUpdate}) {
            // Confirmations do not mutate a snapshot while the owner is still
            // processing the request. A second request targets its own ID.
            queue.queueState = state;
            queue.jobs = {active, finished};
            queue.jobSelected = 0;
            queue.action(FAVORITE);
            queue.action(UP);
            queue.action(CONFIRM);
            assert(queue.cancelRequest && queue.cancelJob == 7 && queue.removeFiles);
            assert(queue.jobs.size() == 2 && queue.selectedJob() == 7);
            queue.cancelRequest = false;
            queue.action(DOWN);
            queue.action(FAVORITE);
            queue.action(UP);
            queue.action(CONFIRM);
            assert(queue.cancelRequest && queue.cancelJob == 8 && queue.removeFiles);
            queue.cancelRequest = false;
            assert(queue.jobs.size() == 2 && queue.selectedJob() == 8);

            // A late snapshot can arrive before either request has succeeded.
            queue.jobs = {active, finished};
            queue.clampSelections();
            assert(queue.jobs.size() == 2);
            DownloadRow failed = finished;
            failed.state = DownloadState::Failed;
            failed.error = "Storage unavailable";
            queue.jobs = {failed};
            queue.clampSelections();
            assert(queue.jobs.size() == 1 && queue.selectedJob() == 8 && queue.jobs.front().error == failed.error);
            queue.action(FAVORITE);
            queue.action(UP);
            queue.action(UP);
            queue.action(CONFIRM);
            assert(queue.cancelRequest && queue.cancelJob == 8 && !queue.removeFiles && queue.jobs.size() == 1);
            queue.cancelRequest = false;

            // Keep the dialog tied to its ID when a row above it disappears.
            queue.jobs = {active, finished};
            queue.action(DOWN);
            queue.action(FAVORITE);
            queue.jobs = {finished};
            queue.clampSelections();
            assert(queue.removeMenu && queue.selectedJob() == 8 && queue.jobSelected == 0);
            queue.jobs = {active};
            queue.clampSelections();
            assert(!queue.removeMenu && !queue.cancelRequest && queue.selectedJob() == 7);
        }
        queue.jobs.clear();
        queue.queueState = DownloadQueueState::Ready;
        assert(queue.canEditQueue() && std::string(queue.queueMessage().title) == "Your download queue is empty");
    }
    {
        StoreState ambiguous("assets","build/test-data");
        ambiguous.games = {
            {100, "Remake (CUSA12345)", "2010", "", "", ""},
            {101, "Remake (CUSA67890)", "2025", "", "", ""},
            {102, "Remake", "", "", "", ""}
        };
        ambiguous.shareTitleIds();
        ambiguous.filter();
        assert(ambiguous.groups.size()==3 && !ambiguous.displayTitleIds.count(102));
    }
    // OPTIONS opens Settings; a source chosen there filters the catalogue and is kept.
    ui.action(SETTINGS);assert(ui.settings);ui.action(CONFIRM);assert(ui.sourceFilterPicker);ui.sourceChoice=2;ui.action(CONFIRM);assert(ui.sourceFilter==2&&!ui.sourceFilterPicker&&ui.settings&&!ui.visible.empty());for(auto&group:ui.groups)for(int n:group)assert(sourceForURL(ui.games[n].url)==2);
    {StoreState again("assets","build/test-data");assert(again.sourceFilter==2);}
    ui.action(CONFIRM);ui.sourceChoice=0;ui.action(CONFIRM);assert(all(ui)==games.size());
    ui.action(DOWN);ui.action(CONFIRM);assert(ui.sortPicker);ui.action(DOWN);ui.action(CONFIRM);assert(ui.sort==1&&!ui.sortPicker);ui.action(CONFIRM);ui.action(UP);ui.action(CONFIRM);assert(ui.sort==0);
    ui.settingsSelected=SETTING_LOCATION;ui.action(CONFIRM);assert(ui.downloadLocationPicker);ui.action(BACK);assert(!ui.downloadLocationPicker&&ui.settings);
    // Debrid: a service, then its key (asked for at once), both kept between runs.
    ui.settingsSelected=SETTING_DEBRID_KEY;ui.action(CONFIRM);assert(ui.debridPicker&&ui.debridChoice==1);ui.action(BACK);ui.settingsSelected=SETTING_DEBRID;ui.action(CONFIRM);assert(ui.debridPicker);ui.action(DOWN);ui.action(CONFIRM);assert(ui.debrid==1&&!ui.debridPicker&&ui.debridKeyRequest&&ui.settingsSelected==SETTING_DEBRID_KEY);ui.debridKeyRequest=false;
    ui.setDebridKey("  ABC123xyz \n");assert(ui.debridKey()=="ABC123xyz");{StoreState again("assets","build/test-data");assert(again.debrid==1&&again.debridKey()=="ABC123xyz");}
    ui.settingsSelected=SETTING_DOWNLOAD_METHOD;
    ui.action(CONFIRM);assert(ui.downloadPolicyPicker);
    ui.action(DOWN);ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.downloadPolicy==DOWNLOAD_ASK && !ui.downloadPolicyPicker);
    {
        StoreState again("assets","build/test-data");
        assert(again.downloadPolicy==DOWNLOAD_ASK && again.debridConfigured());
        again.sources={{"One","https://example.org/one.torrent"},{"Two","https://example.org/two.torrent"}};
        again.sourcePicker=true;
        again.action(DOWN);again.action(CONFIRM);
        assert(again.downloadMethodPrompt && !again.enqueueRequest);
        again.action(BACK);
        assert(!again.downloadMethodPrompt && again.sourcePicker && again.sourceSelected==1);
        again.action(CONFIRM);again.action(DOWN);again.action(CONFIRM);
        assert(again.enqueueRequest && again.enqueueProvider==1 && !again.downloadMethodPrompt);
        again.enqueueRequest=false;
        again.action(CONFIRM);again.action(CONFIRM);
        assert(again.enqueueRequest && again.enqueueProvider==0);
        again.enqueueRequest=false;
        again.downloadPolicy=DOWNLOAD_DEBRID;
        again.action(CONFIRM);
        assert(again.enqueueRequest && again.enqueueProvider==1 && !again.downloadMethodPrompt);
        again.debridKeys.clear();
        again.enqueueRequest=false;
        again.action(CONFIRM);again.action(CONFIRM);
        assert(!again.enqueueRequest && again.settings && again.settingsSelected==SETTING_DEBRID_KEY);
    }
    ui.setDebridKey("");assert(ui.debridKey().empty());ui.settingsSelected=SETTING_DEBRID;ui.action(CONFIRM);ui.action(UP);ui.action(CONFIRM);assert(ui.debrid==0&&!ui.debridKeyRequest);
    // Torrent client: its own screen; a choice cycles, is written to torrent.txt and survives a restart.
    remove("build/test-data/torrent.txt");
    ui.settingsSelected=SETTING_TORRENT;ui.action(CONFIRM);assert(ui.torrentSettings&&ui.dialogOpen()&&ui.torrentSelected==0);
    // The first row is the number of active downloads: Cross jumps to the next preset, Left/Right step by one.
    assert(ui.torrent.label(TORRENT_ACTIVE)=="2"&&ui.torrent.activeDownloads()==2);ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_ACTIVE)=="3");
    ui.action(RIGHT);assert(ui.torrent.activeDownloads()==4);ui.action(CONFIRM);assert(ui.torrent.activeDownloads()==5);ui.action(CONFIRM);assert(ui.torrent.activeDownloads()==10);
    for(int i=0;i<20;++i)ui.action(LEFT);assert(ui.torrent.activeDownloads()==1);ui.action(RIGHT);assert(ui.torrent.activeDownloads()==2);
    ui.action(DOWN);assert(ui.torrentSelected==1);ui.action(LEFT);ui.action(RIGHT);assert(ui.torrent.activeDownloads()==2&&ui.torrent.choice[TORRENT_UPLOAD]==0); // a list ignores the D-pad
    assert(ui.torrent.label(TORRENT_UPLOAD)=="On");ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_UPLOAD)!="On");
    ui.action(DOWN);assert(ui.torrentSelected==2);ui.action(CONFIRM);assert(ui.torrent.choice[TORRENT_SEED]==1);
    for(int i=0;i<20;++i)ui.action(DOWN);assert(ui.torrentSelected==TORRENT_COUNT-1);
    {StoreState again("assets","build/test-data");assert(again.torrent.activeDownloads()==2&&again.torrent.choice[TORRENT_UPLOAD]==1&&again.torrent.choice[TORRENT_SEED]==1&&again.torrent.choice[TORRENT_DHT]==0);}
    ui.action(BACK);assert(!ui.torrentSettings&&ui.settings);ui.torrent=TorrentSettings();saveTorrentSettings("build/test-data",ui.torrent);
    // Parsing: defaults, unknown names and out-of-range indexes fall back, and the engine gets real values.
    {TorrentSettings t=parseTorrentSettings("");for(int i=0;i<TORRENT_COUNT;++i)assert(t.choice[i]==(i==TORRENT_ACTIVE?2:0));
     for(const char*bad:{"active=0\n","active=100\n","active=abc\n","active=-3\n"})assert(parseTorrentSettings(bad).activeDownloads()==2);
     assert(parseTorrentSettings("active=37\n").activeDownloads()==37&&parseTorrentSettings("active=99\n").activeDownloads()==99&&parseTorrentSettings("active=1\n").activeDownloads()==1);
     {TorrentSettings p;int expect[]={3,5,10,20,50,99,1,2};for(int e:expect){p.next(TORRENT_ACTIVE);assert(p.activeDownloads()==e);}p.choice[TORRENT_ACTIVE]=7;p.next(TORRENT_ACTIVE);assert(p.activeDownloads()==10);p.step(TORRENT_ACTIVE,500);assert(p.activeDownloads()==99);p.step(TORRENT_ACTIVE,-500);assert(p.activeDownloads()==1);}
     t=parseTorrentSettings("upload=1\nbogus=3\nseed=9\nup-limit=2\nmax-conn=-1\nencryption=2\n");
     assert(t.choice[TORRENT_UPLOAD]==1&&t.choice[TORRENT_SEED]==0&&t.choice[TORRENT_UP_LIMIT]==2&&t.choice[TORRENT_CONNECTIONS]==0&&t.choice[TORRENT_ENCRYPTION]==2);
     assert(parseTorrentSettings(torrentSettingsText(t)).choice[TORRENT_UP_LIMIT]==2);
     torrent_options o=torrentOptions(TorrentSettings());assert(o.upload==1&&o.up_limit==0&&o.down_limit==0&&o.max_conn==60&&o.dht==1&&o.port_forward==1&&o.encryption==0&&o.seed_mode==0);
     assert(o.no_peers_minutes==10&&o.stall_minutes==30);t=TorrentSettings();t.choice[TORRENT_NO_PEERS]=1;t.choice[TORRENT_STALL]=3;o=torrentOptions(t);assert(o.no_peers_minutes==5&&o.stall_minutes==120);assert(parseTorrentSettings(torrentSettingsText(t)).choice[TORRENT_STALL]==3);
     t=TorrentSettings();t.choice[TORRENT_SEED]=1;o=torrentOptions(t);assert(o.seed_mode==1&&o.seed_value==100);
     t.choice[TORRENT_SEED]=4;t.choice[TORRENT_UP_LIMIT]=3;t.choice[TORRENT_CONNECTIONS]=2;o=torrentOptions(t);assert(o.seed_mode==2&&o.seed_value==120&&o.up_limit==1024*1024&&o.max_conn==20);
     t.choice[TORRENT_UPLOAD]=1;o=torrentOptions(t);assert(!o.upload&&o.seed_mode==0);}
    ui.settingsSelected=SETTING_ARTWORK;ui.action(CONFIRM);assert(!ui.officialArt&&ui.artworkChanged);ui.artworkChanged=false;ui.action(CONFIRM);assert(ui.officialArt);
    ui.settingsSelected=SETTING_REFRESH;ui.action(CONFIRM);assert(ui.refreshRequest);ui.refreshRequest=false;ui.action(BACK);assert(!ui.settings);
    // Install update: once a package is saved, the Settings row opens the dialog instead of checking again.
    // Close NULL_store quits cleanly; Cancel (the only other choice) closes the dialog.
    ui.settings=true;ui.settingsSelected=SETTING_UPDATE;ui.updateSaved=true;ui.updateAvailable=false;
    ui.action(CONFIRM);assert(ui.updateInstallDialog&&!ui.updateRequest&&ui.updateInstallChoice==0);
    ui.action(BACK);assert(!ui.updateInstallDialog&&!ui.quitRequest);
    ui.action(CONFIRM);ui.action(CONFIRM);assert(ui.quitRequest&&!ui.updateInstallDialog);ui.quitRequest=false;
    ui.action(CONFIRM);ui.action(DOWN);ui.action(DOWN);assert(ui.updateInstallChoice==1);ui.action(CONFIRM);
    assert(!ui.updateInstallDialog&&!ui.quitRequest);
    ui.updateSaved=false;ui.action(CONFIRM);assert(!ui.updateInstallDialog&&ui.updateRequest);ui.updateRequest=false;
    ui.updateSaved=true;ui.updateAvailable=true;ui.action(CONFIRM);assert(!ui.updateInstallDialog&&ui.updateRequest);ui.updateRequest=false;
    ui.updateAvailable=false;ui.settings=false;
    // Catalogue grid, search and the game page.
    ui.action(PAGE_NEXT);assert(ui.selected==StoreState::kGridPage);ui.action(PAGE_PREV);assert(ui.selected==0);ui.action(SEARCH);assert(ui.keyboard);ui.key=0;ui.action(CONFIRM);assert(ui.searchDraft=="A"&&ui.query.empty());ui.key=39;ui.action(CONFIRM);assert(!ui.keyboard);ui.action(BACK);assert(ui.query.empty());
    ui.action(CONFIRM);assert(ui.detail);ui.action(SETTINGS);assert(!ui.settings);
    if (!ui.canDownloadVersion()) { ui.action(CONFIRM);ui.action(CONFIRM); }
    ui.action(CONFIRM);assert(ui.sourcePicker&&ui.downloadRequest&&ui.downloadGame.id==ui.variant()->id);ui.action(BACK);assert(!ui.sourcePicker&&ui.detail);ui.action(BACK);assert(!ui.detail);
    ui.downloadRequest=false;
    ui.action(CONFIRM);assert(ui.detail);
    auto& versions = ui.groups[ui.selected];
    if (versions.size() < 2) versions.push_back((versions.front() + 1) % ui.games.size());
    ui.detailFocus = DetailFocus::Version;
    ui.action(DOWN);assert(ui.detailFocus==DetailFocus::Version&&!ui.canDownloadVersion());
    ui.action(CONFIRM);assert(ui.versionPicker);
    const int defaultVersion=ui.variantSelected;
    ui.action(DOWN);assert(ui.variantSelected==defaultVersion&&!ui.downloadRequest);
    ui.action(CONFIRM);assert(!ui.versionPicker&&ui.variantSelected==1&&ui.detailFocus==DetailFocus::Download&&!ui.downloadRequest);
    ui.setGameMedia(ui.current()->id, 3, "https://vulcan.dl.playstation.net/example.mp4");
    ui.action(DOWN);assert(ui.detailFocus==DetailFocus::Media);
    ui.action(RIGHT);ui.action(CONFIRM);assert(ui.screenshotOpen&&ui.mediaSelected==1);
    ui.action(RIGHT);assert(ui.screenshotOpen&&ui.mediaSelected==2);
    ui.action(RIGHT);assert(ui.mediaSelected==2);ui.action(BACK);assert(!ui.screenshotOpen);
    ui.action(MANAGE);assert(ui.trailerOpen&&ui.dialogOpen());ui.action(BACK);assert(!ui.trailerOpen&&ui.detail);
    ui.setGameMedia(ui.current()->id, 3, "");
    ui.action(MANAGE);
    assert(!ui.trailerOpen && ui.trailerCode.size == 0 && ui.mediaCount() == 3);
    ui.action(UP);assert(ui.detailFocus==DetailFocus::Download);
    DownloadRow other;other.id=80;other.gameId=ui.variant()->id;other.page="https://example.com/other-version";
    DownloadRow queued;queued.id=81;queued.page=ui.variant()->url;
    ui.queueState=DownloadQueueState::Ready;
    ui.jobs={other,queued};
    ui.action(CONFIRM);assert(ui.tab==TAB_DOWNLOADS&&!ui.detail&&!ui.sourcePicker&&ui.selectedJob()==81);
    ui.jobs.clear();ui.action(BACK);
    // Download queue: Settings stays closed, only finished downloads install, Square cancels and deletes.
    ui.action(TAB_PREV);assert(ui.tab==TAB_DOWNLOADS);ui.action(SETTINGS);assert(!ui.settings&&ui.torrentSettings&&ui.dialogOpen()&&ui.tab==TAB_DOWNLOADS&&ui.torrentSelected==0);ui.action(CONFIRM);assert(ui.torrent.activeDownloads()==3);ui.action(SETTINGS);assert(!ui.torrentSettings&&!ui.settings&&ui.tab==TAB_DOWNLOADS);ui.torrent=TorrentSettings();saveTorrentSettings("build/test-data",ui.torrent);ui.action(SEARCH);assert(!ui.installPicker);
    // The menu of one download, and the choice Cross offers when its Debrid service is of no use.
    {
        assert(system("rm -rf build/test-data/torrents && mkdir -p build/test-data/torrents") == 0);
        const std::string files = "build/test-data/torrents/";
        StoreState menu("assets", "build/test-data");
        DownloadRow done, direct, pinned;
        done.id = 1;
        direct.id = 2;
        pinned.id = 3;
        done.state = DownloadState::Complete;
        direct.state = DownloadState::Paused;
        pinned.state = DownloadState::Failed;
        done.done = done.total = direct.total = pinned.total = 100;
        direct.done = pinned.done = 40;
        writeFile(files + "2.torrent.transport", "0\n");
        writeFile(files + "3.torrent.transport", "4\n");
        menu.tab = TAB_DOWNLOADS;
        menu.jobs = {done, direct, pinned};
        menu.queueState = DownloadQueueState::Ready;
        using Options = std::vector<DownloadOption>;

        // A finished download is checked only on request.
        menu.action(JOB_OPTIONS);
        assert(menu.downloadMenu && menu.dialogOpen() && menu.downloadOptions == Options{DownloadOption::Verify});
        menu.action(BACK);
        assert(!menu.downloadMenu && !menu.verifyRequest);
        menu.action(JOB_OPTIONS);
        menu.action(CONFIRM);
        assert(!menu.downloadMenu && menu.verifyRequest && menu.optionsJob == 1);
        menu.verifyRequest = false;
        assert(!menu.askDownloadMethod());

        // Without a service there is nothing to offer for a direct torrent.
        menu.debrid = 0;
        menu.debridKeys.clear();
        menu.action(DOWN);
        menu.action(JOB_OPTIONS);
        assert(!menu.downloadMenu);
        menu.debrid = 4;
        menu.debridKeys[4] = "expired";
        menu.action(JOB_OPTIONS);
        assert(menu.downloadMenu && menu.downloadOptions == Options{DownloadOption::Debrid});
        menu.action(CONFIRM);
        assert(menu.methodRequest && menu.optionsJob == 2 && menu.methodProvider == 4);
        menu.methodRequest = false;
        assert(!menu.askDownloadMethod());

        // A Debrid download can always go on as a direct torrent, or move to the service now set up.
        menu.action(DOWN);
        menu.action(JOB_OPTIONS);
        assert(menu.downloadOptions == Options{DownloadOption::Direct});
        menu.action(CONFIRM);
        assert(menu.methodRequest && menu.optionsJob == 3 && menu.methodProvider == 0);
        menu.methodRequest = false;
        menu.debrid = 1;
        menu.debridKeys[1] = "key";
        menu.action(JOB_OPTIONS);
        assert((menu.downloadOptions == Options{DownloadOption::Direct, DownloadOption::Debrid}));
        menu.action(UP);
        assert(menu.menuChoice == 0);
        menu.action(DOWN);
        menu.action(DOWN);
        assert(menu.menuChoice == 1);
        menu.action(CONFIRM);
        assert(menu.methodRequest && menu.methodProvider == 1);
        menu.methodRequest = false;

        // Service switched off, or its key removed: Cross asks, with the direct torrent selected.
        for (bool off : {true, false}) {
            menu.debrid = off ? 0 : 4;
            if (off) menu.debridKeys[4] = "expired";
            else menu.debridKeys.erase(4);
            for (auto state : {DownloadState::Failed, DownloadState::Paused, DownloadState::Cancelled}) {
                menu.jobs[2].state = state;
                assert(menu.askDownloadMethod());
                assert(menu.downloadMethodPrompt && menu.dialogOpen() && menu.downloadMethodChoice == 0);
                menu.action(BACK);
                assert(!menu.downloadMethodPrompt && !menu.methodRequest && !menu.enqueueRequest && !menu.sourcePicker);
            }
            // Pausing never needs the service.
            for (auto state : {DownloadState::Active, DownloadState::Queued, DownloadState::Pausing}) {
                menu.jobs[2].state = state;
                assert(!menu.askDownloadMethod());
            }
            menu.jobs[2].state = DownloadState::Failed;
            assert(menu.askDownloadMethod());
            menu.action(CONFIRM);
            assert(!menu.downloadMethodPrompt && menu.methodRequest && menu.methodProvider == 0 && !menu.enqueueRequest);
            menu.methodRequest = false;
            assert(menu.askDownloadMethod());
            menu.action(DOWN);
            menu.action(CONFIRM);
            assert(!menu.methodRequest && menu.settings);
            menu.settings = false;
        }

        // A download that failed with a working service keeps it unless the user changes it.
        menu.debrid = 4;
        menu.debridKeys[4] = "key";
        assert(menu.askDownloadMethod() && menu.downloadMethodChoice == 1);
        menu.action(CONFIRM);
        assert(!menu.methodRequest && menu.retryRequest && menu.optionsJob == 3);
        menu.retryRequest = false;
        assert(menu.askDownloadMethod());
        menu.action(UP);
        menu.action(CONFIRM);
        assert(menu.methodRequest && menu.methodProvider == 0 && !menu.retryRequest);
        menu.methodRequest = false;
        menu.jobs[2].state = DownloadState::Paused;
        assert(!menu.askDownloadMethod());

        // The hint below the list reads the saved method once for each state of a download.
        assert(menu.hasOptions(menu.jobs[0]) && menu.hasOptions(menu.jobs[2]));
        menu.jobs[1].state = DownloadState::Active;
        menu.debrid = 0;
        assert(!menu.hasOptions(menu.jobs[1]));
        writeFile(files + "2.torrent.transport", "4\n");
        assert(!menu.hasOptions(menu.jobs[1]));
        menu.jobs[1].state = DownloadState::Queued;
        assert(menu.hasOptions(menu.jobs[1]));

        // Every byte is there: nothing is left to choose.
        menu.jobs[2].done = 100;
        menu.jobs[2].infoHash = std::string(40, 'a');
        assert(!menu.askDownloadMethod());
        menu.action(JOB_OPTIONS);
        assert(!menu.downloadMenu && !menu.hasOptions(menu.jobs[2]));
        menu.jobs[2].done = 40;

        // Another owner of the queue, or a download that is gone, closes both dialogs.
        for (bool prompt : {true, false}) {
            for (bool gone : {true, false}) {
                menu.jobs = {done, direct, pinned};
                menu.jobSelected = 2;
                menu.queueState = DownloadQueueState::Ready;
                if (prompt) assert(menu.askDownloadMethod());
                else menu.action(JOB_OPTIONS);
                assert(menu.dialogOpen());
                menu.jobs = {done, pinned};
                menu.clampSelections();
                assert(menu.dialogOpen() && menu.selectedJob() == 3);
                if (gone) menu.jobs = {done};
                else menu.queueState = DownloadQueueState::Saved;
                menu.clampSelections();
                assert(!menu.dialogOpen() && !menu.methodRequest && !menu.retryRequest && !menu.verifyRequest);
            }
        }
        menu.action(JOB_OPTIONS);
        assert(!menu.downloadMenu);
        assert(system("rm -rf build/test-data/torrents") == 0);
    }
    // Cross on a finished download always gets an answer.
    {
        const auto jobs = ui.jobs;
        const auto queueState = ui.queueState;
        const int selected = ui.jobSelected;
        DownloadRow done;
        done.id = 7;
        done.state = DownloadState::Complete;
        done.phase = "Complete";
        const auto press = [&](DownloadQueueState state, const char* phase) {
            done.phase = phase;
            ui.jobs = {done};
            ui.jobSelected = 0;
            ui.queueState = state;
            ui.notice.clear();
            ui.seedRequested(1000);
            ui.updateSeedRequest(1000);
            assert(ui.notice.empty());
        };
        const uint64_t late = 1000 + StoreState::kSeedReplyMicros;
        press(DownloadQueueState::Ready, "Complete");
        ui.jobs[0].phase = "Waiting to seed";
        ui.updateSeedRequest(2000);
        ui.updateSeedRequest(late);
        assert(ui.notice.empty());
        press(DownloadQueueState::Ready, "Complete");
        ui.jobs[0].phase = "Debrid downloads are not seeded.";
        ui.updateSeedRequest(2000);
        assert(ui.notice == "Debrid downloads are not seeded.");
        // Pressed again: the reason was already there, and it may have been solved in the meantime.
        press(DownloadQueueState::Ready, "Uploads are off in the torrent client settings.");
        ui.updateSeedRequest(late - 1);
        assert(ui.notice.empty());
        ui.updateSeedRequest(late);
        assert(ui.notice == "Uploads are off in the torrent client settings.");
        // A worker from before seeding ignores the request.
        press(DownloadQueueState::WorkerUpdate, "Complete");
        ui.updateSeedRequest(late);
        assert(ui.notice == "To seed downloads, open Downloads and press L3 to update the BG worker.");
        // Stopping needs no answer, and neither does a download that was removed.
        press(DownloadQueueState::Ready, "Seeding: 2 peers, 5 MB uploaded");
        ui.updateSeedRequest(late);
        press(DownloadQueueState::Ready, "Complete");
        ui.jobs.clear();
        ui.updateSeedRequest(late);
        assert(ui.notice.empty());
        ui.jobs = jobs;
        ui.queueState = queueState;
        ui.jobSelected = selected;
    }
    // Recovery requires a separate start action, but it uses the usual labels.
    {
        const char* started = "BG worker started. You can close NULL_store.";
        assert(!ui.showWorkerWarning);
        ui.updateWorkerOptions(WorkerInstallState::Current, true);
        ui.setDownloadNotice(started);
        assert(ui.notice == started && std::string(ui.workerStatusLabel()) == "Running. You can close NULL_store.");
        ui.showWorkerWarning = isFirmware1402(0,"14.020.000");
        ui.setDownloadNotice(started);
        assert(ui.notice == "BG worker started." && std::string(ui.workerStatusLabel()) == "Running.");
        ui.setDownloadNotice("Unrelated notification");
        assert(ui.notice == "Unrelated notification");
        ui.updateWorkerOptions(WorkerInstallState::Missing, false);
        assert(std::string(ui.workerStatusLabel()) == "Not installed.");
        ui.updateWorkerOptions(WorkerInstallState::Current, false);
        ui.action(MANAGE);ui.action(CONFIRM);
        assert(ui.startWorker && !ui.workerMenu);
        ui.startWorker = false;
        ui.showWorkerWarning = false;
        ui.notice.clear();
    }
    for (auto action : {WorkerAction::Install, WorkerAction::InstallReplacement})
        assert(std::string(workerActionLabel(action)) == "Install BG worker");
    for (auto action : {WorkerAction::Start, WorkerAction::StartReplacement})
        assert(std::string(workerActionLabel(action)) == "Start BG worker");
    for (auto action : {WorkerAction::Stop, WorkerAction::Replace, WorkerAction::Reinstall, WorkerAction::Uninstall,
                        WorkerAction::UpdateAndStart, WorkerAction::RepairAndStart})
        assert(std::string(workerActionLabel(action)).find("BG worker") != std::string::npos);
    ui.updateWorkerOptions(WorkerInstallState::Missing, false);
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Install);
    ui.action(CONFIRM);assert(ui.installPicker&&ui.installScanRequest&&!ui.startWorker);ui.action(BACK);
    ui.installScanRequest=false;
    ui.updateWorkerOptions(WorkerInstallState::Unknown, false);
    assert(ui.workerActions==std::vector<WorkerAction>{WorkerAction::Test});
    ui.updateWorkerOptions(WorkerInstallState::Current, true);
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Stop);
    ui.action(CONFIRM);assert(ui.stopWorker&&!ui.workerMenu);ui.stopWorker=false;
    ui.updateWorkerOptions(WorkerInstallState::Current, false);
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Start);
    ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.installPicker && !ui.uninstallWorker && !ui.startAfterWorkerUpdate);
    ui.action(BACK);
    ui.action(MANAGE);ui.action(DOWN);ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.confirmWorkerRemoval&&!ui.uninstallWorker&&ui.menuChoice==0);
    ui.action(CONFIRM);assert(ui.workerMenu&&!ui.uninstallWorker);
    ui.action(CONFIRM);ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.uninstallWorker&&!ui.confirmWorkerRemoval);ui.uninstallWorker=false;
    ui.updateWorkerOptions(WorkerInstallState::Different, false);
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::UpdateAndStart);
    ui.action(CONFIRM);assert(ui.installPicker&&ui.startAfterWorkerUpdate&&!ui.uninstallWorker);
    ui.action(BACK);assert(!ui.startAfterWorkerUpdate);
    ui.updateWorkerOptions(WorkerInstallState::RepairRequired, false);
    ui.action(MANAGE);
    assert(ui.workerActions.front()==WorkerAction::RepairAndStart);
    assert(std::find(ui.workerActions.begin(),ui.workerActions.end(),WorkerAction::Uninstall)!=ui.workerActions.end());
    ui.action(CONFIRM);assert(ui.installPicker&&ui.startAfterWorkerUpdate&&!ui.startWorker);
    ui.action(BACK);
    ui.updateWorkerOptions(WorkerInstallState::LaunchBlocked,false);
    assert((ui.workerActions==std::vector<WorkerAction>{WorkerAction::Uninstall,WorkerAction::Test}));
    ui.updateWorkerOptions(WorkerInstallState::ReplacementAvailable,false);
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::InstallReplacement);
    ui.action(CONFIRM);assert(ui.installPicker&&!ui.startAfterWorkerUpdate&&!ui.startWorker);
    ui.action(BACK);
    ui.updateWorkerOptions(WorkerInstallState::ReplacementReady,false);
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::StartReplacement);
    ui.action(CONFIRM);assert(ui.startWorker&&ui.startReplacementWorker);
    ui.startWorker=ui.startReplacementWorker=false;
    ui.updateWorkerOptions(WorkerInstallState::Installed, false);
    assert(ui.workerActions.front()==WorkerAction::UpdateAndStart);
    ui.updateWorkerOptions(WorkerInstallState::Installed, true);
    assert((ui.workerActions==std::vector<WorkerAction>{WorkerAction::UpdateAndStart,WorkerAction::Stop,WorkerAction::Uninstall,WorkerAction::Test}));
    ui.action(MANAGE);
    ui.action(CONFIRM);
    assert(ui.installPicker && ui.startAfterWorkerUpdate && !ui.uninstallWorker && !ui.stopWorker);
    ui.packages = {InstallPackage{}};
    ui.packages.front().path = ui.updateWorkerPath = "worker.pkg";
    ui.installLoading = false;
    ui.updateStopDeadline = 100;
    ui.action(CONFIRM);
    assert(!ui.installSubmitRequest && !ui.workerUpdateReady(true, true, 10));
    assert(!ui.workerUpdateReady(false, false, 11));
    assert(ui.workerUpdateReady(false, true, 12) && !ui.workerUpdateReady(false, true, 13));
    ui.updateStopDeadline = 100;
    assert(!ui.workerUpdateReady(true, false, 101) && !ui.installError.empty() && !ui.updateStopDeadline);
    ui.updateStopDeadline = 200;
    ui.packages.front().path = "changed.pkg";
    assert(!ui.workerUpdateReady(false, true, 102) && !ui.updateStopDeadline);
    ui.updateStopDeadline = 200;
    ui.action(BACK);
    assert(!ui.updateStopDeadline && !ui.installPicker && !ui.startAfterWorkerUpdate);
    ui.updateWorkerOptions(WorkerInstallState::RepairRequired, true);
    assert(ui.workerActions.front() == WorkerAction::RepairAndStart);
    ui.workerStarting=true;
    ui.action(TAB_NEXT);ui.action(MANAGE);ui.action(CONFIRM);
    assert(ui.tab==TAB_DOWNLOADS&&!ui.workerMenu&&!ui.startWorker);
    ui.workerStarting=false;
    DownloadRow running;running.id=2;running.state=DownloadState::Active;ui.jobs.push_back(running);ui.action(SEARCH);assert(!ui.installPicker);ui.jobs.clear();
    DownloadRow completed;completed.id=1;completed.state=DownloadState::Complete;ui.jobs.push_back(completed);ui.action(SEARCH);assert(ui.installPicker&&ui.installScanRequest&&ui.installJob==1);InstallPackage package;package.path="/generated/base.pkg";ui.packages.push_back(package);ui.installLoading=false;ui.action(CONFIRM);assert(ui.installSubmitRequest);ui.action(BACK);assert(!ui.installPicker);
    ui.installSubmitRequest=false;
    ui.action(SEARCH);
    package.jobId=1;package.taskId=55;package.state=InstallState::Error;
    package.note="System installation needs attention (0x80990019). See installer.log for details.";
    ui.packages={package};ui.installLoading=false;
    ui.action(SEARCH);assert(ui.confirmInstallTask==55&&!ui.installSubmitRequest);
    ui.action(BACK);assert(ui.confirmInstallTask<0&&ui.installPicker&&!ui.installSubmitRequest);
    ui.action(SEARCH);ui.packages.front().state=InstallState::Installing;
    ui.action(CONFIRM);assert(ui.confirmInstallTask<0&&!ui.installSubmitRequest);
    ui.packages.front()=package;ui.action(CONFIRM);
    assert(ui.installSubmitRequest&&!ui.installAsNew);ui.installSubmitRequest=false;
    ui.action(SEARCH);ui.action(CONFIRM);assert(ui.installSubmitRequest&&ui.installAsNew);
    ui.installSubmitRequest=ui.installAsNew=false;ui.action(BACK);
    ui.jobs.clear();ui.clampSelections();
    ui.action(BACK);assert(ui.tab==TAB_ALL);ui.action(TAB_NEXT);assert(ui.tab==TAB_FAVORITES&&ui.visible.empty());ui.action(TAB_PREV);assert(ui.tab==TAB_ALL);ui.action(SORT);assert(ui.sort==1);for(int i=0;i<3;++i)ui.action(SORT);assert(ui.sort==0);
    remove("build/test-data/settings.txt");remove("build/test-data/settings.txt.tmp");remove("build/test-data/debrid-keys.txt");
    std::cout<<"Catalog parser, round trip, source restriction, settings, search, navigation, sorting and the download queue passed ("<<games.size()<<" games).\n";
}
