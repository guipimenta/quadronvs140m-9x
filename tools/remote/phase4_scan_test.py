"""Compare the original and optimized NV50 range walks outside the GPU."""
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SHIM = ROOT/"driver/vmdisp9x-nv/nvshim.c"
PATCH = ROOT/"driver/mesa9x-bin/nv50-submit.patch"


def walker(source, name):
    a = source.index("static void shim_kick_scan(", source.index("static void shim_va_draw("))
    b = source.index("static void shim_refresh_queries(", a)
    return source[a:b].replace("shim_kick_scan(", name + "(")


def main():
    old = SHIM.read_text()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        copy = tmp/"nvshim.c"
        copy.write_text(old)
        subprocess.run(["patch", "-p3", "--fuzz=0", "-i", PATCH], cwd=tmp, check=True)
        candidate = copy.read_text()
        assert candidate.replace(walker(candidate, "shim_kick_scan"),
                                 walker(old, "shim_kick_scan")) == old
        state = old[old.index("static struct shim_scan {"):old.index("static void range_mark(")]
        draw = old[old.index("static void shim_va_draw("):]
        draw = draw[:draw.index("static void shim_kick_scan(")]
        source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint32_t g_kgen, g_3d_bound, g_st_m2mf_split;
static int shim_scanreset(void) { return 0; }
struct range { uint32_t vm, len, whole, kind, verify; };
static struct range baseline[65536];
static unsigned nr, expected;
static int compare;
static void range_add(uint32_t vm, uint32_t n, int whole, int kind, int verify) {
    struct range r = {vm, n, whole, kind, verify};
    assert(nr < 65536);
    if (compare) {
        assert(nr < expected && !memcmp(&r, baseline + nr, sizeof(r)));
    } else baseline[nr] = r;
    ++nr;
}
""" + state + draw + walker(old, "before") + walker(candidate, "after") + r"""
static unsigned batches, calls;
static void check(uint32_t *words, unsigned n) {
    for (int verify=0; verify<2; ++verify) {
        struct shim_scan start=g_scan, start0=g_scan0;
        uint32_t gen=g_kgen, bound=g_3d_bound, split=g_st_m2mf_split;
        compare=0; nr=0;
        before(words,n,verify);
        expected=nr;
        struct shim_scan end=g_scan, end0=g_scan0;
        uint32_t g=g_kgen, b=g_3d_bound, s=g_st_m2mf_split;
        g_scan=start; g_scan0=start0;
        g_kgen=gen; g_3d_bound=bound; g_st_m2mf_split=split;
        compare=1; nr=0;
        after(words,n,verify);
        assert(nr==expected && g==g_kgen && b==g_3d_bound && s==g_st_m2mf_split);
        assert(!memcmp(&g_scan,&end,sizeof(end)) && !memcmp(&g_scan0,&end0,sizeof(end0)));
        calls+=nr;
    }
    ++batches;
}
static uint32_t rnd(void) {
    static uint32_t v=3128;
    v ^= v<<13; v ^= v>>17; v ^= v<<5;
    return v;
}
#define HEADER(t,s,m,n) (((uint32_t)(t)<<29)|((s)<<13)|(m)|((uint32_t)(n)<<18))
int main(void) {
    uint32_t w[2048];
    uint32_t begin[]={HEADER(0,3,0,1),1, HEADER(0,3,0x900,3),0x20000020,0,0x800000,
                      HEADER(2,3,0x15f0,3),1,2,3};
    uint32_t end[]={HEADER(0,3,0x15e0,1),0};
    check(begin,sizeof(begin)/4);
    check(end,2);
    assert(nr==1 && baseline[0].whole==1);
    for(unsigned m=0;m<0x2000;m+=4)
        for(unsigned t=0;t<=2;t+=2)
            for(unsigned n=0;n<=5;n++) {
                w[0]=HEADER(t,3,m,n);
                for(unsigned i=1;i<=n;i++) w[i]=rnd();
                check(w,n+1);
            }
    for(unsigned j=0;j<20000;j++) {
        unsigned n=(j%13==0)?2047:rnd()%96;
        unsigned sub=(j%4==0)?rnd()%8:3;
        w[0]=HEADER(rnd()&2,sub,rnd()&0x1ffc,n);
        for(unsigned i=1;i<=n;i++) w[i]=rnd();
        check(w,n+1);
        if(n && j%9==0) check(w,n);
    }
    printf("PASS %u batches, both passes, %u range calls\n",batches,calls);
}
"""
        exe = tmp/"scan"
        subprocess.run(["cc", "-x", "c", "-", "-O2", "-Wall", "-Werror",
                        "-fsanitize=address,undefined", "-o", exe],
                       input=source, text=True, check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main()
