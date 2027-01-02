#pragma once
#include "download_manager.h"
// `stopping` is called before the running downloads are joined, so that none waits to ask a busy site again.
int runPortalService(const std::string&,DownloadFetch,int port=17941,const DebridNet* = nullptr,void (*stopping)() = nullptr);
