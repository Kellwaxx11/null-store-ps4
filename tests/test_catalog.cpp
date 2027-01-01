#include "../src/ui/StoreState.h"
#include "test_source_setup.h"
using namespace ns;
#include <cassert>
#include <iostream>
#include <sys/stat.h>
static WorkerMenuView workerView(WorkerInstallState install, bool running = false) {
    WorkerMenuView view;
    view.install = install;
    view.running = running;
    return view;
}
int main(){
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
    // A key sent from the phone page goes through the same save as a console key,
    // so a later console save keeps it.
    {
        StoreState k("assets", "build/test-data");
        queueDebridKey(1, " rd-phone-key\n");
        queueDebridKey(3, "pm-phone-key");
        drainDebridKeys([&](int service, const std::string& key) { k.setDebridKeyFor(service, key); });
        k.debrid = 4;
        k.setDebridKey("tb-console-key");
        const auto keys = parseDebridKeys(readFile("build/test-data/debrid-keys.txt"));
        assert(keys.size() == 3 && keys.at(1) == "rd-phone-key" && keys.at(3) == "pm-phone-key" && keys.at(4) == "tb-console-key");
    }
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
    {
        // R3 on the grid toggles grouping, and the choice is kept.
        StoreState grid("assets", "build/test-data");
        grid.games = {{1, "Bubsy 4D", "", "", "https://one.example.org/a", ""}};
        grid.shareTitleIds();
        grid.filter();
        const bool before = grid.separateListings;
        grid.action(GROUPING);
        assert(grid.separateListings == !before);
        assert(readFile("build/test-data/catalog-display.txt") == (grid.separateListings ? "separate" : "grouped"));
        grid.action(GROUPING);
        assert(grid.separateListings == before);
    }
    {
        // Release names group with the bridge's titles of the same game.
        StoreState release("assets","build/test-data");
        release.games = {
            {200, "God of War III Remastered", "2015", "", "https://one.example.org/gow", ""},
            {201, "God.of.War.III.Remastered-CUSA01623", "2015", "", "https://two.example.org/gow", ""},
            {202, "Dark Souls III", "2016", "", "https://one.example.org/ds3", ""},
            {203, "Dark.Souls.III.GOTY.MULTI-PRELUDE", "2016", "", "https://two.example.org/ds3", ""},
        };
        release.shareTitleIds();
        release.filter();
        assert(release.groups.size() == 2);
        assert(release.displayTitleIds.count(200) && release.displayTitleIds.at(200) == "CUSA01623");
        assert(release.gameKeys[0] == release.gameKeys[1] && release.gameKeys[2] == release.gameKeys[3]);
        assert(release.gameKeys[0] != release.gameKeys[2]);
    }
    // OPTIONS opens Settings; a source chosen there filters the catalogue and is kept.
    {
        // The archive chooser: ticks, all/none, the cursor, and Triangle extracting only what is ticked.
        StoreState chooser("assets", "build/test-data");
        chooser.archiveChooser = true;
        chooser.archiveChooserLoading = false;
        chooser.archiveChoices = {{"one.zip", "a.txt", 6, true}, {"two.zip", "b.txt", 5, true}};
        chooser.action(CONFIRM);                       // untick the first file
        assert(!chooser.archiveChoices[0].on && chooser.archiveChoices[1].on);
        chooser.action(DOWN);
        chooser.action(CONFIRM);                       // untick the second: none left
        chooser.action(SEARCH);                        // Triangle needs one ticked file
        assert(chooser.archiveChooser && !chooser.archiveChooseRequest);
        assert(chooser.archiveChooserError == "Tick at least one file.");
        chooser.action(FAVORITE);                      // all on
        assert(chooser.archiveChoices[0].on && chooser.archiveChoices[1].on);
        chooser.action(UP);
        chooser.action(CONFIRM);                       // untick the first
        chooser.action(SEARCH);                        // extract the ticked second file
        assert(!chooser.archiveChooser && chooser.archiveChooseRequest);
        chooser.archiveChooseRequest = false;
        chooser.archiveChooser = true;
        chooser.action(BACK);
        assert(!chooser.archiveChooser && chooser.archiveChoices.empty());
    }
    {
        // One ID per game: the IDs of one game's regions and editions map to a canonical ID,
        // a name finds its game's ID (accents folded), and a name shared by two games finds none.
        TitleNames names;
        names.load("assets/ps4-names.tsv");
        assert(names.loaded);
        assert(names.canonicalId("CUSA01715") == "CUSA01623");
        assert(names.canonicalId("CUSA99999") == "CUSA99999");
        assert(names.idForName("God of War III Remastered") == "CUSA01623");
        assert(names.idForName("God of War").empty());
        assert(!names.idForName("God of War Ragnarok").empty());
        assert(names.idForName("God of War Ragnar\xC3\xB6k") == names.idForName("God of War Ragnarok"));
        assert(names.idForName("Remake").empty()); // too short to name a game by itself
        // Cards of one game, one with another region's ID and one with no ID, share a key.
        StoreState merge("assets", "build/test-data");
        merge.games = {{1, "God of War III Remastered", "2015", "", "https://gt.example.org/a", ""},
                       {2, "God of War III Remastered-CUSA01715", "2015", "", "https://bt.example.org/b", ""},
                       {3, "Some Other Game", "2015", "", "https://x.example.org/c", ""}};
        merge.shareTitleIds();
        assert(merge.gameKeys[0] == merge.gameKeys[1] && merge.gameKeys[0] != merge.gameKeys[2]);
    }
    // Source picker: CONFIRM ticks a source and keeps the picker open; BACK closes it.
    ui.action(SETTINGS);assert(ui.settings);ui.action(CONFIRM);assert(ui.sourceFilterPicker);ui.sourceChoice=2;ui.action(CONFIRM);assert(ui.sourceFilterPicker&&ui.sourceIds.size()==1);ui.action(BACK);assert(!ui.sourceFilterPicker&&ui.settings);
    assert(ui.sourceFilter==2&&!ui.visible.empty());for(auto&group:ui.groups)for(int n:group)assert(sourceForURL(ui.games[n].url)==2);
    {StoreState again("assets","build/test-data");assert(again.sourceFilter==2&&again.sourceIds.size()==1);}
    // Ticking a second source shows both; row 0 clears the ticks back to all sources.
    ui.action(CONFIRM);ui.sourceChoice=1;ui.action(CONFIRM);assert(ui.sourceIds.size()==2&&ui.sourceFilter==0);ui.action(BACK);
    {StoreState both("assets","build/test-data");assert(both.sourceIds.size()==2&&both.sourceFilter==0);}
    ui.action(CONFIRM);ui.sourceChoice=0;ui.action(CONFIRM);assert(ui.sourceIds.empty()&&all(ui)==games.size());ui.action(BACK);
    ui.action(DOWN);ui.action(CONFIRM);assert(ui.sortPicker);ui.action(DOWN);ui.action(CONFIRM);assert(ui.sort==1&&!ui.sortPicker);ui.action(CONFIRM);ui.action(UP);ui.action(CONFIRM);assert(ui.sort==0);
    ui.settingsSelected=SETTING_LOCATION;ui.action(CONFIRM);assert(ui.downloadLocationPicker);ui.action(BACK);assert(!ui.downloadLocationPicker&&ui.settings);
    // Debrid: a service, then its key (asked for at once), both kept between runs.
    ui.settingsSelected=SETTING_DEBRID_KEY;ui.action(CONFIRM);assert(ui.debridPicker&&ui.debridChoice==1);ui.action(BACK);ui.settingsSelected=SETTING_DEBRID;ui.action(CONFIRM);assert(ui.debridPicker);ui.action(DOWN);ui.action(CONFIRM);assert(ui.debrid==1&&!ui.debridPicker&&ui.debridKeyRequest&&ui.settingsSelected==SETTING_DEBRID_KEY);ui.debridKeyRequest=false;
    ui.setDebridKey("  ABC123xyz \n");assert(ui.debridKey()=="ABC123xyz");{StoreState again("assets","build/test-data");assert(again.debrid==1&&again.debridKey()=="ABC123xyz");}
    ui.setDebridKey("");assert(ui.debridKey().empty());ui.settingsSelected=SETTING_DEBRID;ui.action(CONFIRM);ui.action(UP);ui.action(CONFIRM);assert(ui.debrid==0&&!ui.debridKeyRequest);
    // Torrent client: its own screen; a choice cycles, is written to torrent.txt and survives a restart.
    remove("build/test-data/torrent.txt");ui.torrent=TorrentSettings();
    ui.settingsSelected=SETTING_TORRENT;ui.action(CONFIRM);assert(ui.torrentSettings&&ui.dialogOpen()&&ui.torrentSelected==0);
    // The first row is the number of active downloads: Cross jumps to the next preset, Left/Right step by one.
    assert(ui.torrent.label(TORRENT_ACTIVE)=="2"&&ui.torrent.activeDownloads()==2);ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_ACTIVE)=="3");
    ui.action(RIGHT);assert(ui.torrent.activeDownloads()==4);ui.action(CONFIRM);assert(ui.torrent.activeDownloads()==5);ui.action(CONFIRM);assert(ui.torrent.activeDownloads()==10);
    for(int i=0;i<20;++i){ui.action(LEFT);}assert(ui.torrent.activeDownloads()==1);ui.action(RIGHT);assert(ui.torrent.activeDownloads()==2);
    ui.action(DOWN);assert(ui.torrentSelected==1);ui.action(LEFT);ui.action(RIGHT);assert(ui.torrent.activeDownloads()==2&&ui.torrent.choice[TORRENT_UPLOAD]==0); // a list ignores the D-pad
    assert(ui.torrent.label(TORRENT_UPLOAD)=="On");ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_UPLOAD)!="On");
    ui.action(DOWN);assert(ui.torrentSelected==2);ui.action(CONFIRM);assert(ui.torrent.choice[TORRENT_SEED]==1);
    ui.action(TAB_NEXT);assert(ui.torrentPage==1&&ui.torrentSelected==TORRENT_DIRECT_STREAMS);
    assert(ui.torrent.label(TORRENT_DIRECT_STREAMS)=="6");
    ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_DIRECT_STREAMS)=="8");
    ui.action(DOWN);assert(ui.torrentSelected==TORRENT_EXTRACT_ARCHIVES);
    assert(ui.torrent.label(TORRENT_EXTRACT_ARCHIVES)=="Off");
    ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_EXTRACT_ARCHIVES)=="Extract");
    ui.action(DOWN);assert(ui.torrentSelected==TORRENT_PACKAGE_SOURCE);
    assert(ui.torrent.label(TORRENT_PACKAGE_SOURCE)=="NULL_store downloader");
    ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_PACKAGE_SOURCE)=="PS4 system downloader (SceBgft)");
    ui.action(DOWN);assert(ui.torrentSelected==TORRENT_INSTALL_CLEANUP);
    assert(ui.torrent.label(TORRENT_INSTALL_CLEANUP)=="Keep files");
    ui.action(CONFIRM);assert(ui.torrent.label(TORRENT_INSTALL_CLEANUP)=="Delete package and download folder");
    {StoreState again("assets","build/test-data");assert(again.torrent.activeDownloads()==2&&again.torrent.choice[TORRENT_UPLOAD]==1&&again.torrent.choice[TORRENT_SEED]==1&&again.torrent.choice[TORRENT_DHT]==0&&again.torrent.choice[TORRENT_DIRECT_STREAMS]==1&&again.torrent.choice[TORRENT_EXTRACT_ARCHIVES]==1&&again.torrent.choice[TORRENT_PACKAGE_SOURCE]==1&&again.torrent.choice[TORRENT_INSTALL_CLEANUP]==1);}
    ui.action(BACK);assert(!ui.torrentSettings&&ui.settings);ui.torrent=TorrentSettings();saveTorrentSettings("build/test-data",ui.torrent);
    // Parsing: defaults, unknown names and out-of-range indexes fall back, and the engine gets real values.
    {TorrentSettings t=parseTorrentSettings("");for(int i=0;i<TORRENT_COUNT;++i)assert(t.choice[i]==(i==TORRENT_ACTIVE?2:0));
     assert(t.choice[TORRENT_PACKAGE_SOURCE]==0&&t.choice[TORRENT_INSTALL_CLEANUP]==0);
     for(const char*bad:{"active=0\n","active=100\n","active=abc\n","active=-3\n"})assert(parseTorrentSettings(bad).activeDownloads()==2);
     assert(parseTorrentSettings("active=2\n").choice[TORRENT_EXTRACT_ARCHIVES]==0);
     assert(parseTorrentSettings("active=37\n").activeDownloads()==37&&parseTorrentSettings("active=99\n").activeDownloads()==99&&parseTorrentSettings("active=1\n").activeDownloads()==1);
     {TorrentSettings p;int expect[]={3,5,10,20,50,99,1,2};for(int e:expect){p.next(TORRENT_ACTIVE);assert(p.activeDownloads()==e);}p.choice[TORRENT_ACTIVE]=7;p.next(TORRENT_ACTIVE);assert(p.activeDownloads()==10);p.step(TORRENT_ACTIVE,500);assert(p.activeDownloads()==99);p.step(TORRENT_ACTIVE,-500);assert(p.activeDownloads()==1);}
     t=parseTorrentSettings("upload=1\nbogus=3\nseed=9\nup-limit=2\nmax-conn=-1\nencryption=2\n");
     assert(t.choice[TORRENT_UPLOAD]==1&&t.choice[TORRENT_SEED]==0&&t.choice[TORRENT_UP_LIMIT]==2&&t.choice[TORRENT_CONNECTIONS]==0&&t.choice[TORRENT_ENCRYPTION]==2);
     assert(parseTorrentSettings(torrentSettingsText(t)).choice[TORRENT_UP_LIMIT]==2);
     torrent_options o=torrentOptions(TorrentSettings());assert(o.upload==1&&o.up_limit==0&&o.down_limit==0&&o.max_conn==60&&o.dht==1&&o.port_forward==1&&o.encryption==0&&o.seed_mode==0&&o.direct_streams==6);
     t=parseTorrentSettings("active=2\nupload=1\n");o=torrentOptions(t);assert(t.choice[TORRENT_DIRECT_STREAMS]==0&&o.direct_streams==6);
     t=TorrentSettings();t.choice[TORRENT_DIRECT_STREAMS]=3;o=torrentOptions(t);assert(o.direct_streams==16&&t.label(TORRENT_DIRECT_STREAMS)=="16");
     t=parseTorrentSettings("package-source=1\ninstall-cleanup=1\nunknown-setting=1\n");assert(t.choice[TORRENT_PACKAGE_SOURCE]==1&&t.choice[TORRENT_INSTALL_CLEANUP]==1);
     assert(parseTorrentSettings("package-source=2\ninstall-cleanup=-1\n").choice[TORRENT_PACKAGE_SOURCE]==0&&parseTorrentSettings("package-source=2\ninstall-cleanup=-1\n").choice[TORRENT_INSTALL_CLEANUP]==0);
     assert(parseTorrentSettings(torrentSettingsText(t)).choice[TORRENT_PACKAGE_SOURCE]==1&&parseTorrentSettings(torrentSettingsText(t)).choice[TORRENT_INSTALL_CLEANUP]==1);
     assert(o.no_peers_minutes==10&&o.stall_minutes==30);t=TorrentSettings();t.choice[TORRENT_NO_PEERS]=1;t.choice[TORRENT_STALL]=3;o=torrentOptions(t);assert(o.no_peers_minutes==5&&o.stall_minutes==120);assert(parseTorrentSettings(torrentSettingsText(t)).choice[TORRENT_STALL]==3);
     t=TorrentSettings();t.choice[TORRENT_SEED]=1;o=torrentOptions(t);assert(o.seed_mode==1&&o.seed_value==100);
     t.choice[TORRENT_SEED]=4;t.choice[TORRENT_UP_LIMIT]=3;t.choice[TORRENT_CONNECTIONS]=2;o=torrentOptions(t);assert(o.seed_mode==2&&o.seed_value==120&&o.up_limit==1024*1024&&o.max_conn==40);
     t.choice[TORRENT_CONNECTIONS]=1;assert(torrentOptions(t).max_conn==100);
     t.choice[TORRENT_CONNECTIONS]=5;assert(torrentOptions(t).max_conn==0&&t.label(TORRENT_CONNECTIONS)=="Unlimited");
     t.choice[TORRENT_UPLOAD]=1;o=torrentOptions(t);assert(!o.upload&&o.seed_mode==0);}
    ui.settingsSelected=SETTING_ARTWORK;ui.action(CONFIRM);assert(!ui.officialArt&&ui.artworkChanged);ui.artworkChanged=false;ui.action(CONFIRM);assert(ui.officialArt);
    ui.settingsSelected=SETTING_REFRESH;ui.action(CONFIRM);assert(ui.refreshRequest);ui.refreshRequest=false;ui.action(BACK);assert(!ui.settings);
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
    ui.jobs={other,queued};
    ui.action(CONFIRM);assert(ui.tab==TAB_DOWNLOADS&&!ui.detail&&!ui.sourcePicker&&ui.selectedJob()==81);
    ui.jobs.clear();ui.action(BACK);
    // Download queue: Settings stays closed, only finished downloads install, Square cancels and deletes.
    ui.action(TAB_PREV);assert(ui.tab==TAB_DOWNLOADS);ui.action(SETTINGS);assert(!ui.settings&&ui.torrentSettings&&ui.dialogOpen()&&ui.tab==TAB_DOWNLOADS&&ui.torrentSelected==0);ui.action(CONFIRM);assert(ui.torrent.activeDownloads()==3);ui.action(SETTINGS);assert(!ui.torrentSettings&&!ui.settings&&ui.tab==TAB_DOWNLOADS);ui.torrent=TorrentSettings();saveTorrentSettings("build/test-data",ui.torrent);ui.action(SEARCH);assert(!ui.installPicker);
    ui.updateWorkerOptions(workerView(WorkerInstallState::Missing, false));
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Install);
    ui.action(CONFIRM);assert(ui.installPicker&&ui.installScanRequest&&!ui.startWorker);ui.action(BACK);
    ui.installScanRequest=false;
    ui.updateWorkerOptions(workerView(WorkerInstallState::Unknown, false));
    assert(ui.workerActions==std::vector<WorkerAction>{WorkerAction::Test});
    ui.updateWorkerOptions(workerView(WorkerInstallState::Current, true));
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Pause);
    ui.action(CONFIRM);assert(ui.pauseWorker&&!ui.workerMenu);ui.pauseWorker=false;
    ui.updateWorkerOptions(workerView(WorkerInstallState::Current, false));
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Start);
    ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.confirmWorkerRemoval&&ui.confirmedWorkerAction==WorkerAction::Reinstall);
    ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.uninstallWorker&&ui.reinstallWorker);ui.uninstallWorker=ui.reinstallWorker=false;
    ui.action(MANAGE);ui.action(DOWN);ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.confirmWorkerRemoval&&!ui.uninstallWorker&&ui.menuChoice==0);
    ui.action(CONFIRM);assert(ui.workerMenu&&!ui.uninstallWorker);
    ui.action(CONFIRM);ui.action(DOWN);ui.action(CONFIRM);
    assert(ui.uninstallWorker&&!ui.reinstallWorker&&!ui.confirmWorkerRemoval);ui.uninstallWorker=false;
    ui.updateWorkerOptions(workerView(WorkerInstallState::Different, false));
    ui.action(MANAGE);assert(ui.workerActions.front()==WorkerAction::Reinstall);ui.action(BACK);
    // Installed but not verified after a restart: Start is offered first, then Reinstall. While running, Pause
    // comes first, Stop (Exit) is offered, and no Start row is shown.
    ui.updateWorkerOptions(workerView(WorkerInstallState::Installed, false));
    assert(ui.workerActions.front()==WorkerAction::Start);
    assert(std::find(ui.workerActions.begin(), ui.workerActions.end(), WorkerAction::Reinstall)!=ui.workerActions.end());
    ui.updateWorkerOptions(workerView(WorkerInstallState::Installed, true));
    assert(std::find(ui.workerActions.begin(), ui.workerActions.end(), WorkerAction::Start)==ui.workerActions.end());
    assert(std::find(ui.workerActions.begin(), ui.workerActions.end(), WorkerAction::Exit)!=ui.workerActions.end());
    assert(ui.workerActions.front()==WorkerAction::Pause);
    ui.updateWorkerOptions(workerView(WorkerInstallState::Installed, false));
    ui.workerStarting=true;
    ui.action(TAB_NEXT);ui.action(MANAGE);ui.action(CONFIRM);
    assert(ui.tab==TAB_DOWNLOADS&&!ui.workerMenu&&!ui.startWorker);
    ui.workerStarting=false;
    DownloadRow running;running.id=2;running.state=DownloadState::Active;ui.jobs.push_back(running);ui.action(SEARCH);assert(!ui.installPicker);ui.jobs.clear();
    DownloadRow completed;completed.id=1;completed.state=DownloadState::Complete;ui.jobs.push_back(completed);ui.action(SEARCH);assert(ui.installPicker&&ui.installScanRequest&&ui.installJob==1);InstallPackage package;package.path="/generated/base.pkg";ui.packages.push_back(package);ui.installLoading=false;ui.action(CONFIRM);assert(ui.installSubmitRequest);ui.action(BACK);assert(!ui.installPicker);
    ui.action(FAVORITE);ui.menuChoice=1;ui.action(CONFIRM);assert(ui.cancelRequest&&ui.cancelJob==1&&ui.jobs.empty()&&ui.deletingJobs.count(1));ui.cancelRequest=false;
    ui.jobs.push_back(completed);ui.hideDeletedJobs();assert(ui.jobs.empty());
    DownloadRow failed=completed;failed.state=DownloadState::Failed;failed.error="Could not delete downloaded files: busy";ui.jobs.push_back(failed);ui.hideDeletedJobs();assert(ui.jobs.size()==1);
    ui.jobs.clear();ui.hideDeletedJobs();assert(ui.deletingJobs.empty());
    ui.action(BACK);assert(ui.tab==TAB_ALL);ui.action(TAB_NEXT);assert(ui.tab==TAB_FAVORITES&&ui.visible.empty());ui.action(TAB_PREV);assert(ui.tab==TAB_ALL);ui.action(SORT);assert(ui.sort==1);for(int i=0;i<3;++i)ui.action(SORT);assert(ui.sort==0);
    remove("build/test-data/settings.txt");remove("build/test-data/settings.txt.tmp");remove("build/test-data/debrid-keys.txt");
    // Circle on the main screen: first back to All games, then the exit menu; its choices are reported to the application.
    ui.keyboard=false;ui.detail=false;ui.query.clear();ui.tab=TAB_ALL;ui.exitMenu=false;ui.exitRequest=false;
    ui.action(BACK);assert(ui.exitRequest&&!ui.exitMenu);
    ui.exitRequest=false;ui.tab=TAB_FAVORITES;ui.action(BACK);assert(ui.tab==TAB_ALL&&!ui.exitRequest);
    ui.action(BACK);assert(ui.exitRequest);ui.exitRequest=false;
    ui.exitMenu=true;ui.menuChoice=0;ui.action(CONFIRM);assert(ui.quitRequest&&!ui.exitMenu&&!ui.stopAndQuitRequest);ui.quitRequest=false;
    ui.exitMenu=true;ui.menuChoice=0;ui.action(DOWN);assert(ui.menuChoice==1);ui.action(CONFIRM);assert(ui.stopAndQuitRequest&&!ui.exitMenu&&!ui.quitRequest);ui.stopAndQuitRequest=false;
    ui.exitMenu=true;ui.menuChoice=0;ui.action(DOWN);ui.action(DOWN);ui.action(DOWN);assert(ui.menuChoice==2);ui.action(CONFIRM);assert(!ui.exitMenu&&!ui.quitRequest&&!ui.stopAndQuitRequest);
    ui.exitMenu=true;ui.action(BACK);assert(!ui.exitMenu&&!ui.quitRequest&&!ui.stopAndQuitRequest);
    // Install update: once a package is saved, the Settings row opens the dialog instead of checking again.
    // Close NULL_store quits cleanly; Open PS4 Settings is a single request (Application makes the call).
    ui.settings=true;ui.settingsSelected=SETTING_UPDATE;ui.updateSaved=true;ui.updateAvailable=false;
    ui.action(CONFIRM);assert(ui.updateInstallDialog&&!ui.updateRequest&&ui.updateInstallChoice==0);
    ui.action(BACK);assert(!ui.updateInstallDialog&&!ui.quitRequest&&!ui.updateSettingsRequest);
    ui.action(CONFIRM);ui.action(CONFIRM);assert(ui.quitRequest&&!ui.updateInstallDialog);ui.quitRequest=false;
    ui.action(CONFIRM);ui.action(DOWN);ui.action(CONFIRM);assert(ui.updateSettingsRequest&&!ui.quitRequest);
    ui.updateSettingsRequest=false;ui.updateSettingsTried=true;ui.action(CONFIRM);
    assert(!ui.updateSettingsRequest&&ui.updateInstallDialog&&ui.updateSettingsNote==StoreState::SettingsNote::Repeat);
    ui.action(DOWN);ui.action(DOWN);ui.action(CONFIRM);assert(!ui.updateInstallDialog&&!ui.quitRequest);
    ui.updateSaved=false;ui.action(CONFIRM);assert(!ui.updateInstallDialog&&ui.updateRequest);ui.updateRequest=false;
    ui.updateSaved=true;ui.updateAvailable=true;ui.action(CONFIRM);assert(!ui.updateInstallDialog&&ui.updateRequest);ui.updateRequest=false;
    ui.updateAvailable=false;ui.updateSettingsTried=false;ui.updateSettingsNote=StoreState::SettingsNote::None;ui.settings=false;
    std::cout<<"Catalog parser, round trip, source restriction, settings, search, navigation, sorting and the download queue passed ("<<games.size()<<" games).\n";
}
