"""Test package 3136-test1 = release 3135 + the direct Direct3D 8 path. Run in pkg/rel after unpacking nvmini-3135.zip there."""
from pathlib import Path
import re, shutil, zipfile, hashlib
D=Path('driver'); P=Path('..')
for f in ('mesa3d.dll','nvd3d8.dll','nvnine8.dll'): shutil.copy(P/'dlls'/f,D/f)
Z=zipfile.ZipFile('../../../smart-clock/nvmini-3135.zip')
def old(n): return Z.read('driver/'+n).decode('ascii').replace('\r\n','\n')
def put(n,s): (D/n).write_bytes(s.replace('\n','\r\n').encode('ascii'))
v=old('VERSION.txt')
a='Build: 3135  (3135 = '
assert v.count(a)==1
v=v.replace(a,'''Build: 3136-test1  (TEST, not a release. 3136-test1 = Direct3D 8 programs draw straight on the GPU: new nvd3d8.dll (picks the way for each program) and nvnine8.dll (d3d8to9 + Mesa Nine + nv50, no OpenGL in between), mesa3d.dll with fewer constant uploads and state checks per draw, 64 KiB texture pages, and three corrections (depth buffer still in use by the GPU, long command packets, indexed draws cut in two). nvmini.vxd, nvmini.drv, vmhal9x.dll and vmhal3d.dll are those of 3135 and report 3135. 3135 = ''')
a='  mesa3d.dll   - Mesa9x 25.1.6'
assert v.count(a)==1
v=v.replace(a,'''  nvd3d8.dll   - what Direct3D 8 programs load instead of d3d8.dll (3136-test1)
  nvnine8.dll  - Direct3D 8 on Mesa Nine, uses mesa3d.dll (3136-test1)
  d3d8-off.reg, d3d8-on.reg - switch the direct path off and on (3136-test1)
'''+a)
put('VERSION.txt',v)
i=old('INSTALL.txt'); a='Build 3135 - FAST GPU CLOCKS'
assert i.count(a)==1
i=i.replace(a,'''Build 3136-test1 - DIRECT3D 8 GAMES DRAW STRAIGHT ON THE GPU (TEST, NOT A RELEASE)
From 3135:
1. Back up C:\\WINDOWS\\SYSTEM\\mesa3d.dll. Close all games.
2. Copy mesa3d.dll, nvd3d8.dll and nvnine8.dll to C:\\WINDOWS\\SYSTEM.
3. Import d3d8-on.reg (double-click). No restart is needed.
Nothing goes into the game folders. Do not rename or delete Microsoft's d3d8.dll.
From an earlier build or a new setup: follow the steps at the top of this file with
this package; the installer sets everything up.
- Measured on the T61: GTA 3 at 800x600 runs at 61 fps instead of 43 (test route).
- Direct3D 8 programs also get vertex and pixel shaders, bump mapping, cube and volume
  textures and 2x/4x multisampling. Shaders need d3dx9_31.dll from DirectX 9.0c.
- If the direct path cannot use the GPU, for example because another 3D program is
  running, the program gets Microsoft's d3d8.dll as before. C:\\nvd3d8.log lists which
  way each program got.
- Direct3D 7 and older and OpenGL games do not use the direct path. They only get the
  new mesa3d.dll.
- To switch it off: import d3d8-off.reg. For one program only, in the registry:
  HKEY_LOCAL_MACHINE\\Software\\vmdisp9x\\apps\\GAME.EXE\\d3d8, string "path" = "system".
- To go back to 3135: import d3d8-off.reg, copy your backup of mesa3d.dll back, delete
  nvd3d8.dll and nvnine8.dll.

'''+a)
put('INSTALL.txt',i)
for f in sorted(D.glob('*')):
    if f.suffix in ('.txt','.reg','.inf','.bat'):
        b=f.read_bytes(); assert b.count(b'\n')==b.count(b'\r\n') and b.isascii(),f
Z2=zipfile.ZipFile('nvmini-3136-test1.zip','w',zipfile.ZIP_DEFLATED,compresslevel=6)
for f in sorted(D.rglob('*')): Z2.write(f,f.as_posix())
Z2.close()
same=[n for n in Z.namelist() if not n.endswith('/') and (Path(n)).read_bytes()==Z.read(n)]
print('new or changed:',sorted(f.as_posix()[7:] for f in D.rglob('*') if f.is_file() and f.as_posix() not in same)); print(Path('nvmini-3136-test1.zip').stat().st_size,hashlib.sha256(Path('nvmini-3136-test1.zip').read_bytes()).hexdigest()[:16])
