"""Toggle clean sampler reuse in an otherwise identical test-only 3129 HAL."""
from pathlib import Path
import struct
import sys

import phase1_profile as p1
from phase4_profile import edit

FIELDS = p1.FIELDS + 'frame mode defaults filters texgen'.split()
ROW = struct.Struct('<qqq12I')
ORDER = (0,0,1,1,0,1,1,0,0,0,1,0,0,1,1,1)


def instrument(tree):
    p1.instrument(tree)
    src = tree/'mesa3d_nuked.c'
    edit(src, 'DWORD tick, draws, uploads, updates, combines, width, height;',
         'DWORD tick, draws, uploads, updates, combines, width, height;\n'
         '    DWORD frame, mode, defaults, filters, texgen;')
    anchor = 'static void p1_record('
    edit(src, anchor, '''static unsigned current_frame;
static BOOL use_sampler(void)
{
    static const BYTE order[16] = {''' + ','.join(map(str, ORDER)) + '''};
    return order[current_frame & 15] ^ ((current_frame >> 4) & 1);
}
''' + anchor)
    edit(src, 'P1.height = h;', '''P1.height = h;
    P1.mode = use_sampler();
    P1.frame = current_frame++;''')
    edit(src, 'p1frames.bin', 'p10hal.bin')
    core = tree/'mesa3d.c'
    edit(core, 'if(ctx->texgen_count[tmu] == num_coords + 1)\n		return;',
         'if(use_sampler() && ctx->texgen_count[tmu] == num_coords + 1)\n'
         '	{ P1.texgen++; return; }')
    edit(core, 'if(!bound)\n	{\n		GL_CHECK(entry->proc.pglActiveTexture',
         'if(!use_sampler() || !bound)\n	{\n		GL_CHECK(entry->proc.pglActiveTexture')
    edit(core, 'if(!tex->gltex || tex->filter_name', 'if(!use_sampler() || !tex->gltex || tex->filter_name')
    edit(core, 'tex->mag_filter = filter_mag;\n		}', 'tex->mag_filter = filter_mag;\n		}\n		else P1.filters++;')
    edit(tree/'mesa3d_buffer.c', 'if(!direct)\n	{\n		se->tex->filter_name',
         'if(use_sampler() && direct) P1.defaults++;\n	else\n	{\n		se->tex->filter_name')


if __name__ == '__main__':
    instrument(Path(sys.argv[1]))
