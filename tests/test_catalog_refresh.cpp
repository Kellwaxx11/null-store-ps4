// OpenOrbis declares these types in libkernel.h even when only using usleep.
#ifdef __APPLE__
typedef int pthread_barrier_t;
typedef int pthread_barrierattr_t;
#endif
#include "app/CatalogRefresh.cpp"
#include "ui/GameText.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

namespace {
const Game guide{882, "Как сбросить PS4 до заводских настроек", "", "",
                 "https://ps4torrent.net/882-kak-sbrosit-ps4-do-zavodskih-nastroek.html", ""};
const Game game{746, "Hard Reset Redux", "2016", "5 GB", "https://ps4torrent.net/746-hard-reset-redux.html", ""};
const std::string firstPage = R"(
    <a class="item" href="/882-kak-sbrosit-ps4-do-zavodskih-nastroek.html">
        <div class="item__title">Как сбросить PS4 до заводских настроек</div></a>
    <a class="item" href="/849-pochemu-ps4-ne-ustanavlivaet-pkg-fajl.html">
        <div class="item__title">Почему PS4 не устанавливает PKG-файл</div></a>
    <a class="item" href="/845-kakie-proshivki-podderzhivaet-goldhen-na-ps4.html">
        <div class="item__title">Какие прошивки поддерживает GoldHEN на PS4</div></a>
    <a class="item" rel="nofollow sponsored" href="/910-offer.html">
        <div class="item__title">Offer</div></a>
    <a class="item item--ad" href="/911-sale.html"><div class="item__title">Sale</div></a>
    <a href="/page/2/">2</a>)";
}

extern "C" int32_t sceKernelUsleep(uint32_t) { return 0; }

bool portalNetworkFetch(const std::string& url, std::string& html, size_t, const std::string&) {
    if (url == "https://ps4torrent.net/") html = firstPage;
    else if (url == "https://ps4torrent.net/page/2/") {
        html = R"(<a class="item" href="/746-hard-reset-redux.html"><span>2016</span><span>5 GB</span>
                  <div class="item__title">Hard Reset Redux</div></a>)";
    } else return false;
    return true;
}

int main() {
    const auto& sources = builtInSources();
    assert(ns::describe(guide).title == "PS4");
    std::set<int> excluded;
    assert(parseListingWith(sources, firstPage, 1, &excluded).empty());
    assert((excluded == std::set<int>{845, 849, 882, 910, 911}));
    auto other = guide;
    other.url = "https://ps4torrent.net/882-post.html";
    assert(nonGameListing(other, SourceKind::PS4Torrent));
    for (auto kind : {SourceKind::Custom, SourceKind::GameTorrent, SourceKind::LoveGames})
        assert(!nonGameListing(guide, kind));
    other = guide;
    other.year = "2024";
    assert(!nonGameListing(other, SourceKind::PS4Torrent));
    other.year.clear();
    other.size = "1 GB";
    assert(!nonGameListing(other, SourceKind::PS4Torrent));
    auto sparse = parseListingWith(sources, R"(
        <a class="item" href="/101-minecraft-playstation-4-edition.html"><div class="item__title">Minecraft: PlayStation 4 Edition</div></a>
        <a class="item" href="/102-how-to-survive.html"><div class="item__title">How to Survive</div></a>
        <a class="item" href="/103-sackboy.html"><div class="item__title">Sackboy (русская озвучка)</div></a>)", 1);
    assert(sparse.size() == 3 && loadCatalog(serialize(sparse)).size() == 3);

    char folder[] = "/tmp/nullstore-catalog-refresh-XXXXXX";
    assert(mkdtemp(folder));
    const std::string root = folder, combined = root + "/catalog.tsv", bundle = root + "/bundle.tsv";
    const auto provider = providerCachePath(root, 1);
    // Simulate pre-upgrade data in each provider, legacy, combined and bundled path.
    const auto old = serialize({guide, game});
    assert(saveQueue(root + "/catalog-provider-1.tsv", old));
    assert(providerCached(root, 1).size() == 1);
    assert(saveQueue(provider, old));
    assert(providerCached(root, 1).size() == 1);
    assert(writeFile(combined, old) && writeFile(bundle, old));
    auto rows = mergedCatalog(combined, sources, bundle);
    assert(rows.size() == 1 && rows[0].id == game.id);
    const Game promo{910, "Offer", "", "", "https://ps4torrent.net/910-offer.html", ""};
    assert(saveQueue(provider, serialize({guide, promo})));
    assert(writeFile(combined, serialize({guide, promo})));
    {
        ns::CatalogRefresh refresh(root);
        refresh.start(1, true);
        bool busy = true;
        std::string status;
        for (int i = 0; busy && i < 500; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            refresh.pollStatus(status, busy);
        }
        assert(!busy && refresh.pollCatalogue(rows));
        assert(rows.size() == 1 && rows.front().id == game.id);
    }
    // A guide-only first page must not hide the game on the next page, and
    // an old sponsored row must not be added back by the short-response merge.
    assert(loadQueue(provider) == serialize({game}));
    assert(readFile(combined) == serialize({game}));
    std::filesystem::remove_all(root);
    std::cout << "Article and ad filtering, sparse games, legacy caches and pagination passed.\n";
}
