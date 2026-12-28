#pragma once
#include <sys/stat.h>

// Creates a folder that other processes can write into. The umask would trim 0777
// to 0755, and a download is removed by a different process from the one that made
// its folder, which then gets "Permission denied". chmod is not affected by the
// umask, so it sets the mode exactly. It runs only on a folder this call created.
inline int makeSharedDirectory(const char* path)
{
    const int made = mkdir(path, 0777);
    if (made == 0) chmod(path, 0777);
    return made;
}
