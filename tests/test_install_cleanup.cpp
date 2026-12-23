#include "../src/install_cleanup.h"

#include <cassert>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int main()
{
    char rootTemplate[] = "/tmp/null-store-cleanup-XXXXXX";
    const char* made = mkdtemp(rootTemplate);
    assert(made);
    const std::string root = made;
    const std::string downloads = root + "/downloads";
    const std::string job = downloads + "/7";
    assert(mkdir(downloads.c_str(), 0700) == 0);
    assert(mkdir(job.c_str(), 0700) == 0);
    const std::string package = job + "/base.PKG";
    int fd = open(package.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    assert(fd >= 0);
    assert(write(fd, "pkg", 3) == 3);
    close(fd);
    assert(validInstallCleanupPath(root, 7, job, package));
    assert(!validInstallCleanupPath(root, 8, job, package));
    assert(!validInstallCleanupPath(root, 7, job, job + "/../outside.pkg"));
    assert(!validInstallCleanupPath(root, 7, job, root + "/outside.pkg"));
    assert(!validInstallCleanupPath(root, 7, job, package + ".txt"));

    assert(symlink(package.c_str(), (job + "/link.pkg").c_str()) == 0);
    assert(!validInstallCleanupPath(root, 7, job, job + "/link.pkg"));
    const std::string outside = root + "/outside";
    assert(mkdir(outside.c_str(), 0700) == 0);
    assert(symlink(outside.c_str(), (job + "/linked-dir").c_str()) == 0);
    assert(!validInstallCleanupPath(root, 7, job, job + "/linked-dir/outside.pkg"));

    unlink((job + "/link.pkg").c_str());
    unlink((job + "/linked-dir").c_str());
    unlink(package.c_str());
    rmdir(outside.c_str());
    rmdir(job.c_str());
    rmdir(downloads.c_str());
    rmdir(root.c_str());
    return 0;
}
