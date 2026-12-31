#include "worker_entry.h"
#include "service_log.h"
#include <cstring>
#include <orbis/SystemService.h>

int main(int argc, char** argv) {
    // LaunchApp may supply the executable name before the caller's argument.
    const char* argument = argv && (argc == 1 || argc == 2) ? argv[argc - 1] : nullptr;
    const bool requested = argument && std::strcmp(argument, kWorkerStartArgument) == 0;
#if !defined(PORTAL_HOST) && defined(PORTAL_SERVICE_DAEMON)
    serviceLogReopen();
#endif
    SERVICE_LOG("Worker entry reached; argument count=%d, start requested=%d", argc, requested);
    const int result = requested ? runPackagedWorker() : 0;
    SERVICE_LOG("Worker requested process exit; result=%d", result);
    const int exitResult = sceSystemServiceLoadExec("exit", nullptr);
    SERVICE_LOG("Worker process exit returned 0x%08X", static_cast<unsigned>(exitResult));
    (void)exitResult;
    return result;
}
