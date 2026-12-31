#ifdef PORTAL_HOST
#define NULLSTORE_SERVICE_BUILD "host-test"
#else
#include "../build/service_build_id.h"
#endif
#include "service_server.h"
#include "download_paths.h"
#include "net_compat.h"
#include "service_protocol.h"
#include "service_log.h"
#include "worker_boot_state.h"
#include "sources.h"
#ifndef PORTAL_HOST
#include <orbis/libkernel.h>
#endif
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <cstdio>
#include <cerrno>
#include <ctime>
#include <memory>

static volatile sig_atomic_t serviceQuit=0;

// Actions taken after the reply to a worker command has been sent (the reply is never delayed by them).
enum AfterReply {NO_ACTION=0,AFTER_PAUSE,AFTER_RESUME,AFTER_EXIT};

// Written at every exit of the worker, after the queue lock is released. The store reads it to refuse another
// launch in the same boot (worker_boot_state.h).
// Seconds since this process started. The boot clock check compares it with the uptime (worker_boot_state.h).
static long long processAgeSeconds(){
#ifdef PORTAL_HOST
    return 0;
#else
    return static_cast<long long>(sceKernelGetProcessTime()/1000000ULL);
#endif
}
static void recordWorkerExit(const std::string&root,const char*reason){
    WorkerBoot::BootReadings clock;std::string error;
    if(!WorkerBoot::readBootClocks(processAgeSeconds(),clock,error)){SERVICE_LOG("server: exit marker skipped (%s): %s",reason,error.c_str());SERVICE_LOG_SYNC();return;}
    SERVICE_LOG("server: boot clocks at exit (%s): %s",reason,WorkerBoot::describeBootReadings(clock).c_str());
    if(WorkerBoot::writeMarker(root+"/worker-boot-exit.txt",clock,error))SERVICE_LOG("server: exit marker written (%s): %s",reason,WorkerBoot::describeBootReadings(clock).c_str());
    else SERVICE_LOG("server: exit marker write failed (%s): %s",reason,error.c_str());
    SERVICE_LOG_SYNC();
}
static void quitService(int sig){SERVICE_LOG("shutdown signal received: %d",sig);serviceQuit=1;}

