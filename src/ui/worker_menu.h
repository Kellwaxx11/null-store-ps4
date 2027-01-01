#pragma once
// Rows and status line of the Background downloads worker menu. Pure logic: the host tests and the PC preview use
// the same functions as the store.
#include "../worker_install_state.h"
#include <string>
#include <vector>

enum class WorkerAction { Start, Resume, Pause, Exit, Install, Reinstall, Uninstall, Test };

inline const char* workerActionLabel(WorkerAction action) {
    switch (action) {
        case WorkerAction::Start: return "Start worker";
        case WorkerAction::Resume: return "Resume worker";
        case WorkerAction::Pause: return "Pause worker";
        case WorkerAction::Exit: return "Stop worker";
        case WorkerAction::Install: return "Install worker";
        case WorkerAction::Reinstall: return "Reinstall worker";
        case WorkerAction::Uninstall: return "Uninstall worker";
        case WorkerAction::Test: return "Test torrent connection";
    }
    return "";
}

// What the menu knows. `restartNeeded`: this boot already launched or stopped the worker, so only a PS4 restart
// lets it start again. `busy`: a removal is running.
struct WorkerMenuView {
    WorkerInstallState install = WorkerInstallState::Unchecked;
    bool running = false, paused = false, restartNeeded = false, busy = false;

    bool operator==(const WorkerMenuView& other) const {
        return install == other.install && running == other.running && paused == other.paused &&
               restartNeeded == other.restartNeeded && busy == other.busy;
    }
    bool operator!=(const WorkerMenuView& other) const { return !(*this == other); }
};

// Only the rows that apply to the state. Test is always last.
inline std::vector<WorkerAction> workerMenuRows(const WorkerMenuView& view) {
    if (view.busy) return { WorkerAction::Test };
    if (view.running) {
        return { view.paused ? WorkerAction::Resume : WorkerAction::Pause, WorkerAction::Exit,
                 WorkerAction::Uninstall, WorkerAction::Test };
    }
    switch (view.install) {
        case WorkerInstallState::Current:
        case WorkerInstallState::Installed:
            if (view.restartNeeded) return { WorkerAction::Reinstall, WorkerAction::Uninstall, WorkerAction::Test };
            return { WorkerAction::Start, WorkerAction::Reinstall, WorkerAction::Uninstall, WorkerAction::Test };
        case WorkerInstallState::Different:
            // An outdated worker cannot start; Reinstall is the way out.
            return { WorkerAction::Reinstall, WorkerAction::Uninstall, WorkerAction::Test };
        case WorkerInstallState::Missing:
            return { WorkerAction::Install, WorkerAction::Test };
        case WorkerInstallState::Unchecked:
        case WorkerInstallState::Unknown:
        case WorkerInstallState::Installing:
            return { WorkerAction::Test };
    }
    return { WorkerAction::Test };
}

// The line above the rows.
inline std::string workerMenuStatus(const WorkerMenuView& view) {
    if (view.busy) return "Updating worker…";
    if (view.running) return view.paused ? "Worker paused" : "Worker running";
    switch (view.install) {
        case WorkerInstallState::Installing: return "Worker installation is in progress…";
        case WorkerInstallState::Unknown:
            return "Could not determine whether the worker is installed. Restart the PS4 and try again.";
        case WorkerInstallState::Unchecked: return "Checking worker installation…";
        case WorkerInstallState::Missing: return "Worker not installed.";
        case WorkerInstallState::Different:
            return "The installed worker is outdated. Reinstall it, then restart the PS4.";
        case WorkerInstallState::Current:
        case WorkerInstallState::Installed:
            if (view.restartNeeded) return "Restart the PS4 to start the worker again.";
            return "Worker installed. Not running.";
    }
    return "";
}

// True while the status line shows work in progress, so the view draws a spinner.
inline bool workerMenuBusyStatus(const WorkerMenuView& view) {
    return view.busy || (!view.running && (view.install == WorkerInstallState::Installing ||
                                           view.install == WorkerInstallState::Unchecked));
}
