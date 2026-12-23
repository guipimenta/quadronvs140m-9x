/* zorder6.exe - zorder.exe's cases for a DirectX 6 game (IDirect3DDevice3): near clipping,
 * 2D overlay over close 3D, z bias. Results in zorder6.txt. Fullscreen 640x480x16.
 * Build: i686-w64-mingw32-gcc -O2 -s -Wall driver/vmdisp9x-nv/tools/zorder6.c -o driver/vmdisp9x-nv/tools/zorder6.exe -lddraw -ldxguid -lgdi32
 */
#define WIN32_LEAN_AND_MEAN
#define DIRECTDRAW_VERSION 0x0600
#define DIRECT3D_VERSION 0x0600
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include <stdio.h>
#include <string.h>

struct v3 { float x, y, z; DWORD c; };
struct v2 { float x, y, z, rhw; DWORD c; };
#define F3 (D3DFVF_XYZ | D3DFVF_DIFFUSE)
#define F2 (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)
#define RED 0xFFFF0000
#define GREEN 0xFF00FF00
static IDirect3DDevice3 *dev; static IDirect3DViewport3 *vp; static IDirectDrawSurface4 *back;
static FILE *lg; static int bad;
#define DP (D3DDP_DONOTLIGHT | D3DDP_WAIT)
static void quad3(float w, float y0, float y1, float z0, float z1, DWORD c)
{ struct v3 v[4] = {{-w,y0,z0,c},{-w,y1,z1,c},{w,y0,z0,c},{w,y1,z1,c}}; IDirect3DDevice3_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, F3, v, 4, DP); }
static void quad2(float y0, float y1, float z, DWORD c)
{ struct v2 v[4] = {{0,y1,z,1,c},{0,y0,z,1,c},{640,y1,z,1,c},{640,y0,z,1,c}}; IDirect3DDevice3_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, F2, v, 4, DP); }
static void rs(D3DRENDERSTATETYPE s, DWORD v) { IDirect3DDevice3_SetRenderState(dev, s, v); }
static void begin(void)
{ D3DRECT r; r.x1 = r.y1 = 0; r.x2 = 640; r.y2 = 480; IDirect3DViewport3_Clear2(vp, 1, &r, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF0000FF, 1.0f, 0); IDirect3DDevice3_BeginScene(dev); }
static void check(const char *name, int x0, int y0, int x1, int y1, char want)
{
	DDSURFACEDESC2 sd; int x, y, n[3] = {0,0,0}, tot = (x1-x0)*(y1-y0), w; HRESULT hr;
	IDirect3DDevice3_EndScene(dev);
	memset(&sd, 0, sizeof(sd)); sd.dwSize = sizeof(sd);
	hr = IDirectDrawSurface4_Lock(back, NULL, &sd, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
	if (FAILED(hr)) { fprintf(lg, "%-46s LOCK FAILED %08lx\r\n", name, (unsigned long)hr); bad++; return; }
	for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) {
		WORD p = ((WORD *)((BYTE *)sd.lpSurface + y * sd.lPitch))[x]; int r = p >> 11, g = (p >> 5) & 63, b = p & 31;
		if (r > 20 && g < 20 && b < 10) n[0]++; else if (g > 40 && r < 10 && b < 10) n[1]++; else if (b > 20 && r < 10 && g < 20) n[2]++;
	}
	IDirectDrawSurface4_Unlock(back, NULL);
	w = want == 'r' ? n[0] : want == 'g' ? n[1] : n[2]; if (w * 100 < tot * 99) bad++;
	fprintf(lg, "%-46s %s  want %c: red %3d%% green %3d%% blue %3d%%\r\n", name, w * 100 >= tot * 99 ? "ok  " : "FAIL", want, n[0]*100/tot, n[1]*100/tot, n[2]*100/tot); fflush(lg);
}
#define TRY(e) do { HRESULT _h = (e); if (FAILED(_h)) { fprintf(lg, "line %d: %s = %08lx\r\n", __LINE__, #e, (unsigned long)_h); fclose(lg); return 2; } } while (0)
static HRESULT CALLBACK zfmt(DDPIXELFORMAT *pf, void *o) { if (pf->dwFlags == DDPF_ZBUFFER && pf->dwZBufferBitDepth == 16) { memcpy(o, pf, sizeof(*pf)); return D3DENUMRET_CANCEL; } return D3DENUMRET_OK; }
#ifdef NV_PHASE2
#include "tl_arrays_test.h"
#endif

