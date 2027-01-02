#pragma once

#include "service_log.h"
#include <orbis/SystemService.h>
#include <orbis/UserService.h>

// The worker registers as a system daemon. It does not unregister (worker group rule).
class WorkerDaemon {
    bool ownsUserService = false;
public:
    WorkerDaemon() {
        OrbisUserServiceInitializeParams params = {};
        params.priority = 256;
        const auto result = sceUserServiceInitialize(&params);
        ownsUserService = result == 0;
        SERVICE_LOG("sceUserServiceInitialize => 0x%08X", static_cast<unsigned>(result));
        SERVICE_LOG("sceSystemServiceRegisterDaemon begin");
        sceSystemServiceRegisterDaemon();
        SERVICE_LOG("sceSystemServiceRegisterDaemon returned");
    }

    WorkerDaemon(const WorkerDaemon&) = delete;
    WorkerDaemon& operator=(const WorkerDaemon&) = delete;

    ~WorkerDaemon() {
        if (ownsUserService) sceUserServiceTerminate();
    }
};
