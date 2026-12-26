/* Many frames in which nothing is set again: same shader, texture, vertex buffer, only draw + Present.
 * GTA III's intro film (white part, ~2050 such frames) crashed in mesa3d.dll: the driver's list of
 * buffers in use got new entries at every frame and was never emptied (2048 entries, then NULL).
 * still_frames.exe frames|formats [count] [flip]   frames: as above; formats: one frame, two vertex formats in turn
 * exit 0 = all done. The pixel is only right on a real GPU (NVSHIM_FAKE draws nothing).
 * build: i686-w64-mingw32-gcc -Wall -Werror -O2 -s still_frames.c -ld3d8 -lgdi32 -o still_frames.exe */
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct vtx { float x, y, z, w; DWORD c, s; float u, v; };
#define F1 (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)
#define F2 (D3DFVF_XYZRHW | D3DFVF_DIFFUSE)
#define CHECK(x) do { HRESULT h_ = (x); if(FAILED(h_)) { printf("FAIL line %d hr %08lx\n", __LINE__, h_); fflush(stdout); return 2; } } while(0)
int main(int argc, char **argv)
{
	int i, k, n = argc > 2 ? atoi(argv[2]) : 6000, bad = 0, frames = argc > 1 && !strcmp(argv[1], "frames"), flip = argc > 3;
	HWND w; IDirect3D8 *d; IDirect3DDevice8 *v; IDirect3DVertexBuffer8 *b; IDirect3DSurface8 *bb, *cp; IDirect3DTexture8 *x;
	D3DPRESENT_PARAMETERS p; D3DDISPLAYMODE m; D3DLOCKED_RECT r; struct vtx *q; D3DSURFACE_DESC ds;
	static const struct vtx t[3] = { {0,0,.5f,1,0xff00ff00,0,0,0}, {600,0,.5f,1,0xff00ff00,0,0,0}, {0,600,.5f,1,0xff00ff00,0,0,0} };
	w = CreateWindowA("STATIC", "two formats", WS_POPUP | WS_VISIBLE, 0, 0, 256, 256, NULL, NULL, NULL, NULL);
	d = Direct3DCreate8(D3D_SDK_VERSION); if(!d) { printf("FAIL no d3d8\n"); return 2; }
	CHECK(IDirect3D8_GetAdapterDisplayMode(d, 0, &m));
	memset(&p, 0, sizeof p); p.Windowed = TRUE; p.SwapEffect = D3DSWAPEFFECT_COPY; p.BackBufferFormat = m.Format;
	p.BackBufferWidth = p.BackBufferHeight = 256; p.BackBufferCount = 1; p.hDeviceWindow = w;
	if(flip) { p.SwapEffect = D3DSWAPEFFECT_FLIP; }
	CHECK(IDirect3D8_CreateDevice(d, 0, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &v));
	CHECK(IDirect3DDevice8_CreateVertexBuffer(v, sizeof t, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &b));
	CHECK(IDirect3DVertexBuffer8_Lock(b, 0, 0, (BYTE **)&q, 0)); memcpy(q, t, sizeof t); IDirect3DVertexBuffer8_Unlock(b);
	CHECK(IDirect3DDevice8_SetRenderState(v, D3DRS_LIGHTING, FALSE));
	CHECK(IDirect3DDevice8_SetRenderState(v, D3DRS_CULLMODE, D3DCULL_NONE));
	CHECK(IDirect3DDevice8_SetStreamSource(v, 0, b, sizeof *t));
	CHECK(IDirect3DDevice8_Clear(v, 0, NULL, D3DCLEAR_TARGET, 0xff0000ff, 1, 0));
	CHECK(IDirect3DDevice8_CreateTexture(v, 16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &x));
	CHECK(IDirect3DTexture8_LockRect(x, 0, &r, NULL, 0));
	for(i = 0; i < 16; i++) memset((BYTE *)r.pBits + i * r.Pitch, 0xff, 64);
	IDirect3DTexture8_UnlockRect(x, 0);
	CHECK(IDirect3DDevice8_SetTexture(v, 0, (IDirect3DBaseTexture8 *)x));
	CHECK(IDirect3DDevice8_SetVertexShader(v, F1));
	for(i = 0; i < n; i += k)
	{
		CHECK(IDirect3DDevice8_BeginScene(v));
		for(k = 0; k < (frames ? 1 : 64) && i + k < n; k++)
		{
			if(!frames) { CHECK(IDirect3DDevice8_SetVertexShader(v, k & 1 ? F2 : F1)); }
			CHECK(IDirect3DDevice8_DrawPrimitive(v, D3DPT_TRIANGLELIST, 0, 1));
		}
		CHECK(IDirect3DDevice8_EndScene(v));
		if(frames && i + k < n) { CHECK(IDirect3DDevice8_Present(v, NULL, NULL, NULL, NULL)); }
		if((i + k) % 512 == 0) { printf("%d done\n", i + k); fflush(stdout); }
	}
	CHECK(IDirect3DDevice8_GetBackBuffer(v, 0, D3DBACKBUFFER_TYPE_MONO, &bb));
	CHECK(IDirect3DSurface8_GetDesc(bb, &ds));
	CHECK(IDirect3DDevice8_CreateImageSurface(v, 256, 256, ds.Format, &cp));
	CHECK(IDirect3DDevice8_CopyRects(v, bb, NULL, 0, cp, NULL));
	CHECK(IDirect3DSurface8_LockRect(cp, &r, NULL, D3DLOCK_READONLY));
	{
		int two = ds.Format == D3DFMT_R5G6B5; BYTE *a = (BYTE *)r.pBits + 20 * r.Pitch + 20 * (two ? 2 : 4);
		DWORD g = two ? *(WORD *)a : *(DWORD *)a & 0xffffff;
		bad = g != (two ? 0x07e0 : 0x00ff00); printf("pixel %06lx %s\n", g, bad ? "WRONG" : "right");
	}
	IDirect3DSurface8_UnlockRect(cp); IDirect3DSurface8_Release(cp); IDirect3DSurface8_Release(bb);
	IDirect3DDevice8_SetTexture(v, 0, NULL); IDirect3DTexture8_Release(x); IDirect3DVertexBuffer8_Release(b); IDirect3DDevice8_Release(v); IDirect3D8_Release(d);
	printf("all %d done\n", n); return bad;
}
