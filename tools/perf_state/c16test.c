/* c16test [SECONDS]: is a Direct3D 8 picture the same with the 16-bit colour target?
 *
 * Draws fixed scenes full screen at 800x600x16 and saves each back buffer, so that c16diff.py
 * can compare two driver builds pixel by pixel. Then it times two scenes with Present.
 * Files: c16_N.raw (800x600 RGB565, rows without padding) and c16test.txt.
 * Put d3d-side DLLs under test (mesa3d.dll, vmhal3d.dll) in the same folder.
 */
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define W 800
#define H 600
#define FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

struct vertex { float x, y, z, rhw; DWORD c; float u, v; };
static IDirect3DDevice8 *dev;
static IDirect3DTexture8 *tex;
static FILE *lg;
static int bad;
#define TRY(e) do { HRESULT hr_ = (e); if (FAILED(hr_)) { bad++; fprintf(lg, "line %d: %08lx\n", __LINE__, hr_); } } while (0)
#define RS(s, v) TRY(IDirect3DDevice8_SetRenderState(dev, s, v))

static void quad(float x0, float y0, float x1, float y1, float z, DWORD a, DWORD b, DWORD c, DWORD d, float rep)
{
    struct vertex v[4] = { { x0, y0, z, 1, a, 0, 0 }, { x1, y0, z, 1, b, rep, 0 },
                           { x0, y1, z, 1, c, 0, rep }, { x1, y1, z, 1, d, rep, rep } };
    TRY(IDirect3DDevice8_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(v[0])));
}

static void texture(int on)
{
    TRY(IDirect3DDevice8_SetTexture(dev, 0, on ? (IDirect3DBaseTexture8 *)tex : NULL));
    TRY(IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLOROP, on ? D3DTOP_MODULATE : D3DTOP_SELECTARG2));
    TRY(IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2));
}

enum { SOLID, RAMP, RAMP_DITHER, TEXTURED, BLEND, ADD, DESTALPHA, BLEND_DITHER, KEEP, NSCENE };
static const char *names[] = { "solid colours", "colour ramps", "ramps, dithered", "textured, depth test",
    "20 blended layers", "additive layers", "destination alpha", "blended, dithered", "drawn over last frame" };

static void scene(int s)
{
    if (s != KEEP) TRY(IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff204060, 1, 0));
    TRY(IDirect3DDevice8_BeginScene(dev));
    RS(D3DRS_LIGHTING, FALSE); RS(D3DRS_CULLMODE, D3DCULL_NONE); RS(D3DRS_ZENABLE, TRUE);
    RS(D3DRS_ALPHABLENDENABLE, s == BLEND || s == ADD || s == DESTALPHA || s == BLEND_DITHER || s == KEEP);
    RS(D3DRS_DITHERENABLE, s == RAMP_DITHER || s == BLEND_DITHER);
    RS(D3DRS_SRCBLEND, s == DESTALPHA ? D3DBLEND_DESTALPHA : D3DBLEND_SRCALPHA);
    RS(D3DRS_DESTBLEND, s == ADD ? D3DBLEND_ONE : s == DESTALPHA ? D3DBLEND_INVDESTALPHA : D3DBLEND_INVSRCALPHA);
    texture(s == TEXTURED);
    if (s == SOLID) {
        for (int i = 0; i < 64; i++) {      /* every value here exists exactly in RGB565 */
            DWORD r = (i & 3) * 255 / 3 ? ((i & 3) == 3 ? 255 : (i & 3) == 2 ? 173 : 82) : 0;
            DWORD g = (i >> 2 & 3) == 3 ? 255 : (i >> 2 & 3) == 2 ? 170 : (i >> 2 & 3) ? 85 : 0;
            DWORD b = (i >> 4) == 3 ? 255 : (i >> 4) == 2 ? 173 : (i >> 4) ? 82 : 0;
            DWORD c = 0xff000000 | r << 16 | g << 8 | b;
            quad((i & 7) * 100.0f, (i >> 3) * 75.0f, (i & 7) * 100 + 99.0f, (i >> 3) * 75 + 74.0f, 0.5f, c, c, c, c, 1);
        }
    } else if (s == RAMP || s == RAMP_DITHER) {
        quad(0, 0, W, H / 2, 0.5f, 0xff000000, 0xffff0000, 0xff0000ff, 0xffffffff, 1);
        quad(0, H / 2, W, H, 0.5f, 0xff00ff00, 0xff000000, 0xffffff00, 0xff00ffff, 1);
    } else if (s == TEXTURED) {
        for (int i = 0; i < 40; i++) {
            float x = (float)(i * 173 % 600), y = (float)(i * 97 % 420), z = (i * 37 % 100) / 100.0f;
            quad(x, y, x + 200, y + 180, z, 0xffffffff, 0xffc0c0ff, 0xffffc0c0, 0xffc0ffc0, 3);
        }
    } else if (s == DESTALPHA) {            /* a 565 back buffer has no alpha: it reads as 1 */
        quad(100, 100, 700, 500, 0.5f, 0x40ff8000, 0x40ff8000, 0x400080ff, 0x400080ff, 1);
    } else {
        int n = s == KEEP ? 2 : 20;
        RS(D3DRS_ZENABLE, FALSE);
        for (int i = 0; i < n; i++) {
            DWORD a = s == ADD ? 0x10000000 : 0x30000000;
            quad(i * 15.0f, i * 10.0f, W - i * 12.0f, H - i * 9.0f, 0.5f, a | 0xff4020, a | 0x20ff40, a | 0x4020ff, a | 0xffffff, 1);
        }
    }
    TRY(IDirect3DDevice8_EndScene(dev));
}

