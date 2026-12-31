/* XeFu Manager - change known, unmodified slots only. Cores are owner's files.
 * No flash writes, no hooks. A journal on the same volume lets us restore a
 * complete previous mapping if the title is interrupted between renames. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core.h"
#ifdef XE_HOST
#include <openssl/sha.h>
static int digest(const unsigned char *p,size_t n,unsigned char *out){
    return SHA256(p,n,out)?0:-1;
}
#else
#include <mbedtls/sha256.h>
#define digest(p,n,out) mbedtls_sha256(p,n,out,0)
#endif
typedef struct { const char *name; int len; uint8_t hash[32]; } Asset;
#include "assets.h"
enum { SLOT_COUNT=13, NONE=255, MAXBUF=700000 };
static unsigned char data[MAXBUF];
typedef struct { uint8_t id[SLOT_COUNT]; } Layout;
typedef struct { char magic[4]; Layout before; unsigned char checksum[32]; } Journal;
static const char *const titles[PROFILE_COUNT]={
  "Авто + Config Loader","Авто из ZIP","XeFu7 + Config Loader","XeFu 2021c",
  "XeFu 2021b","XeFu 2021a","XeFu 2019","XeFu 7b","XeFu 7",
  "XeFu 6","XeFu 5","XeFu 3","XeFu 2","XeFu 1.1","XeFu 1"
};
const char *core_name(int i){return i>=0 && i<PROFILE_COUNT ? titles[i]:"Не определено";}
static Layout mode(int i){
    static const int core[PROFILE_COUNT]={-1,-1,12,11,10,9,8,7,6,5,3,2,1,4,0};
    static const int table[]={-1,-1,-1,13,-1,14,15,16,17,18,18,18,15};
    Layout m={{0,1,2,3,4,5,6,7,13,14,15,16,NONE}};
    if(i==0)m.id[6]=12;
    if(i>=2){
        int c=core[i];
        for(int k=0;k<8;k++)m.id[k]=c;
        if(table[c]>=0)for(int k=8;k<SLOT_COUNT;k++)m.id[k]=table[c];
    }
    return m;
}
static const char *slot(int k){return k==12?"xefutitle.xex":assets[k<8?k:k+5].name;}
static void loc(char *p,const char *dir,const char *file){snprintf(p,256,"%s/%s",dir,file);}
static int detect(const char *p){
    FILE *f=fopen(p,"rb");
    if(!f)return errno==ENOENT ? NONE : -1;
    size_t n=fread(data,1,sizeof data,f);
    int ok=!ferror(f) && n>0 && n<sizeof data;
    fclose(f);
    unsigned char hash[32];
    if(!ok||digest(data,n,hash))return -1;
    for(int k=0;k<20;k++)if((size_t)assets[k].len==n && !memcmp(hash,assets[k].hash,32))return k;
    return -1;
}
static int scan(const char *dir,Layout *m){
    char path[256];
    loc(path,dir,"xbox.xex");
    if(detect(path)!=19)return -1;
    for(int k=0;k<SLOT_COUNT;k++){
        loc(path,dir,slot(k));
        int a=detect(path);
        if(k<8?(a<0||a>12):((a<13||a>18)&&!(k==12 && a==NONE)))return -1;
        m->id[k]=(uint8_t)a;
    }
    for(int i=0;i<PROFILE_COUNT;i++){
        Layout test=mode(i);
        if(!memcmp(m,&test,sizeof test))return i;
    }
    return -2;
}
static int new_file(const char *dir,char *p,const void *src,size_t n){
    int fd=-1;
    for(int i=0;i<100;i++){
        snprintf(p,256,"%s/xfmgr.tmp%d",dir,i);
        fd=open(p,O_WRONLY|O_CREAT|O_EXCL,0600);
        if(fd>=0||errno!=EEXIST)break;
    }
    if(fd<0)return -1;
    size_t off=0;
    while(off<n){
        ssize_t size=write(fd,(const char*)src+off,n-off);
        if(size<=0)break;
        off+=(size_t)size;
    }
    int ok=off==n && fsync(fd)==0;
    if(close(fd))ok=0;
    if(!ok)remove(p);
    return ok?0:-1;
}
static int load(int id){
    if(id==NONE)return 0;
    if(id<0||id>=19)return -1;
    char path[64];snprintf(path,sizeof path,"Cores/%02d.bin",id);
    return detect(path)==id ? 0 : -1;
}
static int ready(const Layout *m){
    for(int k=0;k<SLOT_COUNT;k++)if(load(m->id[k]))return -1;
    return 0;
}
static int apply(const char *dir,const Layout *to){
    char path[256],tmp[256];
    for(int k=0;k<SLOT_COUNT;k++){
        loc(path,dir,slot(k));
        const int a=to->id[k],current=detect(path);
        if(current==a)continue;
        if(current<0 || (current==NONE && k!=12))return -1;
        if(a==NONE){
            if(k!=12||current<13||current>18||remove(path))return -1;
        }else{
            if(load(a)||new_file(dir,tmp,data,assets[a].len))return -1;
            if(detect(tmp)!=a||rename(tmp,path)){remove(tmp);return -1;}
            if(detect(path)!=a)return -1;
        }
#ifdef XE_HOST
        extern int simulate_interrupt;
        if(simulate_interrupt>0 && --simulate_interrupt==0)return -2;
#endif
    }
    Layout now;int r=scan(dir,&now);
    return r>=0 && !memcmp(&now,to,sizeof now)?0:-1;
}
static int read_journal(const char *path,Journal *j){
    FILE *file=fopen(path,"rb");
    if(!file)return errno==ENOENT ? 0 : -1;
    int ok=fread(j,1,sizeof *j,file)==sizeof *j && fgetc(file)==EOF&&!ferror(file);
    fclose(file);
    uint8_t actual[32];
    if(!ok||memcmp(j->magic,"XFM1",4)||digest(j->before.id,SLOT_COUNT,actual)||
       memcmp(actual,j->checksum,32))return -1;
    for(int i=0;i<PROFILE_COUNT;i++){
        Layout m=mode(i);
        if(!memcmp(&j->before,&m,sizeof m))return 1;
    }
    return -1;
}
int core_check(const char *dir){
    char path[256];loc(path,dir,"xfmgr.tx");
    Journal j;int state=read_journal(path,&j);
    if(state<0)return -1;
    if(state==1){
        if(ready(&j.before)||apply(dir,&j.before)||remove(path))return -1;
    }
    Layout m;return scan(dir,&m);
}
int core_set(const char *dir,int target){
    if(target<0 || target>=PROFILE_COUNT)return -1;
    int initial=core_check(dir);
    if(initial<0)return -1;
    if(initial==target)return 0;
    Journal j={.magic={'X','F','M','1'},.before=mode(initial)};
    Layout end=mode(target);
    if(ready(&j.before)||ready(&end)||digest(j.before.id,SLOT_COUNT,j.checksum))return -1;
    char tx[256],tmp[256];loc(tx,dir,"xfmgr.tx");
    Journal copy;
    if(new_file(dir,tmp,&j,sizeof j))return -1;
    if(read_journal(tmp,&copy)!=1||memcmp(&copy,&j,sizeof j)||rename(tmp,tx)){remove(tmp);return -1;}
    int r=apply(dir,&end);
#ifdef XE_HOST
    if(r==-2)return -2;
#endif
    if(!r&&!remove(tx))return 0;
    core_check(dir);
    return -1;
}
