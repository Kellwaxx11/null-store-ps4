#include "../src/download_controller.h"
#include "../src/queue_store.h"
#include "../src/debrid.h"
#include "../src/service_server.h"
#include <cassert>
#include <arpa/inet.h>
#include <filesystem>
#include <iostream>
#include <spawn.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/wait.h>
extern char**environ;
static bool fetch(const std::string&,std::string&,size_t,const std::string&){return false;}
static void delay(){timespec t={0,20000000};nanosleep(&t,0);}

static std::string debridFixture() {
    const unsigned char hash[]={0xea,0x06,0x65,0x5a,0x27,0x58,0x93,0x00,0x27,0x93,0x0f,0x5e,0xad,0xc9,0xae,0xba,0x88,0x7e,0xdd,0x83};
    return "d4:infod6:lengthi4096e4:name11:fixture.pkg12:piece lengthi4096e6:pieces20:" +
           std::string(reinterpret_cast<const char*>(hash), sizeof hash) + "ee";
}

static bool fetchDebridFixture(const std::string&,std::string& result,size_t,const std::string&) {
    result=debridFixture();
    return true;
}

static std::string fixtureHttpRange(int port, uint64_t offset) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    const timeval timeout{4,0};
    assert(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(static_cast<uint16_t>(port));
    assert(connect(fd,reinterpret_cast<sockaddr*>(&address),sizeof address)==0);
    const auto request = "GET /fixture.pkg HTTP/1.0\r\nHost: localhost\r\nRange: bytes=" +
        std::to_string(offset) + "-\r\n\r\n";
    assert(send(fd,request.data(),request.size(),0)==static_cast<ssize_t>(request.size()));
    std::string response;
    char bytes[4096];
    for (;;) {
        const auto count = recv(fd,bytes,sizeof bytes,0);
        assert(count >= 0);
        if (!count) break;
        response.append(bytes,static_cast<size_t>(count));
        assert(response.size() < 8192);
    }
    close(fd);
    const auto header = response.find("\r\n\r\n");
    const auto range = "Content-Range: bytes " + std::to_string(offset) + "-4095/4096\r\n";
    assert(response.compare(0,12,"HTTP/1.0 206")==0 && header!=std::string::npos && response.find(range)<header);
    const auto payload = response.substr(header+4);
    assert(payload.size()==4096-offset);
    return payload;
}

static int runDebridWorker(const std::string& root, bool resume) {
    DebridNet net;
    const char* fixturePort = getenv("NULLSTORE_WORKER_HTTP_PORT");
    const int httpPort = fixturePort ? std::atoi(fixturePort) : 0;
    const auto fixtureUrl = httpPort ? "http://127.0.0.1:" + std::to_string(httpPort) + "/fixture.pkg"
                                     : "https://rd.test/fixture.pkg";
    net.request = [&](const std::string&, const std::string& url, const std::vector<std::string>& headers,
                      const std::string&, std::string& body, int& status, const std::function<bool()>& stopped) {
        if (stopped()) return false;
        assert(!headers.empty() && headers.front()=="Authorization: Bearer fixture-key");
        status=200;
        if (url.find("/addTorrent")!=std::string::npos) {
            assert(!resume);
            status=201;
            body=R"({"id":"worker-job"})";
        } else if (url.find("/info/worker-job")!=std::string::npos) {
            // On restart the provider omits the size. The torrent still gives the full length.
            body=resume
                ? R"({"status":"downloaded","files":[{"path":"/fixture.pkg","selected":1}],"links":["https://rd.test/fixture"]})"
                : R"({"status":"downloaded","bytes":4096,"files":[{"path":"/fixture.pkg","bytes":4096,"selected":1}],"links":["https://rd.test/fixture"]})";
        } else {
            assert(url.find("/unrestrict/link")!=std::string::npos);
            body="{\"download\":\"" + fixtureUrl + "\"}";
        }
        return true;
    };
    net.download = [&](const std::string& url, uint64_t offset, uint64_t, const auto& begin, const auto& write,
                       const auto& stopped, std::string&) {
        assert(url==fixtureUrl);
        if (resume) assert(offset>0 && offset<4096);
        const std::string payload = httpPort ? fixtureHttpRange(httpPort,offset) : std::string(4096-offset,'r');
        if (!begin(offset,4096)) return false;
        for (size_t position=0;position<payload.size();position+=256) {
            for(int n=0;n<8;n++) { if(stopped())return false; delay(); }
            const auto bytes = std::min<size_t>(256,payload.size()-position);
            if (!write(reinterpret_cast<const unsigned char*>(payload.data()+position),bytes)) return false;
        }
        return true;
    };
    net.sleep=[](int){delay();};
    return runPortalService(root,fetchDebridFixture,17941,&net);
}

