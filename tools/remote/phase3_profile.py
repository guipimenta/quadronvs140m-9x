"""Instrument disposable 3128 and Phase 3 trees for the T61 GTA III test."""
import argparse
from pathlib import Path
import re
import struct

import phase1_profile as p1

EXTRA = "tsc refresh_ticks arrays_ticks submit_ticks reloads lookups pointers arrays".split()
FIELDS = p1.FIELDS + EXTRA
ROW = struct.Struct("<qqq15I")


def instrument(tree):
    p1.instrument(tree)

    def edit(name, old, new):
        file = tree / name
        s = file.read_text()
        if s.count(old) != 1:
            raise ValueError(f"{file}: expected one occurrence of {old}")
        file.write_text(s.replace(old, new))

    edit("mesa3d_nuked.c", "} p1_row;", "    DWORD " + ", ".join(EXTRA) + ";\n} p1_row;")
    # Low 32 bits are sufficient for a frame at T61 frequencies. Unsigned
    # subtraction handles a single rollover. No fences on the rendering path.
    edit("mesa3d_nuked.c", "static void p1_record", """
static inline DWORD p3_clock(void)
{
    DWORD lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return lo;
}
static void p1_record""")
    edit("mesa3d_nuked.c", "P1.tick = GetTickCount();",
         "P1.tick = GetTickCount();\n    P1.tsc = p3_clock();")
    edit("mesa3d.c", "NUKED_LOCAL void MesaDrawRefreshState(mesa3d_ctx_t *ctx)\n{",
         "NUKED_LOCAL void MesaDrawRefreshState(mesa3d_ctx_t *ctx)\n{\n\tDWORD p3_start = p3_clock();")
    end = "\n}\n\nNUKED_LOCAL void MesaDraw5("
    edit("mesa3d.c", end, "\n\tP1.refresh_ticks += p3_clock() - p3_start;" + end)
    edit("mesa3d.c", "if(ctx->state.tmu[i].reload)\n\t\t{",
         "if(ctx->state.tmu[i].reload)\n\t\t{\n\t\t\tP1.reloads++;")
    call = "surfex_get(ctx, ts->active_dxid, TRUE, FALSE);"
    edit("mesa3d.c", call, "(P1.lookups++, " + call[:-1] + ");")
    file = tree / "mesa3d_draw.c"
    s = file.read_text()
    s, n = re.subn(r"entry->proc\.pgl(Vertex|Normal|Color|TexCoord)Pointer\(",
                   r"P1.pointers++, entry->proc.pgl\1Pointer(", s)
    if n != 4:
        raise ValueError("unexpected client array setup")
    # FAST_DRAW_* issues one draw on success. Keep its if/else bodies intact.
    s, n = re.subn(r"if\(MesaFastArrays\(entry, ctx, &fa\)\)\{", r"""DWORD p3_before = p3_clock(); \\
    BOOL p3_fast = MesaFastArrays(entry, ctx, &fa); \\
    P1.arrays_ticks += p3_clock() - p3_before; \\
    if(p3_fast){ \\
        P1.arrays++; p3_before = p3_clock();""", s)
    if n != 2 or s.count("\t\tFAST_DRAW_END") != 2:
        raise ValueError("unexpected draw macros")
    file.write_text(s.replace("\t\tFAST_DRAW_END",
                              "\t\tP1.submit_ticks += p3_clock() - p3_before; \\\n\t\tFAST_DRAW_END"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", type=Path)
    instrument(parser.parse_args().tree)
