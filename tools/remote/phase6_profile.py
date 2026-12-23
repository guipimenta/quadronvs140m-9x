"""Add CPU timing around NV50 staging copies in a disposable Mesa9x build."""
import argparse
from pathlib import Path
import struct

from phase4_profile import edit

FIELDS = """qpc frequency tick_ms width height frame mode draws copies bytes
prepare kick drain transfer tail wait_before wait_copy boundary marker last
seen flags tsc""".split()
ROW = struct.Struct("<qq" + str(len(FIELDS) - 2) + "I")
MODES = (0, 0, 1, 1, 2, 2, 0, 2, 1)


class Both:
    """The common 100-byte prefix is followed by staging-blit counters."""
    FIELDS = FIELDS + ["blit_prepare", "blit_kick", "blit_wait"]
    ROW = struct.Struct("<qq" + str(len(FIELDS) - 2) + "I")


def instrument(mesa, drv, location="copy"):
    root = mesa / "mesa-25.1.x/src"
    nv = root / "gallium/drivers/nouveau/nv50"
    transfer = nv / "nv50_transfer.c"
    shim = drv / "nvshim.c"
    # Color-only readback at the GL entry points used by vmhal3d.
    read = root / "mesa/main/readpix.c"
    for suffix in ("", "_no_error"):
        call = f"_mesa_ReadnPixelsARB{suffix}(x, y, width, height, format, type, INT_MAX,"
        call = next(line for line in read.read_text().splitlines() if call in line)
        if not call.endswith("pixels);"):
            call += "\n                                 pixels);"
        edit(read, call, """   extern void p6_begin(unsigned, unsigned);
   extern void p6_end(void);
   bool color = format == GL_RGB || format == GL_BGRA;
   if (color) p6_begin(width, height);
""" + call + """
   if (color) p6_end();""")
    edit(nv/"nv50_vbo.c", "unsigned drawid = drawid_offset;", """unsigned drawid = drawid_offset;
   extern void p6_draw(void);
   p6_draw();""")
    # Outside the transfer's ref/validate sequence. PUSH_KICK takes Mesa's
    # fence lock. The optional wait runs after that lock has been released.
    if location in ("entry", "both"):
        # Same NV50 submission path as PUSH_KICK, before a possible staging blit.
        state = root / "mesa/state_tracker/st_cb_readpixels.c"
        anchor = "   /* Validate state (to be sure we have up-to-date framebuffer surfaces)"
        edit(state, anchor, """   extern int p6_before(unsigned);
   extern void p6_after_kick(void);
   if (p6_before(0))
      pipe->flush(pipe, NULL, 0);
   p6_after_kick();

""" + anchor)
        blit = "   st->pipe->blit(st->pipe, &blit);"
        edit(state, blit, "   extern void p6_blit(void);\n   p6_blit();\n" + blit)
        boundary = """      extern void p6_copy_size(unsigned);
      p6_copy_size(size * tx->base.box.depth);"""
        if location == "both":
            boundary += """
      extern int p6_before_blit_kick(void);
      extern void p6_after_blit_kick(void);
      if (p6_before_blit_kick()) {
         PUSH_KICK(nv50->base.pushbuf);
         p6_after_blit_kick();
      }"""
    else:
        boundary = """      extern int p6_before(unsigned);
      extern void p6_after_kick(void);
      if (p6_before(size * tx->base.box.depth))
         PUSH_KICK(nv50->base.pushbuf);
      p6_after_kick();"""
    anchor = "      unsigned base = tx->rect[0].base;"
    edit(transfer, anchor, boundary + "\n" + anchor)
    edit(transfer, "   ret = BO_MAP(nv50->base.screen, tx->rect[1].bo, flags, nv50->base.client);",
         """   ret = BO_MAP(nv50->base.screen, tx->rect[1].bo, flags, nv50->base.client);
   if (!ret && (usage & PIPE_MAP_READ)) {
      extern void p6_mapped(void);
      p6_mapped();
   }""")
    edit(shim, "static void shim_fence_poll(void)", """static inline uint32_t p6_now(void);
static void p6_progress(void);
static void p6_waited(uint32_t);
static void shim_fence_poll(void)""")
    edit(shim, "g_seq_done = v;\n", "g_seq_done = v;\n        p6_progress();\n")
    edit(shim, "g_seq_done = v; continue;", "g_seq_done = v; p6_progress(); continue;")
    edit(shim, "g_st_wait_n++;", "g_st_wait_n++;\n    uint32_t p6_t = p6_now();")
    edit(shim, "g_st_wait_ms += GetTickCount() - t0;", """p6_waited(p6_t);
    g_st_wait_ms += GetTickCount() - t0;
""")
    anchor = "static int      g_kick_src = 0;"
    define = "#define P6_ENTRY\n" if location != "copy" else ""
    if location == "both":
        define += "#define P6_BOTH\n"
    edit(shim, anchor, define + Path(__file__).with_name("phase6_timing.h").read_text() + anchor)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mesa", type=Path)
    parser.add_argument("driver", type=Path)
    parser.add_argument("location", choices=("copy", "entry", "both"), nargs="?", default="copy")
    args = parser.parse_args()
    instrument(args.mesa, args.driver, args.location)
