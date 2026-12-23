"""Add single-threaded per-readback measurements to disposable Mesa and HAL trees."""
import argparse
from pathlib import Path
import struct

import phase3_profile as p3

COUNTS = """nv_draws indexed fifo_draws fifo_vertices scratch_calls scratch_bytes
generic_bytes validate_calls texture_calls array_calls kicks kick_words waits
fence_calls draw_waits""".split()
TIMERS = """tracker nv_draw validate nv_tex nv_arrays nv_const refs fifo scratch
generic kick scan flush seqwait fence draw_wait draw_kick""".split()
EXTRA = COUNTS + [f + "_cycles" for f in TIMERS]
FIELDS = p3.FIELDS + EXTRA
ROW = struct.Struct("<qqq" + str(len(FIELDS)-3) + "I")


def edit(path, old, new):
    s = path.read_text()
    if s.count(old) != 1:
        raise ValueError(f"{path}: expected exactly one {old!r}")
    path.write_text(s.replace(old, new))


def instrument_hal(tree, extra=EXTRA):
    p3.instrument(tree)
    # Scope the experimental Mesa DLL to the test HAL. Do not replace the ICD.
    edit(tree/"mesa3d.c", '#define MESA_LIB_SW_NAME "mesa3d.dll"',
         r'#define MESA_LIB_SW_NAME "C:\\REMOTE\\p4mesa.dll"')
    main = tree/"mesa3d_nuked.c"
    edit(main, "} p1_row;", f"    DWORD internal[{len(extra)}];\n}} p1_row;")
    edit(main, "static void p1_record(", """
typedef void (__cdecl *p4_read_t)(DWORD *, unsigned);
static void p1_record(HMODULE module, """)
    edit(main, "P1.tsc = p3_clock();", """P1.tsc = p3_clock();
    p4_read_t read_stats = (p4_read_t)GetProcAddress(module, "p4_read");
    if (read_stats) read_stats(P1.internal, sizeof(P1.internal));""")
    edit(tree/"mesa3d_buffer.c", "p1_record(ctx->state.sw,", "p1_record(entry->lib, ctx->state.sw,")


