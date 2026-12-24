"""Stage a private NV50 direct inline gather and optional paired timing probes."""
from pathlib import Path
import struct
import sys

from phase4_profile import edit
from phase7_profile import instrument_reads

FIELDS = """qpc frequency tick_ms width height frame mode indexed draws fifo vertices
packets eligible packed checked errors kicks kick_dw traps
gl_cycles setup_cycles tracker_cycles nv_cycles validate_cycles tex_cycles arrays_cycles
fifo_cycles emit_cycles kick_cycles read_cycles tsc""".split()
ROW = struct.Struct('<qq'+str(len(FIELDS)-2)+'I4x')
SHARED = '''
struct p12_row {
   long long qpc, frequency;
   unsigned '''+', '.join(FIELDS[2:])+''';
};
extern struct p12_row p12;
static inline unsigned p12_now(void)
{
   unsigned lo,hi;
   __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
   return lo;
}
'''
HEADER = r'''
struct p12_row p12;
static struct p12_row p12_rows[16];
static unsigned p12_read_start;
void p7_begin(unsigned w, unsigned h)
{
    p12.width = w;
    p12.height = h;
    p12_read_start = p12_now();
}
void p7_end(void)
{
    LARGE_INTEGER qpc, freq;
    static unsigned old_k,old_dw,old_kc;
    static const unsigned modes[16] = {0,0,1,1,0,1,1,0,0,0,1,0,0,1,1,1};
    unsigned next = p12.frame + 1;
    p12.tsc = p12_now();
    p12.read_cycles = p12.tsc - p12_read_start;
    QueryPerformanceCounter(&qpc);
    QueryPerformanceFrequency(&freq);
    p12.qpc = qpc.QuadPart;
    p12.frequency = freq.QuadPart;
    p12.tick_ms = GetTickCount();
    p12.kicks = g_st_kicks - old_k;
    p12.kick_dw = g_st_kick_dw - old_dw;
    p12.kick_cycles = (unsigned)g_st_kc[2] - old_kc;
    p12.traps = g_st_traps;
    old_k = g_st_kicks;
    old_dw = g_st_kick_dw;
    old_kc = (unsigned)g_st_kc[2];
    p12_rows[p12.frame & 15] = p12;
    if (!(next & 15)) {
       HANDLE f = CreateFileA("C:\\REMOTE\\p12draw.bin", GENERIC_WRITE, FILE_SHARE_READ,
                              NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
       if (f != INVALID_HANDLE_VALUE) {
           DWORD n;
           SetFilePointer(f,0,NULL,FILE_END);
           WriteFile(f,p12_rows,sizeof(p12_rows),&n,NULL);
           CloseHandle(f);
       }
    }
    memset(&p12,0,sizeof(p12));
    p12.frame = next;
    p12.mode = modes[next & 15] ^ ((next >> 4) & 1);
}
'''
CALL = '''ctx->translate->run_elts16(ctx->translate, elts, nr,
                                 ctx->start_instance, ctx->instance_id,
                                 ctx->push->cur);'''
VERIFY = '''
      if (ctx->packed && !(p12.frame % 61) && nr) {
         uint32_t ref[NV04_PFIFO_MAX_PACKET_LEN];
         if (p12.mode)
            ctx->translate->run_elts16(ctx->translate, elts, nr, ctx->start_instance,
                                       ctx->instance_id, ref);
         else
            nv50_packed_emit(ref, ctx->packed, ctx->vertex_words, elts, nr);
         ++p12.checked;
         if (memcmp(ref, ctx->push->cur, size * 4)) {
            ++p12.errors;
            if (p12.mode)
               memcpy(ctx->push->cur, ref, size * 4);
         }
      }'''


