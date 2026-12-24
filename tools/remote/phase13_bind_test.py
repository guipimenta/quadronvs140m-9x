"""Replay the private HAL's object cache, clean bind and matrix branches on the host."""
from pathlib import Path
import subprocess
import tempfile
import sys

from phase10_sampler_test import extract


def test(tree):
    header = (tree/'mesa3d.h').read_text()
    core = (tree/'mesa3d.c').read_text()
    buf = (tree/'mesa3d_buffer.c').read_text()
    matrix = (tree/'mesa3d_matrix.c').read_text()
    fields = extract(header, 'struct mesa_sampler_image\n', 'struct mesa_array_desc')
    lookup = extract(core, 'static BOOL MesaSamplerKnown(', 'static void ApplyTextureState(')
    clean = extract(buf, 'BOOL uploading = se->gl->dirty || force;', '\n\tif(uploading)')
    apply = extract(matrix, 'NUKED_FAST void MesaTMUApplyMatrix(', '#define COPY_MATRIX')
    source = r"""
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
typedef uint32_t DWORD;
typedef unsigned GLenum;
typedef float GLfloat;
typedef int BOOL;
enum {FALSE, TRUE, GL_TEXTURE_2D, GL_TEXTURE_CUBE_MAP, D3DTADDRESS_BORDER};
enum {GL_TEXTURE_BASE_LEVEL, GL_TEXTURE_MAX_LEVEL, GL_TEXTURE_MIN_FILTER,
      GL_TEXTURE_MAG_FILTER, GL_NEAREST, GL_NEAREST_MIPMAP_NEAREST};
enum {D3DTOP_DISABLE=0,MESA_VDT_NONE=0};
#define NUKED_FAST static
#define TOPIC(...)
#define GL_CHECK(x) x
struct mesa3d_tmustate {
  DWORD active_dxid, dx_min, dx_mag, dx_mip, mipmaxlevel, anisotropy;
  DWORD texaddr_u, texaddr_v, texaddr_w, wrap, coordindex;
  int coordscalc_used, projected, reload, color_op, alpha_op;
  GLfloat matrix[16];
};
typedef struct {DWORD gltex, mipmaps;} texture;
typedef struct {DWORD uid;} surface;
typedef struct {int dirty;} info;
typedef struct {texture *tex; surface *dd; info *gl;} surfaceex_t;
""" + fields + r"""
typedef struct {
  struct {DWORD filter_bug, lowdetail, max_anisotropy;} env;
  struct {void (*pglTexParameteri)(int,int,int);
          void (*pglLoadIdentity)(void); void (*pglLoadMatrixf)(const GLfloat *);} proc;
} mesa3d_entry_t;
typedef struct {
  int surface_active;
  mesa3d_entry_t *entry;
  struct mesa_sampler_image sampler_images[128];
  struct {struct mesa3d_tmustate tmu[2];
          struct {struct {int texcoords[8];} type;} vertex;} state;
  BOOL texture_identity[2];
} mesa3d_ctx_t;
static unsigned writes, matrices, identity;
static void parameter(int target,int param,int val){writes++;}
static void load(void){identity++;}
static void setmatrix(const GLfloat *m){matrices++;}
""" + lookup + apply + r"""
static void bind(mesa3d_ctx_t *ctx, surfaceex_t *se, unsigned tmu, int target,
                 DWORD dxid, int force, int max_level) {
    mesa3d_entry_t *entry=ctx->entry;
""" + clean + r"""
}
static uint32_t seed=473;
static uint32_t rnd(void){return seed=1664525*seed+1013904223;}
int main(void) {
    mesa3d_entry_t entry={.proc={parameter,load,setmatrix}};
    mesa3d_ctx_t ctx={.surface_active=1,.entry=&entry};
    texture tex={1,4};
    surface dd={7};
    info gl={0};
    surfaceex_t se={&tex,&dd,&gl};
    struct mesa3d_tmustate *s=&ctx.state.tmu[0];
    s->active_dxid=s->reload=s->color_op=1;
    ctx.state.vertex.type.texcoords[0]=1;
#define HIT() MesaSamplerKnown(&ctx,&se,s,TRUE,GL_TEXTURE_2D)
    assert(!HIT() && HIT());
    bind(&ctx,&se,0,GL_TEXTURE_2D,1,0,5);
    assert(writes==0 && HIT());
    gl.dirty=1;
    bind(&ctx,&se,0,GL_TEXTURE_2D,1,0,5);
    assert(writes==4 && !HIT() && HIT());
    gl.dirty=0;
    bind(&ctx,&se,0,GL_TEXTURE_2D,1,1,5);
    assert(writes==8 && !HIT());
    s->coordindex=~0u;
    bind(&ctx,&se,0,GL_TEXTURE_2D,1,0,5);
    assert(writes==12 && !HIT());
    s->coordindex=0;
    assert(!MesaSamplerKnown(&ctx,NULL,s,FALSE,GL_TEXTURE_2D) && !HIT());
    assert(!MesaSamplerKnown(&ctx,&se,s,TRUE,GL_TEXTURE_CUBE_MAP) && !HIT());
    s->texaddr_v=D3DTADDRESS_BORDER;
    assert(!HIT() && !HIT());
    s->texaddr_v=0;
    assert(!HIT() && HIT());
    ctx.state.tmu[1]=*s;
    assert(MesaSamplerKnown(&ctx,&se,&ctx.state.tmu[1],TRUE,GL_TEXTURE_2D));
    ctx.state.tmu[1].dx_min++;
    assert(!MesaSamplerKnown(&ctx,&se,&ctx.state.tmu[1],TRUE,GL_TEXTURE_2D) && !HIT());
    DWORD *keys[]={&tex.gltex,&dd.uid,&tex.mipmaps,&s->dx_min,&s->dx_mag,&s->dx_mip,
        &s->mipmaxlevel,&s->anisotropy,&s->texaddr_u,&s->texaddr_v,&s->texaddr_w,
        &s->wrap,&entry.env.filter_bug,&entry.env.lowdetail,&entry.env.max_anisotropy};
    for(unsigned i=0;i<200000;i++) {
        DWORD *field=keys[(rnd()>>12)%15];
        /* Reuse a GL name slot with a distinct object, or vary one parameter. */
        *field += 128;
        assert(!HIT() && HIT());
        if(!(i%101)) {
            memset(ctx.sampler_images,0,sizeof(ctx.sampler_images));
            assert(!HIT());
        }
    }
    for(int j=0;j<2;j++){
        struct mesa3d_tmustate *u=&ctx.state.tmu[j];
        MesaTMUApplyMatrix(&ctx,j); MesaTMUApplyMatrix(&ctx,j);
        assert(identity==2u*j+1);
        u->coordscalc_used=3; u->projected=j;
        MesaTMUApplyMatrix(&ctx,j);
        assert(matrices==(unsigned)j+1);
        u->coordscalc_used=0;
        MesaTMUApplyMatrix(&ctx,j); MesaTMUApplyMatrix(&ctx,j);
        assert(identity==2u*j+2);
    }
    puts("PASS 200000 key transitions, collisions, two units, matrix resets and upload fallbacks");
}
"""
    with tempfile.TemporaryDirectory() as tmp:
        c = Path(tmp)/'check.c'
        c.write_text(source)
        subprocess.run(['cc','-O2','-std=c11','-Wall','-Werror','-no-pie',
                        '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                        str(c),'-o',str(c.with_suffix(''))],check=True)
        subprocess.run([str(c.with_suffix(''))],check=True)


if __name__ == '__main__':
    test(Path(sys.argv[1]))
