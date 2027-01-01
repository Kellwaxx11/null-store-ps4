#pragma once
// The store's own "Worker paused" flag, kept in <data>/worker-paused.txt. The worker has no paused flag in its PING
// reply (protocol 11), so the store remembers its own Pause.
//
// The file is a boot marker (worker_boot_state.h: boot=, uptime=, wall=). It means "paused" only when it was
// written in the current boot. After a PS4 restart, or when the clock cannot be trusted, the file is removed and the
// menu shows the worker as running. Pause does not survive a restart: the worker process is gone after one.
#include "worker_boot_state.h"
#include <cerrno>
#include <string>
#include <unistd.h>

namespace WorkerPausedState {

inline std::string recordPath(const std::string& root) { return root + "/worker-paused.txt"; }

// True only when the text is a marker with an uptime field, written in this boot, with a trusted clock and no
// wall-clock disagreement. Anything else, including the older "paused" text and a missing file, is not paused.
inline bool pausedInThisBoot(bool readable, const std::string& text, const WorkerBoot::BootReadings& now) {
    if (!readable) return false;
    WorkerBoot::Marker marker;
    if (!WorkerBoot::parseMarker(text, marker)) return false;
    if (marker.uptime < 0) return false;  // written without an uptime: cannot be placed in this boot
    const WorkerBoot::MarkerCheck check = WorkerBoot::checkMarker(true, marker, now);
    return check.state == WorkerBoot::MarkerState::ThisBoot && !check.disagrees;
}

// Removes the record. A missing file is not an error.
inline void clear(const std::string& root) {
    unlink(recordPath(root).c_str());
}

// Writes the record for a Pause made in this boot. Returns false and sets error when it cannot be saved.
inline bool remember(const std::string& root, const WorkerBoot::BootReadings& now, std::string& error) {
    return WorkerBoot::writeMarker(recordPath(root), now, error);
}

}  // namespace WorkerPausedState
