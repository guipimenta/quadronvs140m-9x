"""Compile the actual fast paths against mock state and exercise their fallbacks."""
from pathlib import Path
import subprocess
import tempfile

from phase14_stream import FAST_TEXTURE, SAMPLER

MOCK = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#define WIN9X
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
enum { _NEW_TEXTURE_OBJECT=1, _NEW_TEXTURE_STATE=2, TEXTURE_2D_INDEX=2,
       GL_TEXTURE_2D=9, GL_COMBINE, GL_COMBINE4_NV, MATRIX_IDENTITY,
       MESA_SHADER_STAGES=6, NV50_NEW_3D_SAMPLERS=32, NV50_SHADER_STAGE_FRAGMENT=1 };
struct gl_texture_object { int Target, Sampler, complete; };
struct gl_texture_unit {
   struct gl_texture_object *_Current, *CurrentTex[3];
   int Sampler;
};
struct gl_fixedfunc_texture_unit {
   int Enabled, TexGenEnabled, EnvMode, *_CurrentCombine, Combine;
};
struct shader { int CurrentProgram[MESA_SHADER_STAGES]; };
struct mat { int type; };
struct gl_context {
   int NewState, arb, ati;
   struct { int _UsesTexEnvProgram; } FragmentProgram;
   struct { int _UsesTnlProgram; } VertexProgram;
   struct {
      int _EnabledCoordUnits, _MaxEnabledTexImageUnit, _TexGenEnabled, _TexMatEnabled, _GenFlags;
      struct gl_texture_unit Unit[3];
      struct gl_fixedfunc_texture_unit FixedFuncUnit[3];
   } Texture;
   struct { struct mat *Top; } TextureMatrixStack[1];
   struct { unsigned MaxTextureUnits; int ForceIntegerTexNearest; } Const;
   struct shader *_Shader;
};
#define _mesa_arb_fragment_program_enabled(c) ((c)->arb)
#define _mesa_ati_fragment_shader_enabled(c) ((c)->ati)
static int refs;
static bool _mesa_is_texture_complete(struct gl_texture_object *t, int *sampler, int force)
{
   assert(sampler == &t->Sampler && force == 1);
   return t->complete;
}
static void _mesa_reference_texobj(struct gl_texture_object **dest, struct gl_texture_object *t)
{
   ++refs;
   *dest = t;
}
struct desc { int id; };
struct screen { struct nv50_context *cur_ctx; struct { unsigned lock[2]; } tsc; };
struct nv50_context {
   struct screen *screen;
   unsigned dirty_3d, num_samplers[2];
   struct { unsigned num_samplers[2]; } state;
   struct desc *samplers[2][1];
};
#define nv50_context(p) (p)
#define nv50_tsc_entry(p) (p)
static int fallback;
"""
BIND = """
static void bind(struct nv50_context *pipe, unsigned s, unsigned start,
                 unsigned num_samplers, struct desc **samplers)
{
""" + SAMPLER + """
   ++fallback;
}
"""
TEST = r"""
int main(void)
{
   struct shader shader = {0};
   struct mat mat = {MATRIX_IDENTITY};
   struct gl_texture_object a = {GL_TEXTURE_2D,0,1}, b = a;
   struct gl_context ctx = {0};
   struct gl_texture_unit *u = ctx.Texture.Unit;
   struct gl_fixedfunc_texture_unit *f = ctx.Texture.FixedFuncUnit;
   ctx.NewState = _NEW_TEXTURE_OBJECT;
   ctx.FragmentProgram._UsesTexEnvProgram = ctx.VertexProgram._UsesTnlProgram = 1;
   ctx.Texture._EnabledCoordUnits = 1;
   ctx.Const.MaxTextureUnits = 3;
   ctx.Const.ForceIntegerTexNearest = 1;
   ctx._Shader = &shader;
   ctx.TextureMatrixStack[0].Top = &mat;
   f->Enabled = 4;
   f->EnvMode = GL_COMBINE;
   f->_CurrentCombine = &f->Combine;
   u->_Current = &a;
   u->CurrentTex[2] = &b;
#define MISS(field, value) do { \
   __typeof__(field) old = (field); (field) = (value); int dirty = ctx.NewState; \
   assert(!nv14_simple_texture(&ctx)); assert(!refs && dirty == ctx.NewState); \
   (field) = old; assert(u->_Current == &a); \
} while (0)
   MISS(ctx.NewState, 3);
   MISS(ctx.FragmentProgram._UsesTexEnvProgram, 0);
   MISS(ctx.VertexProgram._UsesTnlProgram, 0);
   MISS(ctx.Texture._EnabledCoordUnits, 3);
   MISS(ctx.Texture._MaxEnabledTexImageUnit, 1);
   MISS(ctx.Texture._TexGenEnabled, 1);
   MISS(ctx.Texture._TexMatEnabled, 1);
   MISS(ctx.Texture._GenFlags, 1);
   MISS(f->Enabled, 5);
   MISS(f->TexGenEnabled, 1);
   MISS(f->EnvMode, 0);
   MISS(f->_CurrentCombine, NULL);
   MISS(mat.type, 0);
   MISS(u->_Current, NULL);
   MISS(a.Target, 0);
   MISS(u->Sampler, 1);
   MISS(u->CurrentTex[2], NULL);
   MISS(b.Target, 0);
   MISS(b.complete, 0);
   MISS(f[2].Enabled, 4);
   for (int i=0; i<MESA_SHADER_STAGES; ++i) MISS(shader.CurrentProgram[i], 1);
   MISS(ctx.arb, 1);
   MISS(ctx.ati, 1);
   assert(nv14_simple_texture(&ctx) && refs == 1 && u->_Current == &b && ctx.NewState == 3);
   ctx.NewState = 1;
   f->EnvMode = GL_COMBINE4_NV;
   u->CurrentTex[2] = &a;
   assert(nv14_simple_texture(&ctx) && refs == 2 && u->_Current == &a && ctx.NewState == 3);
   struct nv50_context n = {0};
   struct screen screen = {&n, {{0,1u<<31}}};
   struct desc d = {63}, other = {63};
   struct desc *slot = &d, **arg = &slot;
   unsigned stage = 1, start = 0, count = 1;
   n.screen = &screen;
   n.num_samplers[1] = n.state.num_samplers[1] = 1;
   n.samplers[1][0] = &d;
