// The archive picker and the extractor on a folder the way the console sees it.
//
// On the PS4 the libc lstat is a stub that always fails with ENOSYS (src/path_info.h).
// This test makes the host do the same, so any call to lstat in the extractor shows up
// as a missing archive, which is what the console showed. The host build defines
// PORTAL_HOST and PORTAL_DESCRIPTOR_STAT, so portalPathInfo goes open + fstat, as on
// the console, and does not call the overridden lstat.
#include "../src/archive_extractor.h"

#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <thread>

#include <sys/stat.h>
#include <unistd.h>

extern "C" int lstat(const char*, struct stat*) noexcept
{
    errno = ENOSYS;
    return -1;
}

using namespace ns;

static void writeText(const std::string& path, const std::string& text)
{
    FILE* file = fopen(path.c_str(), "wb");
    assert(file);
    assert(fwrite(text.data(), 1, text.size(), file) == text.size());
    fclose(file);
}

static std::string readText(const std::string& path)
{
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return "";
    std::string text;
    char buffer[4096];
    size_t count = 0;
    while ((count = fread(buffer, 1, sizeof buffer, file)) > 0) text.append(buffer, count);
    fclose(file);
    return text;
}

static ArchiveState waitSettled(ArchiveExtractor& extractor, int job)
{
    ArchiveProgress progress;
    for (int i = 0; i < 2000; ++i) {
        assert(extractor.snapshot(job, progress));
        if (progress.state != ArchiveState::Queued && progress.state != ArchiveState::Extracting) return progress.state;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(!"extraction did not settle");
    return progress.state;
}

// A ZIP holding one stored entry. The reader must seek to the central directory at the end.
static uint32_t crc32Of(const std::string& data)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char byte : data) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void put16(std::string& out, uint32_t value)
{
    out.push_back(static_cast<char>(value & 0xff));
    out.push_back(static_cast<char>((value >> 8) & 0xff));
}

static void put32(std::string& out, uint32_t value)
{
    put16(out, value & 0xffff);
    put16(out, value >> 16);
}

static std::string storedZip(const std::string& name, const std::string& data)
{
    const uint32_t crc = crc32Of(data);
    std::string zip;
    put32(zip, 0x04034b50);  // local file header
    put16(zip, 20); put16(zip, 0); put16(zip, 0); put16(zip, 0); put16(zip, 0x21);
    put32(zip, crc); put32(zip, data.size()); put32(zip, data.size());
    put16(zip, name.size()); put16(zip, 0);
    zip += name;
    zip += data;
    const uint32_t directoryOffset = static_cast<uint32_t>(zip.size());
    put32(zip, 0x02014b50);  // central directory header
    put16(zip, 20); put16(zip, 20); put16(zip, 0); put16(zip, 0); put16(zip, 0); put16(zip, 0x21);
    put32(zip, crc); put32(zip, data.size()); put32(zip, data.size());
    put16(zip, name.size()); put16(zip, 0); put16(zip, 0); put16(zip, 0); put16(zip, 0);
    put32(zip, 0); put32(zip, 0);
    zip += name;
    const uint32_t directorySize = static_cast<uint32_t>(zip.size()) - directoryOffset;
    put32(zip, 0x06054b50);  // end of central directory
    put16(zip, 0); put16(zip, 0); put16(zip, 1); put16(zip, 1);
    put32(zip, directorySize); put32(zip, directoryOffset); put16(zip, 0);
    return zip;
}

