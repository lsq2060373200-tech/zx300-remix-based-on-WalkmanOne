/* SPDX-License-Identifier: MIT. Artwork memory/pressure health only.
 * The former audio analyzer service is intentionally not part of Remix. */
#ifndef ZX_ART_HEALTH_H
#define ZX_ART_HEALTH_H
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rust-lite/policy.h"

static bool art_screen_off(void){
    FILE *fp=fopen("/sys/class/leds/lcd-backlight/brightness","r");
    if(!fp)return false;
    int light=-1;
    int n=fscanf(fp,"%d",&light);
    fclose(fp);
    return n==1&&light==0;
}
/* Older kernels lack MemAvailable. Exclude shared pages from file cache. */
static long art_available(FILE *fp){
    char line[144];long avail=-1,free_k=-1,file=0,shared=0,inactive=-1,dirty=0,writeback=0;
    while(fgets(line,sizeof(line),fp)){
        if(sscanf(line,"MemAvailable: %ld",&avail)==1)break;
        if(sscanf(line,"MemFree: %ld",&free_k)==1)continue;
        if(sscanf(line,"Cached: %ld",&file)==1)continue;
        if(sscanf(line,"Inactive(file): %ld",&inactive)==1)continue;
        if(sscanf(line,"Dirty: %ld",&dirty)==1)continue;
        if(sscanf(line,"Writeback: %ld",&writeback)==1)continue;
        (void)sscanf(line,"Shmem: %ld",&shared);
    }
    if(avail>=0||free_k<0)return avail;
    if(inactive>=0&&inactive<file)file=inactive;
    long clean=file-shared-dirty-writeback;
    return free_k+(clean>0?clean*3/4:0);
}
static int art_pressure(int prior,long kb){
    if(kb<0)return prior;
    if(kb<(prior==2?32:22)*1024)return 2;
    return kb<(prior?46:36)*1024;
}
static char *art_health(void){
    static int mode;
    static uint32_t prior;
    long available=-1;
    FILE *fp=fopen("/proc/meminfo","r");
    if(fp){available=art_available(fp);fclose(fp);mode=art_pressure(mode,available);}
    bool dark=art_screen_off();
#if defined(ZX300_RUST_LITE) && defined(ZX_SONY_UI_PID)
    unsigned rss=0;
    if(ZX_SONY_UI_PID>1){
        char path[64],line[96];
        snprintf(path,sizeof(path),"/proc/%d/status",(int)ZX_SONY_UI_PID);
        FILE *s=fopen(path,"r");
        if(s){
            while(fgets(line,sizeof(line),s))if(sscanf(line,"VmRSS: %u",&rss)==1)break;
            fclose(s);
        }
    }
    struct zx_cover_budget b=zx_cover_budget(available,rss,prior);
    prior=b.level;
    char reply[160];
    snprintf(reply,sizeof(reply),"{\"pressure\":%d%s,\"artPressure\":%u,\"flowRadius\":%u,"
             "\"rowPixels\":%u,\"playerPixels\":%u,\"spacingMs\":%u}",
             mode,dark?",\"dark\":true":"",b.level,b.radius,b.row_px,b.player_px,b.spacing_ms);
#else
    char reply[80];
    snprintf(reply,sizeof(reply),"{\"pressure\":%d%s}",mode,dark?",\"dark\":true":"");
#endif
    return strdup(reply);
}
#endif
