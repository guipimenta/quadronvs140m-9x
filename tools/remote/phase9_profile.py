"""Measure interleaved NV50 vertex streams in a private GTA III build."""
from pathlib import Path
import struct
import sys

from phase4_profile import edit
from phase7_profile import instrument_reads

FIELDS = """qpc frequency tick_ms width height frame mode draws fifo changes groups copies uploaded saved non_temporal checks errors copy_cycles
draw_cycles validate_cycles refs_cycles read_cycles tsc""".split()
ROW = struct.Struct("<qq21I")

HEADER = r'''
#pragma pack(push, 1)
struct p9_row {
    LARGE_INTEGER qpc, frequency;
    unsigned tick, width, height, frame, mode, draws, fifo, changes, groups, copies, uploaded, saved, non_temporal, checks, errors, copy_cycles;
    unsigned draw_cycles, validate_cycles, refs_cycles, read_cycles, tsc;
};
#pragma pack(pop)
static struct p9_row p9_rows[16];
static unsigned p9_i, p9_frame, p9_start, p9_active;
#define P9 p9_rows[p9_i]
/* The four-way screen uses every ordered pair once per block. Rotate assignments
 * so each mode incurs an equal share of the previous block's trace I/O. */
unsigned p9_mode(void)
{
    static const unsigned order[] = {0,0,1,0,2,0,3,1,1,2,1,3,2,2,3,3};
    return (order[p9_i] + (p9_frame >> 4)) & 3;
}
void p9_copy(unsigned bytes, unsigned cycles, unsigned streamed)
{
    ++P9.copies;
    P9.uploaded += bytes;
    P9.copy_cycles += cycles;
    P9.non_temporal += streamed;
}
void p9_group(unsigned saved)
{
    ++P9.groups;
    P9.saved += saved;
}
void p9_verify(const void *mapped, const void *original, unsigned size)
{
    if (p9_frame % 61 == 0) {
        ++P9.checks;
        P9.errors += memcmp(mapped, original, size) != 0;
    }
}
void p9_draw(unsigned cycles, unsigned validation, unsigned fifo, unsigned changed)
{
    if (p9_active) return;
    ++P9.draws;
    P9.fifo += fifo;
    P9.changes += changed;
    P9.draw_cycles += cycles;
    P9.validate_cycles += validation;
}
void p7_begin(unsigned w, unsigned h)
{
    static unsigned previous;
    unsigned now = (unsigned)(g_st_kc[0] + g_st_kc[1]);
    P9.refs_cycles = now - previous;
    previous = now;
    P9.width = w; P9.height = h; P9.mode = p9_mode(); P9.frame = p9_frame;
    p9_active = 1;
    p9_start = (unsigned)shim_tsc();
}
void p7_end(void)
{
    P9.tsc = (unsigned)shim_tsc();
    P9.read_cycles = P9.tsc - p9_start;
    QueryPerformanceCounter(&P9.qpc);
    QueryPerformanceFrequency(&P9.frequency);
    P9.tick = GetTickCount();
    p9_active = 0;
    ++p9_frame;
    if (++p9_i == 16) {
        HANDLE f = CreateFileA("C:\\REMOTE\\p9frames.bin", GENERIC_WRITE, FILE_SHARE_READ,
                               NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD n;
            SetFilePointer(f, 0, NULL, FILE_END);
            WriteFile(f, p9_rows, sizeof(p9_rows), &n, NULL);
            CloseHandle(f);
        }
        p9_i = 0;
        memset(p9_rows, 0, sizeof(p9_rows));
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
    anchor = '   const struct nv50_vertex_stateobj *v = nv50->vertex;'
    edit(vbo, anchor, '''   extern unsigned p9_mode(void);
   extern void p9_group(unsigned);
   extern void p9_verify(const void *, const void *, unsigned);
   if (!p9_mode()) return 0;
   unsigned separate = 0;
''' + anchor)
    anchor = '      addrs[b] = addr + delta;'
    edit(vbo, anchor, anchor + '''
      const unsigned extent = span + v->vb_access_size[b];
      separate += extent;
      p9_verify(nv50->base.scratch.map + (addrs[b] + base - bo->offset),
                (const uint8_t *)nv50->vtxbuf[b].buffer.user + base, extent);''')
    anchor = '   return mask;\n}\n#endif'
    edit(vbo, anchor, '   p9_group(separate - size);\n' + anchor)
    anchor = 'unsigned drawid = drawid_offset;'
    edit(vbo, anchor, anchor + '''
   extern unsigned p9_mode(void);
   extern void p9_draw(unsigned, unsigned, unsigned, unsigned);
   unsigned t0 = __builtin_ia32_rdtsc();
   bool changed = false;''')
    if not repeat:
        anchor = '!(info->index_size && ((nv50->vb_elt_limit + 64) < draws[0].count));'
        edit(vbo, anchor, anchor + '''
   if (p9_mode() == 3 && info->index_size && info->index_bounds_valid &&
       nv50->vbo_user && !indirect && num_draws == 1) {
      bool hint = draws[0].count <= (uint64_t)nv50->vb_elt_limit + 16;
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
   p9_draw((unsigned)__builtin_ia32_rdtsc() - t0, validation, fifo, changed);''')
    bo = src/'gallium/drivers/nouveau/nouveau_buffer.c'
    anchor = '   memcpy(nv->scratch.map + bgn, (const uint8_t *)data + base, size);'
    branch = '' if repeat else STREAM
    if not repeat:
        edit(bo, '/* Copy data to a scratch buffer and return address & bo the data resides in. */',
             '#include <emmintrin.h>')
    edit(bo, anchor, '''   extern unsigned p9_mode(void);
   extern void p9_copy(unsigned, unsigned, unsigned);
   unsigned start = __builtin_ia32_rdtsc();
   unsigned streamed = 0;
''' + branch + anchor + '''
   p9_copy(size, (unsigned)__builtin_ia32_rdtsc() - start, streamed);''')


# Test-only streaming stores. Keep short writes cached and finish each full
# cache-line stream before a kick can make the scratch storage GPU-visible.
STREAM = r'''
   if (p9_mode() == 2 && size >= 1024) {
      uint8_t *dst = nv->scratch.map + bgn;
      const uint8_t *src = (const uint8_t *)data + base;
      unsigned off = -(uintptr_t)dst & 63u;
      memcpy(dst, src, off);
      for (; off + 64 <= size; off += 64) {
         for (unsigned j = 0; j < 64; j += 16)
            _mm_stream_si128((__m128i *)(dst + off + j),
                             _mm_loadu_si128((const __m128i *)(src + off + j)));
      }
      _mm_sfence();
      memcpy(dst + off, src + off, size - off);
      streamed = size;
   } else
'''


if __name__ == '__main__':
    instrument(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3] == 'repeat')
