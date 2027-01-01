#pragma once
// Decides whether a Start may launch the packaged worker, from what the store can see. Pure logic, so the host
// tests can drive it. The PS4 reads (installer_ps4.cpp, packaged_worker_launch.cpp) feed it.
#include "worker_install_state.h"
#include "worker_package.h"
#include "worker_record.h"
#include <string>

// Verified: launch as before. LaunchAndCheck: the installed worker cannot be read, so one launch is allowed and
// the running worker must report the bundled build over IPC. The rest are refusals with a message.
enum class LaunchGate { Verified, LaunchAndCheck, Outdated, NotInstalled, Installing, Unknown };

inline const char* launchGateName(LaunchGate gate) {
    switch (gate) {
        case LaunchGate::Verified: return "verified";
        case LaunchGate::LaunchAndCheck: return "launch-and-check";
        case LaunchGate::Outdated: return "outdated";
        case LaunchGate::NotInstalled: return "not-installed";
        case LaunchGate::Installing: return "installing";
        case LaunchGate::Unknown: return "unknown";
    }
    return "unknown";
}

// The install state from the system's answer and what the store can read.
//   present:       the system lists NULL00003 as installed
//   digest:        the package digest comparison (Unverified when the file cannot be read)
//   installedHere: this session confirmed a BGFT install of this build
//   record:        the verified-build record against the bundled build
inline WorkerInstallState installedState(bool present, WorkerPackageMatch digest, bool installedHere,
                                         WorkerRecord::Match record) {
    if (!present) return WorkerInstallState::Missing;
    if (digest == WorkerPackageMatch::Different) return WorkerInstallState::Different;
    if (digest == WorkerPackageMatch::Current || installedHere || record == WorkerRecord::Match::Matches)
        return WorkerInstallState::Current;
    return WorkerInstallState::Installed;
}

inline LaunchGate launchGate(WorkerInstallState state, WorkerRecord::Match record) {
    switch (state) {
        case WorkerInstallState::Current: return LaunchGate::Verified;
        case WorkerInstallState::Installed:
            if (record == WorkerRecord::Match::Matches) return LaunchGate::Verified;
            if (record == WorkerRecord::Match::Mismatch) return LaunchGate::Outdated;
            return LaunchGate::LaunchAndCheck;
        case WorkerInstallState::Different: return LaunchGate::Outdated;
        case WorkerInstallState::Missing: return LaunchGate::NotInstalled;
        case WorkerInstallState::Installing: return LaunchGate::Installing;
        case WorkerInstallState::Unknown:
        case WorkerInstallState::Unchecked: return LaunchGate::Unknown;
    }
    return LaunchGate::Unknown;
}

// The message for a refused start. Empty for Verified and LaunchAndCheck.
inline std::string launchGateMessage(LaunchGate gate) {
    switch (gate) {
        case LaunchGate::Outdated: return "The installed worker is outdated. Reinstall it, then restart the PS4.";
        case LaunchGate::NotInstalled:
            return "The worker is not installed. Choose Install worker in Background downloads first.";
        case LaunchGate::Installing:
            return "The worker is still installing. Wait for the install to finish, then press Start worker.";
        case LaunchGate::Unknown:
            return "Could not read whether the worker is installed. Restart the PS4 and try again.";
        case LaunchGate::Verified:
        case LaunchGate::LaunchAndCheck: return "";
    }
    return "";
}

// After a launch or a resume, the running worker must report exactly the bundled build ID.
inline bool runningBuildMatches(const std::string& running, const std::string& bundled) {
    return bundled.size() == 64 && running == bundled;
}
