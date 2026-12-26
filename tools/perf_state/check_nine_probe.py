#!/usr/bin/env python3
"""Run the patched Win9x presentation logic in isolation, with mock OS and pipe calls."""
import pathlib
import subprocess
import sys
import tempfile

setup = r"""
#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#define WINAPI
#define mesa99_dbg(...) ((void)0)
typedef int BOOL, HRESULT, DWORD, HWND, HDC, RGNDATA;
typedef struct {int left,top,right,bottom;} RECT;
typedef struct {int dmSize,dmBitsPerPel,dmPelsWidth,dmPelsHeight;} DEVMODEA;
enum {D3D_OK=0,S_OK=0,DISP_CHANGE_SUCCESSFUL=0, ENUM_CURRENT_SETTINGS, CDS_FULLSCREEN,
 D3DERR_NOTAVAILABLE, E_NOINTERFACE, D3DERR_DRIVERINTERNALERROR,
 D3DSWAPEFFECT_DISCARD, D3DMULTISAMPLE_NONE=0, PIPE_FORMAT_B5G6R5_UNORM=10,
 PIPE_FORMAT_B8G8R8X8_UNORM,PIPE_TEXTURE_2D};
struct pipe_screen {const char *(*get_name)(struct pipe_screen *);};
struct pipe_context {int unused;};
struct pipe_resource {int width0, height0, format, target, nr_samples;};
struct d3d_drawable {int width,height,depth,hdc,wnd; RECT windowRect; struct {int x,y;} offset;};
typedef struct D3DWindowBuffer {
 int width,height,bpp,pitch;
 struct pipe_screen *screen; struct pipe_context *ctx; struct pipe_resource *res;
} D3DWindowBuffer;
typedef struct {struct d3d_drawable *d3d; int focus_wnd; struct {HWND hDeviceWindow;} params;
 struct pipe_screen *screen;} ID3DPresentM99;
typedef struct {int Windowed,BackBufferCount,SwapEffect;} Params;
static int software, fault, acquired, released, sent, mode_result;
static DEVMODEA mode;
static const char *name(struct pipe_screen *s) {return software ? "llvmpipe" : "NV86";}
static int EnumDisplaySettingsA(void *dev,int which,DEVMODEA *out){
 assert(out->dmSize==sizeof(mode)); *out=mode; return 1;
}
static int ChangeDisplaySettingsA(DEVMODEA *next,int flags){
 if (mode_result==0) mode=*next;
 return mode_result==1 ? -1 : 0; /* 2 simulates success without a switch */
}
static void GetClientRect(int h,RECT *r){*r=(RECT){0,0,800,600};}
#define GetWindowRect GetClientRect
static int GetDC(HWND h){if(fault==1)return 0; acquired++;return h+1;}
static void ReleaseDC(HWND h,HDC dc){assert(dc==h+1);released++;}
static int MesaPresentProc(struct pipe_screen *s,struct pipe_context *c,struct pipe_resource *r,
                           int dc,const RECT *src,const RECT *dst){
 assert(s && c && r && dc);sent++;return fault!=2;
}
"""
tests = r"""
int main(void){
 struct pipe_screen screen={name};
 struct pipe_context ctx={0};
 ID3DPresentM99 present={.screen=&screen,.focus_wnd=7};
 DEVMODEA target={sizeof(mode),16,800,600};
 for (mode_result=0;mode_result<=2;mode_result++){
    mode=(DEVMODEA){sizeof(mode),32,1024,768};
    assert((ChangeDisplaySettingsIfNeccessary(&present,&target)==S_OK)==(mode_result==0));
 }
 for(int i=0;i<64;i++){
    software=!!(i&1);
    Params params={!!(i&2),1+!!(i&4),(i&8)?-1:D3DSWAPEFFECT_DISCARD};
    int selected=direct(&present,&params,(i&16)?2:0,
                        (i&32)?PIPE_FORMAT_B8G8R8X8_UNORM:PIPE_FORMAT_B5G6R5_UNORM);
    assert(selected==(EXPECT_DIRECT && !i));
 }
 for(int i=0;i<64;i++){
    software=!!(i&1);
    struct pipe_resource res={(i&2)?0:800,(i&4)?0:600,
        (i&32)?-1:((i&16)?PIPE_FORMAT_B8G8R8X8_UNORM:PIPE_FORMAT_B5G6R5_UNORM),
        (i&8)?-1:PIPE_TEXTURE_2D,0};
    D3DWindowBuffer *b=NULL;
    int rc=DRIPresent_D3DWindowBufferFromRes(&present,&screen,&ctx,&res,&b);
    assert((rc==D3D_OK)==(i==0 || i==16));
    if (rc!=D3D_OK) {assert(!b);continue;}
    assert(b->width==800 && b->height==600 && b->pitch==0 && b->bpp==(i?32:16));
    assert(b->screen==&screen && b->ctx==&ctx && b->res==&res);
    for(int f=0;f<1002;f++){
        fault=f%3;
        rc=DRIPresent_PresentBuffer(&present,b,0,NULL,NULL,NULL,0);
        assert((rc==D3D_OK)==(fault==0));
        assert(released==acquired && sent==released);
    }
    DRIPresent_DestroyD3DWindowBuffer(&present,b);
    b=NULL; res.nr_samples=2;
    assert(DRIPresent_D3DWindowBufferFromRes(&present,&screen,&ctx,&res,&b)!=D3D_OK && !b);
 }
 assert(sent==1336);
 free(present.d3d);
 printf("direct=%d: 64 swap decisions, 66 resources, 3 mode tests, 2004 mock presents passed\n",EXPECT_DIRECT);
}
"""


def between(source, start, stop):
    pos = source.index(start)
    return source[pos:source.index(stop, pos)]


def main(mesa):
    present = (mesa / "win9x/nine/nine_present.c").read_text()
    swap = (mesa / "mesa-25.1.x/src/gallium/frontends/nine/swapchain9.c").read_text()
    code = setup
    code += between(present, "static HRESULT ChangeDisplaySettingsIfNeccessary(", "/* ID3DPresent */")
    code += between(present, "static HRESULT WINAPI DRIPresent_D3DWindowBufferFromRes(",
                    "static HRESULT WINAPI DRIPresent_WaitBufferReleased(")
    code += between(present, "struct d3d_drawable *get_d3d_drawable(",
                    "static HRESULT WINAPI DRIPresent_GetRasterStatus(")
    code += "static int direct(ID3DPresentM99 *This,Params *pParams,int multisample_type,int pf){\n"
    code += "BOOL has_present_buffers=true;\n"
    code += between(swap, "BOOL nv86_direct =", "/* Note: the buffer depth")
    code += "assert(nv86_direct == !has_present_buffers); return nv86_direct;\n}\n" + tests
    with tempfile.TemporaryDirectory() as temp:
        exe = pathlib.Path(temp) / "test"
        for mode in (0, 1):
            flags = [f"-DEXPECT_DIRECT={mode}"]
            if mode:
                flags.append("-DNV86_PROBE_DIRECT")
            subprocess.run(["cc", "-std=c11", "-O1", "-Wall", "-Werror", "-no-pie",
                            "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            *flags, "-x", "c", "-", "-o", exe], input=code, text=True, check=True)
            subprocess.run([exe], check=True)


if __name__ == "__main__":
    main(pathlib.Path(sys.argv[1]))
