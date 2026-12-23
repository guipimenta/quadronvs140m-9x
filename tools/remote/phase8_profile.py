"""Time NV50 buffer bookkeeping and vertex upload choices in a private GTA III build."""
from pathlib import Path
import struct
import sys

from phase4_profile import edit
from phase7_profile import instrument_reads

FIELDS = """qpc frequency tick_ms width height frame mode draws fifo changes skips
draw_cycles validate_cycles refs_cycles read_cycles tsc""".split()
ROW = struct.Struct("<qq14I")

HEADER = r'''
#pragma pack(push, 1)
struct p8_row {
    LARGE_INTEGER qpc, frequency;
    unsigned tick, width, height, frame, mode, draws, fifo, changes, skips;
    unsigned draw_cycles, validate_cycles, refs_cycles, read_cycles, tsc;
};
#pragma pack(pop)
static struct p8_row p8_rows[16];
static unsigned p8_i, p8_frame, p8_start, p8_active;
#define P8 p8_rows[p8_i]
/* The four-way screen uses every ordered pair once per block. Rotate assignments
 * so each mode incurs an equal share of the previous block's trace I/O. */
unsigned p8_mode(void)
{
    static const unsigned order[] = {0,0,1,0,2,0,3,1,1,2,1,3,2,2,3,3};
    return (order[p8_i] + (p8_frame >> 4)) & 3;
}
void p8_draw(unsigned cycles, unsigned validation, unsigned fifo, unsigned changed)
{
    if (p8_active) return;
    ++P8.draws;
    P8.fifo += fifo;
    P8.changes += changed;
    P8.draw_cycles += cycles;
    P8.validate_cycles += validation;
}
void p7_begin(unsigned w, unsigned h)
{
    static unsigned previous;
    unsigned now = (unsigned)(g_st_kc[0] + g_st_kc[1]);
    P8.refs_cycles = now - previous;
    previous = now;
    P8.width = w; P8.height = h; P8.mode = p8_mode(); P8.frame = p8_frame;
    p8_active = 1;
    p8_start = (unsigned)shim_tsc();
}
void p7_end(void)
{
    P8.tsc = (unsigned)shim_tsc();
    P8.read_cycles = P8.tsc - p8_start;
    QueryPerformanceCounter(&P8.qpc);
    QueryPerformanceFrequency(&P8.frequency);
    P8.tick = GetTickCount();
    p8_active = 0;
    ++p8_frame;
    if (++p8_i == 16) {
        HANDLE f = CreateFileA("C:\\REMOTE\\p8frames.bin", GENERIC_WRITE, FILE_SHARE_READ,
                               NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD n;
            SetFilePointer(f, 0, NULL, FILE_END);
            WriteFile(f, p8_rows, sizeof(p8_rows), &n, NULL);
            CloseHandle(f);
        }
        p8_i = 0;
        memset(p8_rows, 0, sizeof(p8_rows));
    }
}
'''


def instrument(tree, drv, repeat=False):
    src = tree/'mesa-25.1.x/src'
    shim = drv/'nvshim.c'
    vbo = src/'gallium/drivers/nouveau/nv50/nv50_vbo.c'
    instrument_reads(src)
    anchor = 'void nvshim_stats(uint32_t *v)\n{'
    header = HEADER
    if repeat:
        header = header.replace('0,0,1,0,2,0,3,1,1,2,1,3,2,2,3,3',
                                '0,0,1,1,0,1,1,0,0,0,1,0,0,1,1,1')
        header = header.replace('>> 4)) & 3', '>> 4)) & 1')
    edit(shim, anchor, header + anchor)
    anchor = 'uint8_t               bin[SHIM_MAXREF];'
    edit(shim, anchor, anchor + '\n    uint8_t occupied[256];')
    anchor = 'bc->bin[bc->nref] = (uint8_t)bin;'
    edit(shim, anchor, anchor + '\n    bc->occupied[(uint8_t)bin] = 1;')
    anchor = 'int i, j = 0;\n\tuint64_t t = shim_tsc();'
    edit(shim, anchor, anchor + '''
    if (p8_mode() == 1 && !b->occupied[(uint8_t)bin]) {
        ++P8.skips;
        return;
    }
    b->occupied[(uint8_t)bin] = 0;''')
    anchor = 'int i, moved = 0;'
    edit(shim, anchor, anchor + '''
    if (p8_mode() == 1) {
        struct list_head *c = &bc->base.current, *p = &bc->base.pending;
        if (p->next == p) return;
        /* Pending entries are an ordered suffix. A reset compacts stably. */
        c->prev->next = p->next;
        p->next->prev = c->prev;
        c->prev = p->prev;
        c->prev->next = c;
        p->next = p->prev = p;
        memset(bc->cur, 1, bc->nref);
        return;
    }''')
    anchor = 'unsigned drawid = drawid_offset;'
    edit(vbo, anchor, anchor + '''
   extern unsigned p8_mode(void);
   extern void p8_draw(unsigned, unsigned, unsigned, unsigned);
   unsigned t0 = __builtin_ia32_rdtsc(), variant = p8_mode();
   bool changed = false;''')
    anchor = '!(info->index_size && ((nv50->vb_elt_limit + 64) < draws[0].count));'
    edit(vbo, anchor, anchor + '''
   if (variant >= 2 && info->index_size && info->index_bounds_valid &&
       nv50->vbo_user && !indirect && num_draws == 1) {
      unsigned threshold = variant == 2 ? 8 : 256;
      bool hint = draws[0].count <= (uint64_t)nv50->vb_elt_limit + threshold;
      changed = hint != nv50->vbo_push_hint;
      nv50->vbo_push_hint = hint;
   }''')
    anchor = 'nv50_state_validate_3d(nv50, ~0);'
    edit(vbo, anchor, '''unsigned validation = __builtin_ia32_rdtsc();
   ''' + anchor + '''
   validation = (unsigned)__builtin_ia32_rdtsc() - validation;
   unsigned fifo = !!nv50->vbo_fifo;''')
    anchor = 'nouveau_bufctx_reset(nv50->bufctx_3d, NV50_BIND_3D_INDEX);'
    edit(vbo, anchor, anchor + '''
   p8_draw((unsigned)__builtin_ia32_rdtsc() - t0, validation, fifo, changed);''')


if __name__ == '__main__':
    instrument(Path(sys.argv[1]), Path(sys.argv[2]), '--repeat' in sys.argv[3:])
