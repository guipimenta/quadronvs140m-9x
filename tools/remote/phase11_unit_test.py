"""Exercise the two actual texture-target branches with independent GL states."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from phase10_sampler_test import extract


def compare(reference, unit):
    source = r"""
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
typedef unsigned BOOL, GLenum;
#define TRUE 1
#define FALSE 0
#define DDSURFACE_CUBE_MASK 7
#define DDSURFACE_CUBE_SIDE_0 1
#define GL_TEXTURE_2D 0
#define GL_TEXTURE_CUBE_MAP 1
typedef struct dd { unsigned level; struct dd *down; } ddsurface_t;
typedef struct { unsigned gltex, mipmaps; } texture;
typedef struct { ddsurface_t *dd; texture *tex; } surface;
typedef struct {
    BOOL plain_2d[8],surface_active;
    struct { struct { unsigned active_dxid; } tmu[8]; } state;
    struct { unsigned name; } address[256];
} context;
typedef struct { unsigned enable[2],bound[2]; } glstate;
static glstate model[2][8], *current;
static unsigned calls[2], impl;
static void enable(unsigned t){current->enable[t]=1; calls[impl]++;}
static void disable(unsigned t){current->enable[t]=0; calls[impl]++;}
static void bind(unsigned t,unsigned id){current->bound[t]=id; calls[impl]++;}
static void gen(unsigned count,unsigned *id){assert(count==1);*id=12;}
#define GL_CHECK(x) do { x; } while(0)
"""
    for i,tree in enumerate((reference,unit)):
        buf = (tree/'mesa3d_buffer.c').read_text().split('NUKED_LOCAL surfaceex_t *MesaBufferTextureLoad(')[1]
        branch = extract(buf, 'BOOL same_target =' if i else 'if(se == NULL)', 'se->tex->mipmaps =')
        for name,fn in [('Enable','enable'), ('Disable','disable'), ('GenTextures','gen'),
                        ('BindTexture','bind')]:
            branch = branch.replace('entry->proc.pgl'+name,fn)
        source += f'static surface *load{i}(context *ctx,unsigned tmu,surface *se){{\n'
        source += 'ddsurface_t *dd; BOOL force = FALSE;\n'+branch+'\n'
        source += '(void)force;(void)target;(void)max_level;return se;}\n'
    source += r"""
int main(void) {
    context c[2]={0};
    srand(3129);
    for(unsigned i=0;i<200000;i++){
        unsigned u=rand()%8;
        if(!(rand()%53)){
            BOOL scene=rand()%2;
            for(int j=0;j<2;j++){
                c[j].surface_active=scene;
                memset(c[j].plain_2d,0,sizeof(c[j].plain_2d));
            }
        }
        if(!(rand()%11)){
            glstate other={{rand()%2,rand()%2},{rand()%8,rand()%8}};
            for(int j=0;j<2;j++){
                model[j][u]=other;
                c[j].plain_2d[u]=0;
            }
        }
        ddsurface_t d={rand()%5 ? 0:1,NULL};
        texture t[2]={{rand()%32,0}};
        t[1]=t[0];
        int missing=!(rand()%11);
        for(impl=0;impl<2;impl++){
            surface se={&d,&t[impl]};
            current=&model[impl][u];
            (impl?load1:load0)(&c[impl],u,missing?NULL:&se);
        }
        assert(memcmp(model[0],model[1],sizeof(model[0]))==0);
    }
    assert(calls[1]<calls[0]);
    printf("PASS 200000 target switches, GL calls %u -> %u\n",calls[0],calls[1]);
}
"""
    with TemporaryDirectory() as tmp:
        src=Path(tmp)/'unit.c'
        src.write_text(source)
        exe=src.with_suffix('')
        subprocess.run(['cc','-O2','-no-pie','-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all',str(src),'-o',str(exe)],check=True)
        subprocess.run([exe],check=True)


if __name__ == '__main__':
    compare(*map(Path,sys.argv[1:]))
