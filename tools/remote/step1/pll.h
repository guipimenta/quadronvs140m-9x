/* Only the addresses in phase10_clock.c. One snapshot every 2 seconds.
 * Store QPC bounds and raw values, with file IO deferred until the route ends. */
static const DWORD pll_offsets[] = {
    0x101000,0xe81c,0xc040,0x4008,0x400c,0x4020,0x4024,0x4028,0x402c
};
#define NPLL (sizeof(pll_offsets) / sizeof(pll_offsets[0]))
static struct clock_sample {
    DWORD elapsed, regs[NPLL];
    LARGE_INTEGER begin, end;
} clocks[10];
static unsigned nclk;
static BOOL sample_pll(HANDLE dev,DWORD base,DWORD target)
{
    if (target < 200 || (target-200)%2000 != 0) return TRUE;
    if (nclk >= 10) return FALSE;
    struct clock_sample *s = &clocks[nclk++];
    s->elapsed = GetTickCount()-base;
    if (!QueryPerformanceCounter(&s->begin)) return FALSE;
    for (unsigned i=0;i<NPLL;i++) {
        DWORD in[2]={pll_offsets[i],1}, got=0;
        if (!DeviceIoControl(dev,0x5001,in,sizeof(in),s->regs+i,sizeof(DWORD),&got,NULL)
            || (got && got!=sizeof(DWORD)) || !s->regs[i]) return FALSE;
    }
    return QueryPerformanceCounter(&s->end);
}
static BOOL save_pll(void)
{
    if(nclk!=10) return FALSE;
    FILE *out=fopen("s1pll.csv","wb");
    if (!out) return FALSE;
    fprintf(out,"elapsed,qpc0,qpc1");
    for(unsigned i=0;i<NPLL;i++) fprintf(out,",%08lX",pll_offsets[i]);
    for(unsigned k=0;k<nclk;k++){
        struct clock_sample *r=&clocks[k];
        fprintf(out,"\n%lu,%lld,%lld",r->elapsed,r->begin.QuadPart,r->end.QuadPart);
        for(unsigned i=0;i<NPLL;i++) fprintf(out,",%08lX",r->regs[i]);
    }
    fputc('\n',out);
    return fclose(out)==0;
}
