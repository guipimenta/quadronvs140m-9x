"""Compile and exercise the actual XYZRHW staging helper from the patched tree.

Usage: python3 phase2_stage_test.py /path/to/phase2/tl
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("tree", type=Path)
tree = parser.parse_args().tree
s = (tree / "mesa3d_draw.c").read_text()
h = (tree / "mesa3d.h").read_text()
macro=s[s.rindex('#define SV_UNPROJECT('):s.index('#define SV_UNPROJECT_NTP')]
body=s[s.index('static BOOL MesaTLStage('):s.index('/* TRUE: the client arrays')]
struct=h[h.index('struct mesa_tl_position\n'):h.index('typedef struct mesa3d_ctx\n')]
source = '''
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define FALSE 0
#define TRUE 1
typedef uint32_t DWORD;
typedef int BOOL;
typedef unsigned char BYTE;
typedef uint16_t WORD;
typedef float GLfloat;
enum { MESA_VDT_NONE, MESA_VDT_FLOAT4 };
'''+struct+'''
typedef struct {struct mesa_tl_position *tl_position; DWORD tl_capacity, tl_draw;
 struct {float vpnorm[4], zscale;} matrix;
 struct {struct {struct {int xyzw,normal;} type;} vertex;} state;
} mesa3d_ctx_t;
typedef struct { const BYTE *xyzw; DWORD xyzw_stride;} mesa_fast_arrays_t;
static int fail=0;static size_t old=0;
static int hal3d_realloc(void **mem,size_t n) {
 if(fail)return 0;
 void *p=realloc(*mem,n);if(!p)return 0;memset((char*)p+old,0,n-old);*mem=p;old=n;return 1;
}
'''+macro+body+'''
int main(void){
 mesa3d_ctx_t c={0},*ctx=&c;
 float v[512][6]={{0}};
 DWORD ix[1200]; WORD w[1200];
 c.matrix.vpnorm[2]=0.003125f; c.matrix.vpnorm[3]=1.f/240;
 c.matrix.zscale=.99f;c.state.vertex.type.xyzw=MESA_VDT_FLOAT4;
 srand(3128);
 for(int t=0;t<1000;t++){
    int n=t<200?31:512;
    for(int i=0;i<n;i++){
     v[i][0]=rand()%1200;v[i][1]=rand()%900;v[i][2]=(float)rand()/RAND_MAX;v[i][3]=1+(rand()%8);
    }
    for(int i=0;i<1200;i++)w[i]=ix[i]=rand()%n;
    mesa_fast_arrays_t a={(BYTE*)v,sizeof(v[0])};
    if(t==100)c.tl_draw=UINT32_MAX;
    if(t==200){fail=1;assert(!MesaTLStage(ctx,&a,5,1100,w,2,n));fail=0;}
    assert(MesaTLStage(ctx,&a,5,1100,t%2?(void*)w:(void*)ix,t%2?2:4,n));
    for(int i=5;i<1105;i++){
      DWORD k=w[i]; GLfloat ref[4];
      SV_UNPROJECT(ref,v[k][0],v[k][1],v[k][2],v[k][3]);
      assert(!memcmp(ref,a.xyzw+k*a.xyzw_stride,sizeof(ref)));
    }
    a=(mesa_fast_arrays_t){(BYTE*)v,sizeof(v[0])};
    assert(MesaTLStage(ctx,&a,1,n-1,NULL,0,n));
    assert(!MesaTLStage(ctx,&a,2,n,NULL,0,n));
    ix[100]=65536;assert(!MesaTLStage(ctx,&a,0,1100,ix,4,70000));
 }
 free(c.tl_position);puts("PASS 1100000 indexed references, growth failure, wrap, bounds");
}
'''
with tempfile.TemporaryDirectory() as scratch:
    exe = Path(scratch, "stage_test")
    subprocess.run(["cc", "-O2", "-Wall", "-Werror", "-fsanitize=address,undefined",
                    "-x", "c", "-", "-o", exe], input=source, text=True, check=True)
    subprocess.run([exe], check=True)
