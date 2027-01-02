#pragma once
#include "service_protocol.h"
#include "download_queue_state.h"
#include <deque>
#include <pthread.h>
class ServiceClient {
    std::string root;pthread_mutex_t mutex;pthread_cond_t changed;pthread_t thread;bool started=false,quitting=false,queueReady=false;uint64_t version=1;std::vector<DownloadRow>jobs;std::deque<std::string>commands;
    Game pendingGame;int sourceRequestSentGameId=0;bool discovering=false,sourcesReady=false;std::vector<TorrentLink>links;std::string sourceError,notice,status,lastSetupError;
    // A compatible queue is editable. Only an exact build can verify a launch.
    bool processRunning=false, verifiedCurrent=false;
    void invalidateQueue(bool droppedCommand);
    void dispatch(std::string packet);
    bool setupRequested=false,setupReplacement=false,stopRequested=false,quietStop=false,setupBusy=false,launchBusy=false;
    static void* entry(void*);void loop();bool call(const PortalIPC::Writer&,std::string&,std::string&);void push(const PortalIPC::Writer&);
public:
    ServiceClient(std::string);~ServiceClient();bool start();void discover(const Game&);bool takeSources(std::vector<TorrentLink>&,std::string&,std::string&);bool enqueue(const Game&,const TorrentLink&,const std::string&metadata,std::string&why,int provider=-1);void toggle(int);void cancel(int);void verify(int);void setMethod(int,int provider);void remove(int,bool deleteFiles=false);bool takeNotice(std::string&);std::string connectionStatus();void setup(bool replacement = false);void stopService(bool quiet=false);bool isConnected();bool setupInProgress();
    bool snapshot(uint64_t&, std::vector<DownloadRow>&, DownloadQueueState* state = nullptr);
    bool hasQueue();
    void workerStatus(bool& running, bool& current);
};
