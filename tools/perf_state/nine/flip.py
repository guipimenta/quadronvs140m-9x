"""Isolated FLIP experiment. Inputs are the untouched, already built direct16 trees."""
from pathlib import Path
import subprocess as sp
import sys
import difflib

src,out = [Path(a).resolve() for a in sys.argv[1:]]
out.mkdir()
sp.run(['cp','-a','--reflink=auto',src/'mesa',src/'direct.mk',out],check=True)
swap='mesa-25.1.x/src/gallium/frontends/nine/swapchain9.c'
path=out/'mesa'/swap
orig=path.read_text()
def one(s,a,b):
    assert s.count(a)==1
    return s.replace(a,b)
s=one(orig,'                  pParams->SwapEffect == D3DSWAPEFFECT_DISCARD &&',
    '''                  (pParams->SwapEffect == D3DSWAPEFFECT_DISCARD ||
                   pParams->SwapEffect == D3DSWAPEFFECT_FLIP) &&''')
s=one(s,'''    if (!This->present_buffers[0] &&
        (target_width != resource->width0 || target_height != resource->height0)) {''',
'''    /* A FLIP back buffer rotates back to the application. If a software
     * cursor or driver HUD appears, composite on a separate copy instead. */
    struct NineDevice9 *overlay_device = This->base.device;
    BOOL overlay_copy = This->params.SwapEffect == D3DSWAPEFFECT_FLIP &&
        (overlay_device->hud ||
         (overlay_device->cursor.software && overlay_device->cursor.visible &&
          overlay_device->cursor.w));
    if (!This->present_buffers[0] &&
        (overlay_copy || target_width != resource->width0 || target_height != resource->height0)) {''')
s=one(s,'''                    D3DWindowBuffer_release(This, new_handles[i]);
            }
        } else {''','''                    D3DWindowBuffer_release(This, new_handles[i]);
            }
            if (overlay_copy)
                return D3DERR_OUTOFVIDEOMEMORY;
        } else {''')
path.write_text(s)
(out/'flip.patch').write_text(''.join(difflib.unified_diff(orig.splitlines(True),s.splitlines(True),'a/'+swap,'b/'+swap)))
sp.run(['make','-f','../direct.mk','-W',swap,'-j4','mesa89.dll'],cwd=out/'mesa',check=True)
sp.run(['cp',out/'mesa/mesa89.dll',out/'d3d8.dll'],check=True)
assert ('host' in src.name)==(b'NINE_PROBE_NOMODE' in (out/'d3d8.dll').read_bytes())
if 'host' in src.name:
    cube=one((src/'cube.c').read_text(),'pp.SwapEffect = D3DSWAPEFFECT_DISCARD;', 'pp.SwapEffect = full ? D3DSWAPEFFECT_FLIP : D3DSWAPEFFECT_DISCARD;')
    (out/'cube.c').write_text(cube)
    sp.run(['i686-w64-mingw32-gcc','-O2','-s','cube.c','-ld3d8','-lgdi32','-o','cube.exe'],cwd=out,check=True)
    sp.run(['cp',src/'direct16/mesa3d.dll',out],check=True)
