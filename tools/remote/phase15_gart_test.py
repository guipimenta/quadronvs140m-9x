#!/usr/bin/env python3
"""Exercise real nvshim placement, slab, heap and free code on a Linux host."""
from pathlib import Path
import subprocess
import sys
import tempfile

pre = r"""
#define NVSHIM_STANDALONE
#include "nvshim.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NVLOG2(msg,x,y) ((void)(x),(void)(y))
#define NVLOG3(msg,x,y,z) ((void)(x),(void)(y),(void)(z))
typedef uint32_t DWORD;
typedef struct { uint32_t ok, build, vmoff, lin, total_pages, used_pages; } nv_gart_alloc_t;
enum { CAP=255<<20, PG=4096, VRAM=1500*65536, BASE=0x02000000 };
static uint8_t memory[CAP];
static uint32_t shim_gart_cap(void) { return CAP; }
static uint32_t g_rblock;
#define shim_class_ending_at(a) 1
#define shim_class_starting_at(a) 1
#define shim_kind_class(k) 1
#define shim_kind_wants_hi(k) 0
#define heap_init() abort()
#define nvshim_open() 1
#define shim_ioctl(op,p,n,ga,size,ret) get_slab(*(p),ga,ret)
"""
mocks = r"""
static int get_slab(uint32_t pages, nv_gart_alloc_t *ga, DWORD *ret)
{
    assert(pages <= (CAP-g_gart_total)/PG);
    ga->ok=1; ga->build=3126; *ret=sizeof(*ga);
    ga->lin=(uintptr_t)&memory[g_gart_total];
    ga->vmoff=NVSHIM_VM_GART+g_gart_total;
    return 1;
}
enum { BC_NEW_TCACHE, BC_NEW_GART, BC_NEW_TILED, BC_NEW_VRAM };
static unsigned g_bc_n[4], g_bc_cyc[4], g_st_kc[5], g_seq_sub, g_kick_src;
static int g_zombies, g_nzombies, g_ntcache;
static struct nouveau_pushbuf *g_cur_push;
static void shim_wait_seq(uint32_t seq) {
    (void)seq; assert(g_nzombies==1); g_nzombies=0;
    heap_free(&g_vheap, BASE, 65536);
}
#define shim_tsc() 0u
#define shim_fence_poll() abort()
#define tcache_take(a,b) NULL
#define tcache_flush() abort()
#define heap_stats(a,b) (*(a)=0,*(b)=0)
#define push_kref_bufctx(p) abort()
#define nouveau_pushbuf_kick(p) abort()
#define shim_bo_register(b) ((void)0)
static unsigned kind_calls;
static void shim_set_kind(int gart, uint32_t vm, uint32_t size, uint32_t kind) {
    if (kind) {
        unsigned mask = gart ? PG-1 : 65535;
        assert(!((vm|size)&mask));
    }
    ++kind_calls;
}
"""
test = r"""
enum { N=5960, FLAGS=NOUVEAU_BO_VRAM|NOUVEAU_BO_NOSNOOP };
static union nouveau_bo_config color={.nv50={0x70,0x10}};
static struct shim_bo *place(uint32_t requested) {
    struct nouveau_bo *bo=NULL;
    unsigned n=kind_calls;
    if(nouveau_bo_new(NULL,FLAGS,PG,requested,&color,&bo)) {
        assert(!bo && kind_calls==n); return NULL;
    }
    struct shim_bo *b=(struct shim_bo*)bo;
    uint32_t padded=(requested+PG-1)&~(PG-1);
    uint32_t expected=(PACK && b->gart) ? padded : 65536;
    assert(b->asize==expected && bo->size==expected && kind_calls==n+1);
    assert(b->kind==0x70 && b->base.config.nv50.tile_mode==0x10);
    if(b->gart) {
        int i;
        assert(b->gart==memory+(b->vm-NVSHIM_VM_GART));
        for(i=0;i<g_ngslab;i++)
            if(b->vm>=g_gslab[i].vm && b->vm+b->asize<=g_gslab[i].vm+g_gslab[i].size-PG) break;
        assert(i<g_ngslab);
    }
    return b;
}
int main(void) {
#if PACK
    for(unsigned sz=1;sz<=65536;sz++) {
        uint32_t got=shim_small_gart_color(FLAGS,PG,sz,&color);
        assert(got==(sz<=0xf000 ? (sz+4095u)&~4095u : 0));
    }
    union nouveau_bo_config depth={.nv50={0x28,0x10}};
    assert(!shim_small_gart_color(FLAGS,PG,1,&depth));
    assert(!shim_small_gart_color(FLAGS,PG,0,&color));
    assert(!shim_small_gart_color(FLAGS,PG,0x100000001ull,&color));
    assert(!shim_small_gart_color(FLAGS,PG,1,NULL));
    assert(!shim_small_gart_color(FLAGS,PG*2,1,&color));
    assert(!shim_small_gart_color(FLAGS|NOUVEAU_BO_CONTIG,PG,1,&color));
    assert(!shim_small_gart_color(NOUVEAU_BO_GART,PG,1,&color));
#endif
    g_vheap.nfree=0;
    heap_add_region(&g_vheap,BASE,VRAM);
    struct shim_bo *live[N]={0};
    uint32_t sizes[]={2048,7680,16384,32768};
    uint8_t *staging;
    uint32_t stream=gart_alloc(3<<20,256,&staging);
    assert(stream); memset(staging,0xac,3<<20);
    unsigned n;
    for(n=0;n<N;n++) {
        struct shim_bo *b=place(sizes[n%4]);
        if(!b) break;
        live[n]=b;
        if(b->gart) {
            for(unsigned i=0;i<b->asize;i+=PG) {
                assert(!b->gart[i]); b->gart[i]=1;
            }
        }
    }
    assert(g_vheap.used==VRAM && g_gart_total<=CAP);
    printf("%s: %u/%u colors, %u MiB reserved in %d slabs\n",
        PACK?"candidate":"control",n,N,g_gart_total>>20,g_ngslab);
    if(!PACK) assert(n>=4460 && n<N);
    else {
        assert(n==N);
        for(int round=0;round<24;round++) {
            for(unsigned i=round%3;i<n;i+=3) shim_bo_free_storage(live[i]);
            for(unsigned i=round%3;i<n;i+=3) {
                live[i]=place(sizes[(i+round)%4]);
                assert(live[i]);
            }
            static unsigned owners[CAP/PG];
            memset(owners,0,sizeof(owners));
            for(unsigned i=0;i<n;i++) if(live[i]->gart)
                for(unsigned p=0;p<live[i]->asize;p+=PG)
                    assert(!owners[(live[i]->vm-NVSHIM_VM_GART+p)/PG]++);
        }
        printf("24 replacement rounds, peak reserved %u MiB\n",g_gart_total>>20);
    }
    for(unsigned i=0;i<n;i++) shim_bo_free_storage(live[i]);
    for(unsigned i=0;i<(3<<20);i++) assert(staging[i]==0xac);
    gart_free(stream,3<<20);
    assert(!g_gheap.used && !g_vheap.used && g_gheap.nfree==g_ngslab);
    assert(g_vheap.nfree==1 && g_gart_frees==g_gart_allocs);
    /* Exhaust both heaps. A zombie wait releases a VRAM block for retry. */
    g_vheap.nfree=g_gheap.nfree=0; g_gart_total=CAP;
    g_vheap.used=65536; g_nzombies=1;
    struct shim_bo *retry=place(7000);
    assert(retry && retry->phys==BASE && !retry->gart && retry->asize==65536);
    assert(!place(7000));
    shim_bo_free_storage(retry);
    return 0;
}
"""


