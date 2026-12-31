#pragma once
#include <string>
bool portalServicePrivileges(std::string&);
bool portalServiceLaunch(std::string&);
bool portalServiceInstallAndLaunch(std::string&);
bool portalWorkerRunning();
bool portalStartPackagedWorker(std::string& error);
// Opens PS4 Settings once for the Install update dialog; false with the reason in error. Never retried.
bool portalOpenSettingsOnce(std::string& error);
// Ends the stopped worker's application instance if the system still lists it, before uninstall.
void portalEndStoppedWorker();
bool portalWorkerBuildCompatible(const std::string& build);
