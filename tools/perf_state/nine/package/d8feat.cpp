/* Direct3D 8 features games rely on, one small picture each.
 * d8feat.exe OUT [dll] [only]   writes OUT\ALL.BIN (per case: 16 bytes name, 256x256 X8R8G8B8 top down) and OUT\report.txt
 * dll: "d3d8.dll" by default, looked up the way a game does it. Pictures are compared on the PC (feat_cmp.py).
 * exit 0: every call that must work worked. */
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "shaders.h"
#define N 256
typedef IDirect3D8 *(WINAPI *create_t)(UINT);
static IDirect3D8 *d; static IDirect3DDevice8 *v; static HWND win; static FILE *rep; static char out[MAX_PATH];
static D3DCAPS8 caps; static D3DPRESENT_PARAMETERS pp; static int fails; static const char *cur = "-", *only;
static D3DFORMAT desk;
static void say(const char *f, ...) { va_list a; va_start(a, f); char b[512]; vsprintf(b, f, a); va_end(a); printf("%s\n", b); fflush(stdout); if(rep) { fprintf(rep, "%s\n", b); fflush(rep); } }
#define C(x) do { HRESULT h_ = (x); if(FAILED(h_)) { fails++; say("FAIL %s line %d hr %08lx", cur, __LINE__, h_); return; } } while(0)
#define RS(s, x) v->SetRenderState(s, (DWORD)(x))
#define TS(n, s, x) v->SetTextureStageState(n, s, (DWORD)(x))
static DWORD F(float f) { return *(DWORD *)&f; }
struct TL { float x, y, z, w; DWORD c, s; float u, v; };
struct TN { float x, y, z, nx, ny, nz, u, v; };
#define FTL (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)
#define FTN (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1)
static void ident(D3DMATRIX *m) { memset(m, 0, sizeof *m); m->_11 = m->_22 = m->_33 = m->_44 = 1; }
static void persp(D3DMATRIX *m) { memset(m, 0, sizeof *m); m->_11 = m->_22 = 1.5f; m->_33 = 20.f / 19; m->_34 = 1; m->_43 = -20.f / 19; }
static void rot(D3DMATRIX *m, float a, float b, float z)
{
	float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b); ident(m);
	m->_11 = cb; m->_12 = sa * sb; m->_13 = -ca * sb; m->_22 = ca; m->_23 = sa; m->_31 = sb; m->_32 = -sa * cb; m->_33 = ca * cb; m->_43 = z;
}
static void defaults()
{
	D3DMATRIX m; ident(&m); int i;
	for(i = 0; i < 4; i++) { v->SetTexture(i, NULL); TS(i, D3DTSS_COLOROP, i ? D3DTOP_DISABLE : D3DTOP_MODULATE); TS(i, D3DTSS_ALPHAOP, i ? D3DTOP_DISABLE : D3DTOP_SELECTARG1);
		TS(i, D3DTSS_COLORARG1, D3DTA_TEXTURE); TS(i, D3DTSS_COLORARG2, D3DTA_CURRENT); TS(i, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); TS(i, D3DTSS_ALPHAARG2, D3DTA_CURRENT); TS(i, D3DTSS_TEXCOORDINDEX, i);
		TS(i, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP); TS(i, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP); TS(i, D3DTSS_ADDRESSW, D3DTADDRESS_WRAP); TS(i, D3DTSS_MINFILTER, D3DTEXF_POINT); TS(i, D3DTSS_MAGFILTER, D3DTEXF_POINT); TS(i, D3DTSS_MIPFILTER, D3DTEXF_NONE);
		TS(i, D3DTSS_TEXTURETRANSFORMFLAGS, 0); TS(i, D3DTSS_MIPMAPLODBIAS, 0); v->SetTransform((D3DTRANSFORMSTATETYPE)(D3DTS_TEXTURE0 + i), &m); }
	v->SetTransform(D3DTS_WORLD, &m); v->SetTransform(D3DTS_VIEW, &m); persp(&m); v->SetTransform(D3DTS_PROJECTION, &m);
	RS(D3DRS_LIGHTING, 0); RS(D3DRS_CULLMODE, D3DCULL_NONE); RS(D3DRS_ZENABLE, 0); RS(D3DRS_ZWRITEENABLE, 1); RS(D3DRS_ZFUNC, D3DCMP_LESSEQUAL); RS(D3DRS_STENCILENABLE, 0); RS(D3DRS_FOGENABLE, 0);
	RS(D3DRS_ALPHABLENDENABLE, 0); RS(D3DRS_ALPHATESTENABLE, 0); RS(D3DRS_SPECULARENABLE, 0); RS(D3DRS_SHADEMODE, D3DSHADE_GOURAUD); RS(D3DRS_FILLMODE, D3DFILL_SOLID); RS(D3DRS_CLIPPLANEENABLE, 0);
	RS(D3DRS_COLORWRITEENABLE, 15); RS(D3DRS_BLENDOP, D3DBLENDOP_ADD); RS(D3DRS_AMBIENT, 0); RS(D3DRS_POINTSPRITEENABLE, 0); RS(D3DRS_POINTSCALEENABLE, 0); RS(D3DRS_ZBIAS, 0); RS(D3DRS_NORMALIZENORMALS, 0);
	RS(D3DRS_FOGVERTEXMODE, 0); RS(D3DRS_FOGTABLEMODE, 0); RS(D3DRS_COLORVERTEX, 1); RS(D3DRS_VERTEXBLEND, 0); RS(D3DRS_MULTISAMPLEANTIALIAS, 1);
	for(i = 0; i < 8; i++) v->LightEnable(i, FALSE);
	v->SetPixelShader(0); v->SetVertexShader(FTL);
}
static void quad(float x, float y, float w, float h, DWORD c, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1, float z = .5f, DWORD s = 0)
{
	TL q[4] = { {x, y, z, 1, c, s, u0, v0}, {x + w, y, z, 1, c, s, u1, v0}, {x, y + h, z, 1, c, s, u0, v1}, {x + w, y + h, z, 1, c, s, u1, v1} };
	for(int i = 0; i < 4; i++) { q[i].x -= .5f; q[i].y -= .5f; }
	v->SetVertexShader(FTL); v->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof *q);
}
/* a ball: lights, normals, texture coordinates */
static TN ball[33 * 17]; static WORD bidx[32 * 16 * 6];
static void mkball()
{
	int i, j, n = 0;
	for(j = 0; j <= 16; j++) for(i = 0; i <= 32; i++) { float a = i * 6.2831853f / 32, b = j * 3.1415927f / 16; TN *p = &ball[j * 33 + i];
		p->nx = p->x = cosf(a) * sinf(b); p->ny = p->y = cosf(b); p->nz = p->z = sinf(a) * sinf(b); p->u = i / 8.f; p->v = j / 8.f; }
	for(j = 0; j < 16; j++) for(i = 0; i < 32; i++) { int a = j * 33 + i; WORD q[6] = { (WORD)a, (WORD)(a + 1), (WORD)(a + 33), (WORD)(a + 33), (WORD)(a + 1), (WORD)(a + 34) }; memcpy(bidx + n, q, 12); n += 6; }
}
static void drawball() { v->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 33 * 17, 32 * 16 * 2, bidx, D3DFMT_INDEX16, ball, sizeof *ball); }
static DWORD texel(int x, int y, int n) { int k = ((x * 8 / n) ^ (y * 8 / n)) & 1, e = n > 1 ? n - 1 : 1; DWORD r = x * 255 / e, g = y * 255 / e; return k ? 0xff000000 | r << 16 | g << 8 | 0x40 : 0x80000000 | (255 - r) << 16 | 0x4000 | (g / 2 + 64); }
static DWORD pack(D3DFORMAT f, DWORD c)
{
	DWORD a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
	switch(f) { case D3DFMT_R5G6B5: return r >> 3 << 11 | g >> 2 << 5 | b >> 3; case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: return a >> 7 << 15 | r >> 3 << 10 | g >> 3 << 5 | b >> 3;
	case D3DFMT_A4R4G4B4: return a >> 4 << 12 | r >> 4 << 8 | g >> 4 << 4 | b >> 4; case D3DFMT_L8: return g; case D3DFMT_A8: return g; case D3DFMT_A8L8: return a << 8 | g; case D3DFMT_A4L4: return a >> 4 << 4 | g >> 4;
	case D3DFMT_R3G3B2: return r >> 5 << 5 | g >> 5 << 2 | b >> 6; case D3DFMT_V8U8: return (DWORD)((BYTE)(g - 128)) << 8 | (BYTE)(r - 128); default: return c; }
}
static int bytes(D3DFORMAT f) { switch(f) { case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: return 4; case D3DFMT_L8: case D3DFMT_A8: case D3DFMT_A4L4: case D3DFMT_R3G3B2: return 1; default: return 2; } }
static void fill(BYTE *p, int pitch, D3DFORMAT f, int n, DWORD tint = 0xffffffff)
{
	int x, y, b = bytes(f);
	if(f == D3DFMT_DXT1 || f == D3DFMT_DXT3 || f == D3DFMT_DXT5)
	{
		int s = f == D3DFMT_DXT1 ? 8 : 16;
		for(y = 0; y < (n + 3) / 4; y++) for(x = 0; x < (n + 3) / 4; x++) { BYTE *q = p + y * pitch + x * s; if(s == 16) { if(f == D3DFMT_DXT3) memset(q, x & 1 ? 0xff : 0x73, 8); else { static const BYTE a[8] = { 255, 40, 0x88, 0xc6, 0xfa, 0x88, 0xc6, 0xfa }; memcpy(q, a, 8); } q += 8; }
			WORD c0 = (WORD)(0x8000 | (x * 97 + y * 13)), c1 = (WORD)(y * 211 & 0x7fff); memcpy(q, &c0, 2); memcpy(q + 2, &c1, 2); DWORD i = 0x1be4d8e4 ^ x << 4; memcpy(q + 4, &i, 4); }
		return;
	}
	for(y = 0; y < n; y++) for(x = 0; x < n; x++) { DWORD c = pack(f, texel(x, y, n) & tint); memcpy(p + y * pitch + x * b, &c, b); }
}
static IDirect3DTexture8 *tex(D3DFORMAT f, int n, int levels = 1)
{
	static const DWORD tint[] = { 0xffffffff, 0xffff8080, 0xff80ff80, 0xff8080ff, 0xffffff00, 0xffff00ff, 0xff00ffff, 0xffffffff }; IDirect3DTexture8 *t = NULL; D3DLOCKED_RECT r;
	HRESULT h = v->CreateTexture(n, n, levels, 0, f, D3DPOOL_MANAGED, &t);
	if(FAILED(h)) { say("FAIL %s texture format %lu hr %08lx", cur, (DWORD)f, h); fails++; return NULL; }
	for(DWORD l = 0; l < t->GetLevelCount(); l++) if(SUCCEEDED(t->LockRect(l, &r, NULL, 0))) { fill((BYTE *)r.pBits, r.Pitch, f, (n >> l) ? n >> l : 1, levels == 1 ? 0xffffffff : tint[l & 7]); t->UnlockRect(l); }
	return t;
}
static void save(const char *name, IDirect3DSurface8 *s)
{
	D3DLOCKED_RECT r; D3DSURFACE_DESC ds; char p[MAX_PATH]; s->GetDesc(&ds); C(s->LockRect(&r, NULL, D3DLOCK_READONLY));
	sprintf(p, "%s\\ALL.BIN", out); FILE *f = fopen(p, "ab"); if(f) { char h[16]; memset(h, 0, 16); strncpy(h, name, 15); fwrite(h, 16, 1, f); }
	for(UINT y = 0; f && y < ds.Height; y++) for(UINT x = 0; x < ds.Width; x++) { DWORD c; if(ds.Format == D3DFMT_R5G6B5) { WORD w = ((WORD *)((BYTE *)r.pBits + y * r.Pitch))[x]; c = (w >> 11) * 255 / 31 << 16 | (w >> 5 & 63) * 255 / 63 << 8 | (w & 31) * 255 / 31; } else c = ((DWORD *)((BYTE *)r.pBits + y * r.Pitch))[x] & 0xffffff; fwrite(&c, 4, 1, f); }
	if(f) fclose(f); s->UnlockRect(); say("ok %s", name);
}
static void grab(const char *name)
{
	IDirect3DSurface8 *b = NULL, *m = NULL; D3DSURFACE_DESC ds;
	C(v->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &b)); b->GetDesc(&ds); C(v->CreateImageSurface(ds.Width, ds.Height, ds.Format, &m)); C(v->CopyRects(b, NULL, 0, m, NULL)); save(name, m); m->Release(); b->Release();
}
static void clear(DWORD c = 0xff203040) { v->Clear(0, NULL, D3DCLEAR_TARGET | (pp.EnableAutoDepthStencil ? D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL : 0), c, 1, 0); }

