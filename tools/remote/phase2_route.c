/* Run in an already loaded, disposable GTA III new game on the T61.
 * Uses the same t61input.vxd backend and link options as t61util.c.
 * No screenshots, log writes or network polling inside the timed window.
 */
#define main t61util_main
#include "t61util.c"
#undef main
#ifdef T61_BLIT_STATS
#include "phase11_blits.h"
#endif

struct event { DWORD ms; BYTE key; int pressed; };
#define HOLD(ms,vk,duration) {ms,vk,1},{(ms)+(duration),vk,0}
static const struct event bridge[] = {
    {100,'W',1}, {500,VK_SHIFT,1}, HOLD(1850,'D',620),
    HOLD(3100,VK_SPACE,180), {5500,VK_SHIFT,0},
    HOLD(5800,'A',460), HOLD(7100,VK_NUMPAD1,720),
    {8500,VK_SHIFT,1}, HOLD(9450,VK_SPACE,220),
    HOLD(11300,'D',530), {13000,VK_SHIFT,0},
    {13800,'W',0}, HOLD(13900,VK_CONTROL,640),
    {14800,'W',1}, {15100,VK_SHIFT,1}, HOLD(16750,VK_SPACE,190),
    {18500,VK_SHIFT,0}, {18800,'W',0}
};

static const struct event street[] = {
    {100,'W',1}, HOLD(450,'D',730),
    {1300,VK_SHIFT,1}, HOLD(2750,VK_SPACE,200),
    HOLD(4700,'D',450), {6800,VK_SHIFT,0},
    HOLD(8350,VK_NUMPAD1,630), HOLD(9400,VK_SPACE,200),
    {10000,VK_SHIFT,1}, HOLD(12100,'A',440),
    {14500,VK_SHIFT,0}, {15150,'W',0},
    HOLD(15300,'F',310), HOLD(17300,'W',1450)
};

static const struct event drive[] = {
    {100,'W',1}, HOLD(1300,'R',120),
    HOLD(3200,'D',330), HOLD(4110,'A',250),
    {6500,'W',0}, HOLD(6600,'S',670),
    {7600,'W',1}, HOLD(7950,'A',650),
    HOLD(9500,'D',350), HOLD(12000,VK_SPACE,360),
    HOLD(13000,'D',710), {15500,'W',0},
    HOLD(15700,'S',950), HOLD(16800,'W',1800)
};

static int send_control(BYTE key,int down)
{
    BYTE bytes[2];
    int n=vk_scan(key,bytes);
    if(!n) return 0;
    if(!down) bytes[n-1]|=0x80;
    return vin_keys(bytes,n);
}

static void until(DWORD base,DWORD ms)
{
#ifdef T61_BLIT_STATS
    poll_blits(base,ms);
#endif
    while(GetTickCount()-base < ms) Sleep(1);
}

int main(int argc,char **argv)
{
    const struct event *events;
    unsigned count,i;
    DWORD start,times[64];
    FILE *log;
    HWND game;
    BYTE held[256]={0};
    hout=GetStdHandle(STD_OUTPUT_HANDLE);
    if(argc!=2)return 2;
    if(!strcmp(argv[1],"bridge")){
        events=bridge;count=sizeof(bridge)/sizeof(*events);
    }else if(!strcmp(argv[1],"street")){
        events=street;count=sizeof(street)/sizeof(*events);
    }else if(!strcmp(argv[1],"drive")){
        events=drive;count=sizeof(drive)/sizeof(*events);
    }else return 2;
    game=FindWindowA(NULL,"GTA3");
    if(!game || !IsWindowVisible(game) || IsIconic(game) || count>64 || !vin_open())return 3;
    if(GetForegroundWindow()!=game) SetForegroundWindow(game);
    Sleep(400);
    if(GetForegroundWindow()!=game)return 4;
#ifdef T61_BLIT_STATS
    if(!open_blits())return 8;
    log=fopen("p11route.txt","wb");
#else
    log=fopen("p2route.txt","wb");
#endif
    if(!log)return 6;
    timeBeginPeriod(1);
    start=GetTickCount();
    for(i=0;i<count;i++){
        until(start,events[i].ms);
        times[i]=GetTickCount()-start;
        if((events[i].pressed && GetForegroundWindow()!=game) ||
           !send_control(events[i].key,events[i].pressed)){
            unsigned k;
            for(k=0;k<256;k++) if(held[k])send_control(k,0);
            timeEndPeriod(1);fclose(log);return 7;
        }
        held[events[i].key]=events[i].pressed;
    }
    until(start,19000);
    timeEndPeriod(1);
    fprintf(log,"E 0 tick0 %lu\n",start);
    for(i=0;i<count;i++)
        fprintf(log,"E %lu %s %u target %lu\n",times[i],events[i].pressed?"down":"up",
                events[i].key,events[i].ms);
    fprintf(log,"E %lu end\n",GetTickCount()-start);
    fclose(log);
#ifdef T61_BLIT_STATS
    if(!save_blits())return 9;
#endif
    Sleep(5500);
    return 0;
}
