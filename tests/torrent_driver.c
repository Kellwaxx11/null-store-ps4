#include "../src/torrent.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
typedef struct {const char*tracker;uint64_t done,stop;char error[256];uint64_t started_ms,stop_ms;} State;
static uint64_t clock_ms(void){struct timeval tv;gettimeofday(&tv,NULL);return (uint64_t)tv.tv_sec*1000+tv.tv_usec/1000;}
static unsigned char* http(void*p,const char*url,size_t*n){State*s=p;*n=0;if(!strstr(url,"info_hash=")||!strstr(url,"compact=1"))return NULL;FILE*f=fopen(s->tracker,"rb");if(!f)return NULL;fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);unsigned char*b=malloc(size);*n=fread(b,1,size,f);fclose(f);return b;}
static int stopped(void*p){State*s=p;return (s->stop&&s->done>=s->stop)||(s->stop_ms&&clock_ms()-s->started_ms>=s->stop_ms);}
static void progress(void*p,const char*phase,uint64_t done,uint64_t total,unsigned peers){State*s=p;s->done=done;if(getenv("PORTAL_TORRENT_PHASE_LOG"))fprintf(stderr,"phase=%s\n",phase);if(getenv("PORTAL_TORRENT_SIZE_LOG"))fprintf(stderr,"size=%llu/%llu\n",(unsigned long long)done,(unsigned long long)total);(void)peers;}
static void error(void*p,const char*why){State*s=p;snprintf(s->error,sizeof s->error,"%s",why);}
/* PORTAL_TORRENT_OPTIONS="upload=0,up_limit=65536,max_conn=5,dht=0,port_forward=0,encryption=2,seed_mode=1,seed_value=100" */
static void options_from_env(torrent_options*o){const char*e=getenv("PORTAL_TORRENT_OPTIONS");if(!e)return;char*copy=strdup(e);for(char*item=strtok(copy,",");item;item=strtok(NULL,",")){char*eq=strchr(item,'=');if(!eq)continue;*eq=0;long v=strtol(eq+1,0,10);
if(!strcmp(item,"upload"))o->upload=(int)v;else if(!strcmp(item,"down_limit"))o->down_limit=(uint32_t)v;else if(!strcmp(item,"up_limit"))o->up_limit=(uint32_t)v;else if(!strcmp(item,"max_conn"))o->max_conn=(int)v;else if(!strcmp(item,"dht"))o->dht=(int)v;else if(!strcmp(item,"port_forward"))o->port_forward=(int)v;else if(!strcmp(item,"encryption"))o->encryption=(int)v;else if(!strcmp(item,"seed_mode"))o->seed_mode=(int)v;else if(!strcmp(item,"seed_value"))o->seed_value=(uint32_t)v;else if(!strcmp(item,"no_peers"))o->no_peers_minutes=(uint32_t)v;else if(!strcmp(item,"stall"))o->stall_minutes=(uint32_t)v;}free(copy);}
int main(int argc,char**argv){if(argc<4)return 3;State state={argv[3],0,argc>4?strtoull(argv[4],0,10):0,"",clock_ms(),argc>5?strtoull(argv[5],0,10):0};torrent_options options={1,0,0,60,1,1,0,0,0,0,0};options_from_env(&options);torrent_callbacks cb={&state,http,stopped,progress,error};if(getenv("PORTAL_TORRENT_OPTIONS"))cb.options=&options;int r=torrent_run(argv[1],argv[2],&cb);printf("result=%d bytes=%llu error=%s\n",r,(unsigned long long)state.done,state.error);return r==0?0:r==1?2:r==2?4:1;}