int runPortalService(const std::string&root,DownloadFetch fetch,int port){
    using namespace PortalIPC;
    errno=0;int made=mkdir(root.c_str(),0777);int mkdirError=errno;
    SERVICE_LOG("server: mkdir root=%s => %d errno=%d",root.c_str(),made,mkdirError);
    {std::string clockError;WorkerBoot::BootReadings startClock;if(WorkerBoot::readBootClocks(processAgeSeconds(),startClock,clockError))SERVICE_LOG("server: boot clocks at start: %s",WorkerBoot::describeBootReadings(startClock).c_str());else SERVICE_LOG("server: boot clocks at start unavailable: %s",clockError.c_str());SERVICE_LOG_SYNC();}

    errno=0;int ownership=open((root+"/queue-owner.lock").c_str(),O_RDWR|O_CREAT|O_NOFOLLOW|O_NONBLOCK,0666);int openError=errno;
    SERVICE_LOG("server: open queue lock => fd=%d errno=%d",ownership,openError);
    if(ownership<0)return 2;
    struct stat mode={};
    errno=0;
    int shareResult=portalDescriptorInfo(ownership,&mode);
    if(!shareResult&&!S_ISREG(mode.st_mode)){shareResult=-1;errno=EINVAL;}
    if(!shareResult&&(mode.st_mode&0777)!=0666)shareResult=fchmod(ownership,0666);
    int shareError=errno;
    SERVICE_LOG("server: share queue lock => %d errno=%d",shareResult,shareError);
    if(shareResult){close(ownership);return 2;}
    errno=0;int lockResult=flock(ownership,LOCK_EX|LOCK_NB);int lockError=errno;
    SERVICE_LOG("server: acquire queue lock => %d errno=%d",lockResult,lockError);
    if(lockResult){close(ownership);return 2;}

    errno=0;int server=socket(AF_INET,SOCK_STREAM,0);int socketError=errno;
    SERVICE_LOG("server: socket(AF_INET,SOCK_STREAM) => fd=%d errno=%d",server,socketError);
    if(server<0){flock(ownership,LOCK_UN);close(ownership);return 3;}
    int yes=1;errno=0;int reuse=setsockopt(server,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);int reuseError=errno;
    SERVICE_LOG("server: SO_REUSEADDR => %d errno=%d",reuse,reuseError);
    sockaddr_in address={};portalAddress4(&address,htonl(INADDR_LOOPBACK),port);
    errno=0;int bindResult=bind(server,(sockaddr*)&address,sizeof address);int bindError=errno;
    SERVICE_LOG("server: bind 127.0.0.1:%d => %d errno=%d",port,bindResult,bindError);
    if(bindResult){close(server);flock(ownership,LOCK_UN);close(ownership);return 3;}
    errno=0;int listenResult=listen(server,8);int listenError=errno;
    SERVICE_LOG("server: listen backlog=8 => %d errno=%d",listenResult,listenError);
    if(listenResult){close(server);flock(ownership,LOCK_UN);close(ownership);return 3;}

    signal(SIGTERM,quitService);signal(SIGINT,quitService);signal(SIGPIPE,SIG_IGN);serviceQuit=0;
    int result=0;bool exitRequested=false;{
        SERVICE_LOG("server: constructing download manager");
        std::string sourcesError;
        if(!loadSourcesIntoTable(root+"/sources.json",sourcesError))SERVICE_LOG("sources.json rejected: %s",sourcesError.c_str());
        DownloadManager manager(root,fetch);
        SERVICE_LOG("server: download manager constructed");
        errno=0;bool started=manager.start();int startError=errno;
        SERVICE_LOG("server: download manager start => %d errno=%d",started?1:0,startError);
        if(!started){SERVICE_LOG("server: saved queue unavailable: %s",manager.startupError().c_str());close(server);flock(ownership,LOCK_UN);close(ownership);return 4;}
        std::vector<TorrentLink>sourceLinks;std::string sourceError,sourceTitle;bool sourceReady=false;Game sourceGame;
#ifdef PORTAL_HOST
        printf("NULL_store service 1.1 listening on 127.0.0.1:%d (pid %d)\n",port,getpid());fflush(stdout);
#else
        SERVICE_LOG("server: listening on 127.0.0.1:%d pid=%d build=%s",port,getpid(),NULLSTORE_SERVICE_BUILD);
#endif
        time_t lastHeartbeat=time(0);
        while(!serviceQuit){
            fd_set set;FD_ZERO(&set);FD_SET(server,&set);timeval wait={0,250000};
            errno=0;int available=select(server+1,&set,0,0,&wait);int selectError=errno;
            if(available<0){if(selectError==EINTR)continue;SERVICE_LOG("server: select failed errno=%d",selectError);continue;}
            if(available==0){time_t now=time(0);if(now-lastHeartbeat>=30){SERVICE_LOG("server: heartbeat pid=%d interval=%llds",getpid(),(long long)(now-lastHeartbeat));lastHeartbeat=now;}continue;}
            errno=0;int fd=accept(server,0,0);int acceptError=errno;
            if(fd<0){if(acceptError!=EINTR)SERVICE_LOG("server: accept failed errno=%d",acceptError);continue;}
            timeval timeout={1,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
            std::string packet;Writer reply;int afterReply=NO_ACTION;
            if(receiveFrame(fd,packet)){
                try{
                    Reader r(packet);unsigned cmd=r.u32();Writer data;
                    if (cmd == DISCOVER || cmd == ENQUEUE || cmd == ENQUEUE_FOLDER) {
                        std::string why;
                        if (!loadSourcesIntoTable(root + "/sources.json", why))
                            SERVICE_LOG("Using current sources: %s", why.c_str());
                    }
                    switch(cmd){
                        case PING:r.end();data.u32(VERSION);data.string("1.1");data.u32(getpid());break;
                        case BUILD_ID:r.end();data.u32(VERSION);data.string(NULLSTORE_SERVICE_BUILD);break;
                        case QUEUE:{r.end();uint64_t stamp=0;std::vector<DownloadRow>jobs;manager.snapshot(stamp,jobs);data.u32(jobs.size());for(auto&j:jobs)row(data,j);break;}
                        case DISCOVER:{sourceGame=game(r);r.end();sourceLinks.clear();sourceError.clear();sourceReady=false;SERVICE_LOG("server: game-page lookup started game=%d source=%d",sourceGame.id,sourceForURL(sourceGame.url));manager.discover(sourceGame);break;}
                        case SOURCES:{int id=r.u32();r.end();if(id!=sourceGame.id){SERVICE_LOG("server: ignored stale SOURCES request game=%d current=%d",id,sourceGame.id);data.u32(0);break;}if(!sourceReady)sourceReady=manager.takeSources(sourceLinks,sourceTitle,sourceError);data.u32(sourceReady?1:0);if(sourceReady){SERVICE_LOG("server: game-page lookup finished game=%d links=%zu result=%s",id,sourceLinks.size(),sourceError.empty()?"ok":sourceError.c_str());data.string(sourceError);data.u32(sourceLinks.size());for(auto&link:sourceLinks){data.string(link.title);data.string(link.url);}}break;}
                        case ENQUEUE:case ENQUEUE_FOLDER:{Game g=game(r);TorrentLink link;link.title=r.string();link.url=r.string();auto metadata=r.string();auto destination=cmd==ENQUEUE_FOLDER?r.string():std::string();r.end();if(cmd==ENQUEUE_FOLDER&&!validDownloadBase(root,destination))throw std::runtime_error("Invalid download folder");SERVICE_LOG("server: enqueue game=%d cached_torrent_bytes=%zu",g.id,metadata.size());std::string why;if(!manager.enqueue(g,link,why,metadata,destination))throw std::runtime_error(why);data.string(why);break;}
                        case CLEANUP_INSTALLED:{int id=r.u32();std::string path=r.string();bool allowFolderRemoval=r.u32()!=0;r.end();std::string why;const bool ok=manager.cleanupInstalledPackage(id,path,allowFolderRemoval,why);data.u32(ok?1:0);data.string(why);break;}
                        case PAUSE:case RESUME:case CANCEL:case REMOVE:case REMOVE_DELETE:{int id=r.u32();r.end();uint64_t stamp=0;std::vector<DownloadRow>jobs;manager.snapshot(stamp,jobs);bool exists=false;for(auto&j:jobs)if(j.id==id)exists=true;if(!exists)throw std::runtime_error("Download no longer exists");if(cmd==REMOVE||cmd==REMOVE_DELETE)manager.remove(id,cmd==REMOVE_DELETE);else if(cmd==CANCEL)manager.cancel(id);else manager.setPaused(id,cmd==PAUSE);break;}
                        case WORKER_PAUSE:r.end();afterReply=AFTER_PAUSE;break;
                        case WORKER_RESUME:r.end();afterReply=AFTER_RESUME;break;
                        case WORKER_EXIT:case STOP:r.end();SERVICE_LOG("server: EXIT command received");afterReply=AFTER_EXIT;break;
                        default:throw std::runtime_error("Unsupported service command");
                    }
                    reply.u32(0);reply.bytes+=data.bytes;
                }catch(const std::exception&e){SERVICE_LOG("server: rejected IPC request: %s",e.what());afterReply=NO_ACTION;reply.bytes.clear();reply.u32(1);reply.string(e.what());}
                sendFrame(fd,reply.bytes);
            }
            close(fd);
            // The reply has gone out; only now does the worker act on the command (Itemzflow shuts down the same way).
            if(afterReply==AFTER_PAUSE){manager.pauseWorker();SERVICE_LOG("server: PAUSE: downloads paused; process, listener and heartbeat kept");SERVICE_LOG_SYNC();}
            else if(afterReply==AFTER_RESUME){manager.resumeWorker();SERVICE_LOG("server: RESUME: downloads resumed");SERVICE_LOG_SYNC();}
            else if(afterReply==AFTER_EXIT){
                // Pause stops every running transfer and keeps it on the list; the requeue saves those jobs as Queued,
                // so the next start runs them. No job starts again during shutdown.
                manager.pauseWorker();manager.requeueWorkerPausedForExit();exitRequested=true;serviceQuit=1;SERVICE_LOG("server: EXIT: downloads paused and saved as queued; closing listener");SERVICE_LOG_SYNC();}
        }
        SERVICE_LOG("server: stopping download manager");
        close(server);
    }
    flock(ownership,LOCK_UN);close(ownership);
    SERVICE_LOG("server: queue lock released; return=%d",result);
    SERVICE_LOG_SYNC();
    recordWorkerExit(root,exitRequested?"EXIT":"signal");
    return result;
}
