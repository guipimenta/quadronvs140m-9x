"""Measure four existing NVSHIM_KICKDW settings on the original 3132 renderer."""
from pathlib import Path
import struct
import sys
from phase4_profile import edit
from phase7_profile import instrument_reads

LIMITS = (8192,4096,16384,32768)
ORDER = (0,0,1,0,2,0,3,1,1,2,1,3,2,2,3,3)
FIELDS = """qpc frequency tick_ms width height frame mode limit draws kicks kick_dw
waits faults refs_cycles kick_cycles flush_cycles read_cycles wait_cycles tsc""".split()
ROW=struct.Struct('<qq17I')

HEADER=r'''
#pragma pack(push, 1)
struct p12_batch {
    long long qpc, frequency;
    unsigned tick_ms, width, height, frame, mode, limit, draws, kicks, kick_dw;
    unsigned waits, faults, refs_cycles, kick_cycles, flush_cycles;
    unsigned read_cycles, wait_cycles, tsc;
};
#pragma pack(pop)
static struct p12_batch batch[16];
static unsigned p12_frame, p12_read, p12_mode, p12_limit;
static const unsigned p12_limits[] = {8192,4096,16384,32768};
#define P12 batch[p12_frame & 15]
void p12_draw(void) { ++P12.draws; }
void p7_begin(unsigned w,unsigned h)
{
    P12.width=w;
    P12.height=h;
    p12_read=(unsigned)shim_tsc();
}
void p7_end(void)
{
    static unsigned k,dw,w,refs,kc,fc,wc;
    static const unsigned order[16]={0,0,1,0,2,0,3,1,1,2,1,3,2,2,3,3};
    LARGE_INTEGER stamp,freq;
    unsigned r=(unsigned)(g_st_kc[0]+g_st_kc[1]);
    P12.tsc=(unsigned)shim_tsc();
    P12.read_cycles=P12.tsc-p12_read;
    QueryPerformanceCounter(&stamp);
    QueryPerformanceFrequency(&freq);
    P12.qpc=stamp.QuadPart;
    P12.frequency=freq.QuadPart;
    P12.tick_ms=GetTickCount();
    P12.mode=p12_mode;
    P12.limit=p12_limits[p12_mode];
    P12.frame=p12_frame;
    P12.kicks=g_st_kicks-k;
    P12.kick_dw=g_st_kick_dw-dw;
    P12.waits=g_st_wait_n-w;
    P12.faults=g_st_traps|g_st_warn|g_gpu_dead;
    P12.refs_cycles=r-refs;
    P12.kick_cycles=(unsigned)g_st_kc[2]-kc;
    P12.flush_cycles=(unsigned)g_st_kc[3]-fc;
    P12.wait_cycles=p12_wait_cycles-wc;
    k=g_st_kicks; dw=g_st_kick_dw; w=g_st_wait_n; refs=r;
    kc=(unsigned)g_st_kc[2]; fc=(unsigned)g_st_kc[3]; wc=p12_wait_cycles;
    if (!(++p12_frame & 15)) {
        HANDLE out=CreateFileA("C:\\REMOTE\\p12draw.bin", GENERIC_WRITE,
                               FILE_SHARE_READ,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        if (out!=INVALID_HANDLE_VALUE) {
            DWORD n;
            SetFilePointer(out,0,NULL,FILE_END);
            WriteFile(out,batch,sizeof(batch),&n,NULL);
            CloseHandle(out);
        }
        memset(batch,0,sizeof(batch));
    }
    p12_mode=(order[p12_frame & 15]+(p12_frame>>4))&3;
    p12_limit=p12_limits[p12_mode];
}
'''


def instrument(tree,drv):
    src=tree/'mesa-25.1.x/src'
    shim=drv/'nvshim.c'
    instrument_reads(src)
    anchor='static void shim_wait_seq(uint32_t seq)'
    edit(shim,anchor,'''static __inline uint64_t shim_tsc(void);
static unsigned p12_wait_cycles;
'''+anchor)
    edit(shim,'g_st_wait_n++;','g_st_wait_n++;\n    unsigned p12_t=(unsigned)shim_tsc();')
    anchor='g_st_wait_ms += GetTickCount() - t0;'
    edit(shim,anchor,'p12_wait_cycles+=(unsigned)shim_tsc()-p12_t;\n    '+anchor)
    anchor='void nvshim_stats(uint32_t *v)\n{'
    edit(shim,anchor,HEADER+anchor)
    # Never resize a partially filled batch. Keep the shared shim header,
    # physical cap, ring windows, flush and fence logic intact.
    anchor='uint32_t *ring;       /* 3123: GART command ring'
    edit(shim,anchor,'uint32_t p12_window_limit;\n    '+anchor)
    anchor='push->end = p->buf + push_limit(p);'
    edit(shim,anchor,'p->p12_window_limit = p12_limit;\n    '+anchor)
    anchor='return (k && k < p->cap) ? k : p->cap;'
    edit(shim,anchor,'''if (k == 8192 && p->p12_window_limit)
        k=p->p12_window_limit;
    '''+anchor)
    anchor='unsigned drawid = drawid_offset;'
    edit(src/'gallium/drivers/nouveau/nv50/nv50_vbo.c',anchor,
         anchor+'\n   extern void p12_draw(void);\n   p12_draw();')


if __name__=='__main__':
    instrument(Path(sys.argv[1]),Path(sys.argv[2]))
