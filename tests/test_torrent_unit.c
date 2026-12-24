#define _DARWIN_C_SOURCE
#define PORTAL_HOST
#include "../src/torrent/internal.h"
#include "../src/torrent_magnet.h"
#include <assert.h>
static unsigned char* sample_swarm(void* payload,const char* url,size_t* size){
    assert(strstr(url,"http://tracker.opentrackr.org:1337/scrape?info_hash=")==url);
    const uint8_t* hash=payload;
    const char* fields="d8:completei12e10:incompletei3eeee";
    *size=12+20+strlen(fields);
    unsigned char* out=malloc(*size);
    memcpy(out,"d5:filesd20:",12);
    memcpy(out+12,hash,20);
    memcpy(out+32,fields,strlen(fields));
    return out;
}
static char captured[256];
static void capture_log(void*user,const char*line){(void)user;snprintf(captured,sizeof captured,"%s",line);}
int main(int argc,char**argv){
    torrent_session session={0};tr_session_bind(&session);
    {   /* Log lines reach the callback and a rotating file only when the caller asks for them. */
        char logdir[]="/tmp/nullstore-log-XXXXXX";assert(mkdtemp(logdir));
        torrent_callbacks logging={0};logging.log=capture_log;logging.data_dir=logdir;session.ctx_callbacks=&logging;
        LOG("engine says %d",7);
        assert(strstr(captured,"engine says 7")&&strstr(captured,"[job "));
        tr_log_close();
        char path[300];snprintf(path,sizeof path,"%s/torrent.log",logdir);
        FILE*lf=fopen(path,"r");assert(lf);char line[300]={0};assert(fgets(line,sizeof line,lf));fclose(lf);
        assert(strstr(line,"engine says 7"));
        torrent_callbacks quiet={0};session.ctx_callbacks=&quiet;captured[0]=0;LOG("not delivered");assert(!captured[0]);
        session.ctx_callbacks=NULL;
        unlink(path);rmdir(logdir);
    }
    if(argc>1){FILE*f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);uint8_t*data=malloc(n);assert(fread(data,1,n,f)==(size_t)n);fclose(f);const uint8_t*p=data;B*root=tr_bparse(&p,data+n,0);assert(root&&p==data+n);B*info=tr_bget(root,"info"),*files=tr_bget(info,"files"),*pieces=tr_bget(info,"pieces"),*pl=tr_bget(info,"piece length");assert(info&&pieces&&pieces->t=='s'&&pieces->n%20==0&&pl&&pl->i>0&&pl->i<=32*1024*1024);uint64_t size=0;if(files){assert(files->t=='l');for(size_t i=0;i<files->cnt;i++){B*len=tr_bget(files->v[i],"length");assert(len&&len->t=='i'&&len->i>=0);size+=len->i;}}else{B*len=tr_bget(info,"length");assert(len);size=len->i;}assert((size+pl->i-1)/pl->i==pieces->n/20);printf("Live portal metadata parsed: %llu bytes, %zu hashes; no payload transfer.\n",(unsigned long long)size,pieces->n/20);tr_bfree(root);free(data);}
    const char*bad[]={"i","i12","i-0e","i01e","i9223372036854775808e","i--1e","i1xe","9:abc","999999999999999999999999999999999:ab","d1:ai1e","d1:ai1e1:ai2ee","di1ei2ee","l","01:a","d1:bi1e1:ai2ee"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++){const uint8_t*p=(const uint8_t*)bad[i];B*b=tr_bparse(&p,p+strlen(bad[i]),0);assert(!b);}
    const char*good="d1:ai1e1:bl3:xyzee";const uint8_t*p=(const uint8_t*)good;B*b=tr_bparse(&p,p+strlen(good),0);assert(b&&p==(const uint8_t*)good+strlen(good));assert(tr_bget(b,"a")->i==1);tr_bfree(b);
    {   /* FIPS 180 vectors, plus every length around the 64-byte block boundary. */
        static const struct{const char*in;const char*hex;}v[]={
            {"","da39a3ee5e6b4b0d3255bfef95601890afd80709"},
            {"abc","a9993e364706816aba3e25717850c26c9cd0d89d"},
            {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq","84983e441c3bd26ebaae4aa1f95129e5e54670f1"}};
        for(size_t i=0;i<sizeof v/sizeof *v;i++){uint8_t d[20];char hex[41];tr_sha1((const uint8_t*)v[i].in,strlen(v[i].in),d);for(int k=0;k<20;k++)sprintf(hex+2*k,"%02x",d[k]);assert(!strcmp(hex,v[i].hex));}
        uint8_t*million=malloc(1000000);assert(million);memset(million,'a',1000000);uint8_t d[20];char hex[41];tr_sha1(million,1000000,d);free(million);
        for(int k=0;k<20;k++){sprintf(hex+2*k,"%02x",d[k]);}assert(!strcmp(hex,"34aa973cd4c4daa4f61eeb2bdbad27316534016f"));
    }
    {   /* MSE primitives: the RC4 reference vector and 768-bit Diffie-Hellman values computed with big integers. */
        uint8_t text[9]="Plaintext";rc4_t rc;tr_rc4_init(&rc,(const uint8_t*)"Key",3);tr_rc4_crypt(&rc,text,9);
        static const uint8_t rc4_expected[9]={0xBB,0xF3,0x16,0xE8,0xD9,0x40,0xAF,0x0A,0xD3};assert(!memcmp(text,rc4_expected,9));
        uint8_t a[20],b[20],pub_a[96],pub_b[96],s1[96],s2[96];for(int i=0;i<20;i++){a[i]=(uint8_t)(i+1);b[i]=(uint8_t)(i+21);}
        tr_dh_public(a,pub_a);tr_dh_public(b,pub_b);tr_dh_secret(a,pub_b,s1);tr_dh_secret(b,pub_a,s2);
        char hex[193];
        #define CHECK_HEX(buf,want) do{for(int k=0;k<96;k++)sprintf(hex+2*k,"%02x",(buf)[k]);assert(!strcmp(hex,want));}while(0)
        CHECK_HEX(pub_a,"96e112dab29e8c5272accb9b17b26887ce54a144a4e3b697c7d159b7a817e556b0918db2b4c658e02a87f7e5fb14b18a553e084cbf3dad2d30f16596ccb982d406258c61b30c5c1dae2ddc60bdbd48d79896312aad63238c39e1a633821eb693");
        CHECK_HEX(pub_b,"a3e981e821087e74b889c5bfc373ec5be9ed09c85282b9cdb6b07dbaabe0ee5138a91e6245657219d1019ce47ed3613f037c6932a69069a3928b146b354e79cbfeaad601d12598943c43b5b5529915b2c604e43fd6f9ced4efbe68f9edfaeee7");
        CHECK_HEX(s1,"994aac6c359990cf4f678a1742b587eb1a5248ec7fcc0d0bcfcb12d2461bc1fe25417b70869697d9ca884832f1c5f2a2fd3318c22a5a6ba170d36aac91405457c1e8137b1534a776865ed353f12422ff6afc58435f8bd443f61dd051a37bcdeb");
        CHECK_HEX(s2,"994aac6c359990cf4f678a1742b587eb1a5248ec7fcc0d0bcfcb12d2461bc1fe25417b70869697d9ca884832f1c5f2a2fd3318c22a5a6ba170d36aac91405457c1e8137b1534a776865ed353f12422ff6afc58435f8bd443f61dd051a37bcdeb");
    }
    uint8_t h[20];tr_sha1((const uint8_t*)"abc",3,h);const uint8_t expected[]={0xa9,0x99,0x3e,0x36,0x47,0x06,0x81,0x6a,0xba,0x3e,0x25,0x71,0x78,0x50,0xc2,0x6c,0x9c,0xd0,0xd8,0x9d};assert(!memcmp(h,expected,20));
    uint8_t bytes[256];srand(27);for(int i=0;i<20000;i++){size_t n=rand()%sizeof bytes;for(size_t j=0;j<n;j++)bytes[j]=rand()%256;const uint8_t*p=bytes;B*b=tr_bparse(&p,bytes+n,0);tr_bfree(b);}
    B name={0};name.t='s';name.s=(const uint8_t*)"..";name.n=2;char out[256];assert(tr_component(out,sizeof out,&name)<0);name.s=(const uint8_t*)"valid.pkg";name.n=9;assert(tr_component(out,sizeof out,&name)==0);
    char directory[]="/tmp/nullstore-mkdir-XXXXXX";assert(mkdtemp(directory));char resolved[PATH_MAX];assert(realpath(directory,resolved));char nested[512];snprintf(nested,sizeof nested,"%s/a/b",resolved);assert(tr_mkpath(nested)==0&&tr_mkpath(nested)==0);char link[512];snprintf(link,sizeof link,"%s/link",resolved);assert(symlink(nested,link)==0);assert(tr_mkpath(link)<0);char file[512];snprintf(file,sizeof file,"%s/file",resolved);FILE*f=fopen(file,"w");assert(f);fclose(f);assert(tr_mkpath(file)<0&&strstr(last_error,"not a directory"));char hash[41];const char*identity="d4:infod6:lengthi1e4:name1:x12:piece lengthi1e6:pieces20:aaaaaaaaaaaaaaaaaaaaee";assert(torrent_identity((const unsigned char*)identity,strlen(identity),hash)==0&&strlen(hash)==40);
    assert(torrent_metadata_size((const unsigned char*)identity,strlen(identity))==1);
    const char*multi="d4:infod5:filesld6:lengthi1eed6:lengthi2eee12:piece lengthi4e6:pieces20:aaaaaaaaaaaaaaaaaaaaee";
    assert(torrent_metadata_size((const unsigned char*)multi,strlen(multi))==3);
    assert(torrent_metadata_size((const unsigned char*)multi,strlen(multi)-1)==0);
    const char*inconsistent="d4:infod6:lengthi4e12:piece lengthi1e6:pieces20:aaaaaaaaaaaaaaaaaaaaee";
    assert(torrent_metadata_size((const unsigned char*)inconsistent,strlen(inconsistent))==0);
    const char* announce="http://tracker.opentrackr.org:1337/announce";
    char preview[256];
    snprintf(preview,sizeof preview,"d8:announce%zu:%s%s",strlen(announce),announce,identity+1);
    const char* previewInfo=strstr(identity,"4:info")+6;
    unsigned char previewHash[20];
    tr_sha1((const uint8_t*)previewInfo,strlen(previewInfo)-1,previewHash);
    int seeds=-1,leeches=-1;
    assert(torrent_swarm_preview((const uint8_t*)preview,strlen(preview),sample_swarm,previewHash,&seeds,&leeches));
    assert(seeds==12&&leeches==3);
    struct sockaddr_in address;portalAddress4(&address,htonl(INADDR_LOOPBACK),6881);assert(address.sin_family==AF_INET&&ntohs(address.sin_port)==6881);
#ifdef __APPLE__
    assert(address.sin_len==sizeof address);
#endif
    {
        /* Magnet URIs: hex and base32 hashes, trackers, and what is not a magnet. */
        const char*hex="magnet:?xt=urn:btih:0123456789ABCDEF0123456789abcdef01234567&dn=Some+Game%21&tr=udp%3A%2F%2Fa.example%3A1337%2Fannounce&tr.1=http://b.example/announce&tr=udp%3A%2F%2Fa.example%3A1337%2Fannounce&tr=ftp://c.example&ws=https://d.example\n";
        magnet_t magnet;assert(!magnet_parse((const uint8_t*)hex,strlen(hex),&magnet));
        assert(magnet.hash[0]==0x01&&magnet.hash[19]==0x67&&!strcmp(magnet.name,"Some Game!"));
        assert(magnet.ntrackers==2&&!strcmp(magnet.trackers[0],"udp://a.example:1337/announce")&&!strcmp(magnet.trackers[1],"http://b.example/announce"));
        const uint8_t sample[]="d6:lengthi1e4:name1:xe";size_t built_len=0;uint8_t*built=magnet_build(&magnet,sample,sizeof sample-1,&built_len);
        assert(built);torrent_t rebuilt;assert(tr_load_torrent(&rebuilt,built,built_len)==-1||rebuilt.ntrackers==2);
        const uint8_t*cursor=built;B*root=tr_bparse(&cursor,built+built_len,0);assert(root&&cursor==built+built_len);
        B*info=tr_bget(root,"info");assert(info&&(size_t)(info->en-info->st)==sizeof sample-1&&!memcmp(info->st,sample,sizeof sample-1));
        assert(tr_bget(root,"announce")&&tr_bget(root,"announce-list")->cnt==2);tr_bfree(root);tr_free_torrent(&rebuilt);free(built);magnet_free(&magnet);
        char id[41];assert(!torrent_identity((const unsigned char*)hex,strlen(hex),id)&&!strcmp(id,"0123456789abcdef0123456789abcdef01234567"));
        const char*b32="magnet:?dn=x&xt=urn:btih:AERUKZ4JVPG66AJDIVTYTK6N54ASGRLH";
        assert(!torrent_identity((const unsigned char*)b32,strlen(b32),id)&&!strcmp(id,"0123456789abcdef0123456789abcdef01234567"));
        assert(torrent_is_magnet((const unsigned char*)b32,strlen(b32)));
        const char*bad[]={"magnet:?dn=x","magnet:?xt=urn:btih:0123","magnet:?xt=urn:sha1:0123456789abcdef0123456789abcdef01234567","http://x/?xt=urn:btih:0123456789abcdef0123456789abcdef01234567","magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef0123456z",""};
        for(size_t i=0;i<sizeof bad/sizeof bad[0];i++)assert(!torrent_is_magnet((const unsigned char*)bad[i],strlen(bad[i])));
        assert(!torrent_is_magnet((const unsigned char*)preview,strlen(preview)));
    }
    uint8_t wire[]={0xff,0xff,0xff,0xff};assert(be32(wire)==UINT32_MAX);puts("Torrent parser, 20000 malformed inputs, SHA1 and path checks passed.");
}
