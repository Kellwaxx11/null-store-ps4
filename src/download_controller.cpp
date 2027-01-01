#include "download_controller.h"
#include "catalog.h"
#include "download_queue.h"
#include "thread_start.h"
#ifndef PORTAL_HOST
#include "network_ps4.h"
#include "service_start_ps4.h"
#endif
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctime>

// A worker may still own the queue while IPC reconnects or its protocol is
// too old to read. Only inspect complete snapshots here. load() can repair
// files, so it remains exclusive to the manager holding queue-owner.lock.
static std::vector<DownloadRow> readSavedHistory(const std::string& root) {
    std::vector<DownloadRow> history;
    for (const char* suffix : {"/downloads.tsv", "/downloads.tsv.bak"}) {
        std::string bytes;
        downloadQueue::Rows rows;
        if (readQueueFile(root + suffix, bytes) != 1 || !downloadQueue::snapshot(root, bytes, rows)) continue;
        for (auto& entry : rows) {
            auto& row = entry.second;
            if (row.removed || row.deleteFiles) continue;
            // Do not suggest actions or report a live rate on saved records.
            row.phase.clear();
            history.push_back(std::move(row));
        }
        // An intentionally cleared queue takes precedence over an old backup.
        break;
    }
    return history;
}

DownloadController::DownloadController(std::string r,DownloadFetch f):root(r),fetch(f),remote(r){pthread_mutex_init(&mutex,0);}
void DownloadController::quit(){pthread_mutex_lock(&mutex);quitting=true;if(local)local->quit();pthread_mutex_unlock(&mutex);}
DownloadController::~DownloadController(){quit();if(started)pthread_join(monitor,0);local.reset();if(owner>=0){flock(owner,LOCK_UN);close(owner);}pthread_mutex_destroy(&mutex);}
bool DownloadController::start(){if(!remote.start())return false;started=pthread_create(&monitor,0,entry,this)==0;return started;}
void* DownloadController::entry(void*p){static_cast<DownloadController*>(p)->loop();return 0;}
bool DownloadController::ensureLocalLocked(bool report) {
    if (local) return true;
    if (remote.hasQueue()) {
        if (report) notice = "Stop the BG worker before updating it.";
        return false;
    }
    if (switching || remote.setupInProgress()) {
        if (report) notice = "BG worker is starting. Try again shortly.";
        return false;
    }

    const int fd = open((root + "/queue-owner.lock").c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK, 0666);
    if (fd < 0) {
        if (report) notice = "Could not open the download queue lock.";
        return false;
    }
    struct stat info{};
    if (portalDescriptorInfo(fd, &info) || !S_ISREG(info.st_mode)) {
        close(fd);
        if (report) notice = "Invalid queue lock.";
        return false;
    }
    if (info.st_uid == geteuid() && (info.st_mode & 0777) != 0666) fchmod(fd, 0666);
    if (flock(fd, LOCK_EX | LOCK_NB)) {
        close(fd);
        if (report) notice = "Connecting to the current queue owner. Retry in a moment.";
        return false;
    }
    auto manager = std::make_unique<DownloadManager>(root, fetch);
    if (!manager->start()) {
        flock(fd, LOCK_UN);
        close(fd);
        localError = manager->startupError().empty() ? "Could not start downloads in NULL_store." : manager->startupError();
        if (report) notice = localError;
        return false;
    }
    localError.clear();
    owner = fd;
    local = std::move(manager);
    localVersion = 0;
    historyUnavailable = false;
    return true;
}

// Fetch catalogue pages in the store so foreground and worker jobs use the same source settings.
void DownloadController::discover(const Game&g){pthread_mutex_lock(&mutex);sourceGame=g;sourcePending=true;sourceReady=false;sources.clear();sourceTitle=g.title;sourceError.clear();pthread_mutex_unlock(&mutex);}
bool DownloadController::takeSources(std::vector<TorrentLink>&v,std::string&t,std::string&e){pthread_mutex_lock(&mutex);bool ready=sourceReady;if(ready){v=sources;t=sourceTitle;e=sourceError;sourceReady=false;}pthread_mutex_unlock(&mutex);return ready;}

