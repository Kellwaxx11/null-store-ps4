/* Magnet links. Included by torrent.c after the tracker, DHT and socket helpers.
   A magnet names a torrent by info-hash only, so the info dictionary is fetched from
   peers (BEP 9 over the BEP 10 extension protocol), checked against that hash and
   written out as an ordinary .torrent. The transfer engine then starts from a file. */
#define MAGNET_WORKERS 16
#define MAGNET_TRACKERS 24
#define MAGNET_TIMEOUT_MS (10*60*1000)
#define MAGNET_PEER_MS 90000
#define MAGNET_PEER_LINES 120
#define MAGNET_RETRY_MS 120000
#define META_PIECE 16384
typedef struct{uint8_t hash[20];char name[256];char*trackers[MAGNET_TRACKERS];size_t ntrackers;} magnet_t;
typedef struct{torrent_session*session;const magnet_t*magnet;pthread_mutex_t lock;uint8_t*info;size_t size;int done;unsigned tried,talked,logged;} magnet_fetch;

static int magnet_hex(int c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
/* Percent-decodes one query value. Returns its length, or cap when it does not fit. */
static size_t magnet_decode(const uint8_t*s,size_t n,char*out,size_t cap){
    size_t o=0;
    for(size_t i=0;i<n;i++){
        int c=s[i];
        if(c=='%'&&i+2<n&&magnet_hex(s[i+1])>=0&&magnet_hex(s[i+2])>=0){c=magnet_hex(s[i+1])<<4|magnet_hex(s[i+2]);i+=2;}
        else if(c=='+')c=' ';
        if(!c||o+1>=cap)return cap;
        out[o++]=(char)c;
    }
    out[o]=0;return o;
}
/* The info-hash is 40 hex digits or 32 base32 characters. */
static int magnet_hash(const char*s,size_t n,uint8_t out[20]){
    if(n==40){
        for(int i=0;i<20;i++){int a=magnet_hex(s[i*2]),b=magnet_hex(s[i*2+1]);if(a<0||b<0)return -1;out[i]=(uint8_t)(a<<4|b);}
        return 0;
    }
    if(n!=32)return -1;
    uint64_t bits=0;int have=0,o=0;
    for(size_t i=0;i<n;i++){
        int c=(unsigned char)s[i],v;
        if(c>='a'&&c<='z')c-=32;
        if(c>='A'&&c<='Z')v=c-'A';else if(c>='2'&&c<='7')v=c-'2'+26;else return -1;
        bits=bits<<5|(uint64_t)v;have+=5;
        if(have>=8){have-=8;out[o++]=(uint8_t)(bits>>have);}
    }
    return o==20?0:-1;
}
static void magnet_free(magnet_t*m){for(size_t i=0;i<m->ntrackers;i++)free(m->trackers[i]);memset(m,0,sizeof *m);}
/* 0 when data is a magnet URI that names a BitTorrent v1 info-hash. */
static int magnet_parse(const uint8_t*data,size_t len,magnet_t*m){
    memset(m,0,sizeof *m);
    if(!data)return -1;
    while(len&&(data[len-1]=='\n'||data[len-1]=='\r'||data[len-1]==' '||data[len-1]=='\t'))len--;
    if(len<8||len>16384||memchr(data,0,len)||!tr_ci_eq((const char*)data,"magnet:?",8))return -1;
    int found=0;char value[1801];
    for(size_t at=8;at<len;){
        size_t end=at;while(end<len&&data[end]!='&')end++;
        size_t eq=at;while(eq<end&&data[eq]!='=')eq++;
        size_t kl=eq-at;const uint8_t*v=eq<end?data+eq+1:data+end;size_t vl=eq<end?end-eq-1:0;
        /* "tr.1=" style numbered keys are common. */
        size_t dot=0;while(dot<kl&&data[at+dot]!='.')dot++;
        size_t n=magnet_decode(v,vl,value,sizeof value);
        if(n<sizeof value){
            if(dot==2&&tr_ci_eq((const char*)data+at,"xt",2)&&!found&&n>9&&tr_ci_eq(value,"urn:btih:",9))found=!magnet_hash(value+9,n-9,m->hash);
            else if(dot==2&&tr_ci_eq((const char*)data+at,"dn",2)&&!m->name[0])snprintf(m->name,sizeof m->name,"%s",value);
            else if(dot==2&&tr_ci_eq((const char*)data+at,"tr",2)&&m->ntrackers<MAGNET_TRACKERS&&
                    (!strncmp(value,"http://",7)||!strncmp(value,"https://",8)||!strncmp(value,"udp://",6))){
                int dup=0;for(size_t i=0;i<m->ntrackers;i++)if(!strcmp(m->trackers[i],value))dup=1;
                if(!dup){char*copy=malloc(n+1);if(copy){memcpy(copy,value,n+1);m->trackers[m->ntrackers++]=copy;}}
            }
        }
        at=end+1;
    }
    if(!found){magnet_free(m);return -1;}
    return 0;
}
static int magnet_is_uri(const unsigned char*data,size_t length){
    magnet_t m;if(magnet_parse(data,length,&m))return 0;
    magnet_free(&m);return 1;
}
static int magnet_identity(const unsigned char*data,size_t length,char out[41]){
    magnet_t m;if(magnet_parse(data,length,&m))return -1;
    for(int i=0;i<20;i++)sprintf(out+i*2,"%02x",m.hash[i]);
    out[40]=0;magnet_free(&m);return 0;
}
/* Wraps a verified info dictionary in a torrent file that carries the magnet's trackers. */
static uint8_t*magnet_build(const magnet_t*m,const uint8_t*info,size_t n,size_t*out_len){
    size_t cap=n+64;for(size_t i=0;i<m->ntrackers;i++)cap+=2*strlen(m->trackers[i])+48;
    char*out=malloc(cap);if(!out)return NULL;
    size_t o=0;out[o++]='d';
    if(m->ntrackers){
        o+=(size_t)snprintf(out+o,cap-o,"8:announce%zu:%s13:announce-listl",strlen(m->trackers[0]),m->trackers[0]);
        for(size_t i=0;i<m->ntrackers;i++)o+=(size_t)snprintf(out+o,cap-o,"l%zu:%se",strlen(m->trackers[i]),m->trackers[i]);
        out[o++]='e';
    }
    memcpy(out+o,"4:info",6);o+=6;memcpy(out+o,info,n);o+=n;out[o++]='e';
    *out_len=o;return (uint8_t*)out;
}
static int magnet_store(const char*path,const uint8_t*data,size_t n){
    char tmp[1100];if(snprintf(tmp,sizeof tmp,"%s.tmp",path)>=(int)sizeof tmp)return -1;
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC,0644);if(fd<0)return -1;
    int ok=1;for(size_t done=0;done<n&&ok;){ssize_t k=write(fd,data+done,n-done);if(k>0)done+=(size_t)k;else if(errno!=EINTR)ok=0;}
    if(ok&&fsync(fd))ok=0;
    if(close(fd))ok=0;
    if(ok&&rename(tmp,path))ok=0;
    if(!ok)unlink(tmp);
    return ok?0:-1;
}
static int recv_wait(int fd,uint8_t*b,size_t n,int timeout_ms){
    int64_t end=tr_now_ms()+timeout_ms;
    while(n){
        ssize_t k=recv(fd,b,n,MSG_DONTWAIT);
        if(k>0){b+=k;n-=(size_t)k;continue;}
        if(k==0)return -1;
        if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)return -1;
        int64_t left=end-tr_now_ms();if(left<=0||tr_wait_fd(fd,POLLIN,(int)left)<=0)return -1;
    }
    return 0;
}
static int magnet_send(int fd,uint8_t ext,const char*body,size_t n){
    uint8_t h[6];put32(h,(uint32_t)n+2);h[4]=20;h[5]=ext;
    return tr_send_wait(fd,h,6,8000)||tr_send_wait(fd,body,n,8000);
}
static int magnet_request(int fd,int ext,unsigned piece){
    char b[64];int n=snprintf(b,sizeof b,"d8:msg_typei0e5:piecei%uee",piece);
    return magnet_send(fd,(uint8_t)ext,b,(size_t)n);
}
static int magnet_done(magnet_fetch*f){return __atomic_load_n(&f->done,__ATOMIC_ACQUIRE);}
/* One line per failed peer, up to a limit: a long lookup retries the same peers. */
static void magnet_peer_log(magnet_fetch*f,const char*peer,const char*why,int err){
    unsigned n=__atomic_add_fetch(&f->logged,1,__ATOMIC_RELAXED);
    if(n>MAGNET_PEER_LINES)return;
    if(err)LOG("Magnet peer %s: %s (errno %d)",peer,why,err);else LOG("Magnet peer %s: %s",peer,why);
    if(n==MAGNET_PEER_LINES)LOG("Magnet peers: further failures are counted, not listed");
}
/* Asks one peer for the whole info dictionary. 1 when it arrived and matches the hash. */
static int magnet_peer(magnet_fetch*f,uint32_t ip,uint16_t port){
    static const char hello[]="d1:md11:ut_metadatai1eee";
    const uint8_t*hash=f->magnet->hash;
    /* why names the step in progress, so the log line at the end says where the peer stopped. */
    const char*why="handshake not sent";char peer[24];tr_addr_str(peer,ip,port);
    int err=0,result=0,remote=0;int fd=tr_tcp_open(ip,port,4000,&err);
    /* A lookup that has ended interrupts the open connects: that is no peer failure. */
    if(fd<0){if(!magnet_done(f)&&!tr_quitting())magnet_peer_log(f,peer,"connect failed",err);return 0;}
    uint8_t hs[68]={19},*tr_msg=NULL,*info=NULL;size_t size=0,got=0;unsigned next=0;
    int64_t deadline=tr_now_ms()+MAGNET_PEER_MS;
    memcpy(hs+1,"BitTorrent protocol",19);hs[25]=0x10;memcpy(hs+28,hash,20);memcpy(hs+48,peer_id,20);
    if(tr_send_wait(fd,hs,68,8000))goto out;
    why="no handshake reply";
    if(recv_wait(fd,hs,68,10000))goto out;
    why="handshake is not BitTorrent";
    if(hs[0]!=19||memcmp(hs+1,"BitTorrent protocol",19))goto out;
    why="handshake names another torrent";
    if(memcmp(hs+28,hash,20))goto out;
    why="peer has no extension protocol";
    if(!(hs[25]&0x10))goto out;
    why="extension hello not sent";
    __atomic_add_fetch(&f->talked,1,__ATOMIC_RELAXED);
    tr_msg=malloc(META_PIECE+1024);
    if(!tr_msg||magnet_send(fd,0,hello,sizeof hello-1))goto out;
    why="closed before its extension hello";
    while(!magnet_done(f)&&tr_now_ms()<deadline){
        uint8_t head[5];
        if(recv_wait(fd,head,4,20000))goto out;
        uint32_t len=be32(head);if(!len)continue;
        if(recv_wait(fd,head+4,1,20000))goto out;
        len--;
        if(head[4]!=20||!len||len>META_PIECE+1024){
            /* Bitfield, have and the rest are not needed to read metadata. */
            if(len>4u*1024*1024)goto out;
            while(len){size_t chunk=len>META_PIECE?META_PIECE:len;if(recv_wait(fd,tr_msg,chunk,20000))goto out;len-=(uint32_t)chunk;}
            continue;
        }
        if(recv_wait(fd,tr_msg,len,20000))goto out;
        const uint8_t*p=tr_msg+1,*end=tr_msg+len;B*d=tr_bparse(&p,end,0);
        if(!d||d->t!='d'){tr_bfree(d);goto out;}
        if(tr_msg[0]==0){
            B*id=tr_bget(tr_bget(d,"m"),"ut_metadata"),*total=tr_bget(d,"metadata_size");
            int ok=id&&id->t=='i'&&id->i>0&&id->i<256&&total&&total->t=='i'&&total->i>0&&total->i<=(long long)MAX_META;
            if(ok&&!info){remote=(int)id->i;size=(size_t)total->i;info=malloc(size);}
            tr_bfree(d);
            if(!ok)why="peer does not offer torrent details (no ut_metadata)";
            if(!ok||!info||magnet_request(fd,remote,0))goto out;
            why="no reply to the details request";
        }else if(tr_msg[0]==1&&info){
            B*type=tr_bget(d,"msg_type"),*piece=tr_bget(d,"piece");
            long long kind=type&&type->t=='i'?type->i:-1,index=piece&&piece->t=='i'?piece->i:-1;
            tr_bfree(d);
            if(kind==0)continue;            /* the peer asks us; we have nothing to give */
            if(kind==2)why="peer rejected the details request";
            else if(kind!=1||index!=(long long)next)why="unexpected details reply";
            if(kind!=1||index!=(long long)next)goto out;
            size_t off=(size_t)next*META_PIECE,want=size-off>META_PIECE?META_PIECE:size-off;
            if((size_t)(end-p)!=want){why="details piece has the wrong length";goto out;}
            memcpy(info+off,p,want);got+=want;next++;deadline=tr_now_ms()+MAGNET_PEER_MS;
            if(got==size){
                uint8_t digest[20];tr_sha1(info,size,digest);
                if(memcmp(digest,hash,20)){why="details do not match the magnet hash";goto out;}
                pthread_mutex_lock(&f->lock);
                if(!f->done){f->info=info;f->size=size;info=NULL;__atomic_store_n(&f->done,1,__ATOMIC_RELEASE);}
                pthread_mutex_unlock(&f->lock);
                result=1;goto out;
            }
            if(magnet_request(fd,remote,next))goto out;
            why="details transfer stalled";
        }else tr_bfree(d);
    }
out:
    if(result)LOG("Magnet peer %s: sent the torrent details (%zu bytes)",peer,size);
    else if(!magnet_done(f)&&!tr_quitting())magnet_peer_log(f,peer,why,0);
    close(fd);free(tr_msg);free(info);return result;
}
static void*magnet_worker(void*arg){
    magnet_fetch*f=arg;tr_session_bind(f->session);
    while(!tr_quitting()&&!magnet_done(f)){
        uint32_t ip=0;uint16_t port=0;size_t pick=SIZE_MAX;int64_t now=tr_now_ms();
        pthread_mutex_lock(&st_lock);
        for(size_t i=0;i<ncands;i++)if(cands[i].state==C_IDLE&&cands[i].retry_at<=now){pick=i;break;}
        if(pick!=SIZE_MAX){cands[pick].state=C_ACTIVE;ip=cands[pick].ip;port=cands[pick].port;}
        pthread_mutex_unlock(&st_lock);
        if(pick==SIZE_MAX){tr_sleep_ms(200);continue;}
        __atomic_add_fetch(&f->tried,1,__ATOMIC_RELAXED);
        magnet_peer(f,ip,port);
        pthread_mutex_lock(&st_lock);
        if(pick<ncands){cands[pick].state=C_IDLE;cands[pick].retry_at=tr_now_ms()+MAGNET_RETRY_MS;}
        pthread_mutex_unlock(&st_lock);
    }
    return NULL;
}
/* Finds peers with the trackers and DHT, then reads the info dictionary from the first
   peer that has it. 0 fetched (*out is malloc-owned), 1 stopped, -1 failed. */
