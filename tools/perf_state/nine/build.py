"""Add a display timestamp ring to a private copy of the built Nine comparison."""
from pathlib import Path
import subprocess as sp
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
src, out = [Path(p).resolve() for p in sys.argv[1:3]]
out.mkdir()
sp.run(['cp','-a','--reflink=auto',src/'drv',src/'mesa',out],check=True)
sp.run(['sed','-i',f's@^NVDRV = .*@NVDRV = {out}/drv@',out/'mesa/mesa-25.1.x.mk'],check=True)
wgl=out/'mesa/mesa-25.1.x/src/gallium/targets/wgl/wgl.c'
s=wgl.read_text()
for at, addition in [
    ('extern void nvshim_frame_end(void);', '\n'+(HERE/'frame_times.h').read_text()+'\n'),
    ('++attempts;', '\n         ++n9_attempts;'),
    ('nvshim_frame_end();', '''
                     n9_frame(view_w, view_h,
                        res->format == PIPE_FORMAT_B5G6R5_UNORM ? 16 :
                        res->format == PIPE_FORMAT_B8G8R8X8_UNORM ? 32 : 0,
                        hda->bpp, view_x == 0 && view_y == 0 &&
                        !src_x && !src_y && view_w == (int)hda->width &&
                        view_h == (int)hda->height);'''),
    ('case DLL_PROCESS_DETACH:\n#ifdef GALLIUM_NOUVEAU', '\n      n9_save();')]:
    assert s.count(at)==1, at
    s=s.replace(at,at+addition)
wgl.write_text(s)
sp.run(['make','-j4','mesa3d.w98me.dll'],cwd=out/'mesa',check=True)
sp.run(['cp',out/'mesa/mesa3d.w98me.dll',out/'mesa3d.dll'],check=True)
assert b'N9TIME.BIN' in (out/'mesa3d.dll').read_bytes()
assert b'WARN pushbuf_data without a matching header' in (out/'mesa3d.dll').read_bytes()
sp.run(['python3','-I',ROOT/'tools/impcheck_win98.py',ROOT/'driver/build/step1/se',out/'mesa3d.dll'],check=True)
