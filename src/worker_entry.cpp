#include "worker_entry.h"
#include <cstring>

int main(int argc, char** argv) {
    // LaunchApp may supply the executable name before the caller's argument.
    const char* argument = argv && (argc == 1 || argc == 2) ? argv[argc - 1] : nullptr;
    if (argument && std::strcmp(argument, kWorkerStartArgument) == 0) {
        // A started worker is a background service: returning from main ends its process.
        return runPackagedWorker();
    }
    // Opened without the store's argument (for example from the home screen): end at once.
    // The worker never calls LoadExec("exit"): from this background app it crashed the console
    // when it was opened from the home screen, and it was the earlier crash on stop.
    return 0;
}
