"""Compile the scene metadata lookup with a mock DirectDraw surface table."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from phase10_sampler_test import extract


def test(tree):
    src = extract((tree/'surfindex.c').read_text(), 'static BOOL scene_surface(',
                  'NUKED_LOCAL surfaceex_t *surfex_get(')
    code = r'''
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
typedef unsigned DWORD;
typedef int BOOL;
enum { FALSE, TRUE };
typedef struct { DWORD uid, color; void *data; } FBHDA_DD_surface_t;
typedef struct { void *dd_fifo; DWORD dd_fifo_length; volatile DWORD dd_fifo_top; } FBHDA_t;
typedef struct { void *flatptr; DWORD uid; int dirty; } ddsurface_t;
typedef struct { FBHDA_t *hda; } Entry;
typedef struct {
    Entry *entry;
    FBHDA_DD_surface_t surface_info[128];
    DWORD surface_top;
    BOOL surface_active;
} mesa3d_ctx_t;
static int storage[320];
static FBHDA_DD_surface_t surfaces[320];
static unsigned fetches;
static BOOL FBHDA_DD_surface_get(void *flat,FBHDA_DD_surface_t *out) {
    FBHDA_DD_surface_t *s=surfaces+((int *)flat-storage);
    fetches++;
    if (!s->uid) return FALSE;
    *out=*s;
    return TRUE;
}
''' + src + r'''
int main(void) {
    FBHDA_t hda={storage, 16384, 0};
    Entry entry={&hda};
    mesa3d_ctx_t c[2]={0};
    for(unsigned i=0;i<2;i++) c[i].entry=&entry;
    for(unsigned i=0;i<320;i++) surfaces[i]=(FBHDA_DD_surface_t){i+1,235,storage+i};
    unsigned uid=400;
    srand(41);
    for(unsigned i=0;i<200000;i++){
        mesa3d_ctx_t *ctx=&c[rand()%2];
        unsigned n=(rand()%5)?rand()%16:rand()%320;
        FBHDA_DD_surface_t *s=&surfaces[n], out={0};
        if (!(rand()%97)) {
            hda.dd_fifo_top=(hda.dd_fifo_top+1)%hda.dd_fifo_length;
            s->uid=(rand()%9)?uid++:0;
            s->color++;
        }
        if (!(rand()%251)) {
            ctx->surface_active=!ctx->surface_active;
            memset(ctx->surface_info,0,sizeof(ctx->surface_info));
        }
        hda.dd_fifo=rand()%23?storage:NULL;
        ddsurface_t dd={storage+n, (rand()%11)?s->uid:1, rand()%11==0};
        unsigned old=fetches;
        BOOL ok=scene_surface(ctx,&dd,&out);
        if (!ctx->surface_active || !dd.uid || dd.dirty || !hda.dd_fifo)
            assert(fetches==old+1);
        assert(ok==!!s->uid);
        if(ok)assert(out.uid==s->uid && out.data==s->data && out.color==s->color);
    }
    assert(fetches<200000);
    printf("PASS 200000 lookups, %u reused metadata entries\n",200000-fetches);
}
'''
    with TemporaryDirectory() as d:
        f=Path(d)/'lookup.c'
        f.write_text(code)
        b=f.with_suffix('')
        subprocess.run(['cc','-O2','-no-pie','-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all',str(f),'-o',str(b)],check=True)
        subprocess.run([b],check=True)


if __name__ == '__main__':
    test(Path(sys.argv[1]))
