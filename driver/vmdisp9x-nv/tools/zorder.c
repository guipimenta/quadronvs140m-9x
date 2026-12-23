/* zorder.exe - do near geometry, 2D overlays and z bias stack as Direct3D says? (GTA 3:
 * characters drawn over the subtitles.) Draws each case with Direct3D 8, reads the back
 * buffer back and counts pixels; results in zorder.txt.
 *   zorder [hold SECONDS]     fullscreen 640x480x16, hold = keep the overlay case on screen
 * Build: i686-w64-mingw32-gcc -O2 -s -Wall driver/vmdisp9x-nv/tools/zorder.c -o driver/vmdisp9x-nv/tools/zorder.exe -ld3d8 -lgdi32
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct v3 { float x, y, z; DWORD c; };
struct v2 { float x, y, z, rhw; DWORD c; };
#define F3 (D3DFVF_XYZ | D3DFVF_DIFFUSE)
#define F2 (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)
#define RED 0xFFFF0000
#define GREEN 0xFF00FF00
static IDirect3DDevice8 *dev;
static IDirect3DSurface8 *img;
static FILE *lg;
static int bad;

static void quad3(float x0, float x1, float y0, float y1, float z0, float z1, DWORD c)
{	/* z0 at the bottom edge, z1 at the top edge */
	struct v3 v[4] = {{x0,y0,z0,c},{x0,y1,z1,c},{x1,y0,z0,c},{x1,y1,z1,c}};
	IDirect3DDevice8_SetVertexShader(dev, F3);
	IDirect3DDevice8_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(v[0]));
}
static void quad2(float x0, float y0, float x1, float y1, float z, DWORD c)
{
	struct v2 v[4] = {{x0,y1,z,1,c},{x0,y0,z,1,c},{x1,y1,z,1,c},{x1,y0,z,1,c}};
	IDirect3DDevice8_SetVertexShader(dev, F2);
	IDirect3DDevice8_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(v[0]));
}
static void begin(void)
{
	IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF0000FF, 1.0f, 0);
	IDirect3DDevice8_BeginScene(dev);
}
/* count red/green/blue in a rectangle; want = 'r','g','b' must fill at least 99% of it */
static void check(const char *name, int x0, int y0, int x1, int y1, char want)
{
	IDirect3DSurface8 *bb = NULL; D3DLOCKED_RECT lr; HRESULT hr; int x, y, n[3] = {0,0,0}, tot = (x1-x0)*(y1-y0), w;
	hr = IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice8_CopyRects(dev, bb, NULL, 0, img, NULL);
	if (bb) IDirect3DSurface8_Release(bb);
	if (SUCCEEDED(hr)) hr = IDirect3DSurface8_LockRect(img, &lr, NULL, D3DLOCK_READONLY);
	if (FAILED(hr)) { fprintf(lg, "%-44s READBACK FAILED %08lx\r\n", name, (unsigned long)hr); bad++; return; }
	for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) {
		WORD p = ((WORD *)((BYTE *)lr.pBits + y * lr.Pitch))[x];
		int r = p >> 11, g = (p >> 5) & 63, b = p & 31;
		if (r > 20 && g < 20 && b < 10) n[0]++; else if (g > 40 && r < 10 && b < 10) n[1]++; else if (b > 20 && r < 10 && g < 20) n[2]++;
	}
	IDirect3DSurface8_UnlockRect(img);
	w = want == 'r' ? n[0] : want == 'g' ? n[1] : n[2];
	fprintf(lg, "%-44s %s  want %c: red %3d%% green %3d%% blue %3d%%\r\n", name, w * 100 >= tot * 99 ? "ok  " : "FAIL", want, n[0]*100/tot, n[1]*100/tot, n[2]*100/tot);
	if (w * 100 < tot * 99) bad++;
	fflush(lg);
}
static void rs(D3DRENDERSTATETYPE s, DWORD v) { IDirect3DDevice8_SetRenderState(dev, s, v); }

