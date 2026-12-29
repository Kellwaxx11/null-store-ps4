#define PORTAL_HOST
#include "../src/sony_art.h"
#include <cassert>
#include <cstring>
#include <iostream>

static int calls = 0;
static std::string lastUrl;
static bool fetchOk(const std::string& url, std::string& out, size_t, const std::string&)
{
    calls++;
    lastUrl = url;
    if (url.find("BR/pt") != std::string::npos) {
        out = "{\"images\":[{\"type\":10,\"url\":\"https://vulcan.dl.playstation.net/img/rnd/202011/1021/icon.png\"},"
              "{\"type\":12,\"url\":\"https://vulcan.dl.playstation.net/img/rnd/202010/2217/background.png\"},"
              "{\"type\":13,\"url\":\"https://vulcan.dl.playstation.net/img/rnd/202010/2217/logo.png\"}]}";
        return true;
    }
    return false; // the US fallback never answers here
}

int main()
{
    using ns::sony::isBypassHost;
    assert(isBypassHost("https://store.playstation.com/store/api/x"));
    assert(isBypassHost("https://vulcan.dl.playstation.net/img/rnd/x.png"));
    assert(isBypassHost("https://apollo2.dl.playstation.net/cdn/UP0006/x.jpg"));
    assert(isBypassHost("https://image.api.playstation.com/vulcan/ap/rnd/x.jpg"));
    assert(!isBypassHost("https://cdn.orbispatches.com/titles/x_icon0.webp"));
    assert(!isBypassHost("https://ps4torrent.net/x"));
    assert(!isBypassHost("http://store.playstation.com/x")); // https only
    assert(!isBypassHost("https://store.playstation.com.evil.net/x"));

    using ns::sony::isSonyPictureAddress;
    assert(isSonyPictureAddress("https://vulcan.dl.playstation.net/ap/rnd/202407/0401/670c294.png"));
    assert(!isSonyPictureAddress("https://cdn.orbispatches.com/titles/CUSA00001_icon0.webp"));
    assert(!isSonyPictureAddress("https://vulcan.dl.playstation.net/../etc"));

    // A real container answer: type 10 is the icon, type 12 the background,
    // the old http:// scheme is upgraded, types 0/13 are not what we take.
    ns::sony::Art art = ns::sony::artFromContainer(
        "{\"id\":\"UP9000-CUSA00900_00-BLOODBORNE000000\",\"images\":["
        "{\"type\":10,\"url\":\"https://vulcan.dl.playstation.net/img/rnd/202011/0713/WSZq.png\"},"
        "{\"type\":12,\"url\":\"https://vulcan.dl.playstation.net/img/rnd/202010/2614/DbHk.png\"},"
        "{\"type\":13,\"url\":\"http://vulcan.dl.playstation.net/img/rnd/202010/2614/anWz.png\"}]}");
    assert(art.icon == "https://vulcan.dl.playstation.net/img/rnd/202011/0713/WSZq.png");
    assert(art.background == "https://vulcan.dl.playstation.net/img/rnd/202010/2614/DbHk.png");

    // Only type 10: no background. Only type 13 (logo): nothing usable.
    art = ns::sony::artFromContainer(
        "{\"images\":[{\"type\":10,\"url\":\"https://image.api.playstation.com/vulcan/ap/rnd/x.png\"}]}");
    assert(art.icon == "https://image.api.playstation.com/vulcan/ap/rnd/x.png" && art.background.empty());
    art = ns::sony::artFromContainer(
        "{\"images\":[{\"type\":13,\"url\":\"https://vulcan.dl.playstation.net/img/rnd/x.png\"}]}");
    assert(art.icon.empty() && art.background.empty());

    // Foreign or malformed picture servers are never accepted.
    art = ns::sony::artFromContainer(
        "{\"images\":[{\"type\":10,\"url\":\"https://evil.example.com/x.png\"}]}");
    assert(art.icon.empty() && art.background.empty());
    art = ns::sony::artFromContainer("{\"images\":[{\"type\":10,\"url\":\"https://vulcan.dl.playstation.net/..%2F..\"}]}");
    assert(art.icon.empty() && art.background.empty());

    // titleArt: the BR store answers first; the API address carries the title.
    ns::sony::Art found;
    assert(ns::sony::titleArt(fetchOk, "CUSA07408", found));
    assert(calls == 1);
    assert(lastUrl == "https://store.playstation.com/store/api/chihiro/00_09_000/titlecontainer/BR/pt/999/CUSA07408_00");
    assert(found.icon == "https://vulcan.dl.playstation.net/img/rnd/202011/1021/icon.png");
    assert(found.background == "https://vulcan.dl.playstation.net/img/rnd/202010/2217/background.png");

    const auto media = ns::sony::mediaFromContainer(R"({
        "mediaList": {
            "screenshots": [
                {"type":"SCREENSHOT","url":"http:\/\/apollo2.dl.playstation.net\/cdn\/game.jpg"},
                {"url":"https://apollo2.dl.playstation.net/cdn/game.jpg"},
                {"url":"https://example.org/external.jpg"},
                {"url":"https://vulcan.dl.playstation.net/img/game2.jpg"},
                {"url":"https://vulcan.dl.playstation.net/img/game3.jpg"},
                {"url":"https://vulcan.dl.playstation.net/img/game4.jpg"}
            ],
            "previews": [
                {"url":"https://vulcan.dl.playstation.net/gameplay.mp4"},
                {"url":"https://vulcan.dl.playstation.net.trusted.example/trailer.mp4"},
                {"url":"https://apollo2.dl.playstation.net/PREVIEW_TRAILER_VIDEO.mp4"}
            ]
        }
    })");
    assert(media.screenshots.size() == 3);
    assert(media.screenshots[0] == "https://apollo2.dl.playstation.net/cdn/game.jpg");
    assert(media.screenshots[2] == "https://vulcan.dl.playstation.net/img/game3.jpg");
    assert(ns::sony::isPreviewAddress("https://vulcan.dl.playstation.net/" + std::string(240, 'a') + ".mp4"));
    assert(media.preview == "https://apollo2.dl.playstation.net/PREVIEW_TRAILER_VIDEO.mp4");
    assert(ns::sony::mediaFromContainer(R"({"mediaList":{"previews":[{"url":"https://vulcan.dl.playstation.net/stream.m3u8"}]}})").empty());
    assert(ns::sony::mediaFromContainer("{malformed").empty());

    // Search by name: the game's name inside a release name.
    using ns::sony::searchQuery;
    assert(searchQuery("Shadow.of.the.Colossus.iNTERNAL.PS4-PRELUDE") == "Shadow of the Colossus");
    assert(searchQuery("[PS4] The Last Guardian PS4 - DUPLEX") == "The Last Guardian");
    assert(searchQuery("God.of.War.III.Remastered-CUSA01623") == "God of War III Remastered");
    assert(searchQuery("Minecraft [PS4] (RUS)") == "Minecraft");
    assert(searchQuery("God.of.War.III.Remastered.PS4-CUSA01623") == "God of War III Remastered");
    assert(searchQuery("Project CARS 2 (CUSA09493) PS4 5.05.pkg") == "Project CARS 2");
    assert(searchQuery("HITMAN.3.Incl.Update.v1.08.and.DLC.PS4-DUPLEX") == "HITMAN 3");
    assert(searchQuery("DiRT.Rally.2.0.PS4-DUPLEX") == "DiRT Rally 2.0");
    assert(searchQuery("PS4 Dump") == "" && searchQuery("") == "" && searchQuery(std::string(200, 'a')) == "");
    const auto queries = ns::sony::searchQueries("Bloodborne.Game.of.the.Year.Edition.PS4-PRELUDE");
    assert(queries.size() == 2 && queries[0] == "Bloodborne Game of the Year Edition" && queries[1] == "Bloodborne");
    assert(ns::sony::searchQueries("Tekken 7 PS4").size() == 1);
    assert(ns::sony::searchURL("God of War: III", "US/en") ==
           "https://store.playstation.com/store/api/chihiro/00_09_000/tumbler/US/en/999/God%20of%20War%3A%20III?suggested_size=10&mode=game");

    // The first PS4 game whose name agrees with the query gives the title ID.
    const std::string searchAnswer =
        "{\"links\":["
        "{\"name\":\"Bloodborne\xE2\x84\xA2 - Messenger Top Hat DLC\",\"id\":\"UP9000-CUSA00900_00-SPDLCMESSENGER01\",\"playable_platform\":[\"PS4\xE2\x84\xA2\"],\"top_category\":\"add_on\"},"
        "{\"name\":\"Bloodborne 2\",\"id\":\"UP9000-NPUA00001_00-X\",\"playable_platform\":[\"PS3\xE2\x84\xA2\"],\"top_category\":\"downloadable_game\"},"
        "{\"name\":\"FIFA 20\",\"id\":\"UP0006-CUSA15545_00-FIFAFOOTBALL2020\",\"playable_platform\":[\"PS4\xE2\x84\xA2\"],\"top_category\":\"downloadable_game\"},"
        "{\"name\":\"Bloodborne\xE2\x84\xA2\",\"id\":\"UP9000-CUSA00900_00-BLOODBORNE000000\",\"playable_platform\":[\"PS4\xE2\x84\xA2\"],\"top_category\":\"downloadable_game\"}]}";
    using ns::sony::titleIdFromSearch;
    assert(titleIdFromSearch(searchAnswer, "Bloodborne") == "CUSA00900");
    assert(titleIdFromSearch(searchAnswer, "Bloodborne Game of the Year Edition") == "CUSA00900");
    assert(titleIdFromSearch(searchAnswer, "FIFA 19") == "" && titleIdFromSearch(searchAnswer, "FIFA 20") == "CUSA15545");
    assert(titleIdFromSearch(searchAnswer, "") == "" && titleIdFromSearch("<html>", "Bloodborne") == "" &&
           titleIdFromSearch("{\"links\":[]}", "Bloodborne") == "");
    // The store is asked per query and region until one answers with a match.
    static int asked;
    asked = 0;
    bool answered = false;
    assert(ns::sony::searchTitleId([](const std::string& url, std::string& out, size_t, const std::string&) {
        ++asked;
        if (url.find("/GB/en/") == std::string::npos || url.find("/Bloodborne?") == std::string::npos) return false;
        out = "{\"links\":[{\"name\":\"Bloodborne\",\"id\":\"EP9000-CUSA00207_00-BLOODBORNE000000\",\"playable_platform\":[\"PS4\"],\"top_category\":\"downloadable_game\"}]}";
        return true;
    }, "Bloodborne.Game.of.the.Year.Edition.PS4-PRELUDE", answered) == "CUSA00207");
    assert(answered && asked == 4);
    assert(ns::sony::searchTitleId([](const std::string&, std::string&, size_t, const std::string&) { return false; },
                                   "Tekken 7 PS4", answered) == "" && !answered);

    // A release that names its title ID needs no store search.
    calls = 0;
    assert(ns::sony::releaseTitleId("God.of.War.III.Remastered-CUSA01623") == "CUSA01623");
    assert(ns::sony::releaseTitleId("Dark.Souls.III.GOTY.MULTI-PRELUDE").empty());
    assert(ns::sony::releaseTitleId("XCUSA01623").empty() && ns::sony::releaseTitleId("CUSA0162").empty());
    assert(ns::sony::searchTitleId(fetchOk, "God.of.War.III.Remastered-CUSA01623", answered) == "CUSA01623" && answered);
    assert(calls == 0);

    std::cout << "Sony store art parsing, host routing and region fallback passed.\n";
}