bool DownloadController::enqueue(const Game&g,const TorrentLink&l,std::string&why,int provider){
    pthread_mutex_lock(&mutex);
    if(local){bool ok=local->enqueue(g,l,why,"","",provider);pthread_mutex_unlock(&mutex);return ok;}
    if(remote.isConnected()){
        for(const auto&pending:pendingEnqueues)if(pending.link.url==l.url){why="Already preparing this torrent for the BG worker.";pthread_mutex_unlock(&mutex);return false;}
        pendingEnqueues.push_back({g,l,provider});why="Fetching the torrent file in NULL_store for background download…";pthread_mutex_unlock(&mutex);return true;
    }
    bool ok=ensureLocalLocked(true)&&local->enqueue(g,l,why,"","",provider);pthread_mutex_unlock(&mutex);return ok;
}
// The worker cannot reach every source. When it failed to fetch the torrent file, the store fetches it.
bool DownloadController::prepareRetryLocked(int id, int provider) {
    if (local || !remote.isConnected()) return false;
    const auto row = std::find_if(visibleJobs.begin(), visibleJobs.end(),
                                  [id](const DownloadRow& job) { return job.id == id; });
    if (row == visibleJobs.end() || row->state != DownloadState::Failed) return false;
    const bool needsMetadata = row->error.find("Could not fetch a torrent file") == 0 ||
        row->error.find("Could not reach the torrent source") == 0 ||
        row->error.find("The source returned an invalid torrent") == 0;
    if (!needsMetadata || (!sourceURL(row->url) && !isDiagnosticTorrent(row->url))) return false;
    const auto waiting = std::find_if(pendingEnqueues.begin(), pendingEnqueues.end(),
                                      [&](const PendingEnqueue& item) { return item.link.url == row->url; });
    if (waiting != pendingEnqueues.end()) {
        if (provider >= 0) waiting->provider = provider;
        return true;
    }
    if (activeRetryId == id && provider < 0) return true;
    Game game;
    game.id = row->gameId;
    game.url = row->page;
    game.title = row->title;
    pendingEnqueues.push_back({game, {row->title, row->url}, provider, id});
    return true;
}
void DownloadController::toggle(int id) {
    MutexLock lock(mutex);
    if (prepareRetryLocked(id, -1)) return;
    if (local) local->toggle(id);
    else remote.toggle(id);
}
// The choice is written to disk, so the monitor thread does it and not the one that draws.
void DownloadController::setMethod(int id, int provider) {
    MutexLock lock(mutex);
    if (prepareRetryLocked(id, provider)) return;
    for (auto& item : pendingMethods) {
        if (item.id != id) continue;
        item.provider = provider;
        return;
    }
    pendingMethods.push_back({id, provider});
}
void DownloadController::changeMethod() {
    pthread_mutex_lock(&mutex);
    if (pendingMethods.empty()) {
        pthread_mutex_unlock(&mutex);
        return;
    }
    const PendingMethod item = pendingMethods.front();
    pendingMethods.erase(pendingMethods.begin());
    // Only this thread replaces the local manager, so it stays valid without the lock.
    DownloadManager* manager = local.get();
    if (!manager) remote.setMethod(item.id, item.provider);
    pthread_mutex_unlock(&mutex);
    if (!manager) return;
    std::string why;
    manager->setMethod(item.id, item.provider, why);
    MutexLock lock(mutex);
    notice = why;
}
void DownloadController::verify(int id){MutexLock lock(mutex);if(local)local->verify(id);else remote.verify(id);}
void DownloadController::cancel(int id){pthread_mutex_lock(&mutex);if(local)local->cancel(id);else remote.cancel(id);pthread_mutex_unlock(&mutex);}
void DownloadController::remove(int id, bool deleteFiles) {
    pthread_mutex_lock(&mutex);
    if (id > 0) {
        pendingEnqueues.erase(std::remove_if(pendingEnqueues.begin(), pendingEnqueues.end(),
            [id](const PendingEnqueue& item) { return item.retryId == id; }), pendingEnqueues.end());
        if (activeRetryId == id) activeRetryId = 0;
    }
    if (local) local->remove(id, deleteFiles);
    else remote.remove(id, deleteFiles);
    pthread_mutex_unlock(&mutex);
}
bool DownloadController::snapshot(uint64_t& stamp, std::vector<DownloadRow>& out, DownloadQueueState* state) {
    pthread_mutex_lock(&mutex);
    std::vector<DownloadRow> next;
    DownloadQueueState view = DownloadQueueState::Ready;
    const bool changed = local ? local->snapshot(localVersion, next) :
        remote.snapshot(remoteVersion, next, &view);
    if (changed) {
        visibleJobs.swap(next);
        ++version;
        historyUnavailable = false;
    }
    if (view == DownloadQueueState::Loading) {
        if (!visibleJobs.empty()) view = DownloadQueueState::Saved;
        else if (historyUnavailable) view = DownloadQueueState::Unavailable;
    }
    if (state) *state = view;
    const bool publish = version != 0 && stamp != version;
    if (publish) {
        out = visibleJobs;
        stamp = version;
    }
    pthread_mutex_unlock(&mutex);
    return publish;
}
bool DownloadController::takeNotice(std::string&out){pthread_mutex_lock(&mutex);bool found=!notice.empty();if(found){out=notice;notice.clear();}pthread_mutex_unlock(&mutex);return found||remote.takeNotice(out);}
std::string DownloadController::connectionStatus(){pthread_mutex_lock(&mutex);auto status=switching?"Starting BG worker. Your progress is saved.":local?"In-app downloads: they continue only while NULL_store is open. Press L3 to set up the BG worker.":!localError.empty()?localError:remote.connectionStatus();pthread_mutex_unlock(&mutex);return status;}
void DownloadController::setup(bool replacement) {
#ifndef PORTAL_HOST
    if (portalWorkerProbeMode()) {
        remote.setup(replacement);
        return;
    }
#endif
    pthread_mutex_lock(&mutex);
    if (!switching) {
        setupPending = true;
        setupReplacement = replacement;
        switching = true;
    }
    pthread_mutex_unlock(&mutex);
}
bool DownloadController::startingWorker() {
    pthread_mutex_lock(&mutex);
    const bool busy = switching;
    pthread_mutex_unlock(&mutex);
#ifndef PORTAL_HOST
    if (portalWorkerProbeMode()) return remote.setupInProgress();
#endif
    return busy;
}
bool DownloadController::stopForMaintenance(std::string& error) {
    pthread_mutex_lock(&mutex);
    const bool busy = switching || setupPending || remote.setupInProgress();
    if (!busy) remote.stopService(true);
    pthread_mutex_unlock(&mutex);
    if (busy) error = "BG worker is starting. Try again shortly.";
    return !busy;
}

