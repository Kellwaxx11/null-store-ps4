#include "network_ps4.h"
#include "data_root.h"
#include "catalog.h"
#include "service_log.h"
#if !defined(PORTAL_HOST)
#include "network_bypass.h"
#endif
#include <pthread.h>
#include <orbis/Http.h>
#include <orbis/Ssl.h>
#include <orbis/Net.h>
#include <orbis/NetCtl.h>
#include <orbis/Sysmodule.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <vector>
#include "../build/trusted_roots.h"
extern "C" int recvTimeout(int,unsigned) __asm__("sceHttpSetRecvTimeOut");
extern "C" int sslTerminate(int) __asm__("sceSslTerm");
extern "C" int autoRedirect(int,int) __asm__("sceHttpSetAutoRedirect");
extern "C" int httpsError(int,int*,uint32_t*) __asm__("sceHttpsGetSslError");
static int pool=-1,ssl=-1,http=-1,caLoadResult=-1;static pthread_mutex_t initMutex=PTHREAD_MUTEX_INITIALIZER;
void portalNetworkTrace(const char*format,...){char message[768];va_list args;va_start(args,format);vsnprintf(message,sizeof message,format,args);va_end(args);
#if defined(PORTAL_SERVICE_DAEMON) && !defined(PORTAL_HOST)
 SERVICE_LOG("network-fetch: %s",message);
#elif !defined(PORTAL_HOST)
 char line[896];int n=snprintf(line,sizeof line,"[NETWORK 1.1][pid %d][%lld] %s\n",getpid(),(long long)time(0),message);if(n<=0)return;size_t size=(size_t)n<sizeof line?(size_t)n:sizeof line-1;const char*root=nullStoreDataRoot();char path[128];snprintf(path,sizeof path,"%s/network.log",root);int fd=open(path,O_WRONLY|O_CREAT|O_APPEND,0666);if(fd<0){snprintf(path,sizeof path,"/user%s/network.log",root);fd=open(path,O_WRONLY|O_CREAT|O_APPEND,0666);}if(fd>=0){struct stat st;if(!fstat(fd,&st)&&st.st_size>2*1024*1024){close(fd);const std::string old=std::string(path)+".1";rename(path,old.c_str());fd=open(path,O_WRONLY|O_CREAT|O_APPEND,0666);}}if(fd>=0){size_t offset=0;while(offset<size){ssize_t wrote=write(fd,line+offset,size-offset);if(wrote<=0)break;offset+=(size_t)wrote;}close(fd);}
#endif
}
bool portalNetworkInit(){
 int lock=pthread_mutex_lock(&initMutex);if(lock){portalNetworkTrace("initialization mutex failed=%d",lock);return false;}
 if(http>=0){pthread_mutex_unlock(&initMutex);return true;}
 uint32_t netModule=sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET);
 uint32_t sslModule=sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL);
 uint32_t httpModule=sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP);
 int netResult=sceNetInit(),ctlResult=sceNetCtlInit();
 portalNetworkTrace("init modules net=0x%08X ssl=0x%08X http=0x%08X; netInit=0x%08X ctlInit=0x%08X",netModule,sslModule,httpModule,(unsigned)netResult,(unsigned)ctlResult);
 errno=0;pool=sceNetPoolCreate("NULL_storeCatalog",1024*1024,0);int poolError=errno;
 if(pool>=0)ssl=sceSslInit(2*1024*1024);
 if(ssl>=0)http=sceHttpInit(pool,ssl,2*1024*1024);
 bool ok=false;
 if(http>=0){
  // The elevated daemon does not inherit the title's default CA store.
  // These embedded PEM records and pointer arrays outlive the HTTP context.
  caLoadResult=sceHttpsLoadCert(http,(int32_t)portalTrustCount,portalTrustRoots,0,0);
  portalNetworkTrace("HTTPS trust roots=%zu load=0x%08X sha256=%s",portalTrustCount,(unsigned)caLoadResult,portalTrustSHA256);
  ok=caLoadResult>=0;
 }
 portalNetworkTrace("init complete=%d pool=%d pool_errno=%d ssl=%d http=%d",ok?1:0,pool,poolError,ssl,http);
 if(!ok){if(http>=0)sceHttpTerm(http);if(ssl>=0)sslTerminate(ssl);if(pool>=0)sceNetPoolDestroy(pool);http=ssl=pool=-1;}
 pthread_mutex_unlock(&initMutex);return ok;
}
static bool networkURL(const std::string&url){if(url.size()>2300||url.find_first_of(" \t\r\n")!=std::string::npos)return false;size_t p=url.compare(0,8,"https://")==0?8:url.compare(0,7,"http://")==0?7:0;if(!p)return false;auto end=url.find_first_of("/?#",p);auto host=url.substr(p,end-p);return !host.empty()&&host.find('@')==std::string::npos;}
static std::string networkHost(const std::string&url){size_t p=url.compare(0,8,"https://")==0?8:url.compare(0,7,"http://")==0?7:0;if(!p)return "invalid";auto end=url.find_first_of("/?#",p);return url.substr(p,end-p);}
static std::string redirectURL(const std::string&base,std::string path){while(!path.empty()&&(path.back()=='\r'||path.back()==' '))path.pop_back();if(path.compare(0,2,"//")==0)return base.substr(0,base.find(':'))+":"+path;if(path.find("://")!=std::string::npos)return path;auto scheme=base.find("://");auto end=base.find('/',scheme+3);auto origin=base.substr(0,end);if(!path.empty()&&path[0]=='/')return origin+path;return base.substr(0,base.find_last_of('/')+1)+path;}
static std::string nativeCode(int value){char text[11];snprintf(text,sizeof text,"0x%08X",(unsigned)value);return text;}

