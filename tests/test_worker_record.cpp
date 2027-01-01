// Worker verification after a restart: the verified-build record, the install state and the launch gate
// (src/worker_record.h, src/worker_launch_gate.h). Pure logic and temporary files; the console is not involved.
#include "worker_launch_gate.h"
// assert() carries side effects in these tests: keep it live even when a build defines NDEBUG.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

using WorkerRecord::Match;
using WorkerRecord::Record;

static const std::string kBuild(64, 'a');
static const std::string kOtherBuild(64, 'b');

static std::string makeTempDir() {
    char pattern[] = "/tmp/worker-record-XXXXXX";
    char* dir = mkdtemp(pattern);
    assert(dir);
    return dir;
}

static void writeBytes(const std::string& path, const std::string& bytes) {
    FILE* file = fopen(path.c_str(), "wb");
    assert(file);
    assert(fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size());
    fclose(file);
}

static void testRecordFormat() {
    Record record{ WorkerRecord::kContent, kBuild, 1234567 };
    Record parsed;
    assert(WorkerRecord::parse(WorkerRecord::format(record), parsed));
    assert(parsed.content == record.content && parsed.build == kBuild && parsed.size == 1234567);

    Record ignored;
    assert(!WorkerRecord::parse("content=x\nbuild=y\n", ignored));                     // no size
    assert(!WorkerRecord::parse("content=x\nbuild=y\nsize=12x\n", ignored));           // size not decimal
    assert(!WorkerRecord::parse("content=x\nbuild=y\nsize=\n", ignored));              // empty size
    assert(!WorkerRecord::parse("content=x\nbuild=y\nsize=5\nextra=1\n", ignored));    // unknown key
    assert(!WorkerRecord::parse("content x\nbuild=y\nsize=5\n", ignored));             // no '='
    assert(!WorkerRecord::parse("", ignored));
    std::puts("  record format: ok");
}

static void testBundledRecordAndFiles() {
    const std::string dir = makeTempDir();
    const std::string pkg = dir + "/download-worker.pkg";
    const std::string path = dir + "/worker-verified.txt";
    Record bundled;
    assert(!WorkerRecord::bundledRecord(kBuild, pkg.c_str(), bundled));     // package missing
    writeBytes(pkg, std::string(4096, 'x'));
    assert(!WorkerRecord::bundledRecord("short", pkg.c_str(), bundled));     // build ID not 64 characters
    assert(WorkerRecord::bundledRecord(kBuild, pkg.c_str(), bundled));
    assert(bundled.size == 4096 && bundled.build == kBuild && bundled.content == WorkerRecord::kContent);

    // No record file is Absent, and so is a corrupt one.
    assert(WorkerRecord::matchRecord(path, bundled) == Match::Absent);
    writeBytes(path, "garbage");
    assert(WorkerRecord::matchRecord(path, bundled) == Match::Absent);

    std::string error;
    assert(WorkerRecord::save(path, bundled, error));
    assert(WorkerRecord::matchRecord(path, bundled) == Match::Matches);

    // Any change to the bundled package or build is a mismatch.
    Record resized = bundled;
    resized.size = 4097;
    assert(WorkerRecord::matchRecord(path, resized) == Match::Mismatch);
    Record rebuilt = bundled;
    rebuilt.build = kOtherBuild;
    assert(WorkerRecord::matchRecord(path, rebuilt) == Match::Mismatch);

    WorkerRecord::clear(path);
    assert(WorkerRecord::matchRecord(path, bundled) == Match::Absent);
    std::printf("  record files: ok (%s)\n", dir.c_str());
}

static void testInstalledState() {
    using S = WorkerInstallState;
    using D = WorkerPackageMatch;
    using R = Match;
    // Not listed by the system.
    assert(installedState(false, D::Unverified, false, R::Matches) == S::Missing);
    // Readable package digests decide first.
    assert(installedState(true, D::Different, true, R::Matches) == S::Different);
    assert(installedState(true, D::Current, false, R::Absent) == S::Current);
    // This session confirmed the install (state 3 after Install worker, unchanged).
    assert(installedState(true, D::Unverified, true, R::Absent) == S::Current);
    // After a restart the package cannot be read: a matching record makes it Current.
    assert(installedState(true, D::Unverified, false, R::Matches) == S::Current);
    // Otherwise it is only Installed (state 5).
    assert(installedState(true, D::Unverified, false, R::Absent) == S::Installed);
    assert(installedState(true, D::Unverified, false, R::Mismatch) == S::Installed);
    std::puts("  install state: ok");
}

static void testLaunchGateScenarios() {
    using S = WorkerInstallState;
    using R = Match;
    // 1. State 5 with a matching record launches.
    const S afterRestartWithRecord = installedState(true, WorkerPackageMatch::Unverified, false, R::Matches);
    assert(launchGate(afterRestartWithRecord, R::Matches) == LaunchGate::Verified);

    // 2. State 5 without a record: one launch, then the running worker must report the bundled build.
    const S withoutRecord = installedState(true, WorkerPackageMatch::Unverified, false, R::Absent);
    assert(launchGate(withoutRecord, R::Absent) == LaunchGate::LaunchAndCheck);
    assert(runningBuildMatches(kBuild, kBuild));           // the IPC check passes: the record is written
    assert(!runningBuildMatches(kOtherBuild, kBuild));     // an older worker reports another build
    assert(!runningBuildMatches("", kBuild));              // no answer or a protocol mismatch
    assert(!runningBuildMatches(kBuild.substr(1), kBuild));

    // 3. State 5 with a mismatched record refuses with the outdated message.
    const S mismatched = installedState(true, WorkerPackageMatch::Unverified, false, R::Mismatch);
    const LaunchGate refused = launchGate(mismatched, R::Mismatch);
    assert(refused == LaunchGate::Outdated);
    assert(launchGateMessage(refused) == "The installed worker is outdated. Reinstall it, then restart the PS4.");

    // 4. State 3 is unchanged: it launches.
    assert(launchGate(S::Current, R::Absent) == LaunchGate::Verified);

    // The other refusals say what is wrong and what to do.
    assert(launchGate(S::Missing, R::Absent) == LaunchGate::NotInstalled);
    assert(launchGateMessage(LaunchGate::NotInstalled).find("Install worker") != std::string::npos);
    assert(launchGate(S::Installing, R::Absent) == LaunchGate::Installing);
    assert(launchGate(S::Unknown, R::Absent) == LaunchGate::Unknown);
    assert(launchGate(S::Different, R::Absent) == LaunchGate::Outdated);
    for (const LaunchGate gate : { LaunchGate::Outdated, LaunchGate::NotInstalled, LaunchGate::Installing,
                                   LaunchGate::Unknown }) {
        const std::string text = launchGateMessage(gate);
        assert(!text.empty());
        assert(text.find("Keep NULL_store open") == std::string::npos);
    }
    std::puts("  launch gate scenarios: ok");
}

int main() {
    testRecordFormat();
    testBundledRecordAndFiles();
    testInstalledState();
    testLaunchGateScenarios();
    std::puts("test_worker_record: all checks passed");
    return 0;
}
