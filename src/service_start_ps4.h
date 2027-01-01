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
// Opens PS4 Settings once, for the Install update dialog. Never retried; see packaged_worker_launch.cpp.
bool portalOpenSettingsOnce(std::string& refusedCode);
// Ends the stopped worker's application instance if the system still lists it, before uninstall.
void portalEndStoppedWorker();
bool portalWorkerBuildCompatible(const std::string& build);
