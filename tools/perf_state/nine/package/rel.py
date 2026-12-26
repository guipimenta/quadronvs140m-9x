"""rel.py RELEASE_3136_ZIP DLLS OUT: package 3137 = release v3136 + the direct Direct3D 8 path. DLLS holds mesa3d.dll, nvd3d8.dll and nvnine8.dll."""
from pathlib import Path
import hashlib, os, shutil, subprocess, sys, zipfile
here=Path(__file__).resolve().parent; base,dlls,out=(Path(a).resolve() for a in sys.argv[1:4])
Z=zipfile.ZipFile(base); assert hashlib.sha256(base.read_bytes()).hexdigest().startswith('5e25fa3a7b309d19'), 'not the released nvmini-3136.zip'
shutil.rmtree(out,ignore_errors=True); out.mkdir(parents=True); Z.extractall(out); os.chdir(out); D=Path('driver')
for f in ('mesa3d.dll','nvd3d8.dll','nvnine8.dll'): shutil.copy(dlls/f,D/f)
for f in ('d3d8-on.reg','d3d8-off.reg'): shutil.copy(here/f,D/f)
for f in ('LICENSE_mesa.txt','LICENSE_d3d8to9.txt'): (D/f).write_bytes((here.parents[3]/'driver/mesa9x-bin'/f).read_text('ascii').replace('\n','\r\n').encode('ascii'))
subprocess.run(['patch','--batch','--binary','-F0','--no-backup-if-mismatch',D/'vmdisp9x.inf',here/'vmdisp9x-d3d8.patch'],check=True)
def old(n): return Z.read('driver/'+n).decode('ascii').replace('\r\n','\n')
def put(n,s): (D/n).write_bytes(s.replace('\n','\r\n').encode('ascii'))
v=old('VERSION.txt')
a='Build: 3136  (3136 = '
assert v.count(a)==1
v=v.replace(a,'''Build: 3137  (3137 = Direct3D 8 programs draw straight on the GPU: new nvd3d8.dll (picks the way for each program) and nvnine8.dll (d3d8to9 + Mesa Nine + nv50, no OpenGL in between), mesa3d.dll with fewer constant uploads and state checks per draw, 64 KiB texture pages, and three corrections (depth buffer still in use by the GPU, long command packets, indexed draws cut in two). nvmini.vxd, nvmini.drv, vmhal9x.dll and vmhal3d.dll are those of 3136. 3136 = ''')
a='  mesa3d.dll   - Mesa9x 25.1.6'
assert v.count(a)==1
v=v.replace(a,'''  nvd3d8.dll   - what Direct3D 8 programs load instead of d3d8.dll (3137)
  nvnine8.dll  - Direct3D 8 on Mesa Nine, uses mesa3d.dll (3137)
  d3d8-off.reg, d3d8-on.reg - switch the direct path off and on (3137)
  LICENSE_mesa.txt, LICENSE_d3d8to9.txt - licenses of the two open source parts
'''+a)
put('VERSION.txt',v)
i=old('INSTALL.txt'); a='Build 3136 - GAMES AND MODE CHANGES'
assert i.count(a)==1
i=i.replace(a,'''Build 3137 - DIRECT3D 8 GAMES DRAW STRAIGHT ON THE GPU
This is a full package. Close all games and back up every file you replace first.
- From 3136: copy mesa3d.dll, nvd3d8.dll and nvnine8.dll to C:\\WINDOWS\\SYSTEM, import
  d3d8-on.reg (double-click) and restart Windows.
- From 3134 or 3135: the same, and copy nvmini.vxd as well before you restart.
- Earlier builds or a new setup: follow the steps at the top of this file with this
  package; the installer sets everything up.
Nothing goes into the game folders. Do not rename or delete Microsoft's d3d8.dll.
- Measured on the T61: GTA 3 at 800x600 runs at about 61 fps instead of 43 (test route).
- Direct3D 8 programs also get vertex and pixel shaders, bump mapping, cube and volume
  textures and 2x/4x multisampling. Shaders need d3dx9_31.dll from DirectX 9.0c.
- If the direct path cannot use the GPU, for example because another 3D program is
  running, the program gets Microsoft's d3d8.dll as before. C:\\nvd3d8.log lists which
  way each program got.
- Direct3D 7 and older and OpenGL games do not use the direct path. They only get the
  new mesa3d.dll.
- Not tested with this build: a new setup through the Windows installer, Half-Life, Soldier
  of Fortune. Both games ran with the test version before it. Other Direct3D 8 games than
  GTA 3 were not tried.
- To switch it off: import d3d8-off.reg. For one program only, in the registry:
  HKEY_LOCAL_MACHINE\\Software\\vmdisp9x\\apps\\GAME.EXE\\d3d8, string "path" = "system".
- To go back to 3136: import d3d8-off.reg, copy your backup of mesa3d.dll back, delete
  nvd3d8.dll and nvnine8.dll.

'''+a)
put('INSTALL.txt',i)
for f in sorted(D.glob('*')):
    if f.suffix in ('.txt','.reg','.inf','.bat'):
        b=f.read_bytes(); assert b.count(b'\n')==b.count(b'\r\n') and b.isascii(),f
Z2=zipfile.ZipFile('nvmini-3137.zip','w',zipfile.ZIP_DEFLATED,compresslevel=6)
for f in sorted(D.rglob('*')): Z2.write(f,f.as_posix())
Z2.close()
same=[n for n in Z.namelist() if not n.endswith('/') and Path(n).read_bytes()==Z.read(n)]; gone=[n for n in Z.namelist() if not Path(n).exists()]
print('new or changed:',sorted(f.as_posix()[7:] for f in D.rglob('*') if f.is_file() and f.as_posix() not in same),'missing:',gone); print(Path('nvmini-3137.zip').stat().st_size,hashlib.sha256(Path('nvmini-3137.zip').read_bytes()).hexdigest())