int main()
{
    char dir[] = "/tmp/archive-extractor-XXXXXX";
    assert(mkdtemp(dir));
    const std::string root = dir;
    const std::string job = root + "/downloads/25";
    assert(mkdir((root + "/downloads").c_str(), 0777) == 0);
    assert(mkdir(job.c_str(), 0777) == 0);

    // The folder from the report: an archive, and the stale record an earlier run left.
    // The archive is not a real RAR, so the extraction itself must fail.
    writeText(job + "/Gran.Turismo.7_CUSA24767.rar", std::string(4096, 'x'));
    writeText(job + "/.nullstore-extraction.tsv", "COMPLETE\n");

    // 1. The archive is listed even though lstat fails.
    const auto files = scanArchiveFiles(root, 25, job);
    assert(files.size() == 1);
    assert(files[0].name == "Gran.Turismo.7_CUSA24767.rar");
    assert(files[0].bytes == 4096);

    // 2. A COMPLETE record with no extracted entries is not believed: the archive is run, and it fails.
    ArchiveExtractor extractor(root);
    assert(extractor.start());
    assert(extractor.enqueue(25, job, 1));
    assert(waitSettled(extractor, 25) == ArchiveState::Failed);

    // 3. A failed job is not started again by an ordinary call, which the app makes every frame.
    ArchiveProgress progress;
    assert(extractor.enqueue(25, job, 1));
    assert(extractor.snapshot(25, progress) && progress.state == ArchiveState::Failed);
    // 4. An explicit retry runs it again, and it fails again on the same archive.
    assert(extractor.enqueue(25, job, 1, true));
    assert(waitSettled(extractor, 25) == ArchiveState::Failed);

    // 5. Nothing claimed completion: the record is still the one from the earlier run.
    assert(readText(job + "/.nullstore-extraction.tsv") == "COMPLETE\n");

    // 6. A cancel that arrives before the worker starts stops the job during the archive pass,
    //    so no COMPLETE is written and the state can be deleted.
    const std::string cancelJob = root + "/downloads/26";
    assert(mkdir(cancelJob.c_str(), 0777) == 0);
    writeText(cancelJob + "/Game.rar", std::string(4096, 'x'));
    ArchiveExtractor cancelling(root);
    assert(cancelling.enqueue(26, cancelJob, 1));
    cancelling.cancel(26);
    assert(cancelling.start());
    assert(waitSettled(cancelling, 26) == ArchiveState::Cancelled);
    assert(readText(cancelJob + "/.nullstore-extraction.tsv") == "CANCELLED\n");

    // 7. A stored ZIP extracts through the seeking reader, and the file is written.
    const std::string zipJob = root + "/downloads/27";
    assert(mkdir(zipJob.c_str(), 0777) == 0);
    writeText(zipJob + "/Game.zip", storedZip("hello.txt", "hello archive\n"));
    ArchiveExtractor zipper(root);
    assert(zipper.enqueue(27, zipJob, 1));
    assert(zipper.start());
    assert(waitSettled(zipper, 27) == ArchiveState::Complete);
    assert(readText(zipJob + "/hello.txt") == "hello archive\n");
    assert(readText(zipJob + "/.nullstore-extraction.tsv").find("COMPLETE\n") != std::string::npos);
    // The byte count that drives the percentage ends at the full unpacked size.
    ArchiveProgress zipProgress;
    assert(zipper.snapshot(27, zipProgress));
    assert(zipProgress.bytesTotal == 14 && zipProgress.bytesDone == zipProgress.bytesTotal);

    // 8. A folder the extraction creates is writable by other processes (mode 0777),
    //    so the process that later deletes the download can remove its contents.
    const std::string nestedJob = root + "/downloads/28";
    assert(mkdir(nestedJob.c_str(), 0777) == 0);
    writeText(nestedJob + "/Game.zip", storedZip("sub/nested.txt", "nested\n"));
    ArchiveExtractor nester(root);
    assert(nester.enqueue(28, nestedJob, 1));
    assert(nester.start());
    assert(waitSettled(nester, 28) == ArchiveState::Complete);
    assert(readText(nestedJob + "/sub/nested.txt") == "nested\n");
    struct stat folder {};
    assert(stat((nestedJob + "/sub").c_str(), &folder) == 0);
    assert((folder.st_mode & 0777) == 0777);

    // 9. A ZIP inside a ZIP: the archive found inside the first one is extracted too,
    //    and the folder holds its file. Totals cover both passes.
    const std::string nestedZipJob = root + "/downloads/30";
    assert(mkdir(nestedZipJob.c_str(), 0777) == 0);
    writeText(nestedZipJob + "/Outer.zip", storedZip("inner.zip", storedZip("sub/deep.txt", "deep\n")));
    ArchiveExtractor nestedZip(root);
    assert(nestedZip.enqueue(30, nestedZipJob, 1));
    assert(nestedZip.start());
    assert(waitSettled(nestedZip, 30) == ArchiveState::Complete);
    assert(readText(nestedZipJob + "/sub/deep.txt") == "deep\n");
    ArchiveProgress nestedProgress;
    assert(nestedZip.snapshot(30, nestedProgress));
    assert(nestedProgress.entriesTotal == 2 && nestedProgress.bytesDone == nestedProgress.bytesTotal);

    // 10. Old-style multi-volume RAR: stem.rar with stem.r00, stem.r01 is one archive in the
    //     picker, with the bytes of all its volumes. A volume with no first volume is not listed.
    const std::string volumeJob = root + "/downloads/31";
    assert(mkdir(volumeJob.c_str(), 0777) == 0);
    writeText(volumeJob + "/Game.rar", std::string(100, 'a'));
    writeText(volumeJob + "/Game.r00", std::string(200, 'b'));
    writeText(volumeJob + "/Game.r01", std::string(300, 'c'));
    writeText(volumeJob + "/Orphan.r00", std::string(50, 'd'));
    const auto volumes = scanArchiveFiles(root, 31, volumeJob);
    assert(volumes.size() == 1 && volumes[0].name == "Game.rar" && volumes[0].bytes == 600);

    // 11. Listing reads the files without extracting them; a selection then extracts only
    //     the chosen file and leaves the other archive's file alone.
    const std::string pickJob = root + "/downloads/32";
    assert(mkdir(pickJob.c_str(), 0777) == 0);
    writeText(pickJob + "/one.zip", storedZip("a.txt", "alpha\n"));
    writeText(pickJob + "/two.zip", storedZip("b.txt", "beta\n"));
    ArchiveExtractor picker(root);
    assert(picker.start());
    assert(picker.requestListing(32, pickJob));
    ArchiveListing listed;
    for (int tries = 0; tries < 2000 && !(picker.listing(32, listed) && (listed.ready || !listed.error.empty())); ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(listed.ready && listed.entries.size() == 2);
    assert(listed.entries[0].archive == "one.zip" && listed.entries[0].path == "a.txt" && listed.entries[0].bytes == 6);
    assert(listed.entries[1].archive == "two.zip" && listed.entries[1].path == "b.txt");
    assert(readText(pickJob + "/a.txt").empty());
    picker.forgetListing(32);
    const std::vector<std::string> chosen = {archiveEntryKey("one.zip", "a.txt")};
    assert(picker.enqueue(32, pickJob, 1, false, &chosen));
    assert(waitSettled(picker, 32) == ArchiveState::Complete);
    assert(readText(pickJob + "/a.txt") == "alpha\n");
    FILE* skippedFile = fopen((pickJob + "/b.txt").c_str(), "rb");
    assert(skippedFile == nullptr); // not extracted
    if (skippedFile) fclose(skippedFile);
    ArchiveProgress pickedProgress;
    assert(picker.snapshot(32, pickedProgress));
    assert(pickedProgress.entriesTotal == 1 && pickedProgress.entriesDone == 1);

    // 12. A finished extraction removes the packages that cannot be installed (empty, or cut
    //     short of their declared size) in the job folder and its subfolders. A complete
    //     package, a package a download still writes (".parts" record) and other files stay.
    const std::string cleanJob = root + "/downloads/33";
    assert(mkdir(cleanJob.c_str(), 0777) == 0);
    assert(mkdir((cleanJob + "/sub").c_str(), 0777) == 0);
    writeText(cleanJob + "/game.zip", storedZip("a.txt", "alpha\n"));
    auto writePackage = [](const std::string& path, uint64_t declared, size_t bytes) {
        std::string data(bytes, '\0');
        data[0] = 0x7f;
        data[1] = 'C';
        data[2] = 'N';
        data[3] = 'T';
        for (size_t i = 0; i < 8; ++i) data[0x430 + i] = static_cast<char>((declared >> (56 - 8 * i)) & 0xff);
        writeText(path, data);
    };
    writePackage(cleanJob + "/complete.pkg", 0x440, 0x440);
    writePackage(cleanJob + "/cut.pkg", 5000, 0x440);
    writeText(cleanJob + "/empty.pkg", "");
    writePackage(cleanJob + "/sub/cut-deeper.pkg", 5000, 0x440);
    writePackage(cleanJob + "/busy.pkg", 5000, 0x440);
    writeText(cleanJob + "/busy.pkg.parts", "0");
    writeText(cleanJob + "/notes.txt", "keep\n");
    ArchiveExtractor cleaner(root);
    assert(cleaner.start());
    assert(cleaner.enqueue(33, cleanJob, 1, false, nullptr));
    assert(waitSettled(cleaner, 33) == ArchiveState::Complete);
    struct stat gone {};
    assert(stat((cleanJob + "/cut.pkg").c_str(), &gone) != 0);
    assert(stat((cleanJob + "/empty.pkg").c_str(), &gone) != 0);
    assert(stat((cleanJob + "/sub/cut-deeper.pkg").c_str(), &gone) != 0);
    assert(stat((cleanJob + "/complete.pkg").c_str(), &gone) == 0);
    assert(stat((cleanJob + "/busy.pkg").c_str(), &gone) == 0);
    assert(stat((cleanJob + "/notes.txt").c_str(), &gone) == 0);
    assert(readText(cleanJob + "/a.txt") == "alpha\n");

    std::cout << "Archive picker and extractor on a PS4-style stat: listing, stale records, failed retries, cancel, ZIP reading, shared folders and state files passed.\n";
    return 0;
}
