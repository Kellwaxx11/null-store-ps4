#pragma once

#include "service_log.h"
#include <orbis/SystemService.h>
#include <orbis/UserService.h>

// OpenOrbis provides this export in libSceLncUtil but omits its declaration.
extern "C" int32_t sceLncUtilUnregisterDaemon(void);

// The server must finish saving the queue before we release the daemon, and
// the release must run before LoadExec("exit"), which may never return.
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
        SERVICE_LOG("sceLncUtilUnregisterDaemon begin");
        const auto result = sceLncUtilUnregisterDaemon();
        SERVICE_LOG("sceLncUtilUnregisterDaemon => 0x%08X", static_cast<unsigned>(result));
        (void)result;
        if (ownsUserService) sceUserServiceTerminate();
    }
};
