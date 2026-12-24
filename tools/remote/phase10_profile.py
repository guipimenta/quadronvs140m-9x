"""Private Win98 Mesa diagnostics for the single render thread in GTA III."""
from pathlib import Path
import os
import re
import struct
import sys

from phase4_profile import edit

API = """GenTextures DeleteTextures PixelStorei TexImage2D TexSubImage2D CompressedTexImage2D
GetError Begin End ReadPixels Color3f Color4f Color4fv Color3b Color4ub Vertex3f Vertex3fv
Vertex4f Vertex4fv Vertex4dv Normal3f Normal3fv Enable Disable Finish Flush Clear ClearColor
ClearDepth ClearStencil BindTexture ActiveTexture FrontFace PolygonMode TexCoord2f
MultiTexCoord1f MultiTexCoord1fv MultiTexCoord2f MultiTexCoord2fv MultiTexCoord3f MultiTexCoord3fv
MultiTexCoord4f MultiTexCoord4fv GetString CullFace ShadeModel LoadIdentity LoadMatrixf
MultMatrixf MatrixMode PushMatrix PopMatrix DepthMask DepthRange GenFramebuffers BindFramebuffer
FramebufferTexture2D BlitFramebuffer DeleteFramebuffers BindRenderbuffer FramebufferRenderbuffer
DepthFunc TexParameteri TexParameterf TexParameterfv BlendFunc BlendFuncSeparate CheckFramebufferStatus
RenderbufferStorage GetFloatv GetIntegerv AlphaFunc TexEnvi TexEnvf TexEnvfv TexGeni TexGenfv
SecondaryColor3ub SecondaryColor3fv Fogi Fogf Fogfv PolygonStipple Scissor StencilFunc StencilOp
StencilMask Viewport Lightfv Lightf LightModeli LightModelfv Materialf Materialfv ClipPlane
LineStipple PolygonOffset ColorMaterial BlendEquation Scalef GenerateMipmap Hint VertexPointer
NormalPointer ColorPointer TexCoordPointer ClientActiveTexture EnableClientState DisableClientState
DrawArrays DrawElements""".split()
FIELDS = """qpc frequency tick_ms width height frame mode tsc wait_cycles copy_cycles
blits fast pixels blit_cycles front dest checked changed eng2d eng3d first_cycles
first_draw last_draw output_cycles errors""".split() + API + [a + '_cycles' for a in API]
ROW = struct.Struct('<qq' + str(len(FIELDS)-2) + 'I')


def wrappers(header):
    # Use the existing HAL prototypes, including the Win32 GL calling convention.
    funcs = re.findall(r'^MESA_API\(gl(\w+),\s*([^,]+),\s*\((.*?)\)\)', header, re.M)
    if [f[0] for f in funcs] != API:
        raise ValueError('VMHAL gl entry points differ from phase 10')
    result = ['extern void p10_call(unsigned, unsigned, unsigned);',
              'extern void p10_finish(unsigned, unsigned);']
    resolve = []
    for i, (name, ret, params) in enumerate(funcs):
        args = [] if params == 'void' else [re.search(r'(\w+)$', p.strip())[1]
                                             for p in params.split(',')]
        assignment = '' if ret == 'void' else ret + ' value = '
        result.append(f"""static {ret} (GLAPIENTRY *real_{name})({params});
static {ret} GLAPIENTRY time_{name}({params})
{{
   unsigned start10 = __builtin_ia32_rdtsc();
   {assignment}real_{name}({', '.join(args)});
   p10_call({i}, start10, (unsigned)__builtin_ia32_rdtsc());
""")
        if name == 'ReadPixels':
            result.append('   if (format == GL_RGB || format == GL_BGRA) p10_finish(width, height);')
        if assignment:
            result.append('   return value;')
        result.append('}')
        resolve.append(f'''   if (p && !strcmp(name, "gl{name}")) {{
      real_{name} = (__typeof__(real_{name}))p;
      return (OSMESAproc)time_{name};
   }}''')
    return '\n'.join(result + ['static OSMESAproc p10_resolve(const char *name, OSMESAproc p)\n{']
                     + resolve + ['   return p;\n}\n'])


def instrument(tree, drv):
    src = tree/'mesa-25.1.x/src'
    shim = drv/'nvshim.c'
    gl = src/'gallium/frontends/osmesa/osmesa.c'
    state = src/'mesa/state_tracker/st_cb_readpixels.c'
    surface = src/'gallium/drivers/nouveau/nv50/nv50_surface.c'
    hal = Path(os.environ.get('VMHAL_SRC', Path(__file__).resolve().parents[3]/'audio_reverse/vmhal9x-src'))
    proto = (hal/'mesa3d_api.h').read_text()
    # glDrawArrays and glDrawElements were introduced by vmhal3d-fastdraw.
    if 'MESA_API(glDrawElements,' not in proto:
        patch = Path(__file__).resolve().parents[2]/'driver/vmhal9x-bin/vmhal3d-fastdraw.patch'
        proto += '\n' + '\n'.join(s[1:] for s in patch.read_text().splitlines()
                                  if s.startswith('+MESA_API(gl'))
    anchor = 'GLAPI OSMESAproc GLAPIENTRY\nOSMesaGetProcAddress('
    edit(gl, anchor, wrappers(proto) + anchor)
    edit(gl, 'return _mesa_glapi_get_proc_address(funcName);',
         'return p10_resolve(funcName, _mesa_glapi_get_proc_address(funcName));')
    extra = Path(__file__).with_name('phase10_timing.h').read_text()
    for label, code in [('NAPI', len(API)), ('DRAW', API.index('DrawArrays')),
                        ('RECORD', ROW.size)]:
        extra = extra.replace('@'+label+'@', str(code))
    edit(shim, 'void nvshim_stats(uint32_t *v)\n{', extra + '\nvoid nvshim_stats(uint32_t *v)\n{')
    edit(shim, 'static void shim_wait_seq(uint32_t seq)',
         'static unsigned p10_wait;\nstatic void shim_wait_seq(uint32_t seq)')
    edit(shim, 'g_st_wait_n++;', 'g_st_wait_n++;\n    unsigned p10_t = __builtin_ia32_rdtsc();')
    edit(shim, 'g_st_wait_ms += GetTickCount() - t0;',
         'p10_wait += (unsigned)__builtin_ia32_rdtsc() - p10_t;\n    g_st_wait_ms += GetTickCount() - t0;')
    anchor = '      nv50_blit_eng2d(nv50, info);'
    edit(surface, '   if (!eng3d)\n'+anchor, '''   extern void p10_engine(unsigned);
   if (info->dst.format == PIPE_FORMAT_B5G6R5_UNORM &&
       info->dst.box.width == 640 && info->dst.box.height == 480)
      p10_engine(eng3d);
   if (!eng3d)
''' + anchor)
    edit(state, '         memcpy(dest, map, bytesPerRow * height);', '''         extern void p10_output(void *, const void *, unsigned, unsigned);
         unsigned p10_t = __builtin_ia32_rdtsc();
         memcpy(dest, map, bytesPerRow * height);
         p10_output(dest, map, bytesPerRow * height, (unsigned)__builtin_ia32_rdtsc() - p10_t);''')


if __name__ == '__main__':
    instrument(Path(sys.argv[1]), Path(sys.argv[2]))
