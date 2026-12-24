/* Count completed display transfers on the installed NV driver. No register
 * writes. Read at 4 Hz plus the 200, 15300 and 18800 ms route boundaries.
 * This estimates displayed frame throughput only when each transfer is one
 * full frame. It cannot measure panel refresh or individual frame latency. */
static HANDLE display_vxd;
static struct display_sample {
    DWORD target, elapsed, count, fast, pixels, cycles, last;
    LARGE_INTEGER before, after;
} samples[80];
static unsigned num_samples, missed;
static LARGE_INTEGER display_freq;

static BOOL open_blits(void)
{
    if (!QueryPerformanceFrequency(&display_freq) || display_freq.QuadPart <= 0)
        return FALSE;
    display_vxd = CreateFileA("\\\\.\\nvmini.vxd",0,0,NULL,OPEN_EXISTING,0,NULL);
    return display_vxd != INVALID_HANDLE_VALUE;
}

static void poll_blits(DWORD base, DWORD stop)
{
    static DWORD target = 200;
    while(target <= stop && target <= 18800) {
        DWORD out[64], ret=0;
        struct display_sample *s;
        if (num_samples >= sizeof(samples)/sizeof(samples[0])) {
            missed = 1;
            return;
        }
        while(GetTickCount()-base < target) Sleep(1);
        s = &samples[num_samples++];
        s->target = target;
        s->elapsed = GetTickCount()-base;
        if (!QueryPerformanceCounter(&s->before) ||
            !DeviceIoControl(display_vxd,0x500C,NULL,0,out,sizeof(out),&ret,NULL) ||
            ret != sizeof(out) || !QueryPerformanceCounter(&s->after)) {
            missed = 1;
        } else {
            s->count = out[40]; s->fast = out[41];
            s->pixels = out[42]; s->cycles = out[44]; s->last = out[46];
        }
        if (target == 15200 || target == 18700) target += 100;
        else if (target == 15300) target += 150;
        else target += 250;
    }
}

static BOOL save_blits(void)
{
    unsigned i;
    FILE *f;
    CloseHandle(display_vxd);
    if (missed || !num_samples || samples[num_samples-1].target != 18800) return FALSE;
    f = fopen("p11blit.csv","wb");
    if (!f) return FALSE;
    fprintf(f,"target,elapsed,qpc0,qpc1,frequency,count,fast,pixels,cycles,last\n");
    for(i=0; i<num_samples; i++) {
        struct display_sample *s=&samples[i];
        fprintf(f,"%lu,%lu,%lld,%lld,%lld,%lu,%lu,%lu,%lu,%lu\n",s->target,
                s->elapsed,s->before.QuadPart,s->after.QuadPart,display_freq.QuadPart,
                s->count,s->fast,s->pixels,s->cycles,s->last);
    }
    return fclose(f)==0;
}