static void t_shade() { TL t[3] = { {10, 10, .5f, 1, 0xffff0000, 0xff404040, 0, 0}, {240, 30, .5f, 1, 0xff00ff00, 0, 0, 0}, {60, 240, .5f, 1, 0xff0000ff, 0xff008080, 0, 0} }; clear(); C(v->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, t, sizeof *t)); RS(D3DRS_SPECULARENABLE, 1); RS(D3DRS_SHADEMODE, D3DSHADE_FLAT); for(int i = 0; i < 3; i++) { t[i].x = 256 - t[i].x; t[i].y = 256 - t[i].y / 2; } C(v->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, t, sizeof *t)); }
static void t_depth()
{
	clear(); RS(D3DRS_ZENABLE, 1); quad(20, 20, 120, 120, 0xffff0000, 0, 0, 1, 1, .3f); quad(80, 80, 120, 120, 0xff00ff00, 0, 0, 1, 1, .6f); RS(D3DRS_ZFUNC, D3DCMP_GREATER); quad(40, 100, 180, 60, 0xff0000ff, 0, 0, 1, 1, .4f);
	RS(D3DRS_ZFUNC, D3DCMP_ALWAYS); RS(D3DRS_ZWRITEENABLE, 0); quad(200, 10, 50, 50, 0xffffffff, 0, 0, 1, 1, .1f); RS(D3DRS_ZFUNC, D3DCMP_LESSEQUAL); quad(190, 20, 50, 50, 0xffffff00, 0, 0, 1, 1, .2f);
}
static void t_stencil()
{
	clear(); RS(D3DRS_STENCILENABLE, 1); RS(D3DRS_STENCILFUNC, D3DCMP_ALWAYS); RS(D3DRS_STENCILPASS, D3DSTENCILOP_INCRSAT); RS(D3DRS_STENCILMASK, 255); RS(D3DRS_STENCILWRITEMASK, 255); RS(D3DRS_COLORWRITEENABLE, 0);
	quad(20, 20, 140, 140, ~0u); quad(80, 80, 140, 140, ~0u); RS(D3DRS_COLORWRITEENABLE, 15); RS(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP); RS(D3DRS_STENCILFUNC, D3DCMP_EQUAL); RS(D3DRS_STENCILREF, 1); quad(0, 0, 256, 256, 0xff00ff80); RS(D3DRS_STENCILREF, 2); quad(0, 0, 256, 256, 0xffff8000);
}
static void light(int i, D3DLIGHTTYPE t, float r, float g, float b, float x, float y, float z)
{
	D3DLIGHT8 l; memset(&l, 0, sizeof l); l.Type = t; l.Diffuse.r = r; l.Diffuse.g = g; l.Diffuse.b = b; l.Specular.r = l.Specular.g = l.Specular.b = 1; l.Ambient.b = .1f;
	if(t == D3DLIGHT_DIRECTIONAL) { l.Direction.x = x; l.Direction.y = y; l.Direction.z = z; } else { l.Position.x = x; l.Position.y = y; l.Position.z = z; l.Direction.x = -x; l.Direction.y = -y; l.Direction.z = 3 - z; }
	l.Range = 50; l.Attenuation0 = .6f; l.Attenuation1 = .1f; l.Theta = .3f; l.Phi = .8f; l.Falloff = 1; v->SetLight(i, &l); v->LightEnable(i, TRUE);
}
static void mat() { D3DMATERIAL8 m; memset(&m, 0, sizeof m); m.Diffuse.r = m.Diffuse.g = m.Diffuse.b = m.Diffuse.a = 1; m.Specular.r = m.Specular.g = m.Specular.b = .8f; m.Ambient = m.Diffuse; m.Power = 20; m.Emissive.g = .05f; v->SetMaterial(&m); }
static void world(float a, float b, float z) { D3DMATRIX m; rot(&m, a, b, z); v->SetTransform(D3DTS_WORLD, &m); }
static void t_lights() { clear(); mat(); RS(D3DRS_ZENABLE, 1); RS(D3DRS_LIGHTING, 1); RS(D3DRS_SPECULARENABLE, 1); RS(D3DRS_AMBIENT, 0xff202020); RS(D3DRS_COLORVERTEX, 0); light(0, D3DLIGHT_DIRECTIONAL, .8f, .2f, .2f, 1, -1, 1); light(1, D3DLIGHT_POINT, .1f, .7f, .1f, -2, 0, 1); light(2, D3DLIGHT_SPOT, .1f, .1f, 1, 0, 2.5f, 1); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); }
static void t_cull() { clear(); mat(); RS(D3DRS_LIGHTING, 1); light(0, D3DLIGHT_DIRECTIONAL, 1, 1, 1, 0, 0, 1); RS(D3DRS_CULLMODE, D3DCULL_CW); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); }
static void t_cullccw() { clear(); mat(); RS(D3DRS_LIGHTING, 1); light(0, D3DLIGHT_DIRECTIONAL, 1, 1, 1, 0, 0, 1); RS(D3DRS_CULLMODE, D3DCULL_CCW); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); }
static void fog(DWORD vm, DWORD tm) { clear(); IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 64); v->SetTexture(0, t); RS(D3DRS_ZENABLE, 1); RS(D3DRS_FOGENABLE, 1); RS(D3DRS_FOGCOLOR, 0xff8090ff); RS(D3DRS_FOGSTART, F(1.8f)); RS(D3DRS_FOGEND, F(3.4f)); RS(D3DRS_FOGDENSITY, F(.35f)); RS(D3DRS_FOGVERTEXMODE, vm); RS(D3DRS_FOGTABLEMODE, tm); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); if(t) t->Release(); }
static void t_fogv() { fog(D3DFOG_LINEAR, 0); }
static void t_fogt() { fog(0, D3DFOG_LINEAR); }
static void t_foge() { fog(0, D3DFOG_EXP2); }
static void t_fogtl() { clear(); RS(D3DRS_FOGENABLE, 1); RS(D3DRS_FOGCOLOR, 0xffff80ff); for(int i = 0; i < 8; i++) quad(i * 32, 20, 32, 200, 0xff00a000, 0, 0, 1, 1, .5f, (DWORD)(i * 36) << 24); }
static const struct { D3DFORMAT f; const char *n; } fm[] = { {D3DFMT_A8R8G8B8, "A8R8G8B8"}, {D3DFMT_X8R8G8B8, "X8R8G8B8"}, {D3DFMT_R5G6B5, "R5G6B5"}, {D3DFMT_A1R5G5B5, "A1R5G5B5"}, {D3DFMT_X1R5G5B5, "X1R5G5B5"}, {D3DFMT_A4R4G4B4, "A4R4G4B4"}, {D3DFMT_L8, "L8"}, {D3DFMT_A8L8, "A8L8"}, {D3DFMT_A8, "A8"}, {D3DFMT_DXT1, "DXT1"}, {D3DFMT_DXT3, "DXT3"}, {D3DFMT_DXT5, "DXT5"}, {D3DFMT_P8, "P8"}, {D3DFMT_V8U8, "V8U8"}, {D3DFMT_R3G3B2, "R3G3B2"}, {D3DFMT_A4L4, "A4L4"} };
static void t_formats()
{
	clear(); RS(D3DRS_ALPHABLENDENABLE, 1); RS(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); RS(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	for(int i = 0; i < 12; i++) if(SUCCEEDED(d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, desk, 0, D3DRTYPE_TEXTURE, fm[i].f))) { IDirect3DTexture8 *t = tex(fm[i].f, 32); if(!t) continue; v->SetTexture(0, t); quad((i % 4) * 64 + 4, (i / 4) * 64 + 4, 56, 56, ~0u); v->SetTexture(0, NULL); t->Release(); }
}
static void t_mips() { IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 128, 0); if(!t) return; clear(); v->SetTexture(0, t); TS(0, D3DTSS_MIPFILTER, D3DTEXF_POINT); for(int i = 0; i < 6; i++) quad(8 + (i % 3) * 80, 8 + (i / 3) * 80, (float)(64 >> i / 2), (float)(64 >> i / 2), ~0u, 0, 0, 1.f + i, 1.f + i); TS(0, D3DTSS_MIPFILTER, D3DTEXF_LINEAR); TS(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR); TS(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR); quad(8, 170, 240, 80, ~0u, 0, 0, 5, 3); v->SetTexture(0, NULL); t->Release(); }
static void t_address() { static const DWORD a[] = { D3DTADDRESS_WRAP, D3DTADDRESS_MIRROR, D3DTADDRESS_CLAMP, D3DTADDRESS_BORDER }; IDirect3DTexture8 *t = tex(D3DFMT_X8R8G8B8, 32); if(!t) return; clear(); v->SetTexture(0, t); TS(0, D3DTSS_BORDERCOLOR, 0xffff00ff); for(int i = 0; i < 4; i++) { TS(0, D3DTSS_ADDRESSU, a[i]); TS(0, D3DTSS_ADDRESSV, a[(i + 1) & 3]); quad((i & 1) * 128 + 4.f, (i >> 1) * 128 + 4.f, 120, 120, ~0u, -.75f, -.75f, 1.75f, 1.75f); } v->SetTexture(0, NULL); t->Release(); }
static void t_stages()
{
	static const struct { DWORD op; } o[] = { {D3DTOP_MODULATE}, {D3DTOP_MODULATE2X}, {D3DTOP_MODULATE4X}, {D3DTOP_ADD}, {D3DTOP_ADDSIGNED}, {D3DTOP_ADDSIGNED2X}, {D3DTOP_SUBTRACT}, {D3DTOP_ADDSMOOTH}, {D3DTOP_BLENDDIFFUSEALPHA}, {D3DTOP_BLENDTEXTUREALPHA}, {D3DTOP_BLENDFACTORALPHA}, {D3DTOP_BLENDCURRENTALPHA}, {D3DTOP_MODULATEALPHA_ADDCOLOR}, {D3DTOP_DOTPRODUCT3}, {D3DTOP_MULTIPLYADD}, {D3DTOP_LERP} };
	IDirect3DTexture8 *a = tex(D3DFMT_A8R8G8B8, 32), *b = tex(D3DFMT_R5G6B5, 16); if(!a || !b) return; clear(); v->SetTexture(0, a); v->SetTexture(1, b); RS(D3DRS_TEXTUREFACTOR, 0x60c08040); TS(1, D3DTSS_TEXCOORDINDEX, 0); TS(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	for(int i = 0; i < 16; i++) { TS(1, D3DTSS_COLOROP, o[i].op); TS(1, D3DTSS_COLORARG1, D3DTA_TEXTURE); TS(1, D3DTSS_COLORARG2, i & 1 ? D3DTA_CURRENT : D3DTA_CURRENT | D3DTA_COMPLEMENT); TS(1, D3DTSS_COLORARG0, D3DTA_TFACTOR); quad((i & 3) * 64 + 2.f, (i >> 2) * 64 + 2.f, 60, 60, 0xa0ffc0e0); }
	v->SetTexture(0, NULL); v->SetTexture(1, NULL); a->Release(); b->Release();
}
static void t_blend()
{
	static const DWORD m[][3] = { {D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA, D3DBLENDOP_ADD}, {D3DBLEND_ONE, D3DBLEND_ONE, D3DBLENDOP_ADD}, {D3DBLEND_ZERO, D3DBLEND_SRCCOLOR, D3DBLENDOP_ADD}, {D3DBLEND_DESTCOLOR, D3DBLEND_SRCCOLOR, D3DBLENDOP_ADD}, {D3DBLEND_INVDESTCOLOR, D3DBLEND_ONE, D3DBLENDOP_ADD}, {D3DBLEND_ONE, D3DBLEND_ONE, D3DBLENDOP_REVSUBTRACT}, {D3DBLEND_ONE, D3DBLEND_ONE, D3DBLENDOP_MIN}, {D3DBLEND_ONE, D3DBLEND_ONE, D3DBLENDOP_MAX}, {D3DBLEND_ZERO, D3DBLEND_INVSRCCOLOR, D3DBLENDOP_ADD} };
	clear(0xff406080); quad(0, 100, 256, 60, 0xffc0a020); RS(D3DRS_ALPHABLENDENABLE, 1); for(int i = 0; i < 9; i++) { RS(D3DRS_SRCBLEND, m[i][0]); RS(D3DRS_DESTBLEND, m[i][1]); RS(D3DRS_BLENDOP, m[i][2]); quad((i % 3) * 85 + 4.f, (i / 3) * 85 + 4.f, 76, 76, 0x60d04090); }
}
static void t_atest() { IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 32); if(!t) return; clear(); v->SetTexture(0, t); RS(D3DRS_ALPHATESTENABLE, 1); RS(D3DRS_ALPHAREF, 0x90); RS(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL); quad(4, 4, 120, 120, ~0u); RS(D3DRS_ALPHAFUNC, D3DCMP_LESS); quad(132, 4, 120, 120, ~0u); RS(D3DRS_ALPHAREF, 0x80); RS(D3DRS_ALPHAFUNC, D3DCMP_EQUAL); quad(4, 132, 120, 120, ~0u); RS(D3DRS_ALPHAFUNC, D3DCMP_NEVER); quad(132, 132, 120, 120, ~0u); v->SetTexture(0, NULL); t->Release(); }
static void t_prims()
{
	TL p[40]; WORD ix[] = { 0, 1, 2, 2, 1, 3 }; int i; memset(p, 0, sizeof p); clear(); for(i = 0; i < 40; i++) { p[i].z = .5f; p[i].w = 1; p[i].c = 0xff000000 | (i * 6) << 16 | (255 - i * 6) << 8 | 0x80; p[i].x = 10.f + i * 6; p[i].y = 20.f + (i & 1) * 20; }
	RS(D3DRS_POINTSIZE, F(3)); C(v->DrawPrimitiveUP(D3DPT_POINTLIST, 40, p, sizeof *p)); for(i = 0; i < 40; i++) p[i].y += 40; C(v->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 38, p, sizeof *p)); p[0].x = 60; p[0].y = 180; for(i = 1; i < 14; i++) { p[i].x = 60 + 50 * cosf(i * .5f); p[i].y = 180 + 50 * sinf(i * .5f); } C(v->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 12, p, sizeof *p));
	for(i = 0; i < 4; i++) { p[i].x = 150.f + (i & 1) * 80; p[i].y = 130.f + (i >> 1) * 80; } C(v->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, ix, D3DFMT_INDEX16, p, sizeof *p));
}
static void t_lines() { TL p[12]; int i; memset(p, 0, sizeof p); clear(0xff000000); for(i = 0; i < 12; i++) { p[i].z = .5f; p[i].w = 1; p[i].c = 0xffffffff; p[i].x = 20.f + i * 18; p[i].y = i & 1 ? 100.f : 40.f; } C(v->DrawPrimitiveUP(D3DPT_LINESTRIP, 11, p, sizeof *p)); for(i = 0; i < 12; i++) p[i].y += 100; C(v->DrawPrimitiveUP(D3DPT_LINELIST, 6, p, sizeof *p)); }
static void t_wire() { clear(0xff000000); RS(D3DRS_FILLMODE, D3DFILL_WIREFRAME); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2); TS(0, D3DTSS_COLORARG2, D3DTA_TFACTOR); RS(D3DRS_TEXTUREFACTOR, 0xffffffff); drawball(); }
static void t_sprites()
{
	struct { float x, y, z, s; DWORD c; } p[6]; IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 32); if(!t) return; clear(); v->SetTexture(0, t); for(int i = 0; i < 6; i++) { p[i].x = -1.f + i * .4f; p[i].y = -.8f + i * .3f; p[i].z = 2.f + i * .5f; p[i].s = 1.f; p[i].c = 0xffffffff; }
	RS(D3DRS_POINTSPRITEENABLE, 1); RS(D3DRS_POINTSCALEENABLE, 1); RS(D3DRS_POINTSCALE_A, F(0)); RS(D3DRS_POINTSCALE_B, F(0)); RS(D3DRS_POINTSCALE_C, F(9)); RS(D3DRS_POINTSIZE_MAX, F(64)); v->SetVertexShader(D3DFVF_XYZ | D3DFVF_PSIZE | D3DFVF_DIFFUSE); C(v->DrawPrimitiveUP(D3DPT_POINTLIST, 6, p, sizeof *p)); v->SetTexture(0, NULL); t->Release();
}
static void t_clip() { float a[4] = { 1, 0, 0, .2f }, b[4] = { 0, 1, 0, .3f }; clear(); mat(); RS(D3DRS_LIGHTING, 1); RS(D3DRS_ZENABLE, 1); light(0, D3DLIGHT_DIRECTIONAL, 1, 1, .5f, .3f, -.5f, 1); v->SetClipPlane(0, a); v->SetClipPlane(1, b); RS(D3DRS_CLIPPLANEENABLE, 3); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); }
static void t_viewport() { D3DVIEWPORT8 o, w = { 60, 40, 100, 160, .2f, .9f }; v->GetViewport(&o); clear(); mat(); RS(D3DRS_LIGHTING, 1); light(0, D3DLIGHT_DIRECTIONAL, 1, .5f, .5f, .3f, -.5f, 1); C(v->SetViewport(&w)); v->Clear(0, NULL, D3DCLEAR_TARGET, 0xff600060, 1, 0); world(.4f, .6f, 2.2f); v->SetVertexShader(FTN); drawball(); C(v->SetViewport(&o)); }
static void t_texgen() { D3DMATRIX m; IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 64); if(!t) return; clear(); RS(D3DRS_ZENABLE, 1); v->SetTexture(0, t); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); TS(0, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACENORMAL); ident(&m); m._11 = .5f; m._22 = -.5f; m._41 = m._42 = .5f; v->SetTransform(D3DTS_TEXTURE0, &m); TS(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); v->SetTexture(0, NULL); t->Release(); }
static void t_texmat() { D3DMATRIX m; IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 64); if(!t) return; clear(); RS(D3DRS_ZENABLE, 1); v->SetTexture(0, t); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); ident(&m); m._11 = .7f; m._12 = .7f; m._21 = -.7f; m._22 = .7f; m._31 = .3f; v->SetTransform(D3DTS_TEXTURE0, &m); TS(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); v->SetTexture(0, NULL); t->Release(); }
static void t_cube()
{
	IDirect3DCubeTexture8 *t = NULL; D3DLOCKED_RECT r; if(!(caps.TextureCaps & D3DPTEXTURECAPS_CUBEMAP)) { say("no cube maps"); return; } C(v->CreateCubeTexture(32, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t));
	for(int f = 0; f < 6; f++) { static const DWORD c[] = { 0xffff4040, 0xff40ff40, 0xff4040ff, 0xffffff40, 0xffff40ff, 0xff40ffff }; C(t->LockRect((D3DCUBEMAP_FACES)f, 0, &r, NULL, 0)); fill((BYTE *)r.pBits, r.Pitch, D3DFMT_A8R8G8B8, 32, c[f]); t->UnlockRect((D3DCUBEMAP_FACES)f, 0); }
	clear(); RS(D3DRS_ZENABLE, 1); v->SetTexture(0, t); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); TS(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP); TS(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP); TS(0, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR); TS(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT3); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); v->SetTexture(0, NULL); t->Release();
}
static void t_volume()
{
	IDirect3DVolumeTexture8 *t = NULL; D3DLOCKED_BOX b; if(!(caps.TextureCaps & D3DPTEXTURECAPS_VOLUMEMAP)) { say("no volume textures"); return; } C(v->CreateVolumeTexture(16, 16, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t)); C(t->LockBox(0, &b, NULL, 0)); static const DWORD c[] = { 0xffff4040, 0xff40ff40, 0xff4040ff, 0xffffff40 }; for(int z = 0; z < 4; z++) fill((BYTE *)b.pBits + z * b.SlicePitch, b.RowPitch, D3DFMT_A8R8G8B8, 16, c[z]); t->UnlockBox(0);
	struct { float x, y, z, w, u, v, q; } p[4]; clear(); v->SetTexture(0, t); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); v->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0)); for(int i = 0; i < 4; i++) { for(int k = 0; k < 4; k++) { p[k].x = (i & 1) * 128 + 3.5f + (k & 1) * 120; p[k].y = (i >> 1) * 128 + 3.5f + (k >> 1) * 120; p[k].z = .5f; p[k].w = 1; p[k].u = (float)(k & 1); p[k].v = (float)(k >> 1); p[k].q = .125f + i * .25f; } C(v->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, p, sizeof *p)); } v->SetTexture(0, NULL); t->Release();
}
static void t_rtt()
{
	IDirect3DTexture8 *t = NULL, *u = NULL; IDirect3DSurface8 *s, *bb, *zz = NULL, *nz = NULL; D3DVIEWPORT8 o; v->GetViewport(&o); C(v->CreateTexture(128, 128, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &t)); C(v->CreateTexture(64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R5G6B5, D3DPOOL_DEFAULT, &u)); C(v->CreateDepthStencilSurface(128, 128, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &nz));
	C(v->GetRenderTarget(&bb)); v->GetDepthStencilSurface(&zz); clear(); C(t->GetSurfaceLevel(0, &s)); C(v->SetRenderTarget(s, nz)); v->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff004000, 1, 0); mat(); RS(D3DRS_ZENABLE, 1); RS(D3DRS_LIGHTING, 1); light(0, D3DLIGHT_DIRECTIONAL, 1, .5f, .5f, .3f, -.5f, 1); world(.4f, .6f, 2.6f); v->SetVertexShader(FTN); drawball(); s->Release();
	C(u->GetSurfaceLevel(0, &s)); C(v->SetRenderTarget(s, NULL)); RS(D3DRS_ZENABLE, 0); RS(D3DRS_LIGHTING, 0); v->Clear(0, NULL, D3DCLEAR_TARGET, 0xff800000, 1, 0); v->SetTexture(0, t); quad(8, 8, 48, 48, ~0u); v->SetTexture(0, NULL); s->Release();
	C(v->SetRenderTarget(bb, zz)); C(v->SetViewport(&o)); v->SetTexture(0, t); quad(4, 4, 120, 120, ~0u); v->SetTexture(0, u); quad(132, 60, 120, 120, 0xffffff80); v->SetTexture(0, NULL); if(zz) zz->Release(); nz->Release(); bb->Release(); t->Release(); u->Release();
}
static void t_copyrects()
{
	IDirect3DTexture8 *m = tex(D3DFMT_X8R8G8B8, 64), *t = NULL, *r = NULL, *x = NULL, *xm = tex(D3DFMT_DXT1, 64); IDirect3DSurface8 *a, *b, *bb, *sys = NULL; if(!m || !xm) return; C(v->CreateTexture(64, 64, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &t)); C(v->CreateTexture(128, 128, 1, D3DUSAGE_RENDERTARGET, desk, D3DPOOL_DEFAULT, &r)); C(v->CreateTexture(64, 64, 1, 0, D3DFMT_DXT1, D3DPOOL_DEFAULT, &x));
	clear(); C(v->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &bb)); quad(10, 10, 60, 60, 0xffff4000);
	m->GetSurfaceLevel(0, &a); t->GetSurfaceLevel(0, &b); C(v->CopyRects(a, NULL, 0, b, NULL)); RECT q = { 8, 8, 40, 24 }; POINT p = { 20, 40 }; C(v->CopyRects(a, &q, 1, b, &p)); a->Release(); b->Release();                                              /* managed -> default */
	xm->GetSurfaceLevel(0, &a); x->GetSurfaceLevel(0, &b); C(v->CopyRects(a, NULL, 0, b, NULL)); RECT qx = { 0, 0, 32, 16 }; POINT px = { 32, 32 }; C(v->CopyRects(a, &qx, 1, b, &px)); a->Release(); b->Release();
	v->SetTexture(0, t); quad(80, 10, 64, 64, ~0u); v->SetTexture(0, x); quad(160, 10, 64, 64, ~0u);
	C(r->GetSurfaceLevel(0, &b)); RECT s0 = { 0, 0, 128, 128 }; POINT p0 = { 0, 0 }; C(v->CopyRects(bb, &s0, 1, b, &p0)); b->Release(); v->SetTexture(0, r); quad(10, 120, 120, 120, ~0u); v->SetTexture(0, NULL);                              /* back buffer -> texture, as trails and blur do */
	C(v->CreateImageSurface(100, 100, desk, &sys)); RECT s1 = { 60, 0, 160, 100 }; C(v->CopyRects(bb, &s1, 1, sys, &p0)); RECT s2 = { 10, 10, 90, 90 }; POINT p2 = { 150, 150 }; C(v->CopyRects(sys, &s2, 1, bb, &p2)); sys->Release();                  /* back buffer part -> memory -> back buffer */
	bb->Release(); m->Release(); t->Release(); r->Release(); x->Release(); xm->Release();
}
static void t_bump()
{
	if(!(caps.TextureOpCaps & D3DTEXOPCAPS_BUMPENVMAP) || FAILED(d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, desk, 0, D3DRTYPE_TEXTURE, D3DFMT_V8U8))) { say("no bump mapping"); clear(); return; }
	IDirect3DTexture8 *a = tex(D3DFMT_V8U8, 32), *b = tex(D3DFMT_A8R8G8B8, 64); if(!a || !b) return; clear(); v->SetTexture(0, a); v->SetTexture(1, b); TS(0, D3DTSS_COLOROP, D3DTOP_BUMPENVMAP); TS(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); TS(0, D3DTSS_BUMPENVMAT00, F(.3f)); TS(0, D3DTSS_BUMPENVMAT01, F(0)); TS(0, D3DTSS_BUMPENVMAT10, F(0)); TS(0, D3DTSS_BUMPENVMAT11, F(.2f)); TS(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1); TS(1, D3DTSS_TEXCOORDINDEX, 0); quad(10, 10, 236, 236, ~0u); v->SetTexture(0, NULL); v->SetTexture(1, NULL); a->Release(); b->Release();
}
static void mul(const D3DMATRIX *a, const D3DMATRIX *b, float *t) { for(int i = 0; i < 4; i++) for(int j = 0; j < 4; j++) { float s = 0; for(int k = 0; k < 4; k++) s += a->m[i][k] * b->m[k][j]; t[j * 4 + i] = s; } }
static DWORD vs(const DWORD *code) { static const DWORD decl[] = { D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT3), D3DVSD_REG(3, D3DVSDT_FLOAT3), D3DVSD_REG(7, D3DVSDT_FLOAT2), D3DVSD_END() }; DWORD h = 0; HRESULT r = v->CreateVertexShader(decl, code, &h, 0); if(FAILED(r)) { say("FAIL %s vertex shader hr %08lx", cur, r); fails++; } return h; }
static DWORD ps(const DWORD *code) { DWORD h = 0; HRESULT r = v->CreatePixelShader(code, &h); if(FAILED(r)) { say("FAIL %s pixel shader hr %08lx", cur, r); fails++; } return h; }
static void mvp() { D3DMATRIX w, p; float t[16]; rot(&w, .4f, .6f, 2.6f); persp(&p); mul(&w, &p, t); v->SetVertexShaderConstant(0, t, 4); }
static void t_vs11()
{
	if(caps.VertexShaderVersion < D3DVS_VERSION(1, 1)) { say("no vertex shaders"); clear(); return; } float k[16] = { .5f, .6f, -.6f, 0, 0, 0, 0, 0, 1, .8f, .6f, 1, .1f, .1f, .2f, 0 }; DWORD h = vs(vs_light); if(!h) return; clear(); RS(D3DRS_ZENABLE, 1); mvp(); C(v->SetVertexShaderConstant(4, k, 4)); IDirect3DTexture8 *t = tex(D3DFMT_A8R8G8B8, 64); v->SetTexture(0, t); C(v->SetVertexShader(h)); drawball(); v->SetTexture(0, NULL); t->Release(); v->SetVertexShader(FTL); C(v->DeleteVertexShader(h));
}
static void t_vspal()
{
	if(caps.VertexShaderVersion < D3DVS_VERSION(1, 1)) { say("no vertex shaders"); clear(); return; } float k[32] = { -.4f, 0, 0, 0, .4f, 0, 0, 0, 0, -.4f, 0, 0, 0, .4f, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1, 0, 1 }; DWORD h = vs(vs_pal); if(!h) return; clear(); mvp(); C(v->SetVertexShaderConstant(10, k, 8)); static TN b[33 * 17]; memcpy(b, ball, sizeof b); for(int i = 0; i < 33 * 17; i++) b[i].nx = (float)(i / 33 * 4 / 17); C(v->SetVertexShader(h)); TS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2); C(v->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 33 * 17, 1024, bidx, D3DFMT_INDEX16, b, sizeof *b)); v->SetVertexShader(FTL); C(v->DeleteVertexShader(h));
}
static void pstest(const DWORD *code, D3DFORMAT f0, DWORD ver)
{
	if(caps.PixelShaderVersion < ver) { say("no pixel shaders %lx", ver & 0xffff); clear(); return; } DWORD h = ps(code); if(!h) return; IDirect3DTexture8 *a = tex(f0, 32), *b = tex(D3DFMT_A8R8G8B8, 64); if(!a || !b) return; float k[12] = { .5f, .5f, .5f, .5f, .6f, .3f, .8f, 1, .5f, .5f, .5f, 0 }, k3[4] = { .1f, 0, .1f, 0 };
	struct { float x, y, z, w; DWORD c; float u, v, s, t; } q[4]; for(int i = 0; i < 4; i++) { q[i].x = 9.5f + (i & 1) * 236; q[i].y = 9.5f + (i >> 1) * 236; q[i].z = .5f; q[i].w = 1; q[i].c = i & 1 ? 0xffff8040 : 0x8040c0ff; q[i].u = q[i].s = (float)(i & 1); q[i].v = q[i].t = (float)(i >> 1); }
	clear(); v->SetTexture(0, a); v->SetTexture(1, b); TS(1, D3DTSS_BUMPENVMAT00, F(.3f)); TS(1, D3DTSS_BUMPENVMAT01, F(0)); TS(1, D3DTSS_BUMPENVMAT10, F(0)); TS(1, D3DTSS_BUMPENVMAT11, F(.2f)); C(v->SetPixelShaderConstant(0, k, 3)); C(v->SetPixelShaderConstant(3, k3, 1)); C(v->SetPixelShader(h)); v->SetVertexShader(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX2); C(v->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof *q)); v->SetPixelShader(0); v->SetTexture(0, NULL); v->SetTexture(1, NULL); a->Release(); b->Release(); C(v->DeletePixelShader(h));
}
static void t_ps11() { pstest(ps_mod, D3DFMT_A8R8G8B8, D3DPS_VERSION(1, 1)); }
static void t_pscnd() { pstest(ps_cnd, D3DFMT_A8R8G8B8, D3DPS_VERSION(1, 1)); }
static void t_psbem() { pstest(ps_bem, D3DFMT_V8U8, D3DPS_VERSION(1, 1)); }
static void t_ps14() { pstest(ps_14, D3DFMT_A8R8G8B8, D3DPS_VERSION(1, 4)); }
static void t_stateblock() { DWORD b; clear(); C(v->BeginStateBlock()); RS(D3DRS_ALPHABLENDENABLE, 1); RS(D3DRS_SRCBLEND, D3DBLEND_ONE); RS(D3DRS_DESTBLEND, D3DBLEND_ONE); C(v->EndStateBlock(&b)); quad(10, 10, 150, 150, 0xff600000); C(v->ApplyStateBlock(b)); quad(80, 80, 150, 150, 0xff006040); RS(D3DRS_SRCBLEND, D3DBLEND_ZERO); C(v->CaptureStateBlock(b)); RS(D3DRS_SRCBLEND, D3DBLEND_ONE); C(v->ApplyStateBlock(b)); quad(0, 0, 256, 256, 0xffffffff); C(v->DeleteStateBlock(b)); }
static void t_dynamic()
{
	IDirect3DVertexBuffer8 *b = NULL; IDirect3DIndexBuffer8 *x = NULL; TL *p; WORD *ip; UINT at = 0; C(v->CreateVertexBuffer(400 * sizeof(TL), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, FTL, D3DPOOL_DEFAULT, &b)); C(v->CreateIndexBuffer(12, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &x)); C(x->Lock(0, 0, (BYTE **)&ip, 0)); static const WORD q[] = { 0, 1, 2, 2, 1, 3 }; memcpy(ip, q, 12); x->Unlock(); clear(); v->SetVertexShader(FTL); C(v->SetStreamSource(0, b, sizeof(TL)));
	for(int i = 0; i < 1024; i++) { DWORD fl = at + 4 > 400 ? (at = 0, D3DLOCK_DISCARD) : D3DLOCK_NOOVERWRITE; C(b->Lock(at * sizeof(TL), 4 * sizeof(TL), (BYTE **)&p, fl)); float X = (float)(i % 32 * 8), Y = (float)(i / 32 * 8); for(int k = 0; k < 4; k++) { TL t = { X + (k & 1) * 7 - .5f, Y + (k >> 1) * 7 - .5f, .5f, 1, 0xff000000 | i * 7919, 0, 0, 0 }; p[k] = t; } b->Unlock(); C(v->SetIndices(x, at)); C(v->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 4, 0, 2)); at += 4; }
	v->SetStreamSource(0, NULL, 0); v->SetIndices(NULL, 0); b->Release(); x->Release();
}
static void t_zbias() { clear(); RS(D3DRS_ZENABLE, 1); D3DMATRIX m; rot(&m, .9f, 0, 2.6f); v->SetTransform(D3DTS_WORLD, &m); struct { float x, y, z; DWORD c; } q[4]; v->SetVertexShader(D3DFVF_XYZ | D3DFVF_DIFFUSE); for(int k = 0; k < 2; k++) { for(int i = 0; i < 4; i++) { float e = k ? .6f : 1.2f; q[i].x = i & 1 ? e : -e; q[i].y = i >> 1 ? -e : e; q[i].z = 0; q[i].c = k ? 0xffffff00 : 0xff0060a0; } RS(D3DRS_ZBIAS, k * 8); RS(D3DRS_ZFUNC, k ? D3DCMP_LESS : D3DCMP_LESSEQUAL); C(v->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof *q)); } }

