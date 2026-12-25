#pragma once
#include <map>
#include <string>
#include "network_bypass.h"

bool portalNetworkInit();
bool portalNetworkFetch(const std::string&,std::string&,size_t,const std::string&);
bool portalNetworkHead(const std::string&,std::map<std::string,std::string>&,int&,std::string&);
bool portalNetworkDownload(const std::string&,PortalStream&,std::string&);
// HTTP status of the calling thread's last portalNetworkFetch; 0 = the server gave no answer.
int portalNetworkLastStatus();
void portalNetworkTrace(const char*,...);
