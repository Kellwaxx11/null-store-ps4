#include "worker_entry.h"
#include <cstring>
#include <orbis/SystemService.h>

int main(int argc, char** argv) {
    // LaunchApp may supply the executable name before the caller's argument.
    const char* argument = argv && (argc == 1 || argc == 2) ? argv[argc - 1] : nullptr;
    if (argument && std::strcmp(argument, kWorkerStartArgument) == 0) {
        // A started worker is a background service: returning from main ends its process. LoadExec("exit")
        // left the process alive after STOP, so the PS4 kept it "running": removal was refused and a new
        // start failed until the console restarted.
        return runPackagedWorker();
    }
    sceSystemServiceLoadExec("exit", nullptr);
    return 0;
}