int main(int argc, char **argv)
{
	IDirect3D8 *d3d; D3DPRESENT_PARAMETERS pp; HRESULT hr; WNDCLASSA wc; HWND wnd; MSG msg; DWORD t0; int hold = 0, b;
	float n = 0.9f, f = 1000.0f, q = f / (f - n);
	D3DMATRIX P, I;
	if (argc > 2 && !strcmp(argv[1], "hold")) hold = atoi(argv[2]);
	lg = fopen("zorder.txt", "wb"); if (!lg) return 2;
	memset(&wc, 0, sizeof(wc)); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "zorder";
	RegisterClassA(&wc);
	wnd = CreateWindowA("zorder", "zorder", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
	d3d = Direct3DCreate8(D3D_SDK_VERSION); if (!d3d) { fprintf(lg, "no Direct3D 8\r\n"); return 2; }
	memset(&pp, 0, sizeof(pp));
	pp.BackBufferWidth = 640; pp.BackBufferHeight = 480; pp.BackBufferFormat = D3DFMT_R5G6B5; pp.BackBufferCount = 1;
	pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = wnd; pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D16;
	hr = IDirect3D8_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, wnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING * 0 + D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev);
	if (FAILED(hr)) { fprintf(lg, "hardware T&L device: %08lx, trying software\r\n", (unsigned long)hr);
		hr = IDirect3D8_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, wnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev); }
	if (FAILED(hr)) { fprintf(lg, "CreateDevice %08lx\r\n", (unsigned long)hr); fclose(lg); return 2; }
	hr = IDirect3DDevice8_CreateImageSurface(dev, 640, 480, D3DFMT_R5G6B5, &img);
	if (FAILED(hr)) { fprintf(lg, "CreateImageSurface %08lx\r\n", (unsigned long)hr); fclose(lg); return 2; }
	memset(&P, 0, sizeof(P)); memset(&I, 0, sizeof(I)); I._11 = I._22 = I._33 = I._44 = 1;
	P._11 = 1; P._22 = 1; P._33 = q; P._34 = 1; P._43 = -q * n;
	IDirect3DDevice8_SetTransform(dev, D3DTS_PROJECTION, &P);
	IDirect3DDevice8_SetTransform(dev, D3DTS_VIEW, &I);
	IDirect3DDevice8_SetTransform(dev, D3DTS_WORLD, &I);
	rs(D3DRS_LIGHTING, 0); rs(D3DRS_CULLMODE, D3DCULL_NONE); rs(D3DRS_ZENABLE, 1); rs(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

	begin(); quad3(-5, 5, -5, 5, 2, 2, RED); IDirect3DDevice8_EndScene(dev);
	check("plain 3D quad beyond the near plane", 20, 20, 620, 460, 'r');

	begin(); quad3(-5, 5, -5, 5, 0.5f, 0.5f, RED); IDirect3DDevice8_EndScene(dev);
	check("3D quad in front of the near plane is cut", 20, 20, 620, 460, 'b');

	/* floor from the eye outwards: its lower screen part is nearer than the near plane */
	begin(); quad3(-50, 50, -0.2f, -0.2f, 0.1f, 50, RED); quad2(0, 240, 640, 480, 0.0f, GREEN); IDirect3DDevice8_EndScene(dev);
	check("2D overlay at z 0 covers close 3D (subtitles)", 20, 250, 620, 470, 'g');

	begin(); quad2(0, 0, 640, 480, 1.0f, GREEN); quad3(-5, 5, -5, 5, 2, 2, RED); IDirect3DDevice8_EndScene(dev);
	check("3D covers a 2D backdrop at z 1", 20, 20, 620, 460, 'r');

	begin(); quad2(0, 0, 640, 480, 0.25f, RED); quad2(0, 0, 640, 480, 0.75f, GREEN); IDirect3DDevice8_EndScene(dev);
	check("2D z 0.25 stays in front of 2D z 0.75", 20, 20, 620, 460, 'r');

	for (b = 1; b <= 16; b *= 4) { char nm[64];
		/* a surface a hair farther away with a higher z bias must win: bias means closer */
		sprintf(nm, "z bias %d lifts a decal over its surface", b);
		begin(); rs(D3DRS_ZBIAS, 0); quad3(-60, 60, -60, 60, 40, 60, RED);
		rs(D3DRS_ZBIAS, b); quad3(-60, 60, -60, 60, 40.0005f, 60.0005f, GREEN); rs(D3DRS_ZBIAS, 0); IDirect3DDevice8_EndScene(dev);
		check(nm, 200, 160, 440, 320, 'g');
	}
	begin(); rs(D3DRS_ZBIAS, 16); quad3(-60, 60, -60, 60, 40, 60, RED); rs(D3DRS_ZBIAS, 0); quad3(-60, 60, -60, 60, 40, 60, GREEN); IDirect3DDevice8_EndScene(dev);
	check("a biased surface stays over an unbiased one", 200, 160, 440, 320, 'r');

	fprintf(lg, "%s: %d failed\r\n", bad ? "FAIL" : "PASS", bad); fclose(lg);
	for (t0 = GetTickCount(); GetTickCount() - t0 < (DWORD)hold * 1000;) {
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
		begin(); quad3(-50, 50, -0.2f, -0.2f, 0.1f, 50, RED); quad2(0, 240, 640, 480, 0.0f, GREEN); IDirect3DDevice8_EndScene(dev);
		IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL);
	}
	IDirect3DSurface8_Release(img); IDirect3DDevice8_Release(dev); IDirect3D8_Release(d3d);
	return bad ? 1 : 0;
}
