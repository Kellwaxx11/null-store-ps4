#include "../src/installer.h"
#include "../src/queue_store.h"
#include <cassert>
#include <atomic>
#include <iostream>
static std::atomic<int>registrations(0),starts(0),resumes(0);static std::atomic<bool>resumed(false),queryFails(false);
static bool reg(const InstallPackage&,int&id,std::string&){++registrations;id=55;return true;}
static bool start(int id,std::string&error){assert(id==55);++starts;error="Injected start failure";return false;}
static bool resume(int id,std::string&){assert(id==55);++resumes;resumed=true;return true;}
static bool poll(int id,int&percent,bool&complete,std::string&error){assert(id==55);if(queryFails){error="Injected query failure";return false;}complete=resumed;percent=resumed?100:0;return true;}
static void pauseMs(){struct timespec t={0,5000000};nanosleep(&t,0);}
static bool waitFor(PackageInstaller&i,InstallState state,std::vector<InstallPackage>&view){uint64_t stamp=0;bool busy=true;std::string error;for(int n=0;n<300;n++){i.snapshot(stamp,view,busy,error);if(!busy&&!view.empty()&&view[0].state==state)return true;pauseMs();}return false;}

namespace fresh {
static const std::string reported = "System installation needs attention (0x80990019). See installer.log for details.";
enum class Status { Reported, Other, Live, Complete };
static std::atomic<Status> status{Status::Reported};
static std::atomic<bool> refuse{false};
static std::atomic<int> attempts{0}, newStarts{0}, checks{0};
static bool registerNew(const InstallPackage& p, int& id, std::string& error) {
    ++attempts;
    assert(p.jobId == 1 && p.taskId == -1 && p.contentType == 0x1a && p.bytes == 4096);
    if (refuse) {
        error = "A system installation task already exists (0x80990015).";
        return false;
    }
    id = 78;
    return true;
}
static bool startNew(int id, std::string&) { assert(id == 78); ++newStarts; return true; }
static bool check(int id, int& percent, bool& done, std::string& error) {
    if (id == 78) { assert(newStarts == 1); percent = 100; done = true; return true; }
    assert(id == 77);
    ++checks;
    const auto now = status.load();
    if (now == Status::Reported || now == Status::Other) {
        error = now == Status::Reported ? reported : "Temporary error (0x80990018)";
        return false;
    }
    done = now == Status::Complete;
    percent = done ? 100 : 43;
    return true;
}

static void run(const std::string& root, const std::string& path, const std::string& header) {
    InstallBackend api = {registerNew, startNew, check, resume};
    std::vector<InstallPackage> view;
    const std::string journal = root + "/installs.tsv";
    const std::string saved = "1\t" + path + "\tbase.pkg\t" + header.substr(0x40, 36) +
                              "\t4096\t77\t5\t37\t" + reported + "\n";
    auto openPicker = [&](PackageInstaller& installer) {
        assert(installer.start());
        installer.scan(1);
        assert(waitFor(installer, InstallState::Error, view));
        assert(view.size() == 1 && view[0].taskId == 77 && canRetryInstallAsNew(view[0]));
    };
    // A changed system result always supersedes the confirmation.
    for (auto current : {Status::Live, Status::Complete, Status::Other}) {
        assert(saveQueue(journal, saved));
        PackageInstaller installer(root, api);
        openPicker(installer);
        status = current;
        installer.submit(path, true);
        const auto expected = current == Status::Live ? InstallState::Installing :
                              current == Status::Complete ? InstallState::Complete : InstallState::Error;
        assert(waitFor(installer, expected, view));
        assert(view[0].taskId == 77 && !canRetryInstallAsNew(view[0]));
        installer.submit(path, true);
        assert(attempts == 0 && newStarts == 0);
    }
    status = Status::Reported;
    assert(saveQueue(journal, saved));
    {
        PackageInstaller installer(root, api);
        openPicker(installer);
        auto package = view[0];
        package.state = InstallState::Unavailable;
        assert(canRetryInstallAsNew(package));
        package.jobId = 0;
        assert(!canRetryInstallAsNew(package));
        package.jobId = 1;
        package.taskId = -1;
        assert(!canRetryInstallAsNew(package));
        package.taskId = 77;
        package.note = "BGFT service initialization failed (0x80990019).";
        assert(!canRetryInstallAsNew(package));
        // A normal retry must never register a second task, even with this exact code.
        checks = 0;
        installer.submit(path);
        assert(waitFor(installer, InstallState::Error, view));
        assert(checks == 1 && attempts == 0);
        auto assertRejected = [&] {
            installer.submit(path, true);
            assert(waitFor(installer, InstallState::Error, view));
            assert(view[0].taskId == 77 && loadQueue(journal) == saved && newStarts == 0);
        };
        auto changed = header;
        changed[0x40 + 15] = '2';
        assert(durableReplace(path, changed));
        assertRejected();
        changed = header;
        changed.resize(8192);
        changed[0x436] = 0x20;
        assert(durableReplace(path, changed));
        assertRejected();
        assert(durableReplace(path, header));
        const auto torrents = root + "/torrents";
        const auto transport = torrents + "/1.torrent.transport";
        assert(mkdir(torrents.c_str(), 0700) == 0 && durableReplace(transport, "1\n"));
        assert(durableReplace(path + ".parts", "1"));
        assertRejected(); // Its Debrid transfer started again after the initial scan.
        assert(unlink((path + ".parts").c_str()) == 0);
        assert(unlink(transport.c_str()) == 0 && rmdir(torrents.c_str()) == 0);
        assert(attempts == 0);
        refuse = true;
        assertRejected();
        assert(attempts == 1);
    }
    {
        PackageInstaller installer(root, api);
        openPicker(installer);
        refuse = false;
        installer.submit(path, true);
        installer.submit(path, true);
        assert(waitFor(installer, InstallState::Complete, view));
        assert(view.size() == 1 && view[0].taskId == 78 && attempts == 2 && newStarts == 1);
        auto rows = loadQueue(journal);
        assert(rows.find("\t78\t4\t100\tInstalled\n") != std::string::npos);
        assert(std::count(rows.begin(), rows.end(), '\n') == 1);
    }
}
}
int main(){
 char folder[]="/tmp/nullstore-installer-retry-XXXXXX";assert(mkdtemp(folder));std::string root=folder;mkdir((root+"/downloads").c_str(),0700);mkdir((root+"/downloads/1").c_str(),0700);
 std::string path=root+"/downloads/1/base.pkg",header(4096,0);header[0]=0x7f;header[1]='C';header[2]='N';header[3]='T';header[0x77]=0x1a;header.replace(0x40,36,"IV0000-TEST00001_00-TESTPACKAGE00001");header[0x436]=0x10;assert(durableReplace(path,header));
 InstallBackend api={reg,start,poll,resume};std::vector<InstallPackage>view;
 {PackageInstaller i(root,api);assert(i.start());i.scan(1);assert(waitFor(i,InstallState::Ready,view));i.submit(path);assert(waitFor(i,InstallState::Error,view));assert(view[0].taskId==55&&registrations==1&&starts==1);}
 // Reopen after a failed native start, then retry the same journaled task ID.
 {PackageInstaller i(root,api);assert(i.start());i.scan(1);assert(waitFor(i,InstallState::Error,view));queryFails=true;i.submit(path);assert(waitFor(i,InstallState::Error,view)&&view[0].note=="Injected query failure");assert(registrations==1&&resumes==0);queryFails=false;i.submit(path);assert(waitFor(i,InstallState::Complete,view));assert(view[0].taskId==55&&registrations==1&&starts==1&&resumes==1);}
 fresh::run(root,path,header);
 unlink(path.c_str());unlink((root+"/installs.tsv").c_str());unlink((root+"/installs.tsv.bak").c_str());rmdir((root+"/downloads/1").c_str());rmdir((root+"/downloads").c_str());rmdir(root.c_str());std::cout<<"Normal retry preserves the owned task. Explicit retry rechecks the task and package before a single registration.\n";
}
