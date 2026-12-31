/* XeFu Manager - a local, controller-driven homebrew utility. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/text.h"
#include "xsdk/thread.h"
#include "core.h"
#include "screen.h"
#include "update.h"
extern const char *compat_path(void);
extern int mount_compat(void);
extern void unmount_compat(void);

#define BG 0xff091822u
enum { CHECK=1, SWITCH, SYNC };
static struct {
    int job,choice,active,done,result;
    int pos,total;
    char step[90],msg[220];
} shared;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_t worker;
static int busy,selection,active=-1;
static bool auto_check=true,confirm,failed;
static char message[240];

static void progress(const char *text,int n,int total){
    pthread_mutex_lock(&lock);
    snprintf(shared.step,sizeof shared.step,"%s",text);
    shared.pos=n;shared.total=total;
    pthread_mutex_unlock(&lock);
}
static void *task(void *arg){
    (void)arg;
    char msg[200]={0};
    int a=shared.active,r=0;
    if(shared.job==CHECK){
        progress("Inspecting installation",0,1);
        a=mount_compat()==0 ? core_check(compat_path()) : -1;
        r=a<0?-1:0;
        snprintf(msg,sizeof msg,"%s",r?"Check HddX and the XeFu files. Writing is disabled.":"All core checksums match.");
    }else if(shared.job==SWITCH){
        progress("Applying profile",0,1);
        r=core_set(compat_path(),shared.choice);
        a=core_check(compat_path());
        if(a!=shared.choice)r=-1;
        snprintf(msg,sizeof msg,"%s",r?"Could not switch cores. Check the Cores folder and HddX.":"Core switched and verified.");
    }else{
        r=update_profiles(compat_path(),progress,msg,sizeof msg);
        int updated,kept;char rev[12]={0};
        if(!r && sscanf(msg,"Updated %d. Custom kept %d. Git %8s",&updated,&kept,rev)==3)
            snprintf(msg,sizeof msg,"Updated %d   Custom profiles kept %d   Git %.8s",updated,kept,rev);
    }
    xsdk_log_write("XeFu Manager job=%d rc=%d mode=%d %s",shared.job,r,a,msg);
    pthread_mutex_lock(&lock);
    shared.active=a;shared.result=r;shared.done=1;
    snprintf(shared.msg,sizeof shared.msg,"%s",msg);
    pthread_mutex_unlock(&lock);
    return NULL;
}
static void start(int kind){
    if(busy)return;
    memset(&shared,0,sizeof shared);
    shared.job=kind;shared.active=active;shared.choice=selection;
    pthread_attr_t attr;
    if(pthread_attr_init(&attr))goto error;
    if(pthread_attr_setstacksize(&attr,2*1024*1024)){pthread_attr_destroy(&attr);goto error;}
    int err=pthread_create(&worker,&attr,task,NULL);
    pthread_attr_destroy(&attr);
    if(err)goto error;
    busy=kind;failed=false;confirm=false;
    return;
error:
    failed=true;
    strcpy(message,"Could not start the background task.");
}
static void tick(void){
    if(!busy)return;
    pthread_mutex_lock(&lock);
    int done=shared.done;
    pthread_mutex_unlock(&lock);
    if(!done)return;
    pthread_join(worker,NULL);
    const int finished=busy;busy=0;
    active=shared.active;failed=shared.result!=0;
    snprintf(message,sizeof message,"%s",shared.msg);
    if(finished==CHECK && !failed){
        selection=active;
        if(auto_check)start(SYNC);
    }
}
static void preference(void){
    const char *name="manual.txt";
    int rc;
    if(auto_check){
        FILE *f=fopen(name,"wb");
        if(!f)rc=-1;
        else{rc=fputs("Manual updates\n",f)<0?-1:0;if(fclose(f))rc=-1;}
    }else rc=remove(name);
    if(!rc)auto_check=!auto_check;
    failed=rc!=0;
    strcpy(message,failed?"Could not save this setting.":auto_check?"Profiles will be checked at startup.":"Press X to update profiles manually.");
}
static const char *label(const char *s){
    if(strstr(s,"Installing"))return "Installing verified profiles";
    if(strstr(s,"Backing"))return "Backing up existing profiles";
    if(strstr(s,"Downloading"))return "Verifying downloads";
    if(strstr(s,"local"))return "Checking local files";
    if(strstr(s,"names"))return "Reading the file list";
    return "Checking profiles on GitHub";
}
static void text(int x,int y,int z,uint32_t color,const char *s){xsdk_text_draw(x,y,z,color,s);}
static void paint(int w,int h){
    char status[120],detail[240];
    const char *hint=selection==0 ? "Selects a core for each game. XeFu7 uses external game profiles." :
        selection==1?"Uses the original ConsoleMods cores. Profiles stay on disk." :
        selection==2?"Loads external profiles for all original Xbox games." :
                     "Uses one core for all games. External profiles are off.";
    if(busy){
        int pos,total;char step[90];
        pthread_mutex_lock(&lock);
        pos=shared.pos;total=shared.total;
        snprintf(step,sizeof step,"%s",shared.step);
        pthread_mutex_unlock(&lock);
        snprintf(status,sizeof status,"%s",busy==CHECK?"Checking XeFu files":busy==SWITCH?"Switching cores":label(step));
        if(total>1)snprintf(detail,sizeof detail,"%d / %d",pos,total);
        else snprintf(detail,sizeof detail,"%s",busy==SYNC?"Goatman13 / xefu / Configs":"Verifying checksums");
    }else if(confirm){
        snprintf(status,sizeof status,"Apply this mode?");
        snprintf(detail,sizeof detail,"This change affects all original Xbox games.");
    }else{
        snprintf(status,sizeof status,"%s",failed?"Action failed":"Ready");
        snprintf(detail,sizeof detail,"%s",message);
    }
    const Screen s={w,h,active<0&&busy==CHECK?"Checking...":core_name(active),
       core_name(selection),hint,status,detail,selection,PROFILE_COUNT,
       busy!=0,failed&&!busy&&!confirm,confirm,auto_check,active>=0};
    draw_screen(&s,text);
}
static bool input(uint32_t pressed){
    if(busy)return true;
    if(pressed&(INPUT_GAMEPAD_B|INPUT_GAMEPAD_BACK)){
        if(confirm){confirm=false;return true;}
        return false;
    }
    if(active<0){if(pressed&INPUT_GAMEPAD_X)start(CHECK);return true;}
    if(confirm){if(pressed&INPUT_GAMEPAD_A)start(SWITCH);return true;}
    if(pressed&(INPUT_GAMEPAD_DPAD_LEFT|INPUT_GAMEPAD_DPAD_UP))
        selection=(selection+PROFILE_COUNT-1)%PROFILE_COUNT;
    if(pressed&(INPUT_GAMEPAD_DPAD_RIGHT|INPUT_GAMEPAD_DPAD_DOWN))
        selection=(selection+1)%PROFILE_COUNT;
    if(pressed&INPUT_GAMEPAD_A){
        if(selection!=active)confirm=true;
        else{failed=false;strcpy(message,"This mode is already active.");}
    }else if(pressed&INPUT_GAMEPAD_X)start(SYNC);
    else if(pressed&INPUT_GAMEPAD_Y)preference();
    return true;
}
int main(void){
    FILE *pref=fopen("manual.txt","rb");
    if(pref){auto_check=false;fclose(pref);}
    if(!NT_SUCCESS(xsdk_gpu_open()))return 1;
    uint32_t w=0,h=0;
    if(!NT_SUCCESS(xsdk_present_open(XSDK_DISPLAY_720P,2,1,&w,&h)))return 1;
    if(!NT_SUCCESS(xsdk_text_open()))return 1;
    xsdk_log_write("XeFu Manager 1.1 viewport %ux%u",(unsigned)w,(unsigned)h);
    uint32_t prev=0xffff;int first=1;
    start(CHECK);
    for(;;){
        INPUT_STATE pad={0};uint32_t buttons=0;
        for(int p=0;p<4;p++)if(XamInputGetState(p,0,&pad)==ERROR_SUCCESS)buttons|=pad.gamepad.buttons;
        uint32_t edges=buttons & ~prev;prev=buttons;
        if(!input(edges))break;
        tick();
        uint32_t address;
        if(!NT_SUCCESS(xsdk_present_begin(&address,6000)))break;
        xsdk_gpu_set_target(w,h);
        if(!first)paint((int)w,(int)h);
        first=0;
        xsdk_gpu_resolve(address,w,h,BG);
        xsdk_present_end();
    }
    if(busy)pthread_join(worker,NULL);
    unmount_compat();xsdk_text_close();xsdk_present_close();xsdk_gpu_close();
    return 0;
}
