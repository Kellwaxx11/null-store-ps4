#pragma once
#include <string>
bool portalServicePrivileges(std::string&);
bool portalServiceLaunch(std::string&);
bool portalServiceInstallAndLaunch(std::string&);
bool portalWorkerRunning();
bool portalStartPackagedWorker(std::string& error);
// Seconds since this process started (sceKernelGetProcessTime). Used with the boot clocks for the Pause record.
long long portalProcessAgeSeconds();
// True when this boot already launched or stopped the worker (menu only; nothing is written).
bool portalWorkerNeedsRestart();
// Ends the stopped worker's application instance if the system still lists it, before uninstall.
void portalEndStoppedWorker();
bool portalWorkerBuildCompatible(const std::string& build);
