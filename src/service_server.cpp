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
#include "worker_heartbeat.h"
#include "sources.h"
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
#include <chrono>
#include <memory>

static volatile sig_atomic_t serviceQuit=0;
static void quitService(int sig){serviceQuit=sig;}

int runPortalService(const std::string&root,DownloadFetch fetch,int port,const DebridNet* debrid,void (*stopping)()){
    using namespace PortalIPC;
    errno=0;int made=mkdir(root.c_str(),0777);int mkdirError=errno;
    SERVICE_LOG("server: mkdir root=%s => %d errno=%d",root.c_str(),made,mkdirError);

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
    if(server<0||server>=FD_SETSIZE){if(server>=0)close(server);flock(ownership,LOCK_UN);close(ownership);return 3;}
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
    int result=0;{
        SERVICE_LOG("server: constructing download manager");
        std::string sourcesError;
        if(!loadSourcesIntoTable(root+"/sources.json",sourcesError))SERVICE_LOG("sources.json rejected: %s",sourcesError.c_str());
        DownloadManager manager(root,fetch,debrid);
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
        unsigned heartbeatSequence = 0;
        auto nextHeartbeat = std::chrono::steady_clock::now();
        // A listener that keeps failing (after rest mode, or without free descriptors) must not spin and flood the log.
        int lastFailure = 0;
        unsigned failures = 0;
        const auto listenerFailed = [&lastFailure, &failures](const char* operation, int code) {
            if (++failures < 4 && (code == EINTR || code == ECONNABORTED)) return; // normal now and then
            if (code != lastFailure) SERVICE_LOG("server: %s failed errno=%d", operation, code);
            lastFailure = code;
            const timespec pause{0, 250000000};
            nanosleep(&pause, nullptr);
        };
        while(!serviceQuit){
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextHeartbeat) {
                ++heartbeatSequence;
                if (!publishWorkerHeartbeat(root, NULLSTORE_SERVICE_BUILD, heartbeatSequence, false))
                    SERVICE_LOG("server: could not publish readiness heartbeat: errno=%d", errno);
                if (heartbeatSequence == 1 || heartbeatSequence % 6 == 0)
                    SERVICE_LOG("server: IPC ready; heartbeat pid=%d sequence=%u", getpid(), heartbeatSequence);
                nextHeartbeat = now + std::chrono::seconds(5);
            }
            fd_set set;FD_ZERO(&set);FD_SET(server,&set);timeval wait={0,250000};
            errno=0;int available=select(server+1,&set,0,0,&wait);int selectError=errno;
            if(available<0){listenerFailed("select",selectError);continue;}
            if(available==0)continue;
            errno=0;int fd=accept(server,0,0);int acceptError=errno;
            if(fd<0){listenerFailed("accept",acceptError);continue;}
            lastFailure=0;failures=0;
            timeval timeout={1,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
            std::string packet;Writer reply;
            try{
                if(receiveFrame(fd,packet))try{
                    Reader r(packet);unsigned cmd=r.u32();Writer data;
                    if (cmd == DISCOVER || cmd == ENQUEUE || cmd == ENQUEUE_FOLDER || cmd == ENQUEUE_METHOD) {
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
                        case ENQUEUE:
                        case ENQUEUE_FOLDER:
                        case ENQUEUE_METHOD: {
                            Game g = game(r);
                            TorrentLink link{r.string(), r.string()};
                            const auto metadata = r.string();
                            const auto destination = cmd == ENQUEUE ? std::string() : r.string();
                            int provider = -1;
                            if (cmd == ENQUEUE_METHOD) {
                                const auto selected = r.u32();
                                if (selected > 5) throw std::runtime_error("Invalid download method");
                                provider = static_cast<int>(selected);
                            }
                            r.end();
                            if ((cmd == ENQUEUE_FOLDER || !destination.empty()) && !validDownloadBase(root,destination))
                                throw std::runtime_error("Invalid download folder");
                            SERVICE_LOG("server: enqueue game=%d cached_torrent_bytes=%zu provider=%d",g.id,metadata.size(),provider);
                            std::string why;
                            if (!manager.enqueue(g,link,why,metadata,destination,provider)) throw std::runtime_error(why);
                            data.string(why);
                            break;
                        }
                        case PAUSE:case RESUME:case CANCEL:case REMOVE:case REMOVE_DELETE:case VERIFY:{int id=r.u32();r.end();uint64_t stamp=0;std::vector<DownloadRow>jobs;manager.snapshot(stamp,jobs);bool exists=false;for(auto&j:jobs)if(j.id==id)exists=true;if(!exists)throw std::runtime_error("Download no longer exists");if(cmd==REMOVE||cmd==REMOVE_DELETE)manager.remove(id,cmd==REMOVE_DELETE);else if(cmd==CANCEL)manager.cancel(id);else if(cmd==VERIFY)manager.verify(id);else manager.setPaused(id,cmd==PAUSE);break;}
                        case SET_METHOD: {
                            const int id = r.u32();
                            const uint32_t provider = r.u32();
                            r.end();
                            std::string why;
                            if (provider > 5 || !manager.setMethod(id, static_cast<int>(provider), why))
                                throw std::runtime_error(why.empty() ? "Invalid download method." : why);
                            data.string(why);
                            break;
                        }
                        case STOP:r.end();SERVICE_LOG("server: STOP command received");serviceQuit=1;break;
                        default:throw std::runtime_error("Unsupported service command");
                    }
                    reply.u32(0);reply.bytes+=data.bytes;
                }catch(const std::exception&e){SERVICE_LOG("server: rejected IPC request: %s",e.what());reply.bytes.clear();reply.u32(1);reply.string(e.what());}
                if(!reply.bytes.empty())sendFrame(fd,reply.bytes);
            }catch(const std::exception&e){SERVICE_LOG("server: dropped IPC request: %s",e.what());}
            close(fd);
        }
        SERVICE_LOG("server: stopping download manager (shutdown reason=%d)",(int)serviceQuit);
        manager.quit();
        if(stopping)stopping();
        close(server);
    }
    flock(ownership,LOCK_UN);close(ownership);
    SERVICE_LOG("server: queue lock released; return=%d",result);
    return result;
}
