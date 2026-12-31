/* Title-safe area based on the actual drawable surface returned by xsdk.
 * The kernel can choose a 4:3 480-line surface even when the panel is HD. */
#include "screen.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum {
    FG=0xfff1f5f8u, SUB=0xffaec2cfu, OK=0xff58ecbau,
    GOLD=0xffffce76u, ERR=0xffff978au, CYAN=0xff74c9ffu
};
typedef struct { int x,y,w,h,body; DrawText draw; } Canvas;
static int minimum(int a,int b){return a<b?a:b;}
static int maximum(int a,int b){return a>b?a:b;}
static int cells(const char *p){
    int n=0;
    for(;*p;p++)if(((unsigned char)*p&0xc0)!=0x80)n++;
    return n;
}
static void row(const Canvas *c,int y,int lines,int emph,uint32_t color,const char *s){
    int n=cells(s);
    if(!n)return;
    const int v=c->h*lines/1800;
    int scale=minimum(minimum(v/20,c->w/(10*n)),emph?c->body*2:c->body);
    if(scale<1)return;
    c->draw(c->x,c->y+c->h*y/1800+(v-20*scale)/2,scale,color,s);
}
static void pair(const Canvas *c,int y,int lines,uint32_t a,const char *left,uint32_t b,const char *right){
    const int n=cells(right);
    int scale=minimum(c->body,c->w/(10*(cells(left)+n+2)));
    if(scale<1){row(c,y,lines,0,a,left);return;}
    int baseline=c->y+c->h*y/1800+(c->h*lines/1800-20*scale)/2;
    c->draw(c->x,baseline,scale,a,left);
    c->draw(c->x+c->w-n*scale*10,baseline,scale,b,right);
}
/* All UI text uses single-cell glyphs. Break at spaces without splitting UTF-8. */
static void paragraph(const Canvas *c,int y,int lines,uint32_t color,const char *p){
    const int cap=c->w/(10*c->body);
    for(int i=0;i<lines&&*p;i++){
        while(*p==' ')p++;
        const char *start=p,*br=NULL;
        int n=0;
        while(*p && n<cap){
            if(*p==' ')br=p;
            do{p++;}while(((unsigned char)*p&0xc0)==0x80);
            n++;
        }
        if(*p && *p!=' ' && br)p=br;
        char s[400];
        size_t len=(size_t)(p-start);
        if(len>=sizeof s)return;
        memcpy(s,start,len);s[len]=0;
        row(c,y+100*i,100,0,color,s);
    }
}
void draw_screen(const Screen *v,DrawText fn){
    int mx=minimum(v->width/10,maximum(0,(v->width-470)/2));
    int my=minimum(v->height/10,maximum(0,(v->height-360)/2));
    Canvas c={mx,my,v->width-2*mx,v->height-2*my,1,fn};
    c.body=maximum(1,minimum(3,minimum(c.w/480,c.h/360)));
    char s[128],counter[48];
    row(&c,0,205,1,OK,"XeFu Manager");
    snprintf(s,sizeof s,"%dx%d",v->width,v->height);
    int label=cells(s)*10*c.body;
    if(c.w>=label+260*c.body)
        fn(c.x+c.w-label,c.y+(c.h*205/1800-20*c.body)/2,c.body,SUB,s);

    snprintf(s,sizeof s,"Active   %s",v->active);
    row(&c,230,110,0,FG,s);
    pair(&c,350,110,CYAN,"GitHub   /   Configs",v->automatic?OK:SUB,
         v->automatic?"On startup":"Manual");
    snprintf(counter,sizeof counter,"%02d / %02d",v->index+1,v->count);
    pair(&c,530,100,SUB,"SELECT CORE   <  >",SUB,counter);
    row(&c,645,210,1,FG,v->choice);
    paragraph(&c,875,2,SUB,v->hint);
    row(&c,1080,110,0,GOLD,"Some saves may not work with a different core.");
    row(&c,1240,110,0,v->failed?ERR:v->confirm?GOLD:v->busy?CYAN:OK,v->status);
    paragraph(&c,1355,2,v->failed?ERR:FG,v->detail);

    if(v->busy){
        row(&c,1650,110,0,GOLD,"Keep the console on until this finishes.");
    }else if(v->confirm){
        pair(&c,1650,110,OK,"[A] Confirm",ERR,"[B] Cancel");
    }else if(!v->valid){
        pair(&c,1650,110,CYAN,"[X] Check again",ERR,"[B] Exit");
    }else{
        pair(&c,1590,100,OK,"[A] Apply",CYAN,"[X] Update profiles");
        pair(&c,1700,100,GOLD,"[Y] Toggle auto-check",ERR,"[B] Exit");
    }
}