#define BIND() bind(&n, stage, start, count, arg)
#define REBIND(field, value) do { \
   __typeof__(field) old = (field); (field) = (value); int before = fallback; \
   BIND(); assert(fallback == before+1); (field) = old; \
} while (0)
   BIND(); assert(!fallback);
   REBIND(start, 1); REBIND(count, 0); REBIND(count, 2);
   REBIND(stage, 0); REBIND(stage, 3);
   REBIND(arg, NULL); REBIND(slot, NULL); REBIND(slot, &other);
   REBIND(screen.cur_ctx, NULL); REBIND(n.dirty_3d, NV50_NEW_3D_SAMPLERS);
   REBIND(n.num_samplers[1], 2); REBIND(n.state.num_samplers[1], 2);
   REBIND(n.samplers[1][0], NULL); REBIND(d.id, -1); REBIND(d.id, 64);
   REBIND(d.id, 31); REBIND(screen.tsc.lock[1], 1u<<30);
   int before = fallback;
   d.id = 0; screen.tsc.lock[0] = 1;
   BIND(); assert(fallback == before);
}
"""

if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp)/'guards'
        subprocess.run(['cc', '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-no-pie', '-x', 'c', '-', '-o', str(exe)],
                       input=MOCK+FAST_TEXTURE+BIND+TEST, text=True, check=True)
        subprocess.run([str(exe)], check=True)
        print('Texture and sampler guard checks passed')
