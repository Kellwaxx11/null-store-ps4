#include "service_client.h"
#include "download_paths.h"
#include "catalog.h"
#include "worker_paused_state.h"
#include <unistd.h>
#ifndef PORTAL_HOST
#include "service_start_ps4.h"
#include "network_ps4.h"
#include "service_setup_log.h"
#endif
using namespace PortalIPC;
// Seconds since this process started. The PS4 value comes from the packaged launch code; the host has no PS4 clock.
static long long pauseProcessAgeSeconds() {
#ifndef PORTAL_HOST
    return portalProcessAgeSeconds();
#else
    return 0;
#endif
}
// Setup log line for the Pause record. The host build writes no log.
static void pauseRecordLog(const std::string& text) {
#ifndef PORTAL_HOST
    serviceSetupLog(false, "%s", text.c_str());
#else
    (void)text;
#endif
}
// The Pause record counts only when it was written in this boot. A record from an earlier boot is removed here,
// so the menu never shows "Worker paused" after a restart or a new launch.
static bool pausedAtStart(const std::string& root) {
    const std::string text = readFile(WorkerPausedState::recordPath(root));
    WorkerBoot::BootReadings now;
    std::string clockError;
    const bool clockOk = WorkerBoot::readBootClocks(pauseProcessAgeSeconds(), now, clockError);
    const bool paused = clockOk && WorkerPausedState::pausedInThisBoot(!text.empty(), text, now);
    if (!text.empty() && !paused) {
        WorkerPausedState::clear(root);
        pauseRecordLog(std::string("Worker pause record removed: ") + (clockOk ? "not written in this boot" : clockError));
    }
    return paused;
}
ServiceClient::ServiceClient(std::string p):root(p){pthread_mutex_init(&mutex,0);pthread_cond_init(&changed,0);status="Connecting to background service...";workerPausedByStore=pausedAtStart(root);}
ServiceClient::~ServiceClient(){pthread_mutex_lock(&mutex);quitting=true;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);if(started)pthread_join(thread,0);pthread_cond_destroy(&changed);pthread_mutex_destroy(&mutex);}
bool ServiceClient::start(){if(started)return true;started=pthread_create(&thread,0,entry,this)==0;return started;}
void* ServiceClient::entry(void*p){static_cast<ServiceClient*>(p)->loop();return 0;}
void ServiceClient::push(const Writer&w){commands.push_back(w.bytes);pthread_cond_signal(&changed);}
void ServiceClient::discover(const Game&g){pthread_mutex_lock(&mutex);pendingGame=g;sourceRequestSentGameId=0;links.clear();sourceError.clear();sourcesReady=false;discovering=true;Writer w;w.u32(DISCOVER);game(w,g);push(w);pthread_mutex_unlock(&mutex);}
bool ServiceClient::takeSources(std::vector<TorrentLink>&out,std::string&title,std::string&error){pthread_mutex_lock(&mutex);bool ready=sourcesReady;if(ready){out=links;title=pendingGame.title;error=sourceError;sourcesReady=false;}pthread_mutex_unlock(&mutex);return ready;}
bool ServiceClient::enqueue(const Game&g,const TorrentLink&link,const std::string&metadata,std::string&why){pthread_mutex_lock(&mutex);bool ok=connected&&queueReady;if(ok){auto base=readFile(root+"/download-location.txt");while(!base.empty()&&(base.back()=='\n'||base.back()=='\r'))base.pop_back();
        base=migratedDownloadPath(root,base);
        bool custom=validDownloadBase(root,base)&&base!=root&&base!=downloadVolume(root,base)+"/NULL_store";
        Writer w;w.u32(custom?ENQUEUE_FOLDER:ENQUEUE);game(w,g);w.string(link.title);w.string(link.url);w.string(metadata);if(custom)w.string(base);push(w);why="Sending cached torrent to background service...";}else why="Service is not connected. Press L3 in Downloads to start it.";pthread_mutex_unlock(&mutex);return ok;}