static int magnet_fetch_info(const magnet_t*m,uint8_t**out,size_t*out_len){
    torrent_t t;memset(&t,0,sizeof t);memcpy(t.ihash,m->hash,20);
    snprintf(t.name,sizeof t.name,"%s",m->name);t.trackers=(char**)m->trackers;t.ntrackers=m->ntrackers;
    magnet_fetch f;memset(&f,0,sizeof f);f.session=tr_session_current();f.magnet=m;pthread_mutex_init(&f.lock,NULL);
    g_t=&t;__atomic_store_n(&g_quit,0,__ATOMIC_RELEASE);g_halt=g_stopped=0;g_private=0;memset(&stats,0,sizeof stats);
    pthread_mutex_lock(&st_lock);
    cands=calloc(MAX_CAND,sizeof *cands);ncands=0;memset(src_count,0,sizeof src_count);need_peers=1;listen_port=0;
    /* The size is unknown until the metadata arrives; trackers only need a non-zero "left". */
    st_left=1;st_down=0;st_up=0;tracker_key=(tr_session_random()<<16)^tr_session_random();
    snprintf(dht_status,sizeof dht_status,"DHT starting");
    pthread_mutex_unlock(&st_lock);
    int rc=-1,nworkers=0;pthread_t th[3],workers[MAGNET_WORKERS];int th_ok[3]={0,0,0};
    if(!cands||tr_setup_trackers(&t,0)){tr_fail("Out of memory starting magnet lookup");goto cleanup;}
    if(tr_init_socket_transport()){tr_fail("Socket transport probe failed; see torrent.log");goto cleanup;}
    LOG("Magnet: %s, %u trackers, fetching torrent details from peers",m->name[0]?m->name:"(unnamed)",(unsigned)ntrk);
    {pthread_attr_t attr;pthread_attr_init(&attr);pthread_attr_setstacksize(&attr,256*1024);
     int hh=0,hu=0;for(size_t i=0;i<ntrk;i++){if(trk[i].udp)hu=1;else hh=1;}
     void*(*fn[3])(void*)={tr_tracker_http_thread,tr_tracker_udp_thread,tr_dht_thread};int want[3]={hh,hu,1};
     for(int i=0;i<3;i++)if(want[i]&&!pthread_create(&th[i],&attr,fn[i],tr_session_current()))th_ok[i]=1;
     for(int i=0;i<MAGNET_WORKERS;i++)if(!pthread_create(&workers[nworkers],&attr,magnet_worker,&f))nworkers++;
     pthread_attr_destroy(&attr);}
    if(!nworkers){tr_fail("Cannot start magnet lookup threads");goto cleanup;}
    int64_t start=tr_now_ms(),last_report=0,last_log=start;
    while(!magnet_done(&f)){
        int64_t now=tr_now_ms();
        if(tr_stopped()){g_stopped=1;rc=1;LOG("Stop request observed during magnet lookup");break;}
        if(now-start>=MAGNET_TIMEOUT_MS){tr_fail("No peer supplied the torrent details for this magnet link. Retry later.");break;}
        if(now-last_log>=30000){
            last_log=now;pthread_mutex_lock(&st_lock);unsigned known=(unsigned)ncands;pthread_mutex_unlock(&st_lock);
            LOG("Magnet lookup progress: %u peers known, %u tried, %u handshakes, %us left",known,
                __atomic_load_n(&f.tried,__ATOMIC_RELAXED),__atomic_load_n(&f.talked,__ATOMIC_RELAXED),
                (unsigned)((MAGNET_TIMEOUT_MS-(now-start))/1000));
        }
        if(now-last_report>=1000){
            last_report=now;pthread_mutex_lock(&st_lock);unsigned known=(unsigned)ncands;pthread_mutex_unlock(&st_lock);
            if(callbacks&&callbacks->progress)callbacks->progress(callbacks->user,"Fetching torrent details",0,0,known);
        }
        tr_sleep_ms(50);
    }
    if(magnet_done(&f)){
        *out=magnet_build(m,f.info,f.size,out_len);
        if(*out)rc=0;else tr_fail("Out of memory building torrent details");
    }
cleanup:
    __atomic_store_n(&g_quit,1,__ATOMIC_RELEASE);
    tr_platform_abort(rids);
    for(int i=0;i<nworkers;i++)pthread_join(workers[i],NULL);
    for(int i=0;i<3;i++)if(th_ok[i])pthread_join(th[i],NULL);
    LOG("Magnet lookup end: %u peers known, %u tried, %u handshakes, %s",(unsigned)ncands,f.tried,f.talked,rc==0?"details verified":rc==1?"stopped":"no details");
    free(f.info);pthread_mutex_destroy(&f.lock);
    pthread_mutex_lock(&st_lock);free(cands);cands=NULL;ncands=0;free(trk);trk=NULL;ntrk=0;pthread_mutex_unlock(&st_lock);
    g_t=NULL;__atomic_store_n(&g_quit,0,__ATOMIC_RELEASE);
    return rc;
}
/* Turns a stored magnet into torrent metadata and saves it over the magnet, so a restart
   resumes from the file. *data is replaced. 0 metadata ready, 1 stopped, -1 failed. */
static int magnet_resolve(const char*path,uint8_t**data,size_t*len,int*converted){
    magnet_t m;*converted=0;
    if(magnet_parse(*data,*len,&m))return 0;
    uint8_t*built=NULL;size_t n=0;int r=magnet_fetch_info(&m,&built,&n);
    magnet_free(&m);
    if(r)return r;
    if(magnet_store(path,built,n)){free(built);tr_fail("Cannot save torrent details to disk");return -1;}
    free(*data);*data=built;*len=n;*converted=1;return 0;
}
