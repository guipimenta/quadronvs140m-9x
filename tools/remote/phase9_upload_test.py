"""Exercise the patched NV50 upload helper against the independent stream ranges."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(source):
    text = source.read_text()
    start = text.index("static unsigned\nnv50_upload_interleaved(")
    helper = text[start:text.index("\n}", start) + 2]
    src = r'''
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#define MIN2(a,b) ((a)<(b)?(a):(b))
#define MAX2(a,b) ((a)>(b)?(a):(b))
struct nv50_vertex_stateobj {
    unsigned instance_bufs, strides[16], vb_access_size[16];
};
struct nv50_context {
    struct nv50_vertex_stateobj *vertex;
    unsigned vbo_user, vbo_constant, vb_elt_first, vb_elt_limit, num_vtxbufs;
    struct { struct { void *user; } buffer; unsigned is_user_buffer; } vtxbuf[16];
    int base;
};
struct nouveau_bo { unsigned stub; };
static struct nouveau_bo object;
static unsigned copies, refs, fail, size_written;
static unsigned char dst[16384];
static uint64_t nouveau_scratch_data(int *ctx, const void *ptr,
                                     unsigned base, unsigned n, struct nouveau_bo **bo)
{
    if (fail) return 0;
    assert(base+n <= sizeof(dst));
    memcpy(dst+base, (const char *)ptr+base, n);
    *bo = &object;
    size_written = n;
    ++copies;
    return 0x23000000;
}
#define BCTX_REFN_bo(ctx,bin,flags,b) do { assert((b) == &object); ++refs; } while (0)
''' + helper + r'''
int main(void)
{
    uint64_t addr[16];
    uint32_t limit[16];
    struct nv50_vertex_stateobj v = {0};
    struct nv50_context c = {.vertex=&v};
    uint32_t data[4096];
    srand(3132);
    for (int i=0;i<4096;i++) data[i]=rand();
    for (int i=0;i<50000;++i) {
        unsigned n = 2 + rand()%6, stride = n*16 + (rand()%6)*4;
        /* Also exercise a constant attribute next to the shared arrays. */
        c.num_vtxbufs=n+1;
        const unsigned arrays=(1u<<n)-1;
        c.vbo_constant=(i & 1) ? 1u<<n : 0;
        c.vbo_user=arrays|c.vbo_constant;
        addr[n]=UINT64_MAX;
        limit[n]=UINT32_MAX;
        c.vb_elt_first=rand()%12;
        c.vb_elt_limit=1+rand()%100;
        unsigned start=c.vb_elt_first*stride;
        unsigned max_end=0, rotate=rand()%n;
        for (unsigned b=0;b<n;b++) {
            unsigned offset = (b+rotate)%n*16;
            v.strides[b]=stride;
            v.vb_access_size[b]=4*(1+rand()%4);
            c.vtxbuf[b].buffer.user=(char *)data+offset;
            c.vtxbuf[b].is_user_buffer=1;
            max_end=MAX2(max_end,offset+v.vb_access_size[b]);
        }
        copies=refs=0;
        assert(nv50_upload_interleaved(&c,addr,(i & 1)?limit:NULL)==arrays);
        assert(addr[n]==UINT64_MAX && limit[n]==UINT32_MAX);
        assert(copies==1 && refs==1 && size_written==c.vb_elt_limit*stride+max_end);
        for (unsigned b=0;b<n;b++) {
            unsigned size=c.vb_elt_limit*stride+v.vb_access_size[b];
            if (i & 1) assert(limit[b]==start+size-1);
            assert(!memcmp(dst+(addr[b]-0x23000000+start),
                           (char *)c.vtxbuf[b].buffer.user+start,size));
        }
        switch (i%16) {
        case 0: c.vb_elt_limit=UINT32_MAX; break;
        case 1: c.vb_elt_limit=0; break;
        case 2: v.instance_bufs=2; break;
        case 3: c.vbo_user=1; break;
        case 4: c.vtxbuf[0].is_user_buffer=0; break;
        case 5: v.strides[0]+=4; break;
        case 6: c.vtxbuf[0].buffer.user=data+1024; break;
        case 7: c.vb_elt_first=UINT32_MAX; break;
        case 8: c.vtxbuf[1].buffer.user=(void *)(UINTPTR_MAX-3); break;
        case 9: fail=1; break;
        case 10: v.vb_access_size[1]=0; break;
        case 11: v.vb_access_size[0]=stride+1; break;
        case 12: c.vtxbuf[0].buffer.user=NULL; break;
        case 13: c.vtxbuf[0].buffer.user=(char *)data+1; break;
        case 14: c.num_vtxbufs=n-1; break;
        case 15: c.vbo_user=0; break;
        }
        assert(nv50_upload_interleaved(&c,addr,limit)==0);
        assert(copies==1 && refs==1);
        fail=0;
        v.instance_bufs=0;
    }
    puts("PASS 50000 shared layouts and 50000 fallback cases");
}
'''
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp)/"test"
        subprocess.run(["cc", "-O2", "-Wall", "-Werror", "-fsanitize=address,undefined",
                        "-o", str(binary), "-xc", "-"], input=src, text=True, check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
