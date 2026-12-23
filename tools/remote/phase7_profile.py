"""Compare NV50 staging strategies in a disposable Mesa build."""
from pathlib import Path
import sys
import struct

from phase4_profile import edit

FIELDS = """qpc frequency tick_ms width height frame mode draws path address source pitch
read_cycles map_cycles wait_cycles check errors tsc""".split()
ROW = struct.Struct("<qq16I")

HEADER = r'''
/* Only for single-threaded GTA III profiling. */
#pragma pack(push, 1)
struct p7_row {
   LARGE_INTEGER qpc, frequency;
   unsigned tick, width, height, frame, mode, draws, path, address, source, pitch;
   unsigned read_cycles, map_cycles, wait_cycles, check, errors, tsc;
};
#pragma pack(pop)
static struct p7_row p7_rows[16];
static unsigned p7_index, p7_frame, p7_start, p7_active, p7_reference;
#define P7 p7_rows[p7_index]
unsigned p7_mode(void) { return p7_active && !p7_reference ? P7.mode : 0; }
void p7_draw(void) { if (!p7_active) ++P7.draws; }
void p7_begin(unsigned w, unsigned h) {
   static const unsigned modes[9] = {0,0,1,1,2,2,0,2,1};
   P7.width = w; P7.height = h;
   P7.frame = p7_frame++;
   P7.mode = modes[P7.frame % 9];
   p7_active = 1;
   p7_start = (unsigned)shim_tsc();
}
unsigned p7_check(void) {
   /* Compare the exact same full frame against the old tiled path.
    * Keep the extra work identifiable in every timing report. */
   if (p7_mode() && (P7.frame < 40 || P7.frame % 64 < 3)) {
      p7_reference = 1;
      P7.check = 1;
      return 1;
   }
   return 0;
}
void p7_checked(unsigned errors) {
   P7.errors = errors;
   p7_reference = 0;
}
void p7_map(unsigned path, unsigned addr, unsigned src, unsigned pitch, unsigned cycles) {
   if (p7_active && !p7_reference) {
      P7.path = path; P7.address = addr; P7.source = src; P7.pitch = pitch;
      P7.map_cycles += cycles;
   }
}
void p7_end(void) {
   P7.tsc = (unsigned)shim_tsc();
   P7.read_cycles = P7.tsc - p7_start;
   p7_active = 0;
   QueryPerformanceCounter(&P7.qpc);
   QueryPerformanceFrequency(&P7.frequency);
   P7.tick = GetTickCount();
   if (++p7_index == 16) {
      HANDLE f = CreateFileA("C:\\REMOTE\\p7frames.bin", GENERIC_WRITE, FILE_SHARE_READ,
         NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
      if (f != INVALID_HANDLE_VALUE) {
         DWORD n;
         SetFilePointer(f, 0, NULL, FILE_END);
         WriteFile(f, p7_rows, sizeof(p7_rows), &n, NULL);
         CloseHandle(f);
      }
      p7_index = 0;
      memset(p7_rows, 0, sizeof(p7_rows));
   }
}
#undef P7
'''


def instrument_reads(src):
    for suffix in ('', '_no_error'):
        read = src/'mesa/main/readpix.c'
        start = f'_mesa_ReadnPixelsARB{suffix}(x, y, width, height, format, type, INT_MAX,'
        text = read.read_text()
        idx = text.index(start)
        call = text[idx:text.index(');', idx)+2]
        edit(read, call, '''extern void p7_begin(unsigned, unsigned);
   extern void p7_end(void);
   bool color = format == GL_RGB || format == GL_BGRA;
   if (color) p7_begin(width, height);
   ''' + call + '''
   if (color) p7_end();''')