static DownloadRow awaitDebridRow(const std::function<bool(const DownloadRow&)>& matches) {
    for(int n=0;n<500;n++) {
        PortalIPC::Writer request;
        request.u32(PortalIPC::QUEUE);
        std::string reply,error;
        if (PortalIPC::request(request.bytes,reply,error)) {
            PortalIPC::Reader reader(reply);
            if (reader.u32()==1) {
                const auto row=PortalIPC::row(reader);
                if (matches(row)) return row;
            }
        }
        delay();
    }
    assert(!"Real-Debrid worker job did not reach the expected state");
    return {};
}

static pid_t startDebridWorker(const char* binary, char* root, bool resume) {
    char* args[]={const_cast<char*>(binary),const_cast<char*>(resume?"debrid-resume":"debrid-start"),root,nullptr};
    pid_t child=-1;
    assert(posix_spawn(&child,binary,nullptr,nullptr,args,environ)==0);
    return child;
}

static void stopDebridWorker(pid_t child) {
    PortalIPC::Writer request;
    request.u32(PortalIPC::STOP);
    std::string reply,error;
    assert(PortalIPC::request(request.bytes,reply,error));
    int status=-1;
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0);
}

static void testBackgroundDebrid(const char* binary) {
    char folder[]="/tmp/nullstore-debrid-handoff-XXXXXX";
    assert(mkdtemp(folder));
    const std::string root=folder;
    assert(writeFile(root+"/settings.txt","debrid=0\ndownload-method=2\n"));
    assert(writeFile(root+"/debrid-keys.txt","1=fixture-key\n"));
    const pid_t first=startDebridWorker(binary,folder,false);
    uint64_t last=0;
    {
        DownloadController store(root,fetchDebridFixture);
        assert(store.start());
        for(int n=0;n<500 && store.connectionStatus().find("Background service connected")!=0;++n)delay();
        assert(store.connectionStatus().find("Background service connected")==0);
        Game game;
        game.id=775;
        game.title="Generated fixture";
        game.url="https://ps4torrent.net/fixture/";
        std::string why;
        assert(store.enqueue(game,{"Fixture","https://ps4torrent.net/fixture.torrent"},why,1));
        last=awaitDebridRow([](const DownloadRow& row){return row.state==DownloadState::Active && row.done>0;}).done;
    }
    awaitDebridRow([last](const DownloadRow& row){return row.state==DownloadState::Active && row.done>last;});
    stopDebridWorker(first);
    const auto partial=readFile(root+"/downloads/1/fixture.pkg");
    assert(!partial.empty() && partial.size()<4096);
    assert(readFile(root+"/torrents/1.torrent.transport")=="1\n");
    assert(writeFile(root+"/settings.txt","debrid=4\ndownload-method=0\n"));
    const pid_t second=startDebridWorker(binary,folder,true);
    const auto resumed=awaitDebridRow([&](const DownloadRow& row){
        return row.state==DownloadState::Active && row.done>partial.size() && row.done<4096;
    });
    assert(resumed.total==4096 && resumed.done<resumed.total);
    const auto finished=awaitDebridRow([](const DownloadRow& row){return row.state==DownloadState::Complete;});
    assert(finished.done==4096 && finished.total==4096);
    assert(readFile(root+"/downloads/1/fixture.pkg")==std::string(4096,'r'));
    assert(readFile(root+"/torrents/1.torrent.verified").substr(41)=="fixture.pkg\t4096\n");
    stopDebridWorker(second);
    std::filesystem::remove_all(root);
    std::cout<<"Real-Debrid continues after the store closes and resumes from disk after the worker restarts.\n";
}
static void checkRows(const std::vector<DownloadRow>& jobs,const std::string&root,DownloadState second){
    assert(jobs.size()==2);
    assert(jobs[0].id==8&&jobs[0].state==DownloadState::Complete&&jobs[0].done==16&&jobs[0].total==16&&jobs[0].outputDir==root+"/downloads/8");
    assert(jobs[1].id==12&&jobs[1].state==second&&jobs[1].done==4&&jobs[1].total==32&&jobs[1].outputDir=="/mnt/usb0/NULL_store/downloads/12");
}
static void checkRows(DownloadController&controller,const std::string&root,DownloadState second){
    uint64_t stamp=0;std::vector<DownloadRow>jobs;assert(controller.snapshot(stamp,jobs));
    checkRows(jobs,root,second);
}
static void testFirstInstall(const std::string& root) {
    DownloadController store(root,fetch);
    uint64_t stamp=0;
    std::vector<DownloadRow> jobs;
    DownloadQueueState state=DownloadQueueState::Loading;
    assert(!store.snapshot(stamp,jobs,&state));
    assert(store.start());
    for(int n=0;n<250;++n) {
        if(store.snapshot(stamp,jobs,&state)) {
            assert(state==DownloadQueueState::Ready && store.ownsQueue() && jobs.empty());
            return;
        }
        delay();
    }
    assert(!"First installation never published a valid empty queue");
}
static void testLockedQueue(const std::string& root,const std::string& rows,bool corrupt) {
    const auto queue=root+"/downloads.tsv";
    const auto file=root+"/downloads/8/fixture.bin";
    const auto history=rows+"10\t775\tRemoved\thttps://example.org/10.torrent\t4\t8\t8\t\t\t\t1\t0\t"+root+"/downloads/10\n";
    if(!corrupt) assert(saveQueue(queue,"")); // A stale empty backup must not hide a valid primary.
    assert(saveQueue(queue,history));
    if(corrupt) {
        assert(durableReplace(queue+".bak",readFile(queue)));
        assert(durableReplace(queue,"PORTAL_QUEUE_V2\t00000000\ntruncated"));
    }
    const auto primary=readFile(queue), backup=readFile(queue+".bak");
    const int lock=open((root+"/queue-owner.lock").c_str(),O_RDWR|O_CREAT,0666);
    assert(lock>=0 && flock(lock,LOCK_EX|LOCK_NB)==0);
    {
        DownloadController store(root,fetch);
        assert(store.start());
        uint64_t stamp=0;
        std::vector<DownloadRow> jobs;
        DownloadQueueState state=DownloadQueueState::Loading;
        auto awaitState=[&](DownloadQueueState expected) {
            for(int n=0;n<250;++n) {
                if(store.snapshot(stamp,jobs,&state)) checkRows(jobs,root,DownloadState::Paused);
                if(state==expected && !jobs.empty()) return;
                delay();
            }
            assert(!"Saved queue did not reach expected ownership state");
        };
        awaitState(DownloadQueueState::Saved);
        assert(!store.ownsQueue());
        store.toggle(12);
        store.remove(8,true);
        for(int n=0;n<30;++n) {
            delay();
            store.snapshot(stamp,jobs,&state);
            assert(state==DownloadQueueState::Saved && !store.ownsQueue());
            checkRows(jobs,root,DownloadState::Paused);
        }
        assert(readFile(queue)==primary && readFile(queue+".bak")==backup);
        assert(readFile(file)=="generated sample");
        if(!corrupt) {
            assert(flock(lock,LOCK_UN)==0);
            awaitState(DownloadQueueState::Ready);
            checkRows(store,root,DownloadState::Paused);
            assert(store.ownsQueue() && readFile(file)=="generated sample");
        }
    }
    if(corrupt) assert(readFile(queue)==primary && readFile(queue+".bak")==backup);
    close(lock);
}
static void awaitMode(DownloadController&controller,const std::string&root,const std::string&mode,DownloadState second){
    for(int n=0;n<500;n++){checkRows(controller,root,second);if(controller.connectionStatus().find(mode)==0)return;delay();}assert(!"Queue owner did not switch");
}
int main(int argc,char**argv){
    if(argc==3)return runDebridWorker(argv[2],std::string(argv[1])=="debrid-resume");
    if(argc==2&&std::string(argv[1])=="--http-background"){testBackgroundDebrid(argv[0]);return 0;}
    assert(argc==2);char folder[]="/tmp/nullstore-handoff-XXXXXX";assert(mkdtemp(folder));std::string root=folder;
    std::string rows="8\t773\tComplete generated fixture\thttps://example.org/8.torrent\t4\t16\t16\t\thttps://example.org/8.html\t\t0\t0\t"+root+"/downloads/8\n12\t774\tPaused generated fixture\thttps://example.org/12.torrent\t3\t4\t32\t\thttps://example.org/12.html\t\t0\t0\t/mnt/usb0/NULL_store/downloads/12\n";
    testFirstInstall(root);
    assert(std::filesystem::create_directories(root+"/downloads/8"));
    assert(writeFile(root+"/downloads/8/fixture.bin","generated sample"));
    testLockedQueue(root,rows,true);
    testLockedQueue(root,rows,false);
    assert(saveQueue(root+"/downloads.tsv",rows));
    {
        DownloadController controller(root,fetch);assert(controller.start());
        for(int n=0;n<500&&controller.connectionStatus().find("In-app")!=0;n++)delay();checkRows(controller,root,DownloadState::Paused);
        DownloadState second=DownloadState::Paused;
        for(int cycle=0;cycle<2;cycle++){
            controller.setup();int probe=open((root+"/queue-owner.lock").c_str(),O_RDWR);assert(probe>=0);bool released=false;
            for(int n=0;n<200;n++){checkRows(controller,root,second);if(flock(probe,LOCK_EX|LOCK_NB)==0){flock(probe,LOCK_UN);released=true;break;}delay();}close(probe);assert(released);
            pid_t service=-1;char*args[]={argv[1],const_cast<char*>(root.c_str()),nullptr};assert(posix_spawn(&service,argv[1],nullptr,nullptr,args,environ)==0);
            awaitMode(controller,root,"Background service connected",second);
            if(cycle==0){controller.cancel(12);bool cancelled=false;for(int n=0;n<300;n++){uint64_t stamp=0;std::vector<DownloadRow>jobs;controller.snapshot(stamp,jobs);assert(jobs.size()==2);if(jobs[1].state==DownloadState::Cancelled){cancelled=true;break;}delay();}assert(cancelled);second=DownloadState::Cancelled;}
            controller.stopService();awaitMode(controller,root,"In-app downloads",second);int status=-1;assert(waitpid(service,&status,0)==service&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
            assert(readFile(root+"/downloads/8/fixture.bin")=="generated sample");struct stat st;assert(stat((root+"/downloads.tsv").c_str(),&st)==0&&(st.st_mode&0777)==0644);
        }
    }
    for(const char*name:{"downloads.tsv","downloads.tsv.bak","queue-owner.lock","service-stopped.txt","downloads/8/fixture.bin"})unlink((root+"/"+name).c_str());rmdir((root+"/downloads/8").c_str());rmdir((root+"/downloads").c_str());rmdir((root+"/torrents").c_str());rmdir(root.c_str());
    std::cout<<"Repeated app/service handoffs preserve the list, IDs, states, progress, custom paths and downloaded files.\n";
    testBackgroundDebrid(argv[0]);
}
