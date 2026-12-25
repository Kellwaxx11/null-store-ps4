#include "app/CatalogRefresh.h"

#include <unordered_map>

#include <orbis/libkernel.h>

#include "network_ps4.h"
#include "providers.h"
#include "sources.h"
#include "json_lite.h"

namespace ns {

namespace {


bool fetchPage(const std::string& url, std::string& out)
{
    return sourceURL(url) && portalNetworkFetch(url, out, 4 * 1024 * 1024, "");
}

std::string sourceStatusURL(const SourceTable& sources, int source)
{
    const std::string listing = sources.listingURL(source, 1);
    const size_t scheme = listing.find("://");
    if (scheme == std::string::npos) return "";
    const size_t path = listing.find('/', scheme + 3);
    const std::string origin = path == std::string::npos ? listing : listing.substr(0, path);
    return origin + "/status/";
}

bool bridgeNeedsCookieUpdate(const SourceTable& sources, int source)
{
    const std::string statusURL = sourceStatusURL(sources, source);
    std::string response;
    if (statusURL.empty() || !fetchPage(statusURL, response)) return false;
    const json::Value status = json::parse(response);
    const json::Value& providers = status["sources"];
    for (const json::Value& provider : providers.items) {
        if (provider["auth_required"].truthy()) return true;
    }
    return false;
}

} // namespace

CatalogRefresh::CatalogRefresh(std::string dataPath) : data_(std::move(dataPath)) {}

CatalogRefresh::~CatalogRefresh()
{
    pthread_mutex_lock(&lock_);
    closing_ = true;
    interrupted_ = true;
    pthread_mutex_unlock(&lock_);
    if (joinable_) pthread_join(thread_, nullptr);
    pthread_mutex_destroy(&lock_);
}

void CatalogRefresh::setStatus(const std::string& text)
{
    pthread_mutex_lock(&lock_);
    message_ = text;
    pthread_mutex_unlock(&lock_);
}

void CatalogRefresh::publish(const std::vector<Game>& games, bool persist)
{
    if (persist && !games.empty()) writeFile(data_ + "/catalog.tsv", serialize(games));
    pthread_mutex_lock(&lock_);
    refreshed_ = games;
    ready_ = true;
    pthread_mutex_unlock(&lock_);
}

bool CatalogRefresh::pollStatus(std::string& current, bool& busy)
{
    pthread_mutex_lock(&lock_);
    busy = working_;
    const bool changed = !message_.empty() && message_ != current;
    if (changed) {
        current = message_;
    }
    pthread_mutex_unlock(&lock_);
    return changed;
}

bool CatalogRefresh::pollCatalogue(std::vector<Game>& games)
{
    pthread_mutex_lock(&lock_);
    const bool ready = ready_;
    if (ready) {
        games = refreshed_;
        ready_ = false;
    }
    pthread_mutex_unlock(&lock_);
    return ready;
}

void CatalogRefresh::start(int source, bool force, bool sourcesChanged)
{
    pthread_mutex_lock(&lock_);
    if (working_) {
        if (force || sourcesChanged) {
            source_ = source;
            forced_ = force;
            pending_ = true;
            interrupted_ = true;
            ready_ = false;
        }
        pthread_mutex_unlock(&lock_);
        return;
    }
    source_ = source;
    forced_ = force;
    working_ = true;
    pthread_mutex_unlock(&lock_);

    if (joinable_) pthread_join(thread_, nullptr);
    joinable_ = pthread_create(&thread_, nullptr, entry, this) == 0;
    if (!joinable_) {
        pthread_mutex_lock(&lock_);
        working_ = false;
        message_ = "Could not start the refresh. Try again.";
        pthread_mutex_unlock(&lock_);
    }
}

void* CatalogRefresh::entry(void* self)
{
    auto* refresh = static_cast<CatalogRefresh*>(self);
    for (;;) {
        refresh->run();
        pthread_mutex_lock(&refresh->lock_);
        const bool again = refresh->pending_ && !refresh->closing_;
        refresh->pending_ = false;
        if (again) refresh->interrupted_ = false;
        else refresh->working_ = false;
        pthread_mutex_unlock(&refresh->lock_);
        if (!again) break;
    }
    return nullptr;
}

void CatalogRefresh::run()
{
    const auto sources = sourceSnapshot();
    std::vector<Game> next = mergedCatalog(data_ + "/catalog.tsv", *sources, "/app0/assets/catalog.tsv");
    int updated = 0, cached = 0, unavailable = 0;
    bool cookieWarning = false;
    pthread_mutex_lock(&lock_);
    const int chosen = source_;
    const bool force = forced_;
    pthread_mutex_unlock(&lock_);

    // Check additions first, so a phone save can show new cards during a long built-in refresh.
    std::vector<int> order;
    for (int i = 1; i <= static_cast<int>(sources->items.size()); ++i)
        if (sources->at(i)->kind == SourceKind::Custom) order.push_back(i);
    for (int i = 1; i <= static_cast<int>(sources->items.size()); ++i)
        if (sources->at(i)->kind != SourceKind::Custom) order.push_back(i);
    for (int source : order) {
        if (interrupted_ || sources != sourceSnapshot()) return;
        if (!sources->at(source)->enabled || (chosen && source != chosen)) {
            continue;
        }
        if (sources->at(source)->kind == SourceKind::Custom && bridgeNeedsCookieUpdate(*sources, source)) {
            cookieWarning = true;
        }
        if (!force && providerCacheFresh(data_, source, time(nullptr), *sources)) {
            cached++;
            continue;
        }
        const auto& provider = *sources->at(source);
        const bool builtIn = provider.kind != SourceKind::Custom && provider.kind != SourceKind::Listed && provider.kind != SourceKind::Api &&
                             provider.kind != SourceKind::Rss;
        int pages = builtIn ? 1 : provider.maxPages;
        bool ok = true;
        std::vector<Game> part;
        std::set<int> ids;
        std::string cursor;
        std::unordered_map<int, const Game*> old;
        for (const auto& game : next) old.emplace(game.id, &game);
        const bool needsPreview = std::none_of(next.begin(), next.end(),
            [&](const Game& game) { return sources->owns(source, game.url); });
        for (int page = 1; page <= pages; page++) {
            if (interrupted_ || sources != sourceSnapshot()) return;
            setStatus(std::string("Refreshing ") + sources->label(source) + " " + std::to_string(page) + "/" +
                      std::to_string(pages));
            std::string html;
            auto url = sources->listingURL(source, page);
            if (url.empty()) break;
            // Cursor-paged sources name the next page in the previous answer.
            const size_t slot = url.find("{cursor}");
            if (slot != std::string::npos) {
                if (cursor.empty()) break;
                url.replace(slot, 8, cursor);
            }
            if (!fetchPage(url, html)) {
                ok = false;
                break;
            }
            std::vector<Game> cards = parseListingWith(*sources, html, source);
            cursor = provider.kind == SourceKind::Api ? apiNextCursor(html) : "";
            if (cards.empty()) {
                // One search without results does not end the others.
                if (!provider.queries.empty()) {
                    sceKernelUsleep(provider.pageDelayMs * 1000);
                    continue;
                }
                // A site that stops at once (a CAPTCHA page with status 200)
                // has not been read: no time stamp, so the next start retries.
                if (builtIn || (provider.index && page <= 2 && pages > 2)) ok = false;
                break;
            }
            if (builtIn) pages = std::max(pages, builtInLastPage(html, provider.kind));
            size_t previousCount = ids.size();
            for (Game& game : cards) {
                if (!ids.insert(game.id).second) {
                    continue;
                }
                // Keep what an earlier refresh knew and this listing omits.
                const auto found = old.find(game.id);
                if (found != old.end() && found->second->url == game.url) {
                    if (game.image.empty()) game.image = found->second->image;
                    if (game.year.empty()) game.year = found->second->year;
                    if (game.size.empty()) game.size = found->second->size;
                    if (game.version.empty()) game.version = found->second->version;
                    if (game.region.empty()) game.region = found->second->region;
                    if (game.languages.empty()) game.languages = found->second->languages;
                    if (game.edition.empty()) game.edition = found->second->edition;
                    if (game.platform.empty()) game.platform = found->second->platform;
                    if (game.titleId.empty()) game.titleId = found->second->titleId;
                    if (game.flags.empty()) game.flags = found->second->flags;
                    if (game.notes.empty()) game.notes = found->second->notes;
                    if (game.extra.empty()) game.extra = found->second->extra;
                }
                part.push_back(game);
            }
            if (needsPreview && !part.empty() && (page <= 2 || page % 8 == 0)) {
                auto preview = next;
                preview.insert(preview.end(), part.begin(), part.end());
                publish(preview, false);
            }
            if (ids.size() == previousCount && provider.queries.empty()) {
                if (provider.index && page <= 2 && pages > 2) ok = false;
                break;
            }
            if (page < pages) sceKernelUsleep(provider.pageDelayMs * 1000);
        }
        if (sources->at(source)->kind == SourceKind::Custom && bridgeNeedsCookieUpdate(*sources, source)) {
            cookieWarning = true;
        }
        if (interrupted_ || sources != sourceSnapshot()) return;
        if (part.empty()) {
            ++unavailable;
            continue;
        }
        // Retain previous listings if the source stopped early or its pagination changed.
        for (const auto& game : next)
            if (part.size() < 3000 && sources->owns(source, game.url) && ids.insert(game.id).second) part.push_back(game);
        const bool saved = saveProviderCache(data_, source, part, ok, time(nullptr), *sources);
        if (ok && saved) ++updated;
        else ++unavailable;
        next.erase(std::remove_if(next.begin(), next.end(),
                                  [&](const Game& game) { return sources->owns(source, game.url); }), next.end());
        next.insert(next.end(), part.begin(), part.end());
        if (interrupted_ || sources != sourceSnapshot()) return;
        publish(next);
    }

    if (interrupted_ || sources != sourceSnapshot()) return;
    if (cookieWarning) {
        setStatus("RuTracker cookies need updating. Open the bridge page on your PC or phone.");
    } else {
        setStatus(std::to_string(updated) + " updated / " + std::to_string(cached) + " cached / " +
                  std::to_string(unavailable) + " unavailable | Saved catalogues retained");
    }
}

} // namespace ns
