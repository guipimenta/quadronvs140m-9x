"""Additional draw-state and bounded SSE2 experiments on the phase 14 candidate."""
from pathlib import Path
import sys

from phase4_profile import edit

FAST_TEXTURE = '''
#ifdef WIN9X
/* If the only change was a texture object, a complete replacement for
 * the sole 2D unit with explicit combiners leaves the packed combiner,
 * texgen and texture matrices unchanged. Re-read the binding every draw.
 * Other enabled but previously incomplete units require full processing. */
static bool
nv14_simple_texture(struct gl_context *ctx)
{
   if (ctx->NewState != _NEW_TEXTURE_OBJECT ||
       !ctx->FragmentProgram._UsesTexEnvProgram ||
       !ctx->VertexProgram._UsesTnlProgram ||
       ctx->Texture._EnabledCoordUnits != 1 ||
       ctx->Texture._MaxEnabledTexImageUnit != 0 ||
       ctx->Texture._TexGenEnabled || ctx->Texture._TexMatEnabled ||
       ctx->Texture._GenFlags)
      return false;
   struct gl_texture_unit *unit = &ctx->Texture.Unit[0];
   const struct gl_fixedfunc_texture_unit *ff = &ctx->Texture.FixedFuncUnit[0];
   if (ff->Enabled != (1u << TEXTURE_2D_INDEX) || ff->TexGenEnabled ||
       (ff->EnvMode != GL_COMBINE && ff->EnvMode != GL_COMBINE4_NV) ||
       ff->_CurrentCombine != &ff->Combine ||
       ctx->TextureMatrixStack[0].Top->type != MATRIX_IDENTITY ||
       !unit->_Current || unit->_Current->Target != GL_TEXTURE_2D ||
       unit->Sampler)
      return false;
   struct gl_texture_object *tex = unit->CurrentTex[TEXTURE_2D_INDEX];
   if (!tex || tex->Target != GL_TEXTURE_2D ||
       !_mesa_is_texture_complete(tex, &tex->Sampler, ctx->Const.ForceIntegerTexNearest))
      return false;
   for (unsigned i=1; i<ctx->Const.MaxTextureUnits; ++i)
      if (ctx->Texture.FixedFuncUnit[i].Enabled)
         return false;
   for (unsigned i=0; i<MESA_SHADER_STAGES; ++i)
      if (ctx->_Shader->CurrentProgram[i])
         return false;
   if (_mesa_arb_fragment_program_enabled(ctx) || _mesa_ati_fragment_shader_enabled(ctx))
      return false;
   _mesa_reference_texobj(&unit->_Current, tex);
   ctx->NewState |= _NEW_TEXTURE_STATE;
   return true;
}
#endif
'''

SAMPLER = '''
#ifdef WIN9X
   /* Only the live, locked, already validated fragment descriptor.
    * Its paired texture view is still rebound and validated separately. */
   struct nv50_context *n = nv50_context(pipe);
   if (s == NV50_SHADER_STAGE_FRAGMENT && !start && num_samplers == 1 &&
       samplers && samplers[0] && n->screen->cur_ctx == n &&
       !(n->dirty_3d & NV50_NEW_3D_SAMPLERS) &&
       n->num_samplers[s] == 1 && n->state.num_samplers[s] == 1 &&
       n->samplers[s][0] == nv50_tsc_entry(samplers[0])) {
      int id = n->samplers[s][0]->id;
      if (id >= 0 && (unsigned)id / 32 < ARRAY_SIZE(n->screen->tsc.lock) &&
          (n->screen->tsc.lock[id / 32] & (1u << (id % 32))))
         return;
   }
#endif
'''


def apply(src):
    src = Path(src)
    vbo = src/'mesa/vbo/vbo_minmax_index.c'
    pos = 'void\nvbo_get_minmax_index_mapped('
    edit(vbo, pos, '#if defined(WIN9X) && defined(__SSE2__)\n'+
         Path(__file__).with_name('phase14_index16.h').read_text()+'\n#endif\n\n'+pos)
    anchor = 'case 2: {\n      const GLushort *us_indices'
    edit(vbo, anchor, '''case 2: {
#if defined(WIN9X) && defined(__SSE2__)
      if (!restart && count >= 32 && util_get_cpu_caps()->has_sse2) {
         nv14_range16(indices, count, min_index, max_index);
         return;
      }
#endif
      const GLushort *us_indices''')
    tex = src/'mesa/main/texstate.c'
    pos = 'GLbitfield\n_mesa_update_texture_state(struct gl_context *ctx)\n{'
    edit(tex,pos,FAST_TEXTURE+pos+'''
#ifdef WIN9X
   if (nv14_simple_texture(ctx))
      return 0;
#endif''')
    nv = src/'gallium/drivers/nouveau/nv50/nv50_state.c'
    pos = '   nv50_stage_sampler_states_bind(nv50_context(pipe), s, num_samplers,'
    edit(nv,pos,SAMPLER+pos)


if __name__ == '__main__':
    apply(sys.argv[1])
