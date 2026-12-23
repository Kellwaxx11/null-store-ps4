#include "test_source_setup.h"
#define PORTAL_HOST
#ifndef NULLSTORE_NETWORK_SOURCE
#define NULLSTORE_NETWORK_SOURCE "../src/network_ps4.cpp"
#endif
#include NULLSTORE_NETWORK_SOURCE
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>

// Model native requests rejecting HTTPS when the context has no root CAs.
// This exercises the actual PS4 fetch implementation, not desktop TLS.
static SslPem** loadedRoots=0;
static int rootCount=0,loadCalls=0,loadResult=0,sendFailure=0,sslQueries=0;
static int termCalls=0,sslTermCalls=0,poolTermCalls=0;
static bool keepalive=false,bodySent=false;
static int responseStatus=200,lastMethod=-1,lastReceiveTimeout=0;
static std::string nativeHeaders,nativeBody="page",lastRange;
static size_t nativeBodyOffset=0;
static std::atomic<bool> blockRead{false},abortRequested{false},cancelRequest{false};
static std::atomic<int> abortCalls{0};
static void checkRoots(){
 assert(loadedRoots&&rootCount==118);
 for(int i=0;i<rootCount;i++){
  auto* record=loadedRoots[i];assert(record&&record->ptr&&record->size>100&&record->size<16384);
  std::string pem(record->ptr,record->size);
  assert(pem.find("-----BEGIN CERTIFICATE-----\r\n")==0);
  assert(pem.substr(pem.size()-27)=="-----END CERTIFICATE-----\r\n");
  assert(record->ptr[record->size]==0);
  for(size_t p=0;p<pem.size();p++)if(pem[p]=='\n')assert(p>0&&pem[p-1]=='\r');
 }
}
extern "C" uint32_t sceSysmoduleLoadModuleInternal(enum OrbisSysModuleInternal){return 0;}
extern "C" int32_t sceNetInit(){return 0;}
extern "C" int32_t sceNetCtlInit(){return 0;}
extern "C" int32_t sceNetPoolCreate(const char*,int32_t,int32_t){return 1;}
extern "C" void sceNetPoolDestroy(int32_t id){assert(id==1);++poolTermCalls;}
extern "C" int32_t sceSslInit(size_t){return 2;}
extern "C" int sslTerminate(int id){assert(id==2);++sslTermCalls;return 0;}
extern "C" int32_t sceHttpInit(int32_t p,int32_t s,size_t){assert(p==1&&s==2);return 3;}
extern "C" int32_t sceHttpTerm(int32_t id){assert(id==3);loadedRoots=0;rootCount=0;++termCalls;return 0;}
extern "C" int32_t sceHttpsLoadCert(int32_t id,int32_t count,void* roots,void* cert,void* key){
 assert(id==3&&!cert&&!key);++loadCalls;
 if(loadResult<0)return loadResult;
 loadedRoots=static_cast<SslPem**>(roots);rootCount=count;checkRoots();return 0;
}
extern "C" int32_t sceHttpCreateTemplate(int32_t id,const char*,int32_t,int32_t){assert(id==3);return 4;}
extern "C" int32_t sceHttpDeleteTemplate(int32_t id){assert(id==4);return 0;}
extern "C" int autoRedirect(int id,int enabled){assert(id==4&&!enabled);return 0;}
extern "C" int32_t sceHttpSetResolveTimeOut(int32_t,uint32_t){return 0;}
extern "C" int32_t sceHttpSetConnectTimeOut(int32_t,uint32_t){return 0;}
extern "C" int32_t sceHttpSetSendTimeOut(int32_t,uint32_t){return 0;}
extern "C" int32_t sceHttpCreateConnectionWithURL(int32_t id,const char*,bool value){assert(id==4);keepalive=value;return 5;}
extern "C" int32_t sceHttpDeleteConnection(int32_t id){assert(id==5);return 0;}
extern "C" int32_t sceHttpCreateRequestWithURL(int32_t id,int32_t method,const char*,uint64_t){assert(id==5&&(method==ORBIS_METHOD_GET||method==ORBIS_METHOD_HEAD));lastMethod=method;bodySent=false;nativeBodyOffset=0;lastRange.clear();return 6;}
extern "C" int32_t sceHttpDeleteRequest(int32_t id){assert(id==6);return 0;}
extern "C" int32_t sceHttpAddRequestHeader(int32_t,const char*name,const char*value,int32_t){if(strcmp(name,"Range")==0)lastRange=value;return 0;}
extern "C" int32_t sceHttpAbortRequest(int32_t id){assert(id==6);++abortCalls;abortRequested=true;return 0;}
extern "C" int32_t sceHttpSendRequest(int32_t id,const void*,size_t){
 assert(id==6);
 if(!loadedRoots||!keepalive)return (int32_t)0x8095f00c;
 checkRoots();return sendFailure;
}
extern "C" int32_t sceHttpGetLastErrno(int32_t,int32_t* number){*number=0;return 0;}
extern "C" int httpsError(int,int* number,uint32_t* flags){++sslQueries;*number=(int)0x8095f00a;*flags=0x20;return 0;}
extern "C" int32_t sceHttpGetStatusCode(int32_t,int32_t* code){*code=responseStatus;return 0;}
extern "C" int32_t sceHttpGetAllResponseHeaders(int32_t,char** raw,size_t* size){*raw=nativeHeaders.empty()?0:&nativeHeaders[0];*size=nativeHeaders.size();return 0;}
extern "C" int32_t sceHttpReadData(int32_t,void* data,uint32_t size){checkRoots();if(blockRead){while(!abortRequested)std::this_thread::sleep_for(std::chrono::milliseconds(1));return -42;}if(nativeBodyOffset>=nativeBody.size())return 0;size_t amount=std::min<size_t>(size,nativeBody.size()-nativeBodyOffset);memcpy(data,nativeBody.data()+nativeBodyOffset,amount);nativeBodyOffset+=amount;bodySent=true;return (int32_t)amount;}
extern "C" int recvTimeout(int,unsigned timeout){lastReceiveTimeout=(int)timeout;return 0;}
static void resetNetwork(){if(http>=0)sceHttpTerm(http);if(ssl>=0)sslTerminate(ssl);if(pool>=0)sceNetPoolDestroy(pool);http=ssl=pool=-1;}
int main(){
 replaceSources({});registerTestSource("one","https://example.org");registerTestSource("two","https://games2.example.org");registerTestSource("three","https://games3.example.org");
 std::string page;
 assert(portalNetworkFetch("https://example.org/test/",page,1024,"https://example.org/")&&page=="page");
 assert(keepalive&&loadCalls==1);auto** retained=loadedRoots;
 assert(portalNetworkFetch("https://games2.example.org/test/",page,1024,"https://games2.example.org/")&&page=="page");
 assert(loadCalls==1&&loadedRoots==retained);checkRoots();
 std::map<std::string,std::string> headers;int status=0;std::string why;
 nativeHeaders="HTTP/1.1 200 OK\r\nContent-Length: 1024\r\nContent-Disposition: attachment; filename=\"game.pkg\"\r\n\r\n";
 assert(portalNetworkHead("https://dl.example.org/file",headers,status,why));
 assert(status==200&&headers["content-length"]=="1024"&&headers["content-disposition"].find("game.pkg")!=std::string::npos);
 assert(lastMethod==ORBIS_METHOD_HEAD&&lastReceiveTimeout==30000000);
 responseStatus=206;
 nativeHeaders="HTTP/1.1 206 Partial Content\r\nContent-Length: 4\r\nContent-Range: bytes 8-11/16\r\n\r\n";
 nativeBody="DATA";
 PortalStream stream;stream.offset=8;stream.end=12;
 std::string received;uint64_t start=0,total=0;
 stream.begin=[&](uint64_t from,uint64_t size){start=from;total=size;return true;};
 stream.write=[&](const unsigned char*data,size_t size){received.append(reinterpret_cast<const char*>(data),size);return true;};
 stream.stopped=[](){return false;};
 assert(portalNetworkDownload("https://dl.example.org/file",stream,why));
 assert(lastMethod==ORBIS_METHOD_GET&&lastRange=="bytes=8-11"&&start==8&&total==16&&received=="DATA");
 abortRequested=false;cancelRequest=false;blockRead=true;
 PortalStream cancelled;cancelled.offset=8;cancelled.end=12;
 cancelled.begin=[](uint64_t,uint64_t){return true;};
 cancelled.write=[](const unsigned char*,size_t){return true;};
 cancelled.stopped=[](){return cancelRequest.load();};
 const int abortsBefore=abortCalls.load();
 std::thread requestCancel([](){std::this_thread::sleep_for(std::chrono::milliseconds(25));cancelRequest=true;});
 assert(!portalNetworkDownload("https://dl.example.org/file",cancelled,why));
 requestCancel.join();blockRead=false;
 assert(why=="cancelled"&&abortCalls.load()==abortsBefore+1);
 sendFailure=(int)0x8095f00c;
 assert(!portalNetworkFetch("https://games3.example.org/test/",page,1024,"")&&page.empty()&&sslQueries==1);
 sendFailure=0;resetNetwork();loadResult=-1;
 int terms=termCalls,sslTerms=sslTermCalls,poolTerms=poolTermCalls;
 assert(!portalNetworkInit()&&http<0&&ssl<0&&pool<0);
 assert(termCalls==terms+1&&sslTermCalls==sslTerms+1&&poolTermCalls==poolTerms+1);
 loadResult=0;assert(portalNetworkInit());checkRoots();resetNetwork();
 std::cout<<"HTTPS trust registration/lifetime, keepalive, certificate rejection and init retry passed.\n";
}
