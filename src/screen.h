#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef void (*DrawText)(int x,int y,int scale,uint32_t color,const char *s);
typedef struct {
    int width,height;
    const char *active,*choice,*hint,*status,*detail;
    int index,count;
    bool busy,failed,confirm,automatic,valid;
} Screen;
void draw_screen(const Screen *v,DrawText fn);