def run(drv, packed):
    src = (drv / "nvshim.c").read_text()
    def section(start, stop):
        a = src.index(start)
        return src[a:src.index(stop, a)]
    code = "\n".join([
        pre, section("#define NVSHIM_VM_BASE", "\n"),
        section("#define NVSHIM_VM_GART ", "\n#define NVSHIM_GART_MAX "),
        section("#define NVSHIM_HEAP_BASE", "\n"),
        section("#define HEAP_MAXFREE", "/* 3109: nouveau's nv50 storage-kind"),
        section("static uint32_t heap_alloc_in(", "#ifndef NVSHIM_STANDALONE"),
        section("struct shim_push_hdr {", "\n"), mocks,
        section("static uint8_t *gart_ptr(uint32_t vm)    /* CPU", "/* 3115: the storage kind"),
        section("struct shim_push;\nstruct shim_bo {", "#define SHIM_MAXBO"),
        section("/* ========================= buffer objects", "/* 3095: kick the pushbuf"),
        section("static void shim_bo_free_storage(struct shim_bo *old)\n{", "static void tcache_drop("),
        test])
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "check"
        subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-no-pie",
                        "-I", drv, f"-DPACK={int(packed)}", "-x", "c", "-", "-o", exe],
                       input=code, text=True, check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    run(Path(sys.argv[1]), False)
    run(Path(sys.argv[2]), True)