namespace {
struct ActiveHttpRequest {
 int id;
 std::function<bool()> stopped;
 bool aborted;
};
static pthread_mutex_t activeRequestMutex=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t activeRequestChanged=PTHREAD_COND_INITIALIZER;
static std::vector<ActiveHttpRequest> activeRequests;
static pthread_t abortMonitorThread;
static bool abortMonitorStarted=false;

static void* abortMonitor(void*){
 for(;;){
  pthread_mutex_lock(&activeRequestMutex);
  while(activeRequests.empty())pthread_cond_wait(&activeRequestChanged,&activeRequestMutex);
  timespec until{};clock_gettime(CLOCK_REALTIME,&until);until.tv_nsec+=100000000L;
  if(until.tv_nsec>=1000000000L){++until.tv_sec;until.tv_nsec-=1000000000L;}
  pthread_cond_timedwait(&activeRequestChanged,&activeRequestMutex,&until);
  for(auto&request:activeRequests){
   if(!request.aborted&&request.stopped&&request.stopped()){
    request.aborted=true;
    const int result=sceHttpAbortRequest(request.id);
    portalNetworkTrace("native HTTP cancellation: request=%d abort=0x%08X",request.id,(unsigned)result);
   }
  }
  pthread_mutex_unlock(&activeRequestMutex);
 }
 return 0;
}

static bool registerAbortRequest(int id,const std::function<bool()>&stopped,std::string&why){
 if(!stopped)return true;
 pthread_mutex_lock(&activeRequestMutex);
 if(!abortMonitorStarted){
  pthread_attr_t attr;
  const int initialized=pthread_attr_init(&attr);
  if(initialized){pthread_mutex_unlock(&activeRequestMutex);why="HTTP cancellation monitor attr init failed="+std::to_string(initialized);return false;}
  const int detached=pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
  if(detached){pthread_attr_destroy(&attr);pthread_mutex_unlock(&activeRequestMutex);why="HTTP cancellation monitor detach failed="+std::to_string(detached);return false;}
  const int created=pthread_create(&abortMonitorThread,&attr,abortMonitor,0);
  pthread_attr_destroy(&attr);
  if(created){pthread_mutex_unlock(&activeRequestMutex);why="HTTP cancellation monitor thread failed="+std::to_string(created);return false;}
  abortMonitorStarted=true;
 }
 activeRequests.push_back({id,stopped,false});
 pthread_cond_signal(&activeRequestChanged);
 pthread_mutex_unlock(&activeRequestMutex);
 return true;
}

static void unregisterAbortRequest(int id){
 pthread_mutex_lock(&activeRequestMutex);
 activeRequests.erase(std::remove_if(activeRequests.begin(),activeRequests.end(),
                                     [id](const ActiveHttpRequest&request){return request.id==id;}),
                      activeRequests.end());
 pthread_mutex_unlock(&activeRequestMutex);
}

static void parseNativeHeaders(const char*raw,size_t size,std::map<std::string,std::string>&headers){
 headers.clear();
 if(!raw||!size)return;
 std::string text(raw,size);
 while(!text.empty()&&text.back()=='\0')text.pop_back();
 for(size_t start=0;start<text.size();){
  size_t end=text.find('\n',start);if(end==std::string::npos)end=text.size();
  std::string line=text.substr(start,end-start);if(!line.empty()&&line.back()=='\r')line.pop_back();
  const size_t colon=line.find(':');
  if(colon!=std::string::npos){
   std::string name=line.substr(0,colon),value=line.substr(colon+1);
   std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
   const size_t first=value.find_first_not_of(" \t");
   if(first==std::string::npos)value.clear();else value.erase(0,first);
   headers[name]=value;
  }
  start=end+1;
 }
}

struct NativeHttpHandles {
 int tmpl=-1,connection=-1,request=-1;
 bool registered=false;
 ~NativeHttpHandles(){close();}
 void close(){
  if(registered){unregisterAbortRequest(request);registered=false;}
  if(request>=0){sceHttpDeleteRequest(request);request=-1;}
  if(connection>=0){sceHttpDeleteConnection(connection);connection=-1;}
  if(tmpl>=0){sceHttpDeleteTemplate(tmpl);tmpl=-1;}
 }
 bool open(const std::string&url,int method,const std::string&range,const std::function<bool()>*stopped,
           int&status,std::map<std::string,std::string>&headers,std::string&why){
  errno=0;
  tmpl=sceHttpCreateTemplate(http,"NULL_store/1.1",ORBIS_HTTP_VERSION_1_1,1);
  int nativeErrno=errno;
  if(tmpl<0){why="create_template result="+nativeCode(tmpl)+" errno="+std::to_string(nativeErrno);return false;}
  int configured=autoRedirect(tmpl,0);
  if(configured<0){why="disable_auto_redirect result="+nativeCode(configured);return false;}
  configured=sceHttpSetResolveTimeOut(tmpl,8000000);
  if(configured<0){why="set_resolve_timeout result="+nativeCode(configured);return false;}
  configured=sceHttpSetConnectTimeOut(tmpl,8000000);
  if(configured<0){why="set_connect_timeout result="+nativeCode(configured);return false;}
  configured=sceHttpSetSendTimeOut(tmpl,8000000);
  if(configured<0){why="set_send_timeout result="+nativeCode(configured);return false;}
  configured=recvTimeout(tmpl,30000000);
  if(configured<0){why="set_receive_timeout result="+nativeCode(configured);return false;}
  errno=0;
  connection=sceHttpCreateConnectionWithURL(tmpl,url.c_str(),1);
  nativeErrno=errno;
  if(connection<0){why="create_connection result="+nativeCode(connection)+" errno="+std::to_string(nativeErrno);return false;}
  errno=0;
  request=sceHttpCreateRequestWithURL(connection,method,url.c_str(),0);
  nativeErrno=errno;
  if(request<0){why="create_request result="+nativeCode(request)+" errno="+std::to_string(nativeErrno);return false;}
  const int encodingResult=sceHttpAddRequestHeader(request,"Accept-Encoding","identity",0);
  if(encodingResult<0){why="add Accept-Encoding header result="+nativeCode(encodingResult);return false;}
  if(!range.empty()){
   const int rangeResult=sceHttpAddRequestHeader(request,"Range",range.c_str(),0);
   if(rangeResult<0){why="add Range header result="+nativeCode(rangeResult);return false;}
  }
  if(stopped&&*stopped){
   if(!registerAbortRequest(request,*stopped,why))return false;
   registered=true;
  }
  const int sent=sceHttpSendRequest(request,0,0);
  if(sent<0){
   nativeErrno=0;const int errnoResult=sceHttpGetLastErrno(request,&nativeErrno);
   int sslCode=0,sslResult=-1;uint32_t verify=0;
   if(((uint32_t)sent&0xffff0000u)==0x80950000u)sslResult=httpsError(request,&sslCode,&verify);
   why="send_request result="+nativeCode(sent)+" errno_result="+nativeCode(errnoResult)+
       " errno="+std::to_string(nativeErrno)+" ssl_result="+nativeCode(sslResult)+
       " ssl="+nativeCode(sslCode);
   portalNetworkTrace("native HTTP send failed host=%s result=0x%08X errnoResult=0x%08X errno=%d sslResult=0x%08X ssl=0x%08X verify=0x%08X",
                      networkHost(url).c_str(),(unsigned)sent,(unsigned)errnoResult,nativeErrno,
                      (unsigned)sslResult,(unsigned)sslCode,verify);
   return false;
  }
  const int statusResult=sceHttpGetStatusCode(request,&status);
  if(statusResult<0){why="get_status result="+nativeCode(statusResult);return false;}
  char*raw=0;size_t size=0;
  const int headerResult=sceHttpGetAllResponseHeaders(request,&raw,&size);
  if(headerResult<0){why="get_response_headers result="+nativeCode(headerResult);return false;}
  parseNativeHeaders(raw,size,headers);
  return true;
 }
};

static bool redirectStatus(int status){return status==301||status==302||status==303||status==307||status==308;}
static uint64_t headerNumber(const std::map<std::string,std::string>&headers,const char*name){
 auto found=headers.find(name);if(found==headers.end()||found->second.empty())return 0;
 char*end=0;const unsigned long long value=strtoull(found->second.c_str(),&end,10);
 return end==found->second.c_str()||*end?0:static_cast<uint64_t>(value);
}
static bool contentRange(const std::string&value,uint64_t&start,uint64_t&total){
 const size_t bytes=value.find("bytes ");const size_t number=bytes==std::string::npos?0:bytes+6;
 const size_t dash=value.find('-',number),slash=value.find('/',number);
 if(dash==std::string::npos||slash==std::string::npos||dash>=slash)return false;
 char*end=0;start=strtoull(value.c_str()+number,&end,10);if(end!=value.c_str()+dash)return false;
 total=0;if(value[slash+1]!='*'){const char*first=value.c_str()+slash+1;total=strtoull(first,&end,10);if(end==first||(*end&&*end!='\r'))return false;}
 return true;
}
}