static const struct { const char *n; void (*f)(); } tests[] = { {"shade", t_shade}, {"depth", t_depth}, {"stencil", t_stencil}, {"lights", t_lights}, {"cull_cw", t_cull}, {"cull_ccw", t_cullccw}, {"fog_vertex", t_fogv}, {"fog_table", t_fogt}, {"fog_exp2", t_foge}, {"fog_tl", t_fogtl}, {"formats", t_formats}, {"mips", t_mips}, {"address", t_address}, {"stages", t_stages}, {"blend", t_blend}, {"alphatest", t_atest}, {"prims", t_prims}, {"lines", t_lines}, {"wire", t_wire}, {"sprites", t_sprites}, {"clipplanes", t_clip}, {"viewport", t_viewport}, {"texgen", t_texgen}, {"texmatrix", t_texmat}, {"cubemap", t_cube}, {"volume", t_volume}, {"rendertex", t_rtt}, {"copyrects", t_copyrects}, {"bump", t_bump}, {"vs11", t_vs11}, {"vs_palette", t_vspal}, {"ps11", t_ps11}, {"ps_cnd", t_pscnd}, {"ps_bem", t_psbem}, {"ps14", t_ps14}, {"stateblock", t_stateblock}, {"dynamic", t_dynamic}, {"zbias", t_zbias} };

