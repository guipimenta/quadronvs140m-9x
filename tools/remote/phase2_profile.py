"""Add vertex work counters to a disposable Phase 2 HAL build."""
import argparse
from pathlib import Path
import struct

import phase1_profile as p1

ROW = struct.Struct("<qqq11I")
FIELDS = p1.FIELDS + "tl_draws tl_indexed references transformed".split()


def instrument(tree):
    p1.instrument(tree)
    def replace(file, anchor, new):
        p = tree / file
        text = p.read_text()
        if text.count(anchor) != 1:
            raise ValueError(f"{file}: missing or ambiguous {anchor}")
        p.write_text(text.replace(anchor, new))

    replace("mesa3d_nuked.c", "} p1_row;",
            "    DWORD tl_draws, tl_indexed, references, transformed;\n} p1_row;")
    replace("mesa3d_draw.c", "p->draw = ctx->tl_draw;",
            "p->draw = ctx->tl_draw;\n\t\t\tP1.transformed++;")
    replace("mesa3d_draw.c", "fa->xyzw = (const BYTE *)ctx->tl_position;",
            "P1.tl_draws++;\n\tP1.tl_indexed += indices != NULL;\n\tP1.references += count;\n"
            "\tfa->xyzw = (const BYTE *)ctx->tl_position;")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", type=Path)
    instrument(parser.parse_args().tree)