static void save(int s)
{
    char name[32];
    IDirect3DSurface8 *bb = NULL;
    D3DLOCKED_RECT r;
    sprintf(name, "c16_%d.raw", s);
    FILE *f = fopen(name, "wb");
    TRY(IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &bb));
    if (f && bb && SUCCEEDED(IDirect3DSurface8_LockRect(bb, &r, NULL, D3DLOCK_READONLY))) {
        for (int y = 0; y < H; y++) fwrite((char *)r.pBits + y * r.Pitch, 2, W, f);
        IDirect3DSurface8_UnlockRect(bb);
        fprintf(lg, "%d %s: saved\n", s, names[s]);
    } else { bad++; fprintf(lg, "%d %s: FAILED\n", s, names[s]); }
    if (f) fclose(f);
    if (bb) IDirect3DSurface8_Release(bb);
}

static void timed(int s, double seconds)
{
    LARGE_INTEGER hz, a, b;
    int n = 0;
    double t;
    QueryPerformanceFrequency(&hz);
    for (int i = 0; i < 10; i++) { scene(s); TRY(IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL)); }
    QueryPerformanceCounter(&a);
    do {
        scene(s);
        TRY(IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL));
        n++;
        QueryPerformanceCounter(&b);
        t = (double)(b.QuadPart - a.QuadPart) / hz.QuadPart;
    } while (t < seconds && !bad);
    fprintf(lg, "time %s: %.3f ms per frame, %d frames\n", names[s], t * 1000 / n, n);
}

