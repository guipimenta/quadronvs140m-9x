"""Build the private T61 indexed-draw experiment from the phase 12 fixed tree."""
from pathlib import Path
import struct
import subprocess
import sys

import phase12_profile as p12
from phase4_profile import edit

EXTRA = """short_list inline_state same_program no_setup programs arrays views samplers
constants tiny update_cycles program_cycles texture_cycles bounds_cycles
st_array_cycles st_views_cycles st_sampler_cycles st_constants_cycles
st_other_cycles ref_cycles""".split()
FIELDS = p12.FIELDS[:-1] + EXTRA + ['tsc']
ROW = struct.Struct('<qq' + str(len(FIELDS)-2) + 'I4x')

# Call the same validators, in their original order. The tail begins at
# constant buffers and includes the two vertex array flags. New classes
# of dirty state and non-3D validation always start from the first entry.
TAIL = '''      unsigned first = 0;
#ifdef WIN9X
      if (P14_ENABLE validate_list == validate_list_3d &&
          size == ARRAY_SIZE(validate_list_3d) &&
          !(state_mask & ~(NV50_NEW_3D_CONSTBUF | NV50_NEW_3D_TEXTURES |
                           NV50_NEW_3D_SAMPLERS | NV50_NEW_3D_VERTEX |
                           NV50_NEW_3D_ARRAYS))) {
         first = ARRAY_SIZE(validate_list_3d) - 6;
         P14_HIT
      }
#endif
      for (i = first; i < size; i++) {'''

ATOM = '''
static inline void
p14_atom(struct st_context *st, unsigned i)
{
   unsigned t = p12_now();
   st->update_functions[i](st);
   unsigned dt = p12_now() - t;
   switch (i) {
   case ST_NEW_VERTEX_ARRAYS_INDEX:
      ++p12.arrays; p12.st_array_cycles += dt; break;
   case ST_NEW_FS_SAMPLER_VIEWS_INDEX:
      ++p12.views; p12.st_views_cycles += dt; break;
   case ST_NEW_FS_SAMPLERS_INDEX:
      ++p12.samplers; p12.st_sampler_cycles += dt; break;
   case ST_NEW_VS_CONSTANTS_INDEX:
   case ST_NEW_FS_CONSTANTS_INDEX:
      ++p12.constants; p12.st_constants_cycles += dt; break;
   default:
      p12.st_other_cycles += dt;
   }
}
'''


def timed(file, expression, name):
    edit(file, expression, 'do { unsigned t14 = p12_now();\n      ' + expression +
         '\n      p12.' + name + '_cycles += p12_now() - t14;\n   } while (0);')


