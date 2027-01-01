#pragma once
#include <string>
bool portalNetworkInit();
// GET. A catalogue site that is busy or drops the connection is asked again for up to half a minute.
bool portalNetworkFetch(const std::string&,std::string&,size_t,const std::string&);
// The same in one attempt, for pictures and for what nobody is waiting for.
bool portalNetworkFetchOnce(const std::string&,std::string&,size_t,const std::string&);
// The program is closing: a request on its way still ends normally, but nothing is asked again.
void portalNetworkInterrupt();
void portalNetworkTrace(const char*,...);
