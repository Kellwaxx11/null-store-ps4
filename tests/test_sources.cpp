#define PORTAL_HOST
#include "../src/sources.h"
#include "../src/game_details.h"
#include <cassert>
#include <iostream>

static void expectOne(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << "\n"; assert(false); }
}

int main() {
    const auto& builtins = builtInSources();
    assert(sourceSnapshot()->items.size() == 8);
    assert(builtins.listingURL(2, 2) == "https://gametorrent.org/category/playstation-4/page/2/");
    assert(builtins.listingURL(3, 2) == "https://love-games1.net/load/igry_dlja_konsolej/igry_dlja_playstation_4/42-2");
    auto first = parseListingWith(builtins,
        R"(<a class="item grid-item" href="/746-game.html"><div class="item__meta"><span>1997</span><span>458 MB</span></div><div class="item__title">Game</div></a>)", 1);
    assert(first.size()==1 && first[0].id==746 && first[0].year=="1997" && first[0].size=="458 MB");
    auto second = parseListingWith(builtins,
        R"(<article class="shortstory-item"><a href="/category/playstation-4/137-game.html"><h2 class="title">Game</h2><div class="year">2026 •</div><img data-src="/cover.jpg"></a></article>)", 2);
    assert(second.size()==1 && second[0].id==1000000137 && second[0].year=="2026" && second[0].image=="https://gametorrent.org/cover.jpg");
    auto third = parseListingWith(builtins,
        R"(<div id="entryID93"><div class="titl"><a href="/load/igry_dlja_konsolej/igry_dlja_playstation_4/game/42-1-0-93">Game</a></div><p>Размер: 2 GB</p></div>)", 3);
    assert(third.size()==1 && third[0].id==1500000093 && third[0].size=="2 GB");
    assert(builtInLastPage("/42-5 /42-1-0-94 /42-25", SourceKind::LoveGames)==25);
    auto files = parseDownloadLinksWith(builtins,
        R"(<b class="dl__title">Base game</b><a class="dl__btn" href="/base.torrent">Get</a><a data-gt-gated="1" href="/other.torrent">Get</a>)", 1);
    assert(files.size()==1 && files.front().title=="Base game");
    const std::string magnetHash = "0123456789abcdef0123456789abcdef01234567";
    auto magnets = parseDownloadLinksWith(builtins,
        "<a href=\"magnet:?xt=urn:btih:" + magnetHash + "&amp;dn=Game&amp;tr=udp%3A%2F%2Ftracker.example%3A1337\">Magnet</a>"
        "<a href=\"magnet:?xt=urn:btih:" + magnetHash + "&amp;dn=Game&amp;tr=udp%3A%2F%2Ftracker.example%3A1337\">Again</a>"
        "<a data-gt-gated=\"1\" href=\"magnet:?xt=urn:btih:" + magnetHash + "\">Gated</a>"
        "<a href=\"magnet:?dn=no-hash\">Broken</a><a href=\"https://elsewhere.example/a.torrent\">Offsite</a>", 1);
    assert(magnets.size()==1 && magnets.front().title=="Magnet");
    assert(magnets.front().url=="magnet:?xt=urn:btih:" + magnetHash + "&dn=Game&tr=udp%3A%2F%2Ftracker.example%3A1337");
    assert(isMagnetLink(magnets.front().url) && !isMagnetLink("magnet:?dn=x") && !isMagnetLink("https://ps4torrent.net/a.torrent"));

    SourceTable table;
    std::string error;
    expectOne(parseSourcesJSON(readFile("tests/fixtures/sources.json"), table, error), error.c_str());
    expectOne(table.items.size() == 1, "one source parsed");
    expectOne(table.items[0].id == "example", "slug kept");
    expectOne(table.items[0].shape.imageAttributes.size() == 2, "image attribute defaults kept");
    expectOne(table.items[0].shape.blocked.size() == 1, "blocked rule parsed");
    replaceSources(table);

    auto details = parseListingDetails(
        R"(<meta name="nullstore-description" content="A translated game description."><meta name="nullstore-field" data-label="Version" content="1.02"><meta name="nullstore-field" data-label="Size" content="8.84 GB">)", 1);
    expectOne(details.description == "A translated game description." && details.version == "1.02" &&
              details.fields.size() == 2, "custom source exposes translated description and fields");
    replaceSources(builtins);
    auto builtInDetails = parseListingDetails(
        R"(<b>Версия игры:</b> 1.20<br><b>Код диска:</b> CUSA27305<br><b>Язык интерфейса:</b> Английский<br><b>Описание:</b><p>First paragraph.</p><p>Second paragraph.</p><b>Дополнительная информация:</b> Credits)", 3);
    expectOne(builtInDetails.version == "1.20" && builtInDetails.titleId == "CUSA27305" &&
              builtInDetails.screen == "English" && builtInDetails.description == "First paragraph. Second paragraph.",
              "built-in Love Games details include fields and full description");
    replaceSources(table);

    auto bridged = parseListingWith(table,
        R"(<article class="card" data-nullstore-version="1.02" data-nullstore-size="8.84 GB"><a href="/rt/t/6955556/"><span class="card-title">Hitman: Blood Money HD</span></a><span class="card-size">8.84 GB</span></article>)",
        1);
    expectOne(bridged.size() == 1 && bridged[0].version == "1.02" && bridged[0].size == "8.84 GB",
              "custom source keeps the bridge version and size attributes");

    expectOne(sourceForURL("https://games.example.org/games/1.html") == 1, "own host recognised");
    expectOne(sourceForURL("https://www.games.example.org/games/1.html") == 1, "www host recognised");
    expectOne(sourceForURL("https://elsewhere.example/games/1.html") == 0, "foreign host rejected");
    expectOne(sourceForURL("http://games.example.org/games/1.html") == 0, "plain http rejected");
    expectOne(sourceForURL("https://games.example.org.attacker.test/x") == 0, "lookalike host rejected");
    expectOne(sourceURL("https://games.example.org/games/1.html"), "sourceURL agrees with table");

    expectOne(table.listingURL(1, 1) == "https://games.example.org/games/", "page one listing");
    expectOne(table.listingURL(1, 3) == "https://games.example.org/games/page/3/", "later page listing");
    Source single = table.items[0];
    single.pageListing.clear();
    auto singleSource = table; singleSource.items[0] = single; replaceSources(singleSource);
    expectOne(sourceSnapshot()->listingURL(1, 2).empty(), "no page template means no later pages");
    replaceSources(table);

    expectOne(table.resolve(1, "/art/1.jpg") == "https://games.example.org/art/1.jpg", "absolute path resolved");
    expectOne(table.resolve(1, "//cdn.example.org/a.jpg") == "https://cdn.example.org/a.jpg", "protocol-relative resolved");
    expectOne(table.resolve(1, "https://elsewhere.example/a.jpg") == "https://elsewhere.example/a.jpg", "absolute URL kept");

    auto games = parseListing(readFile("tests/fixtures/store-listing.html"), 1);
    expectOne(games.size() == 3, "offsite cards are skipped, artwork-less cards are kept");
    expectOne(games[0].title == "First Game", "title from selector");
    expectOne(games[0].url == "https://games.example.org/games/101-first-game.html", "card URL resolved");
    expectOne(games[0].image == "https://games.example.org/art/101.jpg", "data-src preferred");
    expectOne(games[0].size == "1.2 GB", "size from selector");
    expectOne(games[1].title == "Second Game & Friends", "entities decoded");
    expectOne(games[1].image == "https://games.example.org/art/102.jpg", "src fallback");
    expectOne(games[2].title == "No Artwork" && games[2].image.empty(), "card without artwork still lists");
    expectOne(games[0].id != games[1].id, "ids differ");
    expectOne(games[0].id == stableGameId(games[0].url), "id is stable for a URL");

    auto again = parseListing(readFile("tests/fixtures/store-listing.html"), 1);
    expectOne(again.size() == games.size() && again[0].id == games[0].id, "repeat parse is stable");

    auto links = parseDownloadLinks(readFile("tests/fixtures/store-detail.html"), 1);
    expectOne(links.size() == 2, "locked, offsite, plain and duplicate anchors dropped");
    expectOne(links[0].url == "https://games.example.org/files/first-game.torrent", "class link kept");
    expectOne(links[1].url == "https://games.example.org/index.php?do=download&id=101", "marker link kept");
    expectOne(links[1].title == "Mirror", "anchor text becomes the label");

    std::string round = sourcesToJSON(table);
    SourceTable reloaded;
    expectOne(parseSourcesJSON(round, reloaded, error), error.c_str());
    expectOne(reloaded.items.size() == table.items.size(), "round trip keeps count");
    expectOne(reloaded.items[0].shape.linkClasses == table.items[0].shape.linkClasses, "round trip keeps classes");
    expectOne(reloaded.items[0].base == table.items[0].base, "round trip keeps base");

    SourceTable empty;
    expectOne(!parseSourcesJSON("{", empty, error), "truncated JSON rejected");
    expectOne(!parseSourcesJSON("{\"sources\":{}}", empty, error), "non-array sources rejected");
    expectOne(!parseSourcesJSON("{\"sources\":[{\"base\":\"http://x.test\",\"shape\":{\"item\":\".c\"}}]}", empty, error), "http base rejected");
    expectOne(parseSourcesJSON("{\"sources\":[{\"id\":\"local\",\"label\":\"Local bridge\",\"base\":\"http://192.168.1.40:8099\",\"shape\":{\"item\":\".card\"}}]}", empty, error), "private LAN HTTP source accepted");
    expectOne(empty.items.size() == 1, "local HTTP source parsed");
    replaceSources(empty);
    expectOne(sourceForURL("http://192.168.1.40:8099/games/") == 1, "private HTTP source URLs are owned");
    expectOne(sourceForURL("https://192.168.1.40:8099/games/") == 0, "HTTP source does not accept HTTPS alias");
    expectOne(!parseSourcesJSON("{\"sources\":[{\"base\":\"http://8.8.8.8\",\"shape\":{\"item\":\".c\"}}]}", empty, error), "public HTTP source rejected");
    expectOne(!parseSourcesJSON("{\"sources\":[{\"base\":\"http://localhost:8099\",\"shape\":{\"item\":\".c\"}}]}", empty, error), "console-localhost source rejected");
    expectOne(parseSourcesJSON("{\"sources\":[{\"id\":\"local-mdns\",\"label\":\"Local bridge\",\"base\":\"http://yazan-minipc.local:8099\",\"shape\":{\"item\":\".card\"}}]}", empty, error), "private .local HTTP source accepted");
    replaceSources(empty);
    expectOne(sourceForURL("http://yazan-minipc.local:8099/games/") == 1, ".local HTTP source URLs are owned without a prefix");
    expectOne(sourceSnapshot()->resolve(1, "//yazan-minipc.local:8099/games/") ==
              "http://yazan-minipc.local:8099/games/", ".local source keeps HTTP for protocol-relative links");
    expectOne(!parseSourcesJSON("{\"sources\":[{\"base\":\"http://yazan-minipc.loca:8099\",\"shape\":{\"item\":\".c\"}}]}", empty, error), "incomplete .local hostname rejected");
    replaceSources(table);
    expectOne(!parseSourcesJSON("{\"sources\":[{\"base\":\"https://x.test\"}]}", empty, error), "missing shape rejected");
    expectOne(parseSourcesJSON("{\"sources\":[]}", empty, error), "empty source list allowed");
    expectOne(empty.items.empty(), "empty table stays empty");

    JValue parsed;
    expectOne(jsonParse("{\"a\":[1,true,\"x\\u00e9\\n\"],\"b\":{\"c\":null}}", parsed), "json parser accepts mixed values");
    expectOne(parsed.list("a") && parsed.list("a")->items.size() == 3, "json array parsed");
    expectOne(parsed.list("a")->items[2].text == "x\xc3\xa9\n", "json unicode and escape decoded");

    replaceSources({});
    expectOne(parseListing(readFile("tests/fixtures/store-listing.html"), 1).empty(), "no sources means no games");
    {
        // BitSearch: a built-in source read by its shape; the game page offers a magnet.
        const int bit = builtins.indexForId("bitsearch");
        assert(bit == 4 && builtins.at(bit)->kind == SourceKind::Listed);
        assert(builtins.listingURL(bit, 1) == "https://bitsearch.eu/search?q=ps4&category=6");
        assert(builtins.listingURL(bit, 3) == "https://bitsearch.eu/search?q=ps4&category=6&page=3");
        auto cards = parseListingWith(builtins,
            R"(<div class="torrent-result-card p-6"><div class="flex"><h3 class="text-base"> <a href="/torrent/5c39369ae4955f230abad2bb" class="hover">
 [PS4] Game One - GRP </a></h3><div class="meta"><span>11.99 GB</span></div></div></div>
<div class="torrent-result-card p-6"><h3><a href="https://elsewhere.example/torrent/1">Offsite</a></h3></div>
<div class="torrent-result-card p-6"><h3><a href="/torrent/5c0ccbaf107a220f225c3a58">Game.Two.PS4-GRP</a></h3></div>)", bit);
        assert(cards.size() == 2 && cards[0].title == "[PS4] Game One - GRP" && cards[1].title == "Game.Two.PS4-GRP");
        assert(cards[0].url == "https://bitsearch.eu/torrent/5c39369ae4955f230abad2bb" && cards[0].id != cards[1].id);
        auto offered = parseDownloadLinksWith(builtins,
            R"(<a href="magnet:?xt&#x3D;urn:btih:6549ED491BE4FFB5F29AE86B1E24FDA0E723C0A4&amp;dn&#x3D;Game&amp;tr&#x3D;udp%3A%2F%2Ftracker.example%3A1337%2Fannounce">Magnet</a>
<a href="/download/torrent/6549ED491BE4FFB5F29AE86B1E24FDA0E723C0A4?title=Game">Torrent</a><a href="https://other.example">Other</a>)", bit);
        assert(offered.size() == 1);
        assert(offered[0].url == "magnet:?xt=urn:btih:6549ED491BE4FFB5F29AE86B1E24FDA0E723C0A4&dn=Game&tr=udp%3A%2F%2Ftracker.example%3A1337%2Fannounce");
    }
    {
        // The Pirate Bay: JSON rows from the API; the hash of a row becomes a magnet.
        const int bay = builtins.indexForId("piratebay");
        assert(bay == 5 && builtins.at(bay)->kind == SourceKind::Api);
        assert(builtins.listingURL(bay, 1) == "https://apibay.org/q.php?q=ps4&cat=403");
        const std::string hash = "921C64B99DC8B78F3ECFC898CC8D1DE095236946";
        auto rows = parseListingWith(builtins,
            R"([{"id":"59565966","name":"Game.One.PS4-GRP","info_hash":")" + hash + R"(","size":"32665175307","seeders":"12"},
 {"id":14339003,"name":"Game Two [PS4]","info_hash":"0B5E8A0154278F1668AE9202EEA8CE8EBB919FB9","size":805000000},
 {"id":"59565966","name":"Duplicate","info_hash":")" + hash + R"(","size":"1"},
 {"id":"7","name":"Short hash","info_hash":"ABCD","size":"1"},
 {"id":"../8","name":"Bad id","info_hash":")" + hash + R"(","size":"1"},
 {"id":"0","name":"No results returned","info_hash":"0000000000000000000000000000000000000000","size":"0"},
 "junk", 5])", bay);
        assert(rows.size() == 2);
        assert(rows[0].title == "Game.One.PS4-GRP" && rows[0].size == "30.42 GB");
        assert(rows[0].url == "https://apibay.org/t.php?id=59565966" && builtins.owns(bay, rows[0].url));
        assert(rows[1].url == "https://apibay.org/t.php?id=14339003" && rows[1].size == "767.7 MB" && rows[0].id != rows[1].id);
        assert(parseListingWith(builtins, "<html>blocked</html>", bay).empty());
        assert(parseListingWith(builtins, "{\"id\":\"1\"}", bay).empty());
        auto magnet = parseDownloadLinksWith(builtins,
            R"({"id":59565966,"name":"Game One [PS4] & more","info_hash":")" + hash + R"(","size":1})", bay);
        assert(magnet.size() == 1 && magnet[0].title == "Game One [PS4] & more");
        assert(magnet[0].url.compare(0, 99, "magnet:?xt=urn:btih:" + hash + "&dn=Game%20One%20%5BPS4%5D%20%26%20more") == 0);
        assert(magnet[0].url.find("&tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce") != std::string::npos);
        assert(isMagnetLink(magnet[0].url));
        assert(parseDownloadLinksWith(builtins, R"({"id":"0","name":"x","info_hash":"0000000000000000000000000000000000000000"})", bay).empty());
        assert(parseDownloadLinksWith(builtins, "[]", bay).empty() && parseDownloadLinksWith(builtins, "<a href=\"magnet:?xt=urn:btih:" + hash + "\">m</a>", bay).empty());
    }
    {
        // Torrents-CSV: rows under "torrents", cursor paging, a game is found by name.
        const int csv = builtins.indexForId("torrentscsv");
        assert(csv == 6 && builtins.at(csv)->kind == SourceKind::Api);
        assert(builtins.listingURL(csv, 1) == "https://torrents-csv.com/service/search?q=ps4&size=25");
        assert(builtins.listingURL(csv, 2) == "https://torrents-csv.com/service/search?q=ps4&size=25&after={cursor}");
        const std::string one = "3e8243d43458ad4e18c51ca84bac01ace913c5ad", two = "0bb324a77b30c7ab2ca91625fe45a56b0a684e7e";
        const std::string page = R"({"torrents":[
 {"infohash":")" + one + R"(","name":"Game.One.PS4-GRP","size_bytes":31725721446,"seeders":165,"id":8864},
 {"infohash":")" + two + R"(","name":"Game.One.PS4-GRP","size_bytes":31532455813,"id":40946},
 {"infohash":"584513f71f73ef685b85782363060ee6294b562d","name":"Game Two [PS4] & DLC","size_bytes":2415070285,"id":3},
 {"infohash":"short","name":"Bad hash","size_bytes":1},
 {"infohash":")" + one + R"(","size_bytes":1}],"next":469898})";
        auto rows = parseListingWith(builtins, page, csv);
        assert(rows.size() == 2);  // the two releases of Game.One share a card
        assert(rows[0].title == "Game.One.PS4-GRP" && rows[0].size == "29.55 GB");
        assert(rows[0].url == "https://torrents-csv.com/service/search?q=Game.One.PS4-GRP&size=10");
        assert(rows[1].url == "https://torrents-csv.com/service/search?q=Game%20Two%20%5BPS4%5D%20%26%20DLC&size=10");
        assert(builtins.owns(csv, rows[1].url) && rows[0].id != rows[1].id && rows[1].size == "2.25 GB");
        assert(apiNextCursor(page) == "469898");
        assert(apiNextCursor(R"({"torrents":[],"next":null})").empty() && apiNextCursor("[]").empty());
        assert(apiNextCursor(R"({"next":"1&x=2"})").empty() && apiNextCursor("<html>").empty());
        assert(parseListingWith(builtins, R"({"torrents":[],"next":null})", csv).empty());
        assert(parseListingWith(builtins, R"({"error":"busy"})", csv).empty());
        auto versions = parseDownloadLinksWith(builtins, page, csv);
        assert(versions.size() == 3);  // the same hash is offered once
        assert(versions[0].title == "Game.One.PS4-GRP (29.55 GB)" && versions[1].title == "Game.One.PS4-GRP (29.37 GB)");
        assert(versions[0].url.compare(0, 60, "magnet:?xt=urn:btih:" + one) == 0 && isMagnetLink(versions[1].url));
        assert(versions[1].url.find(two) != std::string::npos);
        std::string many = "{\"torrents\":[";
        for (int i = 0; i < 30; ++i) {
            char hash[41];
            snprintf(hash, sizeof hash, "%040x", i + 1);
            many += std::string(i ? "," : "") + "{\"infohash\":\"" + hash + "\",\"name\":\"n\"}";
        }
        assert(parseDownloadLinksWith(builtins, many + "]}", csv).size() == 10);
    }
    {
        // BTDigg: listed by shape, result pages count from 0.
        const SourceTable& all = builtInSources();
        const int dig = all.indexForId("btdigg");
        assert(dig > 0 && all.at(dig)->kind == SourceKind::Listed);
        assert(all.listingURL(dig, 1) == "https://btdig.com/search?q=ps4+pkg&p=0&order=0");
        assert(all.listingURL(dig, 2) == "https://btdig.com/search?q=ps4+pkg&p=1&order=0");
        const std::string hash = "750dca485f53aa6180bdd487b5a6d6ff763b0f90";
        const auto rows = parseListingWith(all,
            "<div class=\"one_result\"><div><div class=\"torrent_name\"><a href=\"https://btdig.com/" + hash +
            "/ghost\">Ghost of Tsushima PS4 -PSN</a></div></div><div><span class=\"torrent_files\">84</span>"
            "<span class=\"torrent_size\">41.04 GB</span></div></div>"
            "<div class=\"one_result\"><div class=\"torrent_name\"><a href=\"https://elsewhere.example/x\">Off</a></div></div>", dig);
        assert(rows.size() == 1 && rows[0].title == "Ghost of Tsushima PS4 -PSN" && rows[0].size == "41.04 GB");
        assert(rows[0].url == "https://btdig.com/" + hash + "/ghost" && all.owns(dig, rows[0].url));
        const auto links = parseDownloadLinksWith(all,
            "<a href=\"magnet:?xt=urn:btih:" + hash + "&amp;dn=Ghost&amp;tr=udp://t.example:80\">Magnet</a>", dig);
        assert(links.size() == 1 && links[0].url == "magnet:?xt=urn:btih:" + hash + "&dn=Ghost&tr=udp://t.example:80");
        // The site prints the magnet address as the link text: it is no label.
        const auto bare = parseDownloadLinksWith(all,
            "<a href=\"magnet:?xt=urn:btih:" + hash + "\">magnet:?xt=urn:btih:" + hash + "</a>", dig);
        assert(bare.size() == 1 && bare[0].title == "Magnet 1");

        // BT4G: an RSS feed; games only, found again by name.
        const int b4 = all.indexForId("bt4g");
        assert(b4 > 0 && all.at(b4)->kind == SourceKind::Rss);
        assert(all.listingURL(b4, 1) == "https://bt4gprx.com/search?q=ps4+pkg&page=rss");
        // The feed has no pages: page N is the N-th search.
        assert(all.listingURL(b4, 3) == "https://bt4gprx.com/search?q=ps4+cusa&page=rss");
        assert(all.listingURL(b4, all.at(b4)->maxPages + 1).empty());
        const auto named = parseListingWith(all,
            "<item><title>Dino.Frontier.VR.PS4-DUPLEX.pkg</title><link>magnet:?xt=urn:btih:" + hash +
            "</link></item><item><title>%5BX%5D-Game-PS4.pkg?token=abc</title><link>magnet:?xt=urn:btih:" + hash +
            "</link></item>", b4);
        assert(named.size() == 1 && named[0].title == "Dino.Frontier.VR.PS4-DUPLEX");
        // A BTDigg address is the magnet: no page read is needed.
        const auto direct = linksFromPageURL(all, "https://btdig.com/" + hash + "/ghost", dig, "Ghost");
        assert(direct.size() == 1 && direct[0].title == "Ghost" &&
               direct[0].url.compare(0, 60, "magnet:?xt=urn:btih:" + hash) == 0);
        assert(linksFromPageURL(all, "https://btdig.com/search?q=ps4", dig, "x").empty());
        assert(linksFromPageURL(all, "https://btdig.com/" + hash + "x/ghost", dig, "x").empty());
        assert(linksFromPageURL(all, "https://bt4gprx.com/" + hash, b4, "x").empty());
        assert(indexTitleOk("Must Have") && !indexTitleOk("III") && !indexTitleOk("ok") && !indexTitleOk(" - . "));
        assert(all.at(dig)->index && all.at(dig)->maxPages == 10 && all.at(dig)->pageDelayMs == 1500);
        const std::string one = "magnet:?xt=urn:btih:d824208344f8378100096b273d6fb9a4c1b30668";
        const std::string feed =
            "<?xml version=\"1.0\"?><rss><channel><title>ps4</title><link>https://bt4gprx.com</link>"
            "<item><title>Dragons.Crown.Pro.PS4-DUPLEX</title><link>" + one + "&amp;dn=Dragons&amp;tr=udp%3A%2F%2Ft.example%3A80</link>"
            "<description><![CDATA[Dragons.Crown.Pro.PS4-DUPLEX<br>5.52GB<br>Archive file<br>d8]]></description></item>"
            "<item><title>wipeout-omega-collection-ps4-pc-port</title><link>" + one + "1</link></item>"
            "<item><title>Some.Movie.2020</title><link>" + one + "2</link></item>"
            "<item><title>Gang.Beast.PS4</title><link>https://bt4gprx.com/not-a-magnet</link></item>"
            "<item><title>Dragons.Crown.Pro.PS4-DUPLEX</title><link>" + one + "&amp;dn=Again</link></item>"
            "<item><title>Broken.PS4</title><link>" + one;
        const auto games = parseListingWith(all, feed, b4);
        assert(games.size() == 1 && games[0].title == "Dragons.Crown.Pro.PS4-DUPLEX" && games[0].size == "5.52 GB");
        assert(games[0].url == "https://bt4gprx.com/search?q=Dragons.Crown.Pro.PS4-DUPLEX&page=rss" && all.owns(b4, games[0].url));
        const auto magnets = parseDownloadLinksWith(all, feed, b4);
        assert(magnets.size() == 1 && magnets[0].url == one + "&dn=Dragons&tr=udp%3A%2F%2Ft.example%3A80");
        assert(magnets[0].title.find("5.52 GB") != std::string::npos);
        assert(parseListingWith(all, "<html>blocked</html>", b4).empty() && parseDownloadLinksWith(all, "", b4).empty());
        assert(rssSize("x<br>805.9MB<br>y") == "805.9 MB" && rssSize("x") == "" && rssSize("x<br>Archive") == "");
    }
    {
        // One torrent linked twice: one link with the trackers of both.
        std::vector<TorrentLink> links = {
            {"A", "magnet:?xt=urn:btih:ABCDEF0123456789ABCDEF0123456789ABCDEF01&dn=A&tr=udp%3A%2F%2Fone&tr=udp%3A%2F%2Ftwo"},
            {"File", "https://example.org/a.torrent"},
            {"B", "magnet:?xt=urn:btih:abcdef0123456789abcdef0123456789abcdef01&tr=udp%3A%2F%2Ftwo&tr=udp%3A%2F%2Fthree&dn=B"},
            {"C", "magnet:?xt=urn:btih:1111111111111111111111111111111111111111&tr=udp%3A%2F%2Fone"},
            {"File", "https://example.org/a.torrent"}};
        mergeMagnetTrackers(links);
        assert(links.size() == 4 && links[0].title == "A" && links[2].title == "C" && links[3].title == "File");
        assert(links[0].url == "magnet:?xt=urn:btih:ABCDEF0123456789ABCDEF0123456789ABCDEF01&dn=A&tr=udp%3A%2F%2Fone&tr=udp%3A%2F%2Ftwo&tr=udp%3A%2F%2Fthree");
        assert(::magnetHash("https://example.org/btih:x") == "" && ::magnetHash("magnet:?dn=x") == "");
    }
    std::cout << "Source model, generic listing, download detection, JSON round trip and rejection paths passed.\n";
}
