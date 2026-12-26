/* Same read-only VxD queries as step1/pll.h, phase11_blits.h and t61util.c.
 * No querying inside a timed interval. */
static HANDLE probe_open(void) {
    return CreateFileA("\\\\.\\nvmini.vxd", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
}
static DWORD probe_reg(HANDLE v, DWORD addr) {
    DWORD in[2]={addr,1}, value=0, got=0;
    if (!DeviceIoControl(v,0x5001,in,sizeof(in),&value,sizeof(value),&got,NULL))
        return 0;
    return value;
}
static void probe_point(FILE *out, const char *where, int scene) {
    DWORD b[64]={0}, got=0;
    HANDLE v = probe_open();
    DEVMODEA dm = {0};
    char path[MAX_PATH] = {0};
    dm.dmSize=sizeof(dm);
    EnumDisplaySettingsA(NULL,ENUM_CURRENT_SETTINGS,&dm);
    GetModuleFileNameA(GetModuleHandleA("d3d8.dll"),path,MAX_PATH);
    int ok=DeviceIoControl(v,0x500C,NULL,0,b,sizeof(b),&got,NULL) && got==sizeof(b);
    DWORD core=probe_reg(v,0x400c), mem=probe_reg(v,0x402c);
    if (v!=INVALID_HANDLE_VALUE) CloseHandle(v);
    fprintf(out,"check %s %d %lux%lux%lu core=%08lx mem=%08lx wram=%d count=%lu fast=%lu px=%lu last=%lu %s\n",
        where,scene,dm.dmPelsWidth,dm.dmPelsHeight,dm.dmBitsPerPel,core,mem,ok,b[40],b[41],b[42],b[46],path);
    fflush(out);
}
#ifndef GRID_ONLY
static int save_output(const char *name, DWORD w,DWORD h) {
    struct head {DWORD cb,flags,version,width,height,bpp,pitch,surface,stride,onflip; BYTE *base;} *p=NULL;
    HDC dc = GetDC(NULL);
    int ok=ExtEscape(dc,0x110B,0,NULL,sizeof(p),(LPSTR)&p)>0;
    ReleaseDC(NULL,dc);
    if (!ok || !p || IsBadReadPtr(p,sizeof(*p)) ||
        p->width!=w || p->height!=h || p->bpp!=16 || p->pitch<w*2 ||
        p->pitch>16384 || w>1024) return 0;
    HANDLE v=probe_open();
    if(v==INVALID_HANDLE_VALUE)return 0;
    DWORD pitch=p->pitch;
    BYTE *buf=malloc(w*h*2);
    if(!buf) { CloseHandle(v); return 0; }
    Sleep(160);
    for(DWORD y=0;y<h && ok;y++){
        DWORD arg[2]={y*pitch,w/2}, got=0;
        ok=DeviceIoControl(v,0x501A,arg,sizeof(arg),buf+y*w*2,w*2,&got,NULL);
    }
    CloseHandle(v);
    FILE *f=ok ? fopen(name,"wb") : NULL;
    ok=f && fwrite(buf,2,w*h,f)==w*h;
    if(f) fclose(f);
    free(buf);
    return ok;
}
#endif
