#include "service_client.h"
#include "download_paths.h"
#include "catalog.h"
#include <algorithm>
#include <set>
#include <unistd.h>
#ifndef PORTAL_HOST
#include "installer.h"
#include "service_start_ps4.h"
#include "network_ps4.h"
#endif
using namespace PortalIPC;

// Older v8 workers publish pending deletions without a deleteFiles field.
// Match their exact phases so failed deletions and ordinary cancellations
// remain visible and editable.
static bool legacyDeletionPending(const DownloadRow& job) {
    if (job.state == DownloadState::Pausing)
        return job.phase == "Stopping before deleting downloaded files";
    return job.state == DownloadState::Cancelled &&
           (job.phase == "Waiting to delete downloaded files" ||
            job.phase == "Deleting downloaded files" ||
            job.phase == "Delete pending; waiting for worker");
}

ServiceClient::ServiceClient(std::string p):root(p){pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);status="Connecting to BG worker…";}
ServiceClient::~ServiceClient(){pthread_mutex_lock(&mutex);quitting=true;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);if(started)pthread_join(thread,0);pthread_cond_destroy(&changed);pthread_mutex_destroy(&mutex);}
bool ServiceClient::start(){if(started)return true;started=pthread_create(&thread,0,entry,this)==0;return started;}
void* ServiceClient::entry(void*p){static_cast<ServiceClient*>(p)->loop();return 0;}
void ServiceClient::push(const Writer&w){commands.push_back(w.bytes);pthread_cond_signal(&changed);}
void ServiceClient::discover(const Game&g){pthread_mutex_lock(&mutex);pendingGame=g;sourceRequestSentGameId=0;links.clear();sourceError.clear();sourcesReady=false;discovering=true;Writer w;w.u32(DISCOVER);game(w,g);push(w);pthread_mutex_unlock(&mutex);}
bool ServiceClient::takeSources(std::vector<TorrentLink>&out,std::string&title,std::string&error){pthread_mutex_lock(&mutex);bool ready=sourcesReady;if(ready){out=links;title=pendingGame.title;error=sourceError;sourcesReady=false;}pthread_mutex_unlock(&mutex);return ready;}
bool ServiceClient::enqueue(const Game&g,const TorrentLink&link,const std::string&metadata,std::string&why,int provider){pthread_mutex_lock(&mutex);bool ok=queueReady;if(ok){auto base=readFile(root+"/download-location.txt");while(!base.empty()&&(base.back()=='\n'||base.back()=='\r'))base.pop_back();
        base=migratedDownloadPath(root,base);
        bool custom=validDownloadBase(root,base)&&base!=root&&base!=downloadVolume(root,base)+"/NULL_store";
        Writer w;w.u32(provider>=0?ENQUEUE_METHOD:custom?ENQUEUE_FOLDER:ENQUEUE);game(w,g);w.string(link.title);w.string(link.url);w.string(metadata);if(provider>=0){w.string(custom?base:std::string());w.u32(provider);}else if(custom)w.string(base);push(w);why="Sending torrent to BG worker…";}else why="Open Downloads and press L3 to set up the BG worker.";pthread_mutex_unlock(&mutex);return ok;}
