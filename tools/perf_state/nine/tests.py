"""Build identical private benchmark inputs for the installed and both Nine paths."""
from pathlib import Path
import sys
import subprocess as sp
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
TOOLS = ROOT/'driver/vmdisp9x-nv/tools'
OUT = Path(sys.argv[1]).resolve()
OUT.mkdir(exist_ok=True)
def once(s,a,b):
    assert s.count(a)==1,a
    return s.replace(a,b)
def compile_test(s,name):
    src=OUT/(name+'.c')
    src.write_text(s)
    sp.run(['i686-w64-mingw32-gcc','-Wall','-Werror','-O2','-s','-I',HERE,src,'-ld3d8','-lgdi32','-o',OUT/(name+'.exe')],check=True)
cube=(TOOLS/'d3d8test.c').read_text()
cube=once(cube,'static HANDLE g_log;', '#include "test_io.h"\nstatic HANDLE g_log;')
cube=once(cube,'WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 640 + 8, 480 + 27','WS_POPUP | WS_VISIBLE, 0, 0, 640, 480')
cube=once(cube,'full ? D3DSWAPEFFECT_FLIP : D3DSWAPEFFECT_DISCARD;', 'D3DSWAPEFFECT_DISCARD;')
cube=once(cube,'for (i = 0; i < frames; i++) {',r'''LARGE_INTEGER q0 = {0},q1,hz;
    QueryPerformanceFrequency(&hz);
    for (i = 0; i < frames; i++) {
        if (bpp16 && i==10) {
            probe_point(stdout,"begin",rep);
            QueryPerformanceCounter(&q0);
        }
        /* Exclude the diagnostic output on the final frame. */
        if (bpp16 && i==frames-1 && i>10) {
            QueryPerformanceCounter(&q1);
            probe_point(stdout,"end",rep);
            printf("qpc %d %lld %lld %lld %d\n",rep,q0.QuadPart,q1.QuadPart,hz.QuadPart,i-10);
            fflush(stdout);
        }''')
cube=once(cube,'if (tex) { say("-> Release texture");','''probe_point(stdout,"cube",rep);
    if (bpp16 && rep==0)
        say("read scanout = %d",save_output("cube.raw",640,480));
    if (tex) { say("-> Release texture");''')
compile_test(cube,'n9cube')
test=(HERE.parent/'c16test.c').read_text()
test=once(test,'#define W 800','#include "test_io.h"\n#define W 800')
test=once(test,'QueryPerformanceCounter(&a);','probe_point(lg,"begin",s);\n    QueryPerformanceCounter(&a);')
test=once(test,'fprintf(lg, "time %s:',r'''probe_point(lg,"end",s);
    fprintf(lg,"qpc %d %lld %lld %lld %d\n",s,a.QuadPart,b.QuadPart,hz.QuadPart,n);
    fprintf(lg, "time %s:''')
test=once(test,'if (!bad) { scene(SOLID); save(SOLID); }',r'''if (!bad) { scene(SOLID); save(SOLID); }
    for (int scene_no=0; scene_no<=4 && !bad; scene_no++) {
        if (scene_no==1 || scene_no==2) continue;
        char dst[24];
        sprintf(dst,"show%d.raw",scene_no);
        for(int rep=0;rep<3;rep++) {
            scene(scene_no);
            TRY(IDirect3DDevice8_Present(dev,NULL,NULL,NULL,NULL));
        }
        fprintf(lg,"screen %s %d\n", dst,save_output(dst,W,H));
        fflush(lg);
    }''')
test=once(test,'if (!(lg = fopen("c16test.txt", "w"))) return 9;', 'if (!(lg = fopen("c16test.txt", "w"))) return 9;\n    setvbuf(lg,NULL,_IONBF,0);')
compile_test(test,'n9scene')
grid=(ROOT/'tools/remote/phase11_grid.c').read_text()
grid=once(grid,'#include "../../driver/vmdisp9x-nv/tools/texenv_test.c"','#include "' + str(TOOLS/'texenv_test.c') + '"\n#define GRID_ONLY\n#include "test_io.h"')
grid=once(grid,'now(&start);','if(f==0)probe_point(stdout,"begin",pass);\n        now(&start);')
grid=once(grid,'if (!bad) for (int f=0;', 'probe_point(stdout,"end",pass);\n    if (!bad) for (int f=0;')
compile_test(grid,'n9grid')
compile_test((HERE/'which.c').read_text(),'n9which')
# Same workload as the user-pointer grid. Bind the two buffers once per
# device so no mesh uploads or binding changes are needed during the draw.
buffered = once(grid,'    prepare();','''    prepare();
    IDirect3DVertexBuffer8 *vb=NULL;
    IDirect3DIndexBuffer8 *ib=NULL;
    BYTE *vertices=NULL,*indices=NULL;
    TRY(IDirect3DDevice8_CreateVertexBuffer(dev,sizeof(mesh),D3DUSAGE_WRITEONLY,
        D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1,D3DPOOL_DEFAULT,&vb));
    TRY(IDirect3DDevice8_CreateIndexBuffer(dev,TILES*sizeof(index_data),D3DUSAGE_WRITEONLY,
        D3DFMT_INDEX16,D3DPOOL_DEFAULT,&ib));
    TRY(IDirect3DVertexBuffer8_Lock(vb,0,sizeof(mesh),&vertices,0));
    memcpy(vertices,mesh,sizeof(mesh));
    TRY(IDirect3DVertexBuffer8_Unlock(vb));
    TRY(IDirect3DIndexBuffer8_Lock(ib,0,TILES*sizeof(index_data),&indices,0));
    for (int i=0;i<TILES;++i)
        for (int j=0;j<96;++j)
            ((WORD*)indices)[96*i+j]=(WORD)(64*i+index_data[j]);
    TRY(IDirect3DIndexBuffer8_Unlock(ib));
    TRY(IDirect3DDevice8_SetStreamSource(dev,0,vb,sizeof(struct vertex)));
    TRY(IDirect3DDevice8_SetIndices(dev,ib,0));''')
buffered=once(buffered,'''TRY(IDirect3DDevice8_DrawIndexedPrimitiveUP(dev,D3DPT_TRIANGLELIST,
                0,64,32,index_data,D3DFMT_INDEX16,mesh[i],sizeof(struct vertex)));''',
              '''TRY(IDirect3DDevice8_DrawIndexedPrimitive(dev,D3DPT_TRIANGLELIST,
                64*i,64,96*i,32));''')
buffered=once(buffered,'    IDirect3DSurface8_Release(bb);','''    IDirect3DVertexBuffer8_Release(vb);
    IDirect3DIndexBuffer8_Release(ib);
    IDirect3DSurface8_Release(bb);''')
compile_test(buffered,'n9buf')
compile_test(once(cube,'pp.SwapEffect = D3DSWAPEFFECT_DISCARD;', 'pp.SwapEffect = full ? D3DSWAPEFFECT_FLIP : D3DSWAPEFFECT_DISCARD;'),'n9flip')
