#include "test_source_setup.h"
#include "../src/download_manager.h"
#include <ctime>
#include <unistd.h>
#include <iostream>
static std::string metainfo,tracker;
static bool fetch(const std::string&url,std::string&out,size_t,const std::string&){out=readFile(url.find("info_hash=")!=std::string::npos?tracker:metainfo);return !out.empty();}
// The first piece is on record for the next start (its place in the file is in src/torrent/resume.c).
static bool firstPieceSaved(const std::string&root){const auto saved=readFile(root+"/torrents/1.torrent.resume");return saved.size()>72&&saved[72]==1;}
int main(int argc,char**argv){registerTestSource("one","https://example.org");if(argc<5)return 3;metainfo=argv[2];tracker=argv[3];std::string root=argv[1];DownloadManager manager(root,fetch);uint64_t stamp=0;std::vector<DownloadRow>jobs;manager.snapshot(stamp,jobs);if(jobs.empty()){Game g;g.id=773;g.title="Generated restart test";g.url="https://example.org/773-test.html";TorrentLink link={"test.torrent","https://example.org/index.php?do=download&id=775"};std::string why;if(!manager.enqueue(g,link,why))return 4;}if(!manager.start())return 5;for(int i=0;i<4000;i++){manager.snapshot(stamp,jobs);for(auto&j:jobs){if(std::string(argv[4])=="rate"&&j.rate>0&&j.done<j.total){std::cout<<"Rate before first verified piece: "<<j.rate<<" bytes/s\n";return 0;}if(j.done>=32768&&j.state==DownloadState::Active){if(std::string(argv[4])=="crash"&&firstPieceSaved(root))_exit(0);if(std::string(argv[4])=="close")return 0;}if(std::string(argv[4])=="seed"&&j.state==DownloadState::Complete){ // seeding: Complete at once, still serving a moment later, ended by removing the job
            if(!seedingDownload(j)){std::cout<<"No seeding: "<<j.phase<<"\n";return 0;}
            std::cout<<"Complete and seeding\n";struct timespec wait={1,500000000};nanosleep(&wait,0);
            manager.snapshot(stamp,jobs);for(auto&k:jobs)if(k.id==j.id&&(k.state!=DownloadState::Complete||!seedingDownload(k))){std::cout<<"Seeding stopped by itself: "<<k.phase<<"\n";return 7;}
            manager.remove(j.id);for(int w=0;w<200;w++){manager.snapshot(stamp,jobs);bool seeding=false;for(auto&k:jobs)if(k.id==j.id&&seedingDownload(k))seeding=true;if(!seeding){std::cout<<"Seeding ended after removal\n";return 0;}{struct timespec tick={0,25000000};nanosleep(&tick,0);}}
            std::cerr<<"Seeding did not stop after removal\n";return 8;}
        if(j.state==DownloadState::Complete){std::cout<<"Complete after launch/relaunch\n";return 0;}if(j.state==DownloadState::Failed){std::cerr<<j.error<<"\n";return 1;}}struct timespec delay={0,5000000};nanosleep(&delay,0);}return 6;}
