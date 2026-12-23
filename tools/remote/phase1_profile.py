r"""Instrument a disposable, patched vmhal9x source tree for T61 measurements.

Run once on each tree before make vmhal3d.dll (CODENUKED=1). The test DLL
appends 64 color readbacks at a time to C:\remote\p1frames.bin. Unflushed tail
records are deliberately discarded. No glFinish is added. Use gdrive for input marks.
"""
import argparse
from pathlib import Path
import re
import struct

ROW = struct.Struct("<qqq7I")
FIELDS = "qpc frequency readback_ticks tick_ms draws uploads updates combines width height".split()

HEADER = r"""
/* Benchmark only. Single-render-thread GTA III, one buffer per process. */
#pragma pack(push, 1)
typedef struct {
    LARGE_INTEGER qpc, frequency, readback;
    DWORD tick, draws, uploads, updates, combines, width, height;
} p1_row;
#pragma pack(pop)
static p1_row p1_buf[64];
static unsigned p1_index;
#define P1 p1_buf[p1_index]
static void p1_record(DWORD w, DWORD h, LARGE_INTEGER start)
{
    QueryPerformanceCounter(&P1.qpc);
    P1.readback.QuadPart = P1.qpc.QuadPart - start.QuadPart;
    QueryPerformanceFrequency(&P1.frequency);
    P1.tick = GetTickCount();
    P1.width = w;
    P1.height = h;
    if(++p1_index == 64) {
        HANDLE log = CreateFileA("C:\\remote\\p1frames.bin", GENERIC_WRITE, FILE_SHARE_READ,
            NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if(log != INVALID_HANDLE_VALUE) {
            DWORD n;
            SetFilePointer(log, 0, NULL, FILE_END);
            WriteFile(log, p1_buf, sizeof(p1_buf), &n, NULL);
            CloseHandle(log);
        }
        p1_index = 0;
        memset(p1_buf, 0, sizeof(p1_buf));
    }
}
"""


def instrument(root):
    if "p1_record(" in (root / "mesa3d_nuked.c").read_text():
        raise ValueError("already instrumented")

    def edit(name, transform):
        path = root / name
        original = path.read_text()
        changed = transform(original)
        if original == changed:
            raise ValueError("unexpected source " + name)
        path.write_text(changed)

    def once(s, anchor, replacement):
        if s.count(anchor) != 1:
            raise ValueError(anchor)
        return s.replace(anchor, replacement)

    def counters(s):
        # Preserve single-statement if/else in both indexed draw macros.
        return re.sub(r"(?m)^(\s*)(entry->proc.pgl(?:Begin|DrawArrays|DrawElements)\()",
                      r"\1P1.draws++, \2", s)

    def state(s):
        s = once(counters(s), 'TRACE("ApplyTextureState', 'P1.updates++;\n\tTRACE("ApplyTextureState')
        return once(s, 'GLint color_fn = GL_REPLACE;', 'P1.combines++;\n\tGLint color_fn = GL_REPLACE;')

    def uploads(s):
        read = "GL_CHECK(entry->proc.pglReadPixels(0, 0, ctx->state.sw, ctx->state.sh, format, type, dst));"
        s = once(s, read + "\n\n\tif(row_length)", "LARGE_INTEGER start_p1;\n\tQueryPerformanceCounter(&start_p1);\n\t"
                 + read + "\n\tp1_record(ctx->state.sw, ctx->state.sh, start_p1);\n\n\tif(row_length)")
        a = s.index('MesaBufferTextureLoad(mesa3d_ctx_t *ctx,')
        rest, n = re.subn(r"(?m)^([ \t]*)(GL_CHECK\(entry->proc.pgl(?:Compressed)?TexImage2D\()",
                          r"\1P1.uploads++;\n\1\2", s[a:])
        if n != 3:
            raise ValueError("texture upload sites changed")
        return s[:a] + rest

    edit("mesa3d_nuked.c", lambda s: once(s, "#define NUKED_SKIP\n", "#define NUKED_SKIP\n" + HEADER))
    edit("mesa3d.c", state)
    for name in ("mesa3d_draw.c", "mesa3d_draw6.c"):
        edit(name, counters)
    edit("mesa3d_buffer.c", uploads)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", type=Path)
    args = parser.parse_args()
    instrument(args.tree)
