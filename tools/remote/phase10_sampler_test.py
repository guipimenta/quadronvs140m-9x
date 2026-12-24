"""Compile the sampler branches from a built HAL tree and compare state after each draw."""
from pathlib import Path
import subprocess
import sys
import tempfile


def extract(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


def main(tree):
    core = (tree/'mesa3d.c').read_text()
    buf = (tree/'mesa3d_buffer.c').read_text()
    clean = extract(buf, 'struct mesa3d_tmustate *unit = &ctx->state.tmu[tmu];', '// filter!')
    store = extract(core, 'gldata_tex_t *tex = image->tex;', '//TOPIC("SURFEX", "GLFilter')
    enable = extract(core, 'if(ctx->texgen_count[tmu]', '/*\tif(projected')
    fields = extract((tree/'surfindex.h').read_text(), 'unsigned int filter_name;', '} gldata_tex_t;')
    source = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { GL_TEXTURE_2D, GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL=0, GL_TEXTURE_MAX_LEVEL,
       GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_NEAREST, GL_NEAREST_MIPMAP_NEAREST,
       GL_LINEAR };
enum {D3DTOP_DISABLE, MESA_VDT_NONE=0};
typedef int BOOL;
struct mesa3d_tmustate { unsigned active_dxid, reload, color_op, alpha_op, coordindex; };
typedef struct {
   unsigned gltex;
''' + fields + r'''
} gldata_tex_t;
typedef struct { int f[4]; } state;
typedef struct {
   struct {
      struct mesa3d_tmustate tmu[8];
      struct { struct { int texcoords[8]; } type; } vertex;
   } state;
   unsigned char texgen_count[8];
} context;
typedef struct { BOOL dirty; } surface;
typedef struct { surface *gl; gldata_tex_t *tex; } binding;
static state actual[2][32], expected[2][32];
static gldata_tex_t objects[2][32];
static context contexts[2];
static unsigned gens[2][8], ref_gens[2][8], bank, name, writes, skips;
static void set_filter(int target, int param, int value) {
    assert((unsigned)param<4);
    actual[bank][name].f[param]=value;
    writes++;
}
#define GL_CHECK(code) code
#define pglTexParameteri set_filter
struct procs { void (*set_filter)(int,int,int); };
struct entry { struct procs proc; };
static struct entry calls = { { set_filter } }, *entry=&calls;

static void generation(context *ctx, unsigned tmu, unsigned num_coords) {
''' + enable + r'''
    gens[bank][tmu]=num_coords;
}

static void draw(context *ctx, binding *se, unsigned tmu, int target, unsigned dxid,
                 int force, int max_level, int base_level, int max_filter, int filter_min,
                 int filter_mag, int active, unsigned num_coords) {
    binding *image=se;
    int max_level_original=max_level;
    if(ctx->state.tmu[tmu].reload) {
''' + clean + r'''
       if(direct) ++skips;
       if(!active || uploading || target != GL_TEXTURE_2D) assert(!direct);
       expected[bank][name]=(state){{0,max_level_original-1,
             max_level_original>1 ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST,GL_NEAREST}};
    }
    if(active) {
       int max_level=max_filter;
''' + store + r'''
       expected[bank][name]=(state){{base_level,max_filter,filter_min,filter_mag}};
       generation(ctx,tmu,num_coords);
       ref_gens[bank][tmu]=num_coords;
    }
}

int main(void) {
    srand(3132);
    for(unsigned step=0;step<100000;++step) {
       bank=rand()%2;
       name=rand()%32;
       unsigned u=rand()%8;
       context *ctx=&contexts[bank];
       gldata_tex_t *obj=&objects[bank][name];
       int reload=rand()%4!=0, force=rand()%21==0;
       if(!obj->gltex || rand()%103==0) {
          memset(obj,0,sizeof(*obj)); obj->gltex=name+1;
          reload=force=1;
       }
       surface surf={rand()%15==0};
       binding se={&surf,obj};
       int n=rand()%6+1, coords=rand()%5, explicit=rand()%3;
       int op=rand()%3;
       ctx->state.vertex.type.texcoords[u]=explicit;
       ctx->state.tmu[u]=(struct mesa3d_tmustate){name+1,reload,op,0,u};
       draw(ctx,&se,u,name%7==0 ? GL_TEXTURE_CUBE_MAP:GL_TEXTURE_2D,
            name+1,force,n,rand()%n,n-1,rand()%2?GL_LINEAR:GL_NEAREST,
            rand()%2?GL_LINEAR:GL_NEAREST,op && (explicit || coords),coords);
       assert(!memcmp(actual,expected,sizeof(actual)));
       assert(!memcmp(gens,ref_gens,sizeof(gens)));
    }
    assert(skips>10000 && writes>10000);
    printf("PASS 100000 draws, %u skipped default sets\n",skips);
}
'''
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/'replay'
        subprocess.run(['cc','-O2','-Wall','-Werror','-fsanitize=address,undefined',
                        '-xc','-o',str(exe),'-'],input=source,text=True,check=True)
        subprocess.run([str(exe)],check=True)


if __name__ == '__main__':
    main(Path(sys.argv[1]))