def apply(tree, drv, profile):
    src = tree/'mesa-25.1.x/src'
    nv = src/'gallium/drivers/nouveau/nv50'
    state = nv/'nv50_state_validate.c'
    vbo = nv/'nv50_vbo.c'
    push = nv/'nv50_push.c'
    core = src/'mesa/main/state.c'
    tracker = src/'mesa/state_tracker/st_draw.c'
    gl = src/'mesa/main/draw.c'
    patch = Path(__file__).with_name('phase13_mesa.patch')
    subprocess.run(['patch','-p1','--fuzz=0','-d',str(src)],stdin=patch.open(),check=True)
    p12.apply(tree,drv,profile)
    enabled = 'p12.mode &&' if profile else ''
    hit = '++p12.short_list;' if profile else ''
    # Fail the build if Mesa changes the set of validation dependencies.
    table = state.read_text().split('validate_list_3d[] = {')[1].split('};')[0]
    head, tail = table.split('{ nv50_constbufs_validate,')
    for flag in ('CONSTBUF','TEXTURES','SAMPLERS','VERTEX','ARRAYS'):
        key = 'NV50_NEW_3D_'+flag
        if key in head or tail.count(key) != 1:
            raise ValueError('unexpected validation mask: '+key)
    if tail.count('},') != 6:
        raise ValueError('unexpected validation list length')
    edit(state,'      for (i = 0; i < size; i++) {',
         TAIL.replace('P14_ENABLE',enabled).replace('P14_HIT',hit))
    # The normal translator is still initialized on comparison frames.
    # Exclude unused non-user bindings so no resource map may be lost.
    loop = 'for (i = 0; i < nv50->num_vtxbufs; ++i) {'
    edit(push, loop, '''bool direct = ctx.packed && nv50->num_vtxbufs < 32 &&
      nv50->vbo_user == ((1u << nv50->num_vtxbufs) - 1)''' +
         (' && p12.mode && p12.frame % 61' if profile else '') + ';\n   ' +
         ('p12.no_setup += direct;\n   ' if profile else '') +
         'if (!direct)\n   '+loop)
    if not profile:
        return
    shared = p12.SHARED.replace('read_cycles, tsc;', 'read_cycles, '+', '.join(EXTRA)+', tsc;')
    if shared == p12.SHARED:
        raise ValueError('profile layout changed')
    shared += '_Static_assert(sizeof(struct p12_row) == '+str(ROW.size)+', "p14 layout");\n'
    for file in (state, vbo, push, tracker, gl, drv/'nvshim.c'):
        edit(file,p12.SHARED,shared)
    core.write_text(shared+core.read_text())
    edit(core,'if (texture_only && prevFP', 'if (p12.mode && texture_only && prevFP')
    edit(core,'!prevGP && !prevTEP && !prevTCP && !prevCP)\n         return 0;',
         '!prevGP && !prevTEP && !prevTCP && !prevCP) {\n         ++p12.same_program;\n         return 0;\n      }')
    edit(vbo,'if (nv50->vbo_fifo && nv50->vbo_push_hint &&',
         'if (p12.mode && nv50->vbo_fifo && nv50->vbo_push_hint &&')
    edit(vbo,'vertex->num_elements == nv50->state.num_vtxelts)\n      return;',
         'vertex->num_elements == nv50->state.num_vtxelts) {\n      ++p12.inline_state;\n      return;\n   }')
    timed(core, 'new_state |= _mesa_update_texture_state(ctx);', 'texture')
    start=core.read_text().index('new_prog_state |= update_program(ctx,')
    call=core.read_text()[start:core.read_text().index(';',start)+1]
    timed(core,call,'program')
    edit(core,'new_prog_state |= update_program(ctx,','++p12.programs;\n      new_prog_state |= update_program(ctx,')
    text=gl.read_text()
    start=text.index('_mesa_DrawElementsBaseVertex(GLenum mode')
    pos=text.index('_mesa_update_state(ctx);',start)
    end=text.index('p12.setup_cycles',pos)
    part=text[start:end]
    edit(gl,part,part.replace('_mesa_update_state(ctx);',
         '{ unsigned t = p12_now(); _mesa_update_state(ctx); p12.update_cycles += p12_now()-t; }'))
    edit(gl,'if (!validate_index_bounds(ctx, &info, &draw, 1))\n      return;',
         '''unsigned t14 = p12_now();
   if (!validate_index_bounds(ctx, &info, &draw, 1))
      return;
   p12.bounds_cycles += p12_now() - t14;
   p12.tiny += count <= 64;''')
    util=(src/'mesa/state_tracker/st_util.h').read_text()
    code=util[util.index('static inline void\nst_validate_state('):].split('\n}')[0]+'\n}\n'
    code=code.replace('st_validate_state(', 'p14_validate(')
    for idx in ('u_bit_scan64(&dirty)','u_bit_scan(&dirty_lo)','32 + u_bit_scan(&dirty_hi)'):
        code=code.replace('update_state['+idx+'](st);','p14_atom(st, '+idx+');')
    code=code.replace('st_update_func_t *update_state = st->update_functions;', '')
    if code.count('p14_atom(')!=3:
        raise ValueError('unexpected tracker dispatch')
    edit(tracker,'void\nst_prepare_draw(',ATOM+code+'\nvoid\nst_prepare_draw(')
    edit(tracker,'st_validate_state(st, state_mask);','p14_validate(st, state_mask);')
    timed(state,'ret = PUSH_VAL(nv50->base.pushbuf);','ref')


if __name__ == '__main__':
    if len(sys.argv)!=4 or sys.argv[3] not in ('compare','candidate'):
        sys.exit('phase14_index.py MESA DRIVER compare|candidate')
    apply(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]=='compare')