void ServiceClient::toggle(int id){pthread_mutex_lock(&mutex);if(connected){for(auto&j:jobs)if(j.id==id){Writer w;w.u32(j.state==DownloadState::Active||j.state==DownloadState::Queued?PAUSE:RESUME);w.u32(id);push(w);break;}}if(!connected)notice="Service is not connected. Press L3 in Downloads.";pthread_mutex_unlock(&mutex);}
void ServiceClient::remove(int id,bool deleteFiles){pthread_mutex_lock(&mutex);Writer w;w.u32(deleteFiles?REMOVE_DELETE:REMOVE);w.u32(id);push(w);pthread_mutex_unlock(&mutex);}
bool ServiceClient::cleanupInstalledPackage(int id,const std::string&path,bool allowFolderRemoval,std::string&error){
    pthread_mutex_lock(&mutex);
    const bool ready=connected&&queueReady;
    pthread_mutex_unlock(&mutex);
    if(!ready){error="Background service is not connected.";return false;}
    Writer w;w.u32(CLEANUP_INSTALLED);w.u32(id);w.string(path);w.u32(allowFolderRemoval?1:0);
    std::string reply;
    if(!call(w,reply,error))return false;
    try{
        Reader r(reply);const bool ok=r.u32()!=0;error=r.string();r.end();
        return ok;
    }catch(const std::exception&e){error=e.what();return false;}
}
void ServiceClient::cancel(int id){pthread_mutex_lock(&mutex);if(connected){Writer w;w.u32(CANCEL);w.u32(id);push(w);}else notice="Service is not connected. Press L3 in Downloads.";pthread_mutex_unlock(&mutex);}
bool ServiceClient::snapshot(uint64_t&stamp,std::vector<DownloadRow>&out){pthread_mutex_lock(&mutex);bool changed=queueReady&&stamp!=version;if(changed){stamp=version;out=jobs;}pthread_mutex_unlock(&mutex);return changed;}
bool ServiceClient::takeNotice(std::string&out){pthread_mutex_lock(&mutex);bool ready=!notice.empty();if(ready){out=notice;notice.clear();}pthread_mutex_unlock(&mutex);return ready;}
std::string ServiceClient::connectionStatus(){pthread_mutex_lock(&mutex);auto s=status;pthread_mutex_unlock(&mutex);return s;}
void ServiceClient::setup(){pthread_mutex_lock(&mutex);setupRequested=true;setupBusy=true;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
void ServiceClient::pauseService(){pthread_mutex_lock(&mutex);pauseRequested=true;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
void ServiceClient::exitService(bool quiet){pthread_mutex_lock(&mutex);stopRequested=true;quietStop=quiet;pthread_cond_signal(&changed);pthread_mutex_unlock(&mutex);}
// The pause is the store's own: the worker has no paused flag in its PING reply (protocol 11).
void ServiceClient::rememberWorkerPaused(bool paused) {
    pthread_mutex_lock(&mutex);
    workerPausedByStore = paused;
    pthread_mutex_unlock(&mutex);
    if (!paused) {
        WorkerPausedState::clear(root);
        return;
    }
    WorkerBoot::BootReadings now;
    std::string clockError;
    if (!WorkerBoot::readBootClocks(pauseProcessAgeSeconds(), now, clockError)) {
        pauseRecordLog("Worker pause record not saved: " + clockError);
        return;
    }
    std::string error;
    if (!WorkerPausedState::remember(root, now, error)) pauseRecordLog("Worker pause record not saved: " + error);
    else pauseRecordLog("Worker pause record saved: " + WorkerBoot::describeBootReadings(now));
}
bool ServiceClient::workerPaused() {
    pthread_mutex_lock(&mutex);
    const bool paused = workerPausedByStore;
    pthread_mutex_unlock(&mutex);
    return paused;
}
void ServiceClient::workerStatus(bool& running, bool& current) {
    pthread_mutex_lock(&mutex);
    running = processRunning;
    current = verifiedCurrent;
    pthread_mutex_unlock(&mutex);
}
bool ServiceClient::call(const Writer&w,std::string&reply,std::string&error){return request(w.bytes,reply,error);}
void ServiceClient::loop(){
#ifndef PORTAL_HOST
    pthread_mutex_lock(&mutex);launchBusy=true;status="Checking installed background service...";pthread_mutex_unlock(&mutex);
    portalNetworkInit();
#endif
    unsigned verifiedPid=0;for(;;){pthread_mutex_lock(&mutex);if(quitting){pthread_mutex_unlock(&mutex);return;}bool setup=setupRequested,pauseReq=pauseRequested,stop=stopRequested,quiet=quietStop;setupRequested=pauseRequested=stopRequested=false;std::vector<std::string>pending;pending.swap(commands);pthread_mutex_unlock(&mutex);std::string error,reply;
#ifndef PORTAL_HOST
    if(setup){pthread_mutex_lock(&mutex);status="Setting up background service...";lastSetupError.clear();pthread_mutex_unlock(&mutex);bool ok=portalStartPackagedWorker(error);if(ok)rememberWorkerPaused(false);pthread_mutex_lock(&mutex);notice=ok?"Background service started. Downloads can continue after closing NULL_store.":error;lastSetupError=ok?std::string():error;pthread_mutex_unlock(&mutex);pthread_mutex_lock(&mutex);setupBusy=false;pthread_mutex_unlock(&mutex);}
#endif
#ifdef PORTAL_HOST
    if(setup){pthread_mutex_lock(&mutex);setupBusy=false;notice="Native service installation is unavailable in the host test.";pthread_mutex_unlock(&mutex);}
#endif
    if(pauseReq){Writer w;w.u32(WORKER_PAUSE);bool paused=call(w,reply,error);if(paused)rememberWorkerPaused(true);pthread_mutex_lock(&mutex);notice=paused?"Worker paused. Downloads wait until you choose Start worker.":"Could not pause the worker: "+error;pthread_mutex_unlock(&mutex);}
    if(stop){Writer w;w.u32(WORKER_EXIT);bool exited=call(w,reply,error);rememberWorkerPaused(false);pthread_mutex_lock(&mutex);if(!quiet)notice=exited?"Worker stopped. Restart the PS4 to start it again.":"Could not confirm worker shutdown: "+error;pthread_mutex_unlock(&mutex);}
    Writer ping;ping.u32(PING);bool ok=call(ping,reply,error);bool compatible=false;std::string runningBuild;if(ok){try{Reader r(reply);compatible=r.u32()==VERSION;runningBuild=r.string();const unsigned pid=r.u32();r.end();
#ifndef PORTAL_HOST
        if(compatible && (!pid || pid!=verifiedPid)){
            Writer id;id.u32(BUILD_ID);std::string details;
            compatible=call(id,details,error);
            if(compatible){Reader info(details);compatible=info.u32()==VERSION&&portalWorkerBuildCompatible(info.string());info.end();}
            verifiedPid=compatible?pid:0;
        }
#endif
if(!compatible)error="Background service version is incompatible. Stop it before updating.";}catch(const std::exception&e){ok=false;error=e.what();}}
#ifndef PORTAL_HOST
    if(!ok)verifiedPid=0;
#endif
    pthread_mutex_lock(&mutex);launchBusy=false;processRunning=ok;if(ok)verifiedCurrent=compatible;connected=ok&&compatible;if(!connected)queueReady=false;
    // A worker that does not answer is not paused: drop the store's Pause record (written for this boot only).
    const bool pauseEnded=!ok&&workerPausedByStore;
    if(pauseEnded)workerPausedByStore=false;
    if(connected)status="Background service connected | "+runningBuild+" | continues after closing";
    else if(ok)status=error+" | L3 Service";
    else if(!lastSetupError.empty())status="Service setup failed: "+lastSetupError+" | L3 to retry";
    else status="Background service stopped | L3 to start";
    pthread_mutex_unlock(&mutex);
    if(pauseEnded)WorkerPausedState::clear(root);
    if(ok&&compatible){
        for(auto&packet:pending){Writer w;w.bytes=packet;std::string why;Reader command(packet);auto op=command.u32();Game dispatchedGame;bool dispatchedDiscovery=op==DISCOVER;if(dispatchedDiscovery)dispatchedGame=game(command);bool success=call(w,reply,why);pthread_mutex_lock(&mutex);if(success&&dispatchedDiscovery&&pendingGame.id==dispatchedGame.id)sourceRequestSentGameId=dispatchedGame.id;if(!success){notice=op==ENQUEUE_FOLDER&&why=="Unsupported service command"?"Update the background service via Downloads > L3 to use this folder.":why;if(op==DISCOVER){sourceError=why;sourcesReady=true;discovering=false;}}else if(op==ENQUEUE||op==ENQUEUE_FOLDER){try{Reader r(reply);notice=r.string();}catch(...){notice="Refresh Downloads to check whether the request was accepted.";}}pthread_mutex_unlock(&mutex);}
        Writer queue;queue.u32(QUEUE);if(call(queue,reply,error)){try{Reader r(reply);auto count=r.u32();if(count>128)throw std::runtime_error("Service queue is too large");std::vector<DownloadRow>next;for(unsigned i=0;i<count;i++)next.push_back(row(r));r.end();pthread_mutex_lock(&mutex);jobs=next;queueReady=true;++version;pthread_mutex_unlock(&mutex);}catch(const std::exception&e){pthread_mutex_lock(&mutex);notice=e.what();pthread_mutex_unlock(&mutex);}}
        pthread_mutex_lock(&mutex);bool lookup=discovering&&sourceRequestSentGameId==pendingGame.id;int gameId=pendingGame.id;pthread_mutex_unlock(&mutex);if(lookup){Writer w;w.u32(SOURCES);w.u32(gameId);if(call(w,reply,error)){try{Reader r(reply);if(r.u32()){auto why=r.string();unsigned count=r.u32();if(count>128)throw std::runtime_error("Too many torrent links");std::vector<TorrentLink>found;for(unsigned i=0;i<count;i++){TorrentLink l;l.title=r.string();l.url=r.string();found.push_back(l);}r.end();pthread_mutex_lock(&mutex);if(pendingGame.id==gameId){links=found;sourceError=why;sourcesReady=true;discovering=false;}pthread_mutex_unlock(&mutex);}}catch(const std::exception&e){pthread_mutex_lock(&mutex);sourceError=e.what();sourcesReady=true;discovering=false;pthread_mutex_unlock(&mutex);}}else{pthread_mutex_lock(&mutex);sourceError=error;sourcesReady=true;discovering=false;pthread_mutex_unlock(&mutex);}}
    }else if(!pending.empty()){pthread_mutex_lock(&mutex);notice=status;if(discovering){sourceError=status;sourcesReady=true;discovering=false;}pthread_mutex_unlock(&mutex);}
    pthread_mutex_lock(&mutex);if(!quitting&&commands.empty()&&!setupRequested&&!pauseRequested&&!stopRequested){timespec until;clock_gettime(CLOCK_REALTIME,&until);until.tv_nsec+=500000000;if(until.tv_nsec>=1000000000){++until.tv_sec;until.tv_nsec-=1000000000;}pthread_cond_timedwait(&changed,&mutex,&until);}pthread_mutex_unlock(&mutex);
}}

bool ServiceClient::isConnected(){pthread_mutex_lock(&mutex);bool value=connected&&queueReady;pthread_mutex_unlock(&mutex);return value;}
bool ServiceClient::setupInProgress(){pthread_mutex_lock(&mutex);bool value=setupBusy||setupRequested||launchBusy;pthread_mutex_unlock(&mutex);return value;}