static void draw_all() { for(unsigned i = 0; i < sizeof tests / sizeof *tests; i++) { cur = tests[i].n; if(only && strcmp(only, cur)) continue; defaults(); if(FAILED(v->BeginScene())) { fails++; say("FAIL %s BeginScene", cur); return; } tests[i].f(); v->EndScene(); grab(cur); defaults(); v->Present(NULL, NULL, NULL, NULL); } cur = "-"; }
static int params(int w, int h, D3DFORMAT f, BOOL windowed, D3DSWAPEFFECT s, int count, D3DMULTISAMPLE_TYPE ms = D3DMULTISAMPLE_NONE)
{ memset(&pp, 0, sizeof pp); pp.BackBufferWidth = w; pp.BackBufferHeight = h; pp.BackBufferFormat = f; pp.BackBufferCount = count; pp.SwapEffect = s; pp.hDeviceWindow = win; pp.Windowed = windowed; pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = f == D3DFMT_R5G6B5 ? D3DFMT_D16 : D3DFMT_D24S8; pp.MultiSampleType = ms; return 0; }
/* what the screen shows, as GetFrontBuffer tells it */
static void front(const char *name) { D3DDISPLAYMODE m; IDirect3DSurface8 *s = NULL; D3DLOCKED_RECT r; HRESULT h; C(v->GetDisplayMode(&m)); C(v->CreateImageSurface(m.Width, m.Height, D3DFMT_A8R8G8B8, &s)); h = v->GetFrontBuffer(s); if(FAILED(h)) { say("front %s: hr %08lx", name, h); s->Release(); return; }
	RECT w; GetClientRect(win, &w); POINT o = { 0, 0 }; ClientToScreen(win, &o); static const int at[][2] = { {20, 20}, {200, 20}, {128, 128}, {20, 200}, {230, 230} }; char b[200] = ""; C(s->LockRect(&r, NULL, D3DLOCK_READONLY)); for(int i = 0; i < 5; i++) sprintf(b + strlen(b), " %06lx", ((DWORD *)((BYTE *)r.pBits + (o.y + at[i][1]) * r.Pitch))[o.x + at[i][0]] & 0xffffff); s->UnlockRect(); s->Release(); say("front %s:%s", name, b); }
