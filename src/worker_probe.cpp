#include "worker_entry.h"
#include "worker_heartbeat.h"
#include "data_root.h"
#include "service_log.h"
#include "../build/service_build_id.h"
#include "worker_daemon.h"
#include <orbis/libkernel.h>

int runPackagedWorker() {
    serviceLogInstallCrashHandlers();
    SERVICE_LOG("Heartbeat probe entered; pid=%d uid=%d build=%s", getpid(), getuid(), NULLSTORE_SERVICE_BUILD);
    const WorkerDaemon daemon;
    SERVICE_LOG("Heartbeat probe daemon registration returned; network and download queue unused");
    const std::string root = nullStoreDataRoot();
    for (unsigned sequence = 1; sequence <= 120; ++sequence) {
        if (!publishWorkerHeartbeat(root, NULLSTORE_SERVICE_BUILD, sequence, true)) {
            SERVICE_LOG("Heartbeat probe cannot write state: errno=%d", errno);
            return 12;
        }
        if (sequence == 1 || sequence % 5 == 0)
            SERVICE_LOG("Heartbeat probe alive; pid=%d sequence=%u", getpid(), sequence);
        sceKernelUsleep(2000000);
    }
    SERVICE_LOG("Heartbeat probe finished its four-minute run; exiting");
    return 0;
}
