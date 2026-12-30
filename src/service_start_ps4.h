#pragma once
#include <string>
bool portalServicePrivileges(std::string&);
bool portalServiceLaunch(std::string&);
bool portalServiceInstallAndLaunch(std::string&);
bool portalWorkerRunning();
bool portalStartPackagedWorker(std::string& error);
// Ends the stopped worker's application instance if the system still lists it, before uninstall.
void portalEndStoppedWorker();
bool portalWorkerBuildCompatible(const std::string& build);
