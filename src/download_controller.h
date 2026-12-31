#pragma once
#include "service_client.h"
#include "download_queue_state.h"
#include "download_manager.h"
#include <memory>
class DownloadController {
    struct PendingEnqueue {Game game;TorrentLink link;int provider=-1;int retryId=0;};
    struct PendingMethod {int id;int provider;};
    int activeRetryId = 0;
    std::string root;DownloadFetch fetch;ServiceClient remote;std::unique_ptr<DownloadManager>local;pthread_mutex_t mutex;pthread_t monitor;bool started=false,quitting=false,setupPending=false,switching=false,sourcePending=false,sourceReady=false,sourceBusy=false;int owner=-1;uint64_t version=0,localVersion=0,remoteVersion=0;Game sourceGame;std::vector<TorrentLink>sources;std::string sourceTitle,sourceError,notice;std::vector<PendingEnqueue>pendingEnqueues;std::vector<PendingMethod>pendingMethods;
    static void* entry(void*);void loop();bool ensureLocalLocked(bool report);bool prepareRetryLocked(int id,int provider);void changeMethod();
    std::vector<DownloadRow>visibleJobs;std::string localError;
    bool setupReplacement = false, historyUnavailable = false;
public:
    DownloadController(std::string,DownloadFetch);~DownloadController();void quit();bool start();void discover(const Game&);bool takeSources(std::vector<TorrentLink>&,std::string&,std::string&);bool enqueue(const Game&,const TorrentLink&,std::string&,int provider=-1);void toggle(int);void cancel(int);void verify(int);void setMethod(int,int provider);void remove(int,bool deleteFiles=false);bool takeNotice(std::string&);std::string connectionStatus();void setup(bool replacement = false);void stopService();bool stopForMaintenance(std::string&);bool ownsQueue();
    bool snapshot(uint64_t&, std::vector<DownloadRow>&, DownloadQueueState* state = nullptr);
    bool startingWorker();
    void workerStatus(bool& running, bool& current) { remote.workerStatus(running, current); }
};