/* A 32-bit target of the same size must keep its 8 bits per channel after the 16-bit one. */
static void target32(void)
{
    IDirect3DSurface8 *rt = NULL, *bb = NULL, *z = NULL;
    D3DLOCKED_RECT r;
    HRESULT hr = IDirect3DDevice8_CreateRenderTarget(dev, W, H, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, TRUE, &rt);
    if (FAILED(hr)) { fprintf(lg, "32-bit target: not offered (%08lx), skipped\n", hr); return; }
    TRY(IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &bb));
    IDirect3DDevice8_GetDepthStencilSurface(dev, &z);
    hr = IDirect3DDevice8_SetRenderTarget(dev, rt, NULL);
    if (FAILED(hr)) fprintf(lg, "32-bit target: cannot be set (%08lx), skipped\n", hr);
    else {
        TRY(IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff010203, 1, 0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        RS(D3DRS_ALPHABLENDENABLE, FALSE); RS(D3DRS_ZENABLE, FALSE);
        texture(0);
        quad(100, 100, 700, 500, 0.5f, 0xff112233, 0xff112233, 0xff112233, 0xff112233, 1);
        TRY(IDirect3DDevice8_EndScene(dev));
        if (SUCCEEDED(IDirect3DSurface8_LockRect(rt, &r, NULL, D3DLOCK_READONLY))) {
            DWORD in = *(DWORD *)((char *)r.pBits + 300 * r.Pitch + 400 * 4) & 0xffffff, out = *(DWORD *)r.pBits & 0xffffff;
            IDirect3DSurface8_UnlockRect(rt);
            if (in != 0x112233 || out != 0x010203) bad++;
            fprintf(lg, "32-bit target: inside %06lx outside %06lx %s\n", in, out, in == 0x112233 && out == 0x010203 ? "ok" : "WRONG");
        } else fprintf(lg, "32-bit target: cannot be locked, skipped\n");
    }
    TRY(IDirect3DDevice8_SetRenderTarget(dev, bb, z));
    if (z) IDirect3DSurface8_Release(z);
    IDirect3DSurface8_Release(bb); IDirect3DSurface8_Release(rt);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR args, int show)
{
    double seconds = atof(args) > 0 ? atof(args) : 3;
    char path[MAX_PATH], *slash;
    D3DLOCKED_RECT r;
    D3DPRESENT_PARAMETERS pp;
    IDirect3D8 *d3d;
    (void)prev; (void)show;
    GetModuleFileNameA(NULL, path, sizeof(path));
    if ((slash = strrchr(path, '\\'))) { *slash = 0; SetCurrentDirectoryA(path); }
    if (!(lg = fopen("c16test.txt", "w"))) return 9;
    WNDCLASSA wc; memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA; wc.hInstance = inst; wc.lpszClassName = "c16test";
    RegisterClassA(&wc);
    HWND w = CreateWindowA("c16test", "c16test", WS_POPUP | WS_VISIBLE, 0, 0, W, H, NULL, NULL, inst, NULL);
    d3d = Direct3DCreate8(D3D_SDK_VERSION);
    if (!d3d) { fprintf(lg, "no Direct3D 8\n"); fclose(lg); return 8; }
    memset(&pp, 0, sizeof(pp));
    pp.BackBufferWidth = W; pp.BackBufferHeight = H; pp.BackBufferFormat = D3DFMT_R5G6B5; pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = w; pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D16; pp.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
    pp.FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    HRESULT hr = IDirect3D8_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
    if (FAILED(hr)) { fprintf(lg, "CreateDevice %08lx\n", hr); fclose(lg); return 7; }
    TRY(IDirect3DDevice8_SetVertexShader(dev, FVF));
    TRY(IDirect3DDevice8_CreateTexture(dev, 64, 64, 1, 0, D3DFMT_R5G6B5, D3DPOOL_MANAGED, &tex));
    if (tex && SUCCEEDED(IDirect3DTexture8_LockRect(tex, 0, &r, NULL, 0))) {
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++)
            ((WORD *)((char *)r.pBits + y * r.Pitch))[x] = (WORD)((x / 2) << 11 | (y & 63) << 5 | ((x ^ y) & 31));
        IDirect3DTexture8_UnlockRect(tex, 0);
    }
    for (int s = 0; s < NSCENE && !bad; s++) { scene(s); save(s); }
    if (!bad) target32();
    if (!bad) timed(BLEND, seconds);
    if (!bad) timed(TEXTURED, seconds);
    if (!bad) { scene(SOLID); save(SOLID); }        /* still right after the target switch */
    fprintf(lg, "errors %d\n", bad);
    fclose(lg);
    if (tex) IDirect3DTexture8_Release(tex);
    IDirect3DDevice8_Release(dev);
    IDirect3D8_Release(d3d);
    return bad ? 1 : 0;
}