bool DownloadController::ownsQueue() {
    pthread_mutex_lock(&mutex);
    const bool owns = local && owner >= 0;
    pthread_mutex_unlock(&mutex);
    return owns;
}

void DownloadController::stopService(){remote.stopService();}

void DownloadController::loop(){
    time_t start=time(0),setupAt=0,nextHistoryCheck=0;
    for(;;){
        changeMethod();
        pthread_mutex_lock(&mutex);
        if(quitting){pthread_mutex_unlock(&mutex);return;}
        bool doSetup=setupPending;setupPending=false;
        const bool replacement = setupReplacement;
        Game gameToRead;bool doDiscover=sourcePending;if(doDiscover){gameToRead=sourceGame;sourcePending=false;sourceBusy=true;}
        PendingEnqueue enqueueItem;
        const bool doEnqueue = !doDiscover && !pendingEnqueues.empty();
        if (doEnqueue) {
            enqueueItem = std::move(pendingEnqueues.front());
            pendingEnqueues.erase(pendingEnqueues.begin());
            activeRetryId = enqueueItem.retryId;
        }
        std::unique_ptr<DownloadManager> saved;
        int savedOwner=-1;
        if(doSetup){saved=std::move(local);savedOwner=owner;owner=-1;}
        pthread_mutex_unlock(&mutex);

        if(doSetup){saved.reset();if(savedOwner>=0){flock(savedOwner,LOCK_UN);close(savedOwner);}remote.setup(replacement);setupAt=time(0);}

        if(doDiscover){
            const auto table=sourceSnapshot();const int source=table->indexForURL(gameToRead.url);std::string html;
#ifndef PORTAL_HOST
            portalNetworkTrace("app game-page start game=%d source=%d",gameToRead.id,source);
#endif
            bool ok=source&&fetch(gameToRead.url,html,4*1024*1024,table->origin(source)+"/");
            auto found=ok?parseDownloadLinksWith(*table,html,source):std::vector<TorrentLink>{};
            std::string error=!ok?"The source site did not answer. It may be busy. Try again in a moment.":found.empty()?"No public torrent link found on this game page.":"";
#ifndef PORTAL_HOST
            portalNetworkTrace("app game-page result game=%d ok=%d bytes=%zu links=%zu result=%s",gameToRead.id,ok?1:0,html.size(),found.size(),error.empty()?"ok":error.c_str());
#endif
            pthread_mutex_lock(&mutex);if(sourceGame.id==gameToRead.id){sources=found;sourceError=error;sourceReady=true;}sourceBusy=false;pthread_mutex_unlock(&mutex);
        }else if(doEnqueue){
            std::string metadata,reason;
            bool fetched=fetch(enqueueItem.link.url,metadata,8*1024*1024,enqueueItem.game.url)&&!metadata.empty()&&metadata[0]=='d';
#ifndef PORTAL_HOST
            portalNetworkTrace("app torrent-file result game=%d ok=%d bytes=%zu",enqueueItem.game.id,fetched?1:0,metadata.size());
#endif
            // Only the monitor starts fetches. Removal can invalidate this retry
            // while fetch() runs without the lock, even if the owner changes.
            pthread_mutex_lock(&mutex);
            const bool cancelled = enqueueItem.retryId != activeRetryId;
            activeRetryId = 0;
            if (!cancelled && fetched) {
                bool queued=false;
                if(remote.isConnected())queued=remote.enqueue(enqueueItem.game,enqueueItem.link,metadata,reason,enqueueItem.provider);
                if(!queued&&!remote.isConnected()&&ensureLocalLocked(false))queued=local->enqueue(enqueueItem.game,enqueueItem.link,reason,metadata,"",enqueueItem.provider);
                if(queued)notice="Torrent saved and queued for background download.";
                else notice=reason.empty()?"Could not send this torrent to the BG worker. Try again.":reason;
            } else if (!cancelled) {
                notice="The source site did not send the torrent file. It may be busy. Try again in a moment.";
            }
            pthread_mutex_unlock(&mutex);
        }

        if(!doSetup&&!doDiscover&&!doEnqueue){
            pthread_mutex_lock(&mutex);
            const auto now = time(0);
            if (switching && setupAt && !remote.setupInProgress() && (remote.isConnected() || now - setupAt >= 2)) {
                switching = false;
                setupAt = 0;
            }
            const bool waiting = !switching && !local && !remote.hasQueue() &&
                !remote.setupInProgress() && now - start >= 1 && !ensureLocalLocked(false);
            const bool readHistory = waiting && visibleJobs.empty() && now >= nextHistoryCheck;
            pthread_mutex_unlock(&mutex);

            if (readHistory) {
                nextHistoryCheck = now + 5;
                auto history = readSavedHistory(root);
                pthread_mutex_lock(&mutex);
                if (!local && !switching && !remote.hasQueue() && visibleJobs.empty()) {
                    historyUnavailable = history.empty();
                    if (!history.empty()) {
                        visibleJobs.swap(history);
                        ++version;
                    }
                }
                pthread_mutex_unlock(&mutex);
            }
        }
        timespec wait={0,200000000};nanosleep(&wait,0);
    }
}
