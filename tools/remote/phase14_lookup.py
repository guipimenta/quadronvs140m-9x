"""Try bypassing repeated CSO hashes without retaining any user addresses."""
from pathlib import Path
import re
import sys

from phase4_profile import edit

LOOKUP = '''
#ifdef WIN9X
   /* Only compare a state owned by this context and currently bound.
    * The key contains the count and every byte hashed below. */
   if (ctx->velements && ctx->nv14_size == key_size &&
       !memcmp(ctx->nv14_layout, velems, key_size))
      return ctx->velements;
#endif
'''
BIND = '''
#ifdef WIN9X
      unsigned bytes = sizeof(unsigned) + sizeof(struct pipe_vertex_element) * velems->count;
      ctx->nv14_size = (handle && bytes <= sizeof(ctx->nv14_layout)) ? bytes : 0;
      if (ctx->nv14_size)
         memcpy(ctx->nv14_layout, velems, bytes);
#endif'''
SAMPLER = '''
#ifdef WIN9X
   /* sanitize_hash protects live sampler CSOs from eviction. Keep
    * cso_single_sampler_done and the driver's bind/dirty handling. */
   if (shader_stage == PIPE_SHADER_FRAGMENT && idx == 0 && templ) {
      struct cso_sampler *bound = ctx->samplers[shader_stage].cso_samplers[idx];
      if (bound && bound->data &&
          bound->data == ctx->samplers[shader_stage].samplers[idx] &&
          !memcmp(&bound->state, templ, size))
         return true;
   }
#endif
'''
FIELDS = '''
#ifdef WIN9X
   unsigned nv14_size;
   unsigned char nv14_layout[sizeof(unsigned) + 4*sizeof(struct pipe_vertex_element)];
#endif'''
RESET = '''
#ifdef WIN9X
   ctx->nv14_size = 0;
#endif'''


def apply(src):
    path = Path(src)/'gallium/auxiliary/cso_cache/cso_context.c'
    old = path.read_text()
    if re.findall(r'ctx->velements\s*=\s*(\w+(?:->\w+)?);', old) != [
            'handle', 'handle', 'ctx->velements_saved', 'NULL']:
        raise ValueError('unexpected vertex binding changes')
    anchor = '   void *velements, *velements_saved;'
    edit(path, anchor, anchor+FIELDS)
    anchor = '   const unsigned hash_key = cso_construct_key((void*)velems, key_size);'
    edit(path, anchor, LOOKUP+anchor)
    anchor = '      ctx->velements = handle;'
    path.write_text(path.read_text().replace(anchor, anchor+BIND))
    for anchor in ('      ctx->velements = ctx->velements_saved;', '         ctx->velements = NULL;'):
        edit(path, anchor, anchor+RESET)
    anchor = '   struct cso_sampler *cso = set_sampler(ctx, shader_stage, idx, templ, size);'
    edit(path, anchor, SAMPLER+anchor)


if __name__ == '__main__':
    apply(sys.argv[1])