static void pattern() { defaults(); v->BeginScene(); clear(0xff0000ff); quad(0, 0, 128, 128, 0xffff0000); quad(128, 0, 128, 128, 0xff00ff00); quad(0, 128, 128, 128, 0xffffffff); v->EndScene(); }
static void presents()
{
	cur = "present"; pattern(); C(v->Present(NULL, NULL, NULL, NULL)); front("whole"); clear(0xff000000); C(v->Present(NULL, NULL, NULL, NULL)); pattern(); RECT s = { 64, 64, 192, 192 }, t = { 100, 100, 228, 228 }; C(v->Present(&s, &t, NULL, NULL)); front("part"); clear(0xff000000); C(v->Present(NULL, NULL, NULL, NULL)); pattern(); RECT u = { 100, 0, 256, 156 }; C(v->Present(NULL, &u, NULL, NULL)); front("dest"); cur = "-";
}
static void modes()
{
	UINT n = d->GetAdapterModeCount(0), i, k, twice = 0; static D3DDISPLAYMODE m[400]; for(i = 0; i < n && i < 400; i++) { d->EnumAdapterModes(0, i, &m[i]); for(k = 0; k < i; k++) if(!memcmp(&m[i], &m[k], sizeof *m)) twice++; } say("modes %u listed twice %u", n, twice); for(i = 0; i < n && i < 400; i++) say("mode %ux%u format %lu hz %u", m[i].Width, m[i].Height, (DWORD)m[i].Format, m[i].RefreshRate);
	static const struct { int w, h; D3DFORMAT f; D3DSWAPEFFECT s; int c; const char *n; } q[] = { {640, 480, D3DFMT_X8R8G8B8, D3DSWAPEFFECT_DISCARD, 1, "640x480x32 discard"}, {800, 600, D3DFMT_R5G6B5, D3DSWAPEFFECT_FLIP, 1, "800x600x16 flip"}, {640, 480, D3DFMT_R5G6B5, D3DSWAPEFFECT_FLIP, 2, "640x480x16 flip 2 buffers"}, {1024, 768, D3DFMT_X8R8G8B8, D3DSWAPEFFECT_FLIP, 1, "1024x768x32 flip"}, {800, 600, D3DFMT_X8R8G8B8, D3DSWAPEFFECT_COPY, 1, "800x600x32 copy"} };
	for(i = 0; i < 5; i++) { cur = q[i].n; params(q[i].w, q[i].h, q[i].f, FALSE, q[i].s, q[i].c); HRESULT h = v->Reset(&pp); if(FAILED(h)) { say("FAIL reset %s hr %08lx", cur, h); fails++; continue; } SetWindowPos(win, HWND_TOPMOST, 0, 0, q[i].w, q[i].h, SWP_SHOWWINDOW); MSG g; while(PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) DispatchMessage(&g); for(k = 0; k < 6; k++) { pattern(); h = v->Present(NULL, NULL, NULL, NULL); if(FAILED(h)) { say("FAIL present %s hr %08lx", cur, h); fails++; break; } } front(cur); }
	cur = "-"; params(N, N, desk, TRUE, D3DSWAPEFFECT_COPY, 1); HRESULT h = v->Reset(&pp); if(FAILED(h)) { say("FAIL reset to window hr %08lx", h); fails++; } SetWindowPos(win, HWND_TOPMOST, 40, 40, N, N, SWP_SHOWWINDOW);
}
static void msaa(HWND w)
{
	for(int k = 2; k <= 4; k += 2) { cur = "msaa"; HRESULT a = d->CheckDeviceMultiSampleType(0, D3DDEVTYPE_HAL, desk, TRUE, (D3DMULTISAMPLE_TYPE)k), b = d->CheckDeviceMultiSampleType(0, D3DDEVTYPE_HAL, D3DFMT_D24S8, TRUE, (D3DMULTISAMPLE_TYPE)k); say("msaa %dx colour %08lx depth %08lx", k, a, b); if(FAILED(a) || FAILED(b)) continue;
		params(N, N, desk, TRUE, D3DSWAPEFFECT_DISCARD, 1, (D3DMULTISAMPLE_TYPE)k); HRESULT h = v->Reset(&pp); if(FAILED(h)) { say("FAIL msaa reset hr %08lx", h); fails++; continue; } defaults(); v->BeginScene(); t_shade(); v->EndScene(); h = v->Present(NULL, NULL, NULL, NULL); say("msaa %dx present %08lx", k, h); if(FAILED(h)) fails++; front("msaa"); }
	cur = "-";
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }
int main(int argc, char **argv)
{
	const char *dll = argc > 2 ? argv[2] : "d3d8.dll"; char p[MAX_PATH]; if(argc < 2) return 9; strcpy(out, argv[1]); only = argc > 3 ? argv[3] : NULL; CreateDirectoryA(out, NULL); sprintf(p, "%s\\report.txt", out); rep = fopen(p, "w"); sprintf(p, "%s\\ALL.BIN", out); DeleteFileA(p);
	WNDCLASSA wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "d8feat"; RegisterClassA(&wc); win = CreateWindowExA(WS_EX_TOPMOST, "d8feat", "d8feat", WS_POPUP | WS_VISIBLE, 40, 40, N, N, NULL, NULL, wc.hInstance, NULL);
	HMODULE m = LoadLibraryA(dll); create_t c = m ? (create_t)GetProcAddress(m, "Direct3DCreate8") : NULL; if(!c) { say("FAIL load %s error %lu", dll, GetLastError()); return 2; } GetModuleFileNameA(m, p, sizeof p); say("loaded %s", p); d = c(D3D_SDK_VERSION); if(!d) { say("FAIL Direct3DCreate8"); return 3; }
	D3DADAPTER_IDENTIFIER8 id; memset(&id, 0, sizeof id); d->GetAdapterIdentifier(0, 0, &id); say("adapter driver %s | %s | %04lx:%04lx subsys %08lx rev %lx", id.Driver, id.Description, id.VendorId, id.DeviceId, id.SubSysId, id.Revision);
	D3DDISPLAYMODE dm; d->GetAdapterDisplayMode(0, &dm); desk = dm.Format; say("desktop %ux%u format %lu", dm.Width, dm.Height, (DWORD)desk); d->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps); say("vs %08lx ps %08lx consts %lu stages %lu simultaneous %lu streams %lu maxtex %lu lights %lu clip %lu devcaps %08lx texcaps %08lx rastercaps %08lx opcaps %08lx", caps.VertexShaderVersion, caps.PixelShaderVersion, caps.MaxVertexShaderConst, caps.MaxTextureBlendStages, caps.MaxSimultaneousTextures, caps.MaxStreams, caps.MaxTextureWidth, caps.MaxActiveLights, caps.MaxUserClipPlanes, caps.DevCaps, caps.TextureCaps, caps.RasterCaps, caps.TextureOpCaps);
	for(unsigned i = 0; i < sizeof fm / sizeof *fm; i++) say("format %s %s", fm[i].n, SUCCEEDED(d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, desk, 0, D3DRTYPE_TEXTURE, fm[i].f)) ? "yes" : "no");
	mkball(); params(N, N, desk, TRUE, D3DSWAPEFFECT_COPY, 1); HRESULT h = d->CreateDevice(0, D3DDEVTYPE_HAL, win, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &v); if(FAILED(h)) { say("hardware vertex processing hr %08lx, trying software", h); h = d->CreateDevice(0, D3DDEVTYPE_HAL, win, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &v); } if(FAILED(h)) { say("FAIL CreateDevice hr %08lx", h); return 4; } v->GetDeviceCaps(&caps);
	draw_all(); if(!only) { presents(); if(!getenv("D8FEAT_NOMODES")) modes(); msaa(win); }
	ULONG r1 = v->Release(); ULONG r2 = d->Release(); say("released device %lu d3d %lu", r1, r2); say(fails ? "DONE with %d failures" : "DONE all good", fails); return fails != 0;
}
