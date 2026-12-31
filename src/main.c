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
#include "update.h"
extern const char *compat_path(void);
extern int mount_compat(void);
extern void unmount_compat(void);

#define BG 0xff091822u
#define FG 0xfff1f5f8u
#define SUB 0xff95adc0u
#define OK 0xff58ecbau
#define GOLD 0xffffce76u
#define ERR 0xffff9285u
#define CYAN 0xff74c9ffu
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
        snprintf(msg,sizeof msg,"%s",r?"Проверь HddX и файлы XeFu. Запись отключена.":"Контрольные суммы ядер совпали");
    }else if(shared.job==SWITCH){
        progress("Applying profile",0,1);
        r=core_set(compat_path(),shared.choice);
        a=core_check(compat_path());
        if(a!=shared.choice)r=-1;
        snprintf(msg,sizeof msg,"%s",r?"Смена не завершена. Проверь Cores и HddX.":"Ядро выбрано и проверено");
    }else{
        r=update_profiles(compat_path(),progress,msg,sizeof msg);
        int updated,kept;char rev[12]={0};
        if(!r && sscanf(msg,"Updated %d. Custom kept %d. Git %8s",&updated,&kept,rev)==3)
            snprintf(msg,sizeof msg,"Обновлено %d   Своих сохранено %d   Git %.8s",updated,kept,rev);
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
    strcpy(message,"Не удалось создать рабочий поток");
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
    strcpy(message,failed?"Не удалось записать настройку":auto_check?"Проверка при запуске включена":"Обновление только по кнопке X");
}
static const char *label(const char *s){
    if(strstr(s,"Installing"))return "Установка проверенных профилей";
    if(strstr(s,"Backing"))return "Сохранение прежних профилей";
    if(strstr(s,"Downloading"))return "Проверка загрузок";
    if(strstr(s,"local"))return "Сверка файлов на диске";
    if(strstr(s,"names"))return "Чтение списка файлов";
    return "Проверка профилей на GitHub";
}
static void text(int x,int y,int z,uint32_t color,const char *s){xsdk_text_draw(x,y,z,color,s);}
static void paint(void){
    char buf[200];
    text(70,46,2,OK,"XeFu");
    text(172,46,2,FG,"Manager");
    text(890,58,1,SUB,"XBOX ORIGINAL   /   1.0");
    text(70,101,1,SUB,"HddX  /  Compatibility");
    text(70,139,1,CYAN,"СЕЙЧАС");
    text(70,167,2,active<0?GOLD:FG,active<0&&busy==CHECK?"Проверка...":core_name(active));
    text(687,139,1,CYAN,"ПРОФИЛИ ИГР   /   GITHUB");
    text(687,167,2,auto_check?OK:SUB,auto_check?"При запуске":"Вручную");
    text(70,242,1,SUB,"ВЫБОР ЯДРА     [<]   [>]");
    snprintf(buf,sizeof buf,"%02d / %02d",selection+1,PROFILE_COUNT);
    text(1070,242,1,SUB,buf);
    text(70,277,2,OK,"›");
    text(112,277,2,FG,core_name(selection));
    if(selection==0){
        text(112,334,1,SUB,"Штатный выбор ядра. Слот XeFu7 загружает внешние конфиги.");
    }else if(selection==1){
        text(112,334,1,SUB,"Возвращает исходные ядра ConsoleMods. Профили на диске сохранятся.");
    }else if(selection==2){
        text(112,334,1,SUB,"Config Loader для всех игр. Настройки выбираются по идентификатору игры.");
    }else{
        text(112,334,1,SUB,"Выбранное ядро для всех игр. Файлы из Configs не используются.");
    }
    text(112,365,1,GOLD,"У некоторых игр сохранения между версиями XeFu несовместимы.");
    if(busy){
        int pos,total;char step[90];
        pthread_mutex_lock(&lock);
        pos=shared.pos;total=shared.total;
        snprintf(step,sizeof step,"%s",shared.step);
        pthread_mutex_unlock(&lock);
        text(70,432,2,CYAN,busy==CHECK?"Проверка установки":busy==SWITCH?"Смена ядра":label(step));
        if(total>1){snprintf(buf,sizeof buf,"%d / %d",pos,total);text(970,440,1,SUB,buf);}
        text(70,496,1,GOLD,"Дождись завершения. Не выключай консоль.");
    }else if(confirm){
        text(70,432,2,GOLD,"Применить для всех следующих запусков?");
        text(70,497,1,FG,"A   Подтвердить      B   Отмена");
    }else{
        text(70,432,2,failed?ERR:OK,failed?"Проверка не завершена":"Готово");
        text(70,492,1,failed?ERR:FG,message);
        if(failed && active>=0)text(70,523,1,SUB,"Для GitHub проверь интернет и дату консоли. Повторить проверку можно кнопкой X.");
    }
    if(!busy&&!confirm){
        if(active>=0){
            text(70,593,1,OK,"[A]  Применить");
            text(302,593,1,CYAN,"[X]  Проверить GitHub");
            text(599,593,1,GOLD,"[Y]  Автопроверка вкл/выкл");
        }else text(70,593,1,CYAN,"[X]  Проверить установку ещё раз");
        text(1000,593,1,ERR,"[B]  Выйти");
    }
    text(70,643,1,SUB,"GitHub   /   Goatman13  /  xefu  /  Configs");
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
        else{failed=false;strcpy(message,"Этот режим уже выбран");}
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
        if(!first)paint();
        first=0;
        xsdk_gpu_resolve(address,w,h,BG);
        xsdk_present_end();
    }
    if(busy)pthread_join(worker,NULL);
    unmount_compat();xsdk_text_close();xsdk_present_close();xsdk_gpu_close();
    return 0;
}