def instrument(tree, drv, repeat=False):
    src = tree/"mesa-25.1.x/src"
    nv = src/"gallium/drivers/nouveau/nv50"
    state = src/"mesa/state_tracker/st_cb_readpixels.c"
    shim = drv/"nvshim.c"
    header = HEADER
    if repeat:
        # Reverse the mode assignment in the second half of the cycle.
        header = header.replace('modes[9] = {0,0,1,1,2,2,0,2,1}',
                                'modes[18] = {0,0,2,2,0,2,2,2,0, 2,2,0,0,2,0,0,0,2}')
        header = header.replace('P7.frame % 9', 'P7.frame % 18')
    edit(shim, 'static void shim_wait_seq(uint32_t seq)', '''static __inline uint64_t shim_tsc(void);
''' + header + '''
static void shim_wait_seq(uint32_t seq)''')
    edit(shim, 'g_st_wait_n++;', 'g_st_wait_n++;\n    unsigned p7_t = (unsigned)shim_tsc();')
    edit(shim, 'g_st_wait_ms += GetTickCount() - t0;', '''if (p7_active && !p7_reference)
        p7_rows[p7_index].wait_cycles += (unsigned)shim_tsc() - p7_t;
    g_st_wait_ms += GetTickCount() - t0;''')
    edit(nv/'nv50_vbo.c', 'unsigned drawid = drawid_offset;', '''unsigned drawid = drawid_offset;
   extern void p7_draw(void);
   p7_draw();''')
    instrument_reads(src)

    if not repeat:
        edit(state, 'dst_templ.usage = PIPE_USAGE_STAGING;', '''dst_templ.usage = PIPE_USAGE_STAGING;
   extern unsigned p7_mode(void);
   if (p7_mode() == 2 && dst_format == PIPE_FORMAT_B5G6R5_UNORM)
      dst_templ.bind |= PIPE_BIND_LINEAR | PIPE_BIND_SHARED;''')
    edit(state, '   /* memcpy data into a user buffer */', '''   extern unsigned p7_check(void);
   extern void p7_checked(unsigned);
   if (format == GL_RGB && type == GL_UNSIGNED_SHORT_5_6_5 &&
       width == 640 && height == 480 && p7_check()) {
      struct pipe_resource *ref = blit_to_staging(st, rb,
         _mesa_fb_orientation(ctx->ReadBuffer) == Y_0_TOP, x, y, width, height,
         format, src_format, dst_format);
      struct pipe_transfer *other = NULL;
      unsigned bad = 0;
      uint8_t *expected = ref ? pipe_texture_map_3d(pipe, ref, 0, PIPE_MAP_READ,
         0, 0, 0, width, height, 1, &other) : NULL;
      if (expected) {
         for (int row = 0; row < height; ++row)
            bad += memcmp(map + row * tex_xfer->stride, expected + row * other->stride, width * 2) != 0;
         pipe_texture_unmap(pipe, other);
      } else bad = ~0u;
      pipe_resource_reference(&ref, NULL);
      p7_checked(bad);
   }

   /* memcpy data into a user buffer */''')

    if repeat:
        # The release patch has already been applied. Toggle only its
        # staging allocation. Record which map path actually ran.
        edit(nv/'nv50_miptree.c', '   if (pt->usage == PIPE_USAGE_STAGING',
             '''   extern unsigned p7_mode(void);
   if (p7_mode() == 2 && pt->usage == PIPE_USAGE_STAGING''')
        tx = nv/'nv50_transfer.c'
        edit(tx, '   size = tx->base.layer_stride;', '''   size = tx->base.layer_stride;
   extern void p7_map(unsigned, unsigned, unsigned, unsigned, unsigned);
   unsigned t = __builtin_ia32_rdtsc();''')
        for path, bo in [(0, 'tx->rect[1].bo'), (2, 'mt->base.bo')]:
            anchor = 'return ' + bo + '->map;'
            record = f'p7_map({path}, {bo}->offset, mt->base.address, tx->base.stride, (unsigned)__builtin_ia32_rdtsc() - t);'
            tx.write_text(tx.read_text().replace(anchor, record + '\n      ' + anchor))
        return

    edit(nv/'nv50_context.h', '   uint64_t compute_invocations;', '''   uint64_t compute_invocations;
   struct nouveau_bo *p7_cache;''')
    edit(nv/'nv50_context.c', '   util_unreference_framebuffer_state(&nv50->framebuffer);', '''   nouveau_bo_ref(NULL, &nv50->p7_cache);
   util_unreference_framebuffer_state(&nv50->framebuffer);''')
    tx = nv/'nv50_transfer.c'
    edit(tx, '   uint32_t nblocksy;', '   uint32_t nblocksy;\n   bool p7_reuse;')
    edit(tx, '   size = tx->base.layer_stride;', '''   size = tx->base.layer_stride;
   extern unsigned p7_mode(void);
   extern void p7_map(unsigned, unsigned, unsigned, unsigned, unsigned);
   const bool eligible = usage == PIPE_MAP_READ && level == 0 &&
      res->format == PIPE_FORMAT_B5G6R5_UNORM && box->depth == 1 &&
      !box->x && !box->y && !box->z && size == 640 * 480 * 2;
   unsigned path = 0, t = __builtin_ia32_rdtsc();
   if (eligible && p7_mode() == 2 && !nouveau_bo_memtype(mt->base.bo) &&
       mt->base.domain == NOUVEAU_BO_GART && mt->base.address == mt->base.bo->offset &&
       mt->level[0].offset == 0 && mt->base.address >= 0x20000000 &&
       mt->base.address < 0x40000000) {
      if (!BO_MAP(nv50->base.screen, mt->base.bo, NOUVEAU_BO_RD, nv50->base.client)) {
         tx->base.stride = mt->level[0].pitch;
         tx->base.layer_stride = box->height * tx->base.stride;
         *ptransfer = &tx->base;
         p7_map(2, mt->base.address, mt->base.address, tx->base.stride,
                (unsigned)__builtin_ia32_rdtsc() - t);
         return mt->base.bo->map;
      }
   }
   tx->p7_reuse = eligible && p7_mode() == 1;''')
    old = '''   ret = nouveau_bo_new(dev, NOUVEAU_BO_GART | NOUVEAU_BO_MAP, 0,
                        size * tx->base.box.depth, NULL, &tx->rect[1].bo);'''
    edit(tx, old, '''   if (tx->p7_reuse && nv50->p7_cache) {
      tx->rect[1].bo = nv50->p7_cache;
      nv50->p7_cache = NULL;
      path = 1;
      ret = 0;
   } else {
''' + old + '''
   }''')
    edit(tx, '   if (tx->rect[1].bo->map) {', '   if (!path && tx->rect[1].bo->map) {')
    edit(tx, '   *ptransfer = &tx->base;\n   return tx->rect[1].bo->map;', '''   *ptransfer = &tx->base;
   p7_map(path, tx->rect[1].bo->offset, mt->base.address, tx->base.stride,
          (unsigned)__builtin_ia32_rdtsc() - t);
   return tx->rect[1].bo->map;''')
    edit(tx, '   } else {\n      nouveau_bo_ref(NULL, &tx->rect[1].bo);', '''   } else if (tx->p7_reuse && !nv50->p7_cache &&
              tx->rect[1].bo->offset >= 0x20000000 && tx->rect[1].bo->offset < 0x40000000) {
      nv50->p7_cache = tx->rect[1].bo;
   } else {
      nouveau_bo_ref(NULL, &tx->rect[1].bo);''')


if __name__ == '__main__':
    instrument(Path(sys.argv[1]), Path(sys.argv[2]), "--repeat" in sys.argv[3:])
