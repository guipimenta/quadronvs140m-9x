"""Measure stalls during color readback in a private build of the 3129 driver."""
import argparse
from pathlib import Path
import struct

import phase4_profile as p4
from phase4_profile import edit

COUNTS = p4.COUNTS + ["read_marks", "read_waits", "read_kicks", "read_bo_waits"]
TIMERS = p4.TIMERS + ["read_wait", "read_kick", "read_bo_wait"]
EXTRA = COUNTS + [f + "_cycles" for f in TIMERS]
FIELDS = p4.p3.FIELDS + EXTRA
ROW = struct.Struct("<qqq" + str(len(FIELDS) - 3) + "I")


def instrument(mesa, drv, hal, kib_words):
    p4.instrument_mesa(mesa, drv, EXTRA)
    p4.instrument_hal(hal, EXTRA)
    shim = drv / "nvshim.c"
    # Look up the marker outside the HAL's timed region. No additional GL calls.
    edit(hal / "mesa3d_buffer.c", "LARGE_INTEGER start_p1;", """
    typedef void (__cdecl *mark_read_t)(void);
    mark_read_t mark_read = (mark_read_t)GetProcAddress(entry->lib, "p5_begin");
    if (mark_read) mark_read();
    LARGE_INTEGER start_p1;""")
    with (mesa / "mesa3d.mingw.def").open("a") as output:
        output.write("    p5_begin\n")
    edit(shim, "extern unsigned p4_in_draw;", """extern unsigned p4_in_draw;
static unsigned p5_reading;
void __cdecl p5_begin(void) {
    p5_reading = 1;
    ++p4.read_marks;
}""")
    edit(shim, "if (size == sizeof(p4))", "p5_reading = 0;\n    if (size == sizeof(p4))")
    edit(shim, "p4.seqwait_cycles += p4_cost;", """p4.seqwait_cycles += p4_cost;
    if (p5_reading) {
        ++p4.read_waits;
        p4.read_wait_cycles += p4_cost;
    }""")
    edit(shim, "p4.kick_cycles += p4_elapsed;", """p4.kick_cycles += p4_elapsed;
    if (p5_reading) {
        ++p4.read_kicks;
        p4.read_kick_cycles += p4_elapsed;
    }""")
    # Both nouveau_bo_map and nouveau_bo_wait use this sequence. Count only
    # actual stalls after polling, excluding already completed fences.
    anchor = "g_st_wait_map++; shim_wait_seq(b->busy_seq);"
    text = shim.read_text()
    if text.count(anchor) != 2:
        raise ValueError("unexpected BO wait paths")
    shim.write_text(text.replace(anchor, """unsigned before = p4.read_wait_cycles;
            unsigned count = p4.read_waits;
            g_st_wait_map++; shim_wait_seq(b->busy_seq);
            p4.read_bo_waits += p4.read_waits - count;
            p4.read_bo_wait_cycles += p4.read_wait_cycles - before;"""))
    if kib_words == 16:
        edit(shim, "strtoul(v, NULL, 0) : 8192;", "strtoul(v, NULL, 0) : 16384;")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("mesa", "drv", "hal"):
        parser.add_argument(key, type=Path)
    parser.add_argument("words", type=int, choices=(8, 16))
    args = parser.parse_args()
    instrument(args.mesa, args.drv, args.hal, args.words)