bool portalNetworkHead(const std::string&initial,std::map<std::string,std::string>&headers,int&status,std::string&why){
 headers.clear();status=0;why.clear();
 if(!portalNetworkInit()){why="network initialization failed";return false;}
 std::string url=initial;
 for(int hop=0;hop<6;++hop){
  if(!networkURL(url)){why="invalid URL";return false;}
  NativeHttpHandles handles;
  if(!handles.open(url,ORBIS_METHOD_HEAD,"",0,status,headers,why)){
   portalNetworkTrace("native HEAD failed host=%s hop=%d reason=%s",networkHost(url).c_str(),hop,why.c_str());
   return false;
  }
  if(redirectStatus(status)){
   const auto location=headers.find("location");
   if(location==headers.end()){why="redirect response has no Location header";return false;}
   url=redirectURL(url,location->second);continue;
  }
  portalNetworkTrace("native HEAD host=%s hop=%d status=%d length=%llu",networkHost(url).c_str(),hop,status,
                     (unsigned long long)headerNumber(headers,"content-length"));
  return true;
 }
 why="redirect limit exceeded";portalNetworkTrace("native HEAD failed host=%s reason=redirect_limit",networkHost(url).c_str());
 return false;
}

bool portalNetworkDownload(const std::string&initial,PortalStream&stream,std::string&why){
 why.clear();
 if(!portalNetworkInit()){why="network initialization failed";return false;}
 if(stream.stopped&&stream.stopped()){why="cancelled";return false;}
 std::string url=initial;
 const std::string range=stream.offset>0||stream.end>0?
     "bytes="+std::to_string(stream.offset)+"-"+(stream.end>stream.offset?std::to_string(stream.end-1):std::string()):std::string();
 for(int hop=0;hop<6;++hop){
  if(!networkURL(url)){why="invalid URL";return false;}
  NativeHttpHandles handles;std::map<std::string,std::string>headers;int status=0;
  if(!handles.open(url,ORBIS_METHOD_GET,range,&stream.stopped,status,headers,why)){
   portalNetworkTrace("native GET failed host=%s hop=%d status=%d reason=%s",networkHost(url).c_str(),hop,status,why.c_str());
   return false;
  }
  if(redirectStatus(status)){
   const auto location=headers.find("location");
   if(location==headers.end()){why="redirect response has no Location header";return false;}
   url=redirectURL(url,location->second);continue;
  }
  uint64_t start=0,total=headerNumber(headers,"content-length");
  if(status==206){
   const auto cr=headers.find("content-range");
   if(cr==headers.end()||!contentRange(cr->second,start,total)){why="206 response has invalid Content-Range";return false;}
  }else if(status==416&&stream.offset>0){
   start=stream.offset;total=stream.offset;
   if(!stream.begin(start,total)){why="range completion rejected";return false;}
   why="complete";return true;
  }else if(status!=200){why="HTTP status "+std::to_string(status);return false;}
  if(!stream.begin(start,total)){why="range response rejected";return false;}
  std::vector<unsigned char>buffer(512*1024);
  for(;;){
   if(stream.stopped&&stream.stopped()){why="cancelled";return false;}
   const int read=sceHttpReadData(handles.request,buffer.data(),static_cast<uint32_t>(buffer.size()));
   if(read==0){portalNetworkTrace("native GET complete host=%s status=%d",networkHost(url).c_str(),status);return true;}
   if(read<0){
    if(stream.stopped&&stream.stopped()){why="cancelled";return false;}
    why="read_data result="+nativeCode(read);
    int nativeErrno=0;const int errnoResult=sceHttpGetLastErrno(handles.request,&nativeErrno);
    int sslCode=0,sslResult=-1;uint32_t verify=0;
    if(((uint32_t)read&0xffff0000u)==0x80950000u)sslResult=httpsError(handles.request,&sslCode,&verify);
    why+=" errno_result="+nativeCode(errnoResult)+" errno="+std::to_string(nativeErrno)+
         " ssl_result="+nativeCode(sslResult)+" ssl="+nativeCode(sslCode);
    portalNetworkTrace("native GET body failed host=%s status=%d result=0x%08X errnoResult=0x%08X errno=%d sslResult=0x%08X ssl=0x%08X verify=0x%08X",
                       networkHost(url).c_str(),status,(unsigned)read,(unsigned)errnoResult,nativeErrno,
                       (unsigned)sslResult,(unsigned)sslCode,verify);
    return false;
   }
   if(!stream.write(buffer.data(),static_cast<size_t>(read))){why="download sink stopped";return false;}
  }
 }
 why="redirect limit exceeded";portalNetworkTrace("native GET failed host=%s reason=redirect_limit",networkHost(url).c_str());
 return false;
}

