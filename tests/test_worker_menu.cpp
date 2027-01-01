// Worker menu rows and status line for each state (src/ui/worker_menu.h).
#include "ui/worker_menu.h"
// assert() carries side effects in these tests: keep it live even when a build defines NDEBUG.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using A = WorkerAction;
using S = WorkerInstallState;

static WorkerMenuView view(S install, bool running = false, bool paused = false, bool restart = false,
                           bool busy = false) {
    WorkerMenuView v;
    v.install = install;
    v.running = running;
    v.paused = paused;
    v.restartNeeded = restart;
    v.busy = busy;
    return v;
}

static bool has(const std::vector<A>& rows, A action) {
    for (const A row : rows)
        if (row == action) return true;
    return false;
}

static void expectRows(const WorkerMenuView& v, const std::vector<A>& expected) {
    const auto rows = workerMenuRows(v);
    assert(rows == expected);
    assert(!rows.empty() && rows.back() == A::Test);   // Test is always last
}

static void testRowsPerState() {
    // Not installed: Install worker and Test.
    expectRows(view(S::Missing), { A::Install, A::Test });
    // Installed, not running: Start, Reinstall, Uninstall, Test.
    expectRows(view(S::Installed), { A::Start, A::Reinstall, A::Uninstall, A::Test });
    expectRows(view(S::Current), { A::Start, A::Reinstall, A::Uninstall, A::Test });
    // Running: Pause, Stop, Uninstall, Test. No Start row.
    expectRows(view(S::Current, true), { A::Pause, A::Exit, A::Uninstall, A::Test });
    expectRows(view(S::Installed, true), { A::Pause, A::Exit, A::Uninstall, A::Test });
    // Paused: Resume, Stop, Uninstall, Test.
    expectRows(view(S::Current, true, true), { A::Resume, A::Exit, A::Uninstall, A::Test });
    // Stopped or launched in this boot: no Start row.
    expectRows(view(S::Installed, false, false, true), { A::Reinstall, A::Uninstall, A::Test });
    expectRows(view(S::Current, false, false, true), { A::Reinstall, A::Uninstall, A::Test });
    // Outdated: no Start row (it would be refused); Reinstall is the way out.
    expectRows(view(S::Different), { A::Reinstall, A::Uninstall, A::Test });
    // Checking, unknown or installing: Test only.
    expectRows(view(S::Unchecked), { A::Test });
    expectRows(view(S::Unknown), { A::Test });
    expectRows(view(S::Installing), { A::Test });
    // A removal in progress: Test only.
    expectRows(view(S::Current, false, false, false, true), { A::Test });
    std::puts("  rows per state: ok");
}

static void testNoStartWhileRunningOrRestartPending() {
    assert(!has(workerMenuRows(view(S::Current, true)), A::Start));
    assert(!has(workerMenuRows(view(S::Current, true, true)), A::Start));
    assert(!has(workerMenuRows(view(S::Installed, false, false, true)), A::Start));
    assert(!has(workerMenuRows(view(S::Different)), A::Start));
    assert(has(workerMenuRows(view(S::Installed)), A::Start));
    std::puts("  no Start while running or restart pending: ok");
}

static void testLabelsAndStatus() {
    assert(std::string(workerActionLabel(A::Start)) == "Start worker");
    assert(std::string(workerActionLabel(A::Resume)) == "Resume worker");
    assert(std::string(workerActionLabel(A::Pause)) == "Pause worker");
    assert(std::string(workerActionLabel(A::Exit)) == "Stop worker");
    assert(std::string(workerActionLabel(A::Install)) == "Install worker");
    assert(std::string(workerActionLabel(A::Reinstall)) == "Reinstall worker");

    assert(workerMenuStatus(view(S::Current, true)) == "Worker running");
    assert(workerMenuStatus(view(S::Current, true, true)) == "Worker paused");
    assert(workerMenuStatus(view(S::Installed)) == "Worker installed. Not running.");
    assert(workerMenuStatus(view(S::Current)) == "Worker installed. Not running.");
    assert(workerMenuStatus(view(S::Installed, false, false, true)) ==
           "Restart the PS4 to start the worker again.");
    assert(workerMenuStatus(view(S::Missing)) == "Worker not installed.");
    assert(workerMenuStatus(view(S::Different)) ==
           "The installed worker is outdated. Reinstall it, then restart the PS4.");
    assert(workerMenuStatus(view(S::Current, false, false, false, true)) == "Updating worker…");

    assert(workerMenuBusyStatus(view(S::Unchecked)));
    assert(workerMenuBusyStatus(view(S::Installing)));
    assert(!workerMenuBusyStatus(view(S::Current, true)));
    assert(!workerMenuBusyStatus(view(S::Installed)));
    std::puts("  labels and status lines: ok");
}

int main() {
    testRowsPerState();
    testNoStartWhileRunningOrRestartPending();
    testLabelsAndStatus();
    std::puts("test_worker_menu: all checks passed");
    return 0;
}
