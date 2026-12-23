#include "../src/archive_path.h"

#include <cassert>
#include <iostream>

int main()
{
    assert(safeArchiveEntryPath("CUSA00001.pkg", S_IFREG));
    assert(safeArchiveEntryPath("data/eboot.bin", S_IFREG));
    assert(safeArchiveEntryPath("data/", S_IFDIR));
    assert(!safeArchiveEntryPath("", S_IFREG));
    assert(!safeArchiveEntryPath("../outside.pkg", S_IFREG));
    assert(!safeArchiveEntryPath("data/../outside.pkg", S_IFREG));
    assert(!safeArchiveEntryPath("/absolute.pkg", S_IFREG));
    assert(!safeArchiveEntryPath("C:/absolute.pkg", S_IFREG));
    assert(!safeArchiveEntryPath("data\\outside.pkg", S_IFREG));
    assert(!safeArchiveEntryPath("data/link", S_IFREG, true));
    assert(!safeArchiveEntryPath("data/link", S_IFLNK));
    assert(!safeArchiveEntryPath("data/device", S_IFCHR));
    assert(!safeArchiveEntryPath("data//file.pkg", S_IFREG));
    assert(!safeArchiveEntryPath("data/./file.pkg", S_IFREG));
    assert(!safeArchiveEntryPath(std::string(513, 'a'), S_IFREG));
    std::cout << "Archive entry path/type validation passed.\n";
}