def apply(tree, drv, profile):
    src = tree/'mesa-25.1.x/src'
    nv = src/'gallium/drivers/nouveau/nv50'
    push = nv/'nv50_push.c'
    edit(push, 'struct push_context {', Path(__file__).with_name('phase12_inline.h').read_text()+
         '\nstruct push_context {\n   const uint8_t *packed;')
    enable = 'p12.mode && ' if profile else ''
    edit(push, 'ctx.vertex_words = nv50->vertex->vertex_size;', '''ctx.vertex_words = nv50->vertex->vertex_size;
   ctx.packed = NULL;
   if (''' + ('(p12.mode || !(p12.frame % 61)) && ' if profile else '') + '''info->index_size == 2 &&
       info->has_user_indices && !info->primitive_restart && !apply_bias &&
       !ctx.need_vertex_id && !indirect && inst_count == 1 && !info->start_instance)
      ctx.packed = nv50_packed_source(nv50);''')
    packet = '''if (''' + enable + '''ctx->packed)
         nv50_packed_emit(ctx->push->cur, ctx->packed, ctx->vertex_words, elts, nr);
      else
         ''' + CALL
    if profile:
        packet = '''++p12.packets;
      p12.eligible += !!ctx->packed;
      p12.packed += p12.mode && ctx->packed;
      unsigned p12_t = p12_now();
      ''' + packet + '\n      p12.emit_cycles += p12_now() - p12_t;' + VERIFY
    edit(push, CALL, packet)
    if not profile:
        return
    instrument_reads(src)
    shim = drv/'nvshim.c'
    vbo = nv/'nv50_vbo.c'
    state = nv/'nv50_state_validate.c'
    tracker = src/'mesa/state_tracker/st_draw.c'
    gl = src/'mesa/main/draw.c'
    for file in (shim,push,vbo,state,tracker,gl):
        file.write_text(SHARED+file.read_text())
    anchor = 'void nvshim_stats(uint32_t *v)\n{'
    edit(shim,anchor,HEADER+anchor)
    def wrap(file,call,field):
        edit(file,call,'''do {
      unsigned p12_t = p12_now();
      '''+call+'''
      p12.'''+field+'''_cycles += p12_now() - p12_t;
   } while (0);''')
    wrap(tracker,'st_validate_state(st, state_mask);','tracker')
    wrap(vbo, 'nv50_state_validate_3d(nv50, ~0);','validate')
    wrap(vbo, 'nv50_push_vbo(nv50, info, indirect, &draws[0]);','fifo')
    edit(vbo,'unsigned drawid = drawid_offset;', '''unsigned drawid = drawid_offset;
   unsigned p12_start = p12_now();
   ++p12.draws;''')
    anchor = 'nouveau_bufctx_reset(nv50->bufctx_3d, NV50_BIND_3D_INDEX);'
    edit(vbo,anchor,anchor+'''
   p12.fifo += !!nv50->vbo_fifo;
   p12.vertices += draws[0].count;
   p12.nv_cycles += p12_now()-p12_start;''')
    edit(state,'validate->func(nv50);','''{
               unsigned p12_t = p12_now();
               validate->func(nv50);
               if (validate->func == nv50_validate_textures)
                  p12.tex_cycles += p12_now() - p12_t;
               if (validate->func == nv50_vertex_arrays_validate)
                  p12.arrays_cycles += p12_now() - p12_t;
            }''')
    anchor='_mesa_DrawElementsBaseVertex(mode, count, type, indices, 0);'
    edit(gl,anchor,'''unsigned p12_start = p12_now();
   ++p12.indexed;
   '''+anchor+'''
   p12.gl_cycles += p12_now()-p12_start;''')
    anchor='''_mesa_validated_drawrangeelements(ctx, ctx->Array.VAO->IndexBufferObj,
                                     mode, false, 0, ~0,
                                     count, type, indices, basevertex, 1, 0);'''
    begin=gl.read_text().index('_mesa_DrawElementsBaseVertex(GLenum mode')
    before=gl.read_text()[begin:gl.read_text().index(anchor,begin)]
    edit(gl,before+anchor,before.replace('GET_CURRENT_CONTEXT(ctx);','unsigned p12_t = p12_now();\n   GET_CURRENT_CONTEXT(ctx);')+
         'p12.setup_cycles += p12_now()-p12_t;\n   '+anchor)


if __name__ == '__main__':
    if len(sys.argv)!=4 or sys.argv[3] not in ('compare','candidate'):
        sys.exit('phase12_profile.py MESA DRIVER compare|candidate')
    apply(Path(sys.argv[1]),Path(sys.argv[2]),sys.argv[3]=='compare')