def instrument_mesa(tree, drv, extra=EXTRA):
    root = tree/"mesa-25.1.x/src"
    nv = root/"gallium/drivers/nouveau"
    vbo = nv/"nv50/nv50_vbo.c"
    state = nv/"nv50/nv50_state_validate.c"
    bo = nv/"nouveau_buffer.c"
    fence = nv/"nouveau_fence.c"
    tracker = root/"mesa/state_tracker/st_draw.c"
    generic = root/"gallium/auxiliary/util/u_vbuf.c"
    shim = drv/"nvshim.c"
    header = """
struct p4_stats {
    unsigned """ + ", ".join(extra) + """;
};
extern struct p4_stats p4;
extern unsigned p4_in_draw;
static inline unsigned p4_time(void) {
    unsigned lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return lo;
}
"""
    for file in [vbo, state, bo, fence, tracker, generic, shim]:
        file.write_text(header + file.read_text())

    def wrap(path, call, field):
        edit(path, call, f"""do {{
      unsigned p4_t = p4_time();
      {call}
      p4.{field}_cycles += p4_time() - p4_t;
   }} while (0);""")

    with (tree/"mesa3d.mingw.def").open("a") as output:
        output.write("\n    p4_read\n")
    with shim.open("a") as output:
        output.write("""
struct p4_stats p4;
unsigned p4_in_draw;
void __cdecl p4_read(void *out, unsigned size) {
    if (size == sizeof(p4)) memcpy(out, &p4, size);
    memset(&p4, 0, sizeof(p4));
}
""")
    wrap(tracker, "st_validate_state(st, state_mask);", "tracker")
    edit(vbo, "unsigned drawid = drawid_offset;", """unsigned drawid = drawid_offset;
   unsigned p4_begin = p4_time();
   ++p4_in_draw;
   ++p4.nv_draws;
   p4.indexed += info->index_size != 0;""")
    edit(vbo, "nv50_state_validate_3d(nv50, ~0);", """unsigned p4_before = p4_time();
   nv50_state_validate_3d(nv50, ~0);
   p4.validate_cycles += p4_time() - p4_before;
   ++p4.validate_calls;
   if (nv50->vbo_fifo) {
      ++p4.fifo_draws;
      p4.fifo_vertices += draws[0].count;
   }""")
    wrap(vbo, "nv50_push_vbo(nv50, info, indirect, &draws[0]);", "fifo")
    edit(vbo, "nouveau_bufctx_reset(nv50->bufctx_3d, NV50_BIND_3D_INDEX);",
         """nouveau_bufctx_reset(nv50->bufctx_3d, NV50_BIND_3D_INDEX);
   --p4_in_draw;
   p4.nv_draw_cycles += p4_time() - p4_begin;""")
    edit(state, "if (state_mask & validate->states)\n            validate->func(nv50);",
         """if (state_mask & validate->states) {
            unsigned p4_t = p4_time();
            validate->func(nv50);
            unsigned elapsed = p4_time() - p4_t;
            if (validate->func == nv50_validate_textures ||
                validate->func == nv50_validate_samplers) {
               ++p4.texture_calls;
               p4.nv_tex_cycles += elapsed;
            } else if (validate->func == nv50_vertex_arrays_validate) {
               ++p4.array_calls;
               p4.nv_arrays_cycles += elapsed;
            } else if (validate->func == nv50_constbufs_validate)
               p4.nv_const_cycles += elapsed;
         }""")
    edit(state, "ret = PUSH_VAL(nv50->base.pushbuf);",
         """unsigned p4_refs = p4_time();
   ret = PUSH_VAL(nv50->base.pushbuf);
   p4.refs_cycles += p4_time() - p4_refs;""")
    edit(bo, "memcpy(nv->scratch.map + bgn, (const uint8_t *)data + base, size);",
         """unsigned p4_copy = p4_time();
   memcpy(nv->scratch.map + bgn, (const uint8_t *)data + base, size);
   p4.scratch_cycles += p4_time() - p4_copy;
   ++p4.scratch_calls;
   p4.scratch_bytes += size;""")
    edit(generic, "if (u_vbuf_upload_buffers(mgr, start_vertex, num_vertices,",
         """unsigned p4_before = p4_time();
         if (u_vbuf_upload_buffers(mgr, start_vertex, num_vertices,""")
    edit(generic, 'debug_warn_once("u_vbuf_upload_buffers() failed");\n            goto cleanup;\n         }',
         '''debug_warn_once("u_vbuf_upload_buffers() failed");
            goto cleanup;
         }
         p4.generic_cycles += p4_time() - p4_before;''')
    for size in ["size", "end - start"]:
        edit(generic, f"u_upload_data(mgr->pipe->stream_uploader,\n" +
             ("                       " if size == "size" else "                    ") +
             "mgr->has_signed_vb_offset ? 0 : " + ("offset," if size == "size" else "start,"),
             f"p4.generic_bytes += {size};\n      u_upload_data(mgr->pipe->stream_uploader,\n                    mgr->has_signed_vb_offset ? 0 : " +
             ("offset," if size == "size" else "start,"))
    edit(fence, "bool res = _nouveau_fence_wait(fence, debug);", """++p4.fence_calls;
   unsigned p4_wait = p4_time();
   bool res = _nouveau_fence_wait(fence, debug);
   p4.fence_cycles += p4_time() - p4_wait;""")
    edit(shim, "g_st_wait_n++;", """g_st_wait_n++;
    unsigned p4_wait = p4_time();
    ++p4.waits;""")
    edit(shim, "g_st_wait_ms += GetTickCount() - t0;", """g_st_wait_ms += GetTickCount() - t0;
    unsigned p4_cost = p4_time() - p4_wait;
    p4.seqwait_cycles += p4_cost;
    if (p4_in_draw) { ++p4.draw_waits; p4.draw_wait_cycles += p4_cost; }""")
    wrap(shim, "shim_kick_scan(p->buf, count, 0);", "scan")
    wrap(shim, "push_flush_refs(p);", "flush")
    edit(shim, "g_st_kc[2] += shim_tsc() - t;", """g_st_kc[2] += shim_tsc() - t;
    unsigned p4_elapsed = p4_time() - (unsigned)t;
    ++p4.kicks;
    p4.kick_words += count;
    p4.kick_cycles += p4_elapsed;
    if (p4_in_draw) p4.draw_kick_cycles += p4_elapsed;""")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mesa", type=Path)
    parser.add_argument("drv", type=Path)
    parser.add_argument("hal", type=Path)
    args = parser.parse_args()
    instrument_mesa(args.mesa, args.drv)
    instrument_hal(args.hal)