void ServiceClient::toggle(int id) {
    pthread_mutex_lock(&mutex);
    if (queueReady) {
        for (const auto& job : jobs) if (job.id == id) {
            Writer w;
            w.u32(job.state == DownloadState::Active || job.state == DownloadState::Queued || seedingDownload(job) ? PAUSE : RESUME);
            w.u32(id);
            push(w);
            break;
        }
    } else notice = "Open Downloads and press L3 to set up the BG worker.";
    pthread_mutex_unlock(&mutex);
}
void ServiceClient::remove(int id, bool deleteFiles) {
    pthread_mutex_lock(&mutex);
    if (queueReady) {
        Writer w;
        w.u32(deleteFiles ? REMOVE_DELETE : REMOVE);
        w.u32(id);
        push(w);
    } else notice = "Open Downloads and press L3 to set up the BG worker.";
    pthread_mutex_unlock(&mutex);
}
void ServiceClient::cancel(int id) {
    pthread_mutex_lock(&mutex);
    if (queueReady) {
        Writer w;
        w.u32(CANCEL);
        w.u32(id);
        push(w);
    } else notice = "Open Downloads and press L3 to set up the BG worker.";
    pthread_mutex_unlock(&mutex);
}
void ServiceClient::verify(int id) {
    pthread_mutex_lock(&mutex);
    if (queueReady) {
        Writer w;
        w.u32(VERIFY);
        w.u32(id);
        push(w);
    } else notice = "Open Downloads and press L3 to set up the BG worker.";
    pthread_mutex_unlock(&mutex);
}
void ServiceClient::setMethod(int id, int provider) {
    pthread_mutex_lock(&mutex);
    if (queueReady) {
        Writer w;
        w.u32(SET_METHOD);
        w.u32(id);
        w.u32(provider);
        push(w);
    } else notice = "Open Downloads and press L3 to set up the BG worker.";
    pthread_mutex_unlock(&mutex);
}
bool ServiceClient::hasQueue() {
    pthread_mutex_lock(&mutex);
    const bool ready = queueReady;
    pthread_mutex_unlock(&mutex);
    return ready;
}
bool ServiceClient::snapshot(uint64_t& stamp, std::vector<DownloadRow>& out, DownloadQueueState* state) {
    pthread_mutex_lock(&mutex);
    if (state) *state = !queueReady ? DownloadQueueState::Loading :
        verifiedCurrent ? DownloadQueueState::Ready : DownloadQueueState::WorkerUpdate;
    const bool changed = queueReady && stamp != version;
    if (changed) {
        stamp = version;
        out = jobs;
    }
    pthread_mutex_unlock(&mutex);
    return changed;
}
bool ServiceClient::takeNotice(std::string&out){pthread_mutex_lock(&mutex);bool ready=!notice.empty();if(ready){out=notice;notice.clear();}pthread_mutex_unlock(&mutex);return ready;}
std::string ServiceClient::connectionStatus(){pthread_mutex_lock(&mutex);auto s=status;pthread_mutex_unlock(&mutex);return s;}
void ServiceClient::setup(bool replacement){pthread_mutex_lock(&mutex);setupRequested=true;setupReplacement=replacement;setupBusy=true;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
void ServiceClient::stopService(bool quiet){pthread_mutex_lock(&mutex);stopRequested=true;quietStop=quiet;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
void ServiceClient::workerStatus(bool& running, bool& current) {
    pthread_mutex_lock(&mutex);
    running = processRunning;
    current = verifiedCurrent;
    pthread_mutex_unlock(&mutex);
}
bool ServiceClient::call(const Writer&w,std::string&reply,std::string&error){return request(w.bytes,reply,error);}
// Called with the mutex held. Commands queued while an RPC was in flight
// belong to the previous snapshot, even if the next owner reuses job IDs.
void ServiceClient::invalidateQueue(bool droppedCommand) {
    queueReady = false;
    if (droppedCommand || !commands.empty() || discovering) {
        commands.clear();
        notice = "The BG worker changed. Check Downloads and try again.";
        if (discovering) {
            sourceError = notice;
            sourcesReady = true;
            discovering = false;
        }
    }
}

void ServiceClient::dispatch(std::string packet) {
    Writer request{std::move(packet)};
    Reader command(request.bytes);
    const auto op = command.u32();
    if (op == PAUSE || op == RESUME || op == CANCEL || op == REMOVE || op == REMOVE_DELETE || op == VERIFY ||
        op == SET_METHOD) {
        // A second button press can be queued before the previous removal
        // reaches the UI. Older workers still accept edits during deletion.
        const int id = static_cast<int>(command.u32());
        pthread_mutex_lock(&mutex);
        const bool present = std::any_of(jobs.begin(), jobs.end(),
                                         [id](const DownloadRow& job) { return job.id == id; });
        pthread_mutex_unlock(&mutex);
        if (!present) return;
    }
    const int discoveryId = op == DISCOVER ? static_cast<int>(command.u32()) : 0;
    std::string reply, why;
    const bool success = call(request, reply, why);
    pthread_mutex_lock(&mutex);
    if (success && op == DISCOVER && pendingGame.id == discoveryId) sourceRequestSentGameId = discoveryId;
    if (!success) {
        // Early v8 workers do not support per-job methods or custom folders.
        // Never retry with ENQUEUE: it could silently change the user's choice.
        if (why == "Unsupported service command" && op == ENQUEUE_METHOD)
            why = "To use this download method, open Downloads and press L3 to update the BG worker.";
        else if (why == "Unsupported service command" && op == ENQUEUE_FOLDER)
            why = "To use this folder, open Downloads and press L3 to update the BG worker.";
        else if (why == "Unsupported service command" && op == VERIFY)
            why = "To verify files, open Downloads and press L3 to update the BG worker.";
        else if (why == "Unsupported service command" && op == SET_METHOD)
            why = "To change the download method, open Downloads and press L3 to update the BG worker.";
        notice = why;
        if (op == DISCOVER && pendingGame.id == discoveryId) {
            sourceError = why;
            sourcesReady = true;
            discovering = false;
        }
    } else if (op == ENQUEUE || op == ENQUEUE_FOLDER || op == ENQUEUE_METHOD || op == SET_METHOD) {
        try {
            Reader result(reply);
            notice = result.string();
            result.end();
        } catch (const std::exception&) {
            notice = "Refresh Downloads to check whether the request was accepted.";
        }
    }
    pthread_mutex_unlock(&mutex);
}

void ServiceClient::loop() {
#ifndef PORTAL_HOST
    pthread_mutex_lock(&mutex);launchBusy=true;status="Checking BG worker…";pthread_mutex_unlock(&mutex);
    portalNetworkInit();
#endif
    unsigned previousPid = 0;
    for (;;) {
        pthread_mutex_lock(&mutex);
        if (quitting && commands.empty() && !stopRequested) {
            pthread_mutex_unlock(&mutex);
            return;
        }
        const bool setup = setupRequested && !quitting, quiet = quietStop;
        const bool hadQueue = queueReady, wasCurrent = verifiedCurrent;
        bool stop = stopRequested;
#ifndef PORTAL_HOST
        const bool replacement = setupReplacement;
#endif
        setupRequested = stopRequested = false;
        // Each pending command gets a fresh owner check before dispatch.
        std::string pending;
        if (!commands.empty()) {
            pending = std::move(commands.front());
            commands.pop_front();
        }
        pthread_mutex_unlock(&mutex);
        std::string error, reply;
#ifndef PORTAL_HOST
        if (setup) {
            pthread_mutex_lock(&mutex);
            status = "Starting BG worker";
            lastSetupError.clear();
            pthread_mutex_unlock(&mutex);
            const bool ok = portalStartPackagedWorker(error, replacement);
            pthread_mutex_lock(&mutex);
            notice = !ok ? error : portalWorkerProbeMode()
                ? "Heartbeat probe running for four minutes. Close NULL_store to test it."
                : "BG worker started. You can close NULL_store.";
            lastSetupError = ok ? std::string() : error;
            setupBusy = false;
            pthread_mutex_unlock(&mutex);
        }
#endif
#ifdef PORTAL_HOST
        if(setup){pthread_mutex_lock(&mutex);setupBusy=false;notice="Native service installation is unavailable in the host test.";pthread_mutex_unlock(&mutex);}
#endif
        // PING and QUEUE define the v8 control interface. The bundled build
        // identity is checked separately for startup and installation status.
        Writer ping;
        ping.u32(PING);
        bool ok = call(ping, reply, error);
        bool compatible = false, current = false;
        std::string runningBuild;
        unsigned pid = 0;
        if (ok) {
            try {
                Reader r(reply);
                compatible = r.u32() == VERSION;
                runningBuild = r.string();
                pid = r.u32();
                r.end();
                if (!pid || runningBuild.empty()) ok = false;
            } catch (const std::exception&) {
                ok = false;
            }
        }
        compatible = ok && compatible;
        const bool sameOwner = ok && previousPid == pid;
        if (compatible) {
            if (sameOwner && hadQueue) current = wasCurrent;
            else {
                Writer id;
                id.u32(BUILD_ID);
                std::string details;
                if (call(id, details, error)) {
                    try {
                        Reader info(details);
                        const auto protocol = info.u32();
                        const auto build = info.string();
                        info.end();
                        compatible = protocol == VERSION && !build.empty();
#ifdef PORTAL_HOST
                        current = compatible && build == "host-test";
#else
                        current = compatible && portalWorkerBuildCompatible(build);
#endif
                    } catch (const std::exception&) {
                        compatible = false;
                    }
                } else {
                    // The original v8 service predates BUILD_ID. A broken or
                    // interrupted response is not evidence of this legacy case.
                    compatible = error == "Unsupported service command";
                }
            }
        }
        pthread_mutex_lock(&mutex);
        launchBusy = false;
        processRunning = ok;
        verifiedCurrent = current;
        // A stop requested during the handshake also targets the previous process.
        if (!sameOwner && stopRequested) {
            stopRequested = false;
            if (!quietStop) notice = "The BG worker changed. Check Downloads and try again.";
        }
        if (stop && !sameOwner) {
            stop = false;
            if (!quiet) notice = "The BG worker changed. Check Downloads and try again.";
        }
        previousPid = ok ? pid : 0;
        if (!compatible || !sameOwner || !queueReady || stop) {
            invalidateQueue(!pending.empty());
            pending.clear();
        }
        if (compatible) {
            if (!queueReady) status = "Connecting to BG worker…";
        } else if (ok) status = "Stop the BG worker before updating it. | L3 BG worker";
        else if (!lastSetupError.empty()) status = "BG worker setup failed. " + lastSetupError + " | L3 to retry";
        else status = "BG worker stopped | L3 to start";
        pthread_mutex_unlock(&mutex);
        if (compatible && !stop) {
            if (!pending.empty()) dispatch(std::move(pending));
            pthread_mutex_lock(&mutex);bool lookup=discovering&&sourceRequestSentGameId==pendingGame.id;int gameId=pendingGame.id;pthread_mutex_unlock(&mutex);if(lookup){Writer w;w.u32(SOURCES);w.u32(gameId);if(call(w,reply,error)){try{Reader r(reply);if(r.u32()){auto why=r.string();unsigned count=r.u32();if(count>128)throw std::runtime_error("Too many torrent links");std::vector<TorrentLink>found;for(unsigned i=0;i<count;i++){TorrentLink l;l.title=r.string();l.url=r.string();found.push_back(l);}r.end();pthread_mutex_lock(&mutex);if(pendingGame.id==gameId){links=found;sourceError=why;sourcesReady=true;discovering=false;}pthread_mutex_unlock(&mutex);}}catch(const std::exception&e){pthread_mutex_lock(&mutex);sourceError=e.what();sourcesReady=true;discovering=false;pthread_mutex_unlock(&mutex);}}else{pthread_mutex_lock(&mutex);sourceError=error;sourcesReady=true;discovering=false;pthread_mutex_unlock(&mutex);}}
            Writer queue;
            queue.u32(QUEUE);
            bool valid = false;
            std::vector<DownloadRow> next;
            if (call(queue, reply, error)) {
                try {
                    Reader r(reply);
                    const auto count = r.u32();
                    if (count > 128) throw std::runtime_error("Service queue is too large");
                    std::set<int> ids;
                    for (unsigned i = 0; i < count; ++i) {
                        auto entry = row(r);
                        if (entry.id <= 0 || !ids.insert(entry.id).second)
                            throw std::runtime_error("Invalid download ID");
                        if (!current && legacyDeletionPending(entry)) continue;
                        next.push_back(std::move(entry));
                    }
                    r.end();
                    valid = true;
                } catch (const std::exception& e) {
                    error = e.what();
                }
            }
            pthread_mutex_lock(&mutex);
            if (valid) {
                queueReady = true;
                jobs.swap(next);
                status = "Background service connected | " + runningBuild + " | continues after closing";
                ++version;
            } else {
                invalidateQueue(false);
                status = "Connecting to BG worker…";
            }
            pthread_mutex_unlock(&mutex);
        }
        if (stop) {
            Writer w;
            w.u32(STOP);
            const bool acknowledged = call(w, reply, error);
            if (acknowledged) {
                // STOP is acknowledged before the download manager has finished
                // saving. Let the controller reclaim the queue once its lock is
                // released, while keeping Start unavailable during PS4 teardown.
                pthread_mutex_lock(&mutex);
                previousPid = 0;
                status = "Stopping BG worker…";
                lastSetupError.clear();
                pthread_mutex_unlock(&mutex);
                bool exited = true;
#ifndef PORTAL_HOST
                exited = ps4WaitForWorkerExit(error);
#endif
                pthread_mutex_lock(&mutex);
                if (exited) processRunning = verifiedCurrent = false;
                if (!quiet) notice = exited ? "BG worker stopped. Downloads continue only while NULL_store is open." : error;
                pthread_mutex_unlock(&mutex);
            } else if (!quiet) {
                pthread_mutex_lock(&mutex);
                notice = "Could not confirm that the BG worker stopped. " + error;
                pthread_mutex_unlock(&mutex);
            }
        }
        pthread_mutex_lock(&mutex);
        if (!quitting && commands.empty() && !setupRequested && !stopRequested) {
            timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_nsec += 500000000;
            if (until.tv_nsec >= 1000000000) {
                ++until.tv_sec;
                until.tv_nsec -= 1000000000;
            }
            pthread_cond_timedwait(&changed, &mutex, &until);
        }
        pthread_mutex_unlock(&mutex);
    }
}

bool ServiceClient::isConnected(){return hasQueue();}
bool ServiceClient::setupInProgress(){pthread_mutex_lock(&mutex);bool value=setupBusy||setupRequested||launchBusy;pthread_mutex_unlock(&mutex);return value;}
