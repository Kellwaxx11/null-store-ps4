#pragma once
#include <string>
bool portalServicePrivileges(std::string&);
bool portalServiceLaunch(std::string&);
bool portalServiceInstallAndLaunch(std::string&);
bool portalWorkerRunning();
bool portalWorkerProbeMode();
bool portalStartPackagedWorker(std::string& error, bool replacement = false);
bool portalWorkerBuildCompatible(const std::string& build);