int portalNetworkLastStatus(){
#if !defined(PORTAL_HOST)
 return portalSocketLastStatus();
#else
 return 0;
#endif
}
bool portalNetworkFetch(const std::string&initial,std::string&out,size_t cap,const std::string&referer){
 out.clear();
#if !defined(PORTAL_HOST)
 portalSocketSetStatus(0);
#endif
 if(!portalNetworkInit()){portalNetworkTrace("GET failed host=%s reason=network_init",networkHost(initial).c_str());return false;}
#if !defined(PORTAL_HOST)
 // Catalog/source page fetches stay on the socket client. Debrid payload
 // transfers use the native range methods above.
 {
  std::string ref=referer;
  if(sourceURL(initial))ref=sourceForURL(referer)==sourceForURL(initial)?referer:sourceOrigin(sourceForURL(initial))+"/";
  return portalSocketFetch(initial,out,cap,ref);
 }
#endif
 std::string url=initial;
 for(int hop=0;hop<6;hop++){
  if(!networkURL(url)){portalNetworkTrace("GET failed host=%s hop=%d reason=invalid_url",networkHost(url).c_str(),hop);return false;}
  int t=sceHttpCreateTemplate(http,"NULL_store/1.1",ORBIS_HTTP_VERSION_1_1,1);
  if(t<0){portalNetworkTrace("GET failed host=%s hop=%d reason=create_template result=%d",networkHost(url).c_str(),hop,t);return false;}
  int co=-1,r=-1,code=0,sendResult=-1,readFailure=0;bool ok=false;std::string location,failure="create_connection";
  autoRedirect(t,0);sceHttpSetResolveTimeOut(t,8000000);sceHttpSetConnectTimeOut(t,8000000);sceHttpSetSendTimeOut(t,8000000);recvTimeout(t,10000000);
  // The native keepalive path retains the explicitly loaded trust context.
  // Each request/hop still deletes its connection below.
  co=sceHttpCreateConnectionWithURL(t,url.c_str(),1);
  if(co>=0){
   failure="create_request";
   r=sceHttpCreateRequestWithURL(co,ORBIS_METHOD_GET,url.c_str(),0);
   if(r>=0){
    failure="send_request";
    sceHttpAddRequestHeader(r,"Accept-Encoding","identity",0);
    if(sourceURL(url)){std::string ref=sourceForURL(referer)==sourceForURL(url)?referer:sourceOrigin(sourceForURL(url))+"/";sceHttpAddRequestHeader(r,"Referer",ref.c_str(),0);}
    sendResult=sceHttpSendRequest(r,0,0);
    if(sendResult<0){
     int nativeErrno=0,sslCode=0;uint32_t verify=0;int sslQuery=-1;
     int errnoQuery=sceHttpGetLastErrno(r,&nativeErrno);
     if(((uint32_t)sendResult&0xffff0000u)==0x80950000u)sslQuery=httpsError(r,&sslCode,&verify);
     portalNetworkTrace("request failure host=%s send=0x%08X sslQuery=0x%08X ssl=0x%08X verify=0x%08X errnoQuery=0x%08X errno=%d roots=%zu caLoad=0x%08X keepalive=1",networkHost(url).c_str(),(unsigned)sendResult,(unsigned)sslQuery,(unsigned)sslCode,verify,(unsigned)errnoQuery,nativeErrno,portalTrustCount,(unsigned)caLoadResult);
    }
    if(sendResult>=0){
     failure="get_status";
     int statusResult=sceHttpGetStatusCode(r,&code);
     if(statusResult>=0&&code==200){
      failure="read_response";
      char buffer[32768];
      for(;;){int n=sceHttpReadData(r,buffer,sizeof buffer);if(n==0){ok=true;failure="";break;}if(n<0){readFailure=n;break;}if(out.size()+(size_t)n>cap){readFailure=-2;failure="response_too_large";break;}out.append(buffer,(size_t)n);}
     }else if(statusResult>=0&&(code==301||code==302||code==303||code==307||code==308)){
      failure="redirect_without_location";
      char*headers=0;size_t size=0;
      if(sceHttpGetAllResponseHeaders(r,&headers,&size)>=0&&headers){
       std::string all(headers,size),normalized=lower(all);size_t p=normalized.find("\nlocation:");
       if(p==std::string::npos&&normalized.compare(0,9,"location:")==0)p=0;else if(p!=std::string::npos)++p;
       if(p!=std::string::npos){p+=9;while(p<all.size()&&(all[p]==' '||all[p]=='\t'))++p;location=all.substr(p,all.find('\n',p)-p);failure="redirect";}
      }
     }else if(statusResult>=0)failure="http_status";
    }
   }
  }
  if(r>=0)sceHttpDeleteRequest(r);if(co>=0)sceHttpDeleteConnection(co);sceHttpDeleteTemplate(t);
  if(ok){portalNetworkTrace("GET ok host=%s hop=%d status=%d bytes=%zu",networkHost(url).c_str(),hop,code,out.size());return true;}
  out.clear();if(!location.empty()){portalNetworkTrace("GET redirect host=%s hop=%d status=%d",networkHost(url).c_str(),hop,code);url=redirectURL(url,location);continue;}
  portalNetworkTrace("GET failed host=%s hop=%d reason=%s status=%d send=%d read=%d",networkHost(url).c_str(),hop,failure.c_str(),code,sendResult,readFailure);return false;
 }
 portalNetworkTrace("GET failed host=%s reason=redirect_limit",networkHost(url).c_str());return false;
}
