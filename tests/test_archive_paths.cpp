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
    assert(isArchiveFileName("Game.rar"));
    assert(isArchiveFileName("GAME.RAR"));
    assert(isArchiveFileName("Game.part01.rar"));
    assert(isArchiveFileName("extras.zip"));
    assert(isArchiveFileName("bonus.7z"));
    assert(isArchiveFileName(".7z"));
    assert(!isArchiveFileName("a.b"));
    assert(!isArchiveFileName("abc"));
    assert(!isArchiveFileName("ab.r"));
    assert(!isArchiveFileName("rar"));
    assert(!isArchiveFileName("notes.txt"));
    std::cout << "Archive entry path/type validation passed.\n";
}