int main(void)
{
	IDirectDraw *dd0; IDirectDraw4 *dd; IDirect3D3 *d3d; IDirectDrawSurface4 *prim, *zb; DDSURFACEDESC2 sd; DDSCAPS2 caps; D3DVIEWPORT2 v; D3DMATRIX P, I; WNDCLASSA wc; HWND wnd; int b;
	float n = 0.9f, f = 1000.0f, q = f / (f - n);
#ifdef NV_PHASE2
	lg = fopen("p2test.txt", "wb");
#else
	lg = fopen("zorder6.txt", "wb");
#endif
	if (!lg) return 2;
	memset(&wc, 0, sizeof(wc)); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "zorder6"; RegisterClassA(&wc);
	wnd = CreateWindowA("zorder6", "zorder6", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
	TRY(DirectDrawCreate(NULL, &dd0, NULL)); TRY(IDirectDraw_QueryInterface(dd0, &IID_IDirectDraw4, (void **)&dd));
	TRY(IDirectDraw4_SetCooperativeLevel(dd, wnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN)); TRY(IDirectDraw4_SetDisplayMode(dd, 640, 480, 16, 0, 0));
	memset(&sd, 0, sizeof(sd)); sd.dwSize = sizeof(sd); sd.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT; sd.dwBackBufferCount = 1;
	sd.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
	TRY(IDirectDraw4_CreateSurface(dd, &sd, &prim, NULL)); memset(&caps, 0, sizeof(caps)); caps.dwCaps = DDSCAPS_BACKBUFFER;
	TRY(IDirectDrawSurface4_GetAttachedSurface(prim, &caps, &back)); TRY(IDirectDraw4_QueryInterface(dd, &IID_IDirect3D3, (void **)&d3d));
	memset(&sd, 0, sizeof(sd)); sd.dwSize = sizeof(sd); TRY(IDirect3D3_EnumZBufferFormats(d3d, &IID_IDirect3DHALDevice, zfmt, &sd.ddpfPixelFormat));
	sd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT; sd.dwWidth = 640; sd.dwHeight = 480; sd.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
	TRY(IDirectDraw4_CreateSurface(dd, &sd, &zb, NULL)); TRY(IDirectDrawSurface4_AddAttachedSurface(back, zb));
	TRY(IDirect3D3_CreateDevice(d3d, &IID_IDirect3DHALDevice, back, &dev, NULL)); TRY(IDirect3D3_CreateViewport(d3d, &vp, NULL)); TRY(IDirect3DDevice3_AddViewport(dev, vp));
	memset(&v, 0, sizeof(v)); v.dwSize = sizeof(v); v.dwWidth = 640; v.dwHeight = 480; v.dvClipX = -1; v.dvClipY = 1; v.dvClipWidth = 2; v.dvClipHeight = 2; v.dvMaxZ = 1;
	TRY(IDirect3DViewport3_SetViewport2(vp, &v)); TRY(IDirect3DDevice3_SetCurrentViewport(dev, vp));
	memset(&P, 0, sizeof(P)); memset(&I, 0, sizeof(I)); I._11 = I._22 = I._33 = I._44 = 1; P._11 = P._22 = 1; P._33 = q; P._34 = 1; P._43 = -q * n;
	IDirect3DDevice3_SetTransform(dev, D3DTRANSFORMSTATE_PROJECTION, &P); IDirect3DDevice3_SetTransform(dev, D3DTRANSFORMSTATE_VIEW, &I); IDirect3DDevice3_SetTransform(dev, D3DTRANSFORMSTATE_WORLD, &I);
	rs(D3DRENDERSTATE_CULLMODE, D3DCULL_NONE); rs(D3DRENDERSTATE_ZENABLE, 1); rs(D3DRENDERSTATE_ZWRITEENABLE, 1); rs(D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);

	begin(); quad3(5, -5, 5, 2, 2, RED); check("plain 3D quad beyond the near plane", 20, 20, 620, 460, 'r');
	begin(); quad3(5, -5, 5, 0.5f, 0.5f, RED); check("3D quad in front of the near plane is cut", 20, 20, 620, 460, 'b');
	begin(); quad3(50, -0.2f, -0.2f, 0.1f, 50, RED); quad2(240, 480, 0, GREEN); check("2D overlay at z 0 covers close 3D", 20, 250, 620, 470, 'g');
	begin(); quad2(0, 480, 0.25f, RED); quad2(0, 480, 0.75f, GREEN); check("2D z 0.25 stays in front of 2D z 0.75", 20, 20, 620, 460, 'r');
	for (b = 1; b <= 16; b *= 4) { char nm[64]; sprintf(nm, "z bias %d lifts a decal over its surface", b);
		begin(); rs(D3DRENDERSTATE_ZBIAS, 0); quad3(60, -60, 60, 40, 60, RED); rs(D3DRENDERSTATE_ZBIAS, b); quad3(60, -60, 60, 40.0005f, 60.0005f, GREEN); rs(D3DRENDERSTATE_ZBIAS, 0); check(nm, 200, 160, 440, 320, 'g'); }
	begin(); rs(D3DRENDERSTATE_ZBIAS, 16); quad3(60, -60, 60, 40, 60, RED); rs(D3DRENDERSTATE_ZBIAS, 0); quad3(60, -60, 60, 40, 60, GREEN); check("a biased surface stays over an unbiased one", 200, 160, 440, 320, 'r');
#ifdef NV_PHASE2
	if (tl_tests()) bad++;
#endif
	fprintf(lg, "%s: %d failed\r\n", bad ? "FAIL" : "PASS", bad); fclose(lg);
	IDirect3DViewport3_Release(vp); IDirect3DDevice3_Release(dev); IDirect3D3_Release(d3d); IDirectDraw4_RestoreDisplayMode(dd); IDirectDraw4_SetCooperativeLevel(dd, wnd, DDSCL_NORMAL);
	return bad ? 1 : 0;
}
