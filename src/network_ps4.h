#pragma once
#include <map>
#include <string>
#include "network_bypass.h"

bool portalNetworkInit();
bool portalNetworkFetch(const std::string&,std::string&,size_t,const std::string&);
bool portalNetworkHead(const std::string&,std::map<std::string,std::string>&,int&,std::string&);
bool portalNetworkDownload(const std::string&,PortalStream&,std::string&);
void portalNetworkTrace(const char*,...);
