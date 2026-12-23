/* Build with i686-w64-mingw32-gcc -O2 -s interleaved_test.c -ld3d8 -o p9tex.exe
 * Reuse the device setup and original texture regressions. Switch to an
 * indexed draw with changing attributes and a padded stream in the same run.
 */
#define NV_INTERLEAVED_TEST
#include "texenv_test.c"


static void indexed_stream(IDirect3DTexture8 *texture, int pass)
{
    DWORD data[72 * 9];
    WORD indices[32 * 6];
    static const WORD quad[] = {0,1,2, 2,1,3};
    for (int i = 0; i < 192; i++)
        indices[i] = 4 + ((i / 6) % 16) * 4 + quad[i % 6];
    TRY(IDirect3DDevice8_SetVertexShader(dev, D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TSS(0,COLOROP,D3DTOP_MODULATE);
    TSS(0,COLORARG1,D3DTA_TEXTURE);
    TSS(0,COLORARG2,D3DTA_DIFFUSE);
    BIND(0,texture);
    for (int f = 0; f < 64; ++f) {
        const UINT stride = (f & 2) ? 36 : 24;
        const int green = (f ^ (f >> 2) ^ pass) & 1;
        const WORD expected = green ? GREEN : RED;
        memset(data, 0xdd, sizeof(data));
        for (int i = 0; i < 64; ++i) {
            struct vertex { float x,y,z; DWORD c; float u,v; } v = {
                (i & 1) ? 1.f : -1.f, (i & 2) ? -1.f : 1.f, .5f,
                green ? 0xff00ff00 : 0xffff0000, .25f, .5f};
            memcpy((BYTE *)data + (4 + i) * stride, &v, sizeof(v));
        }
        TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff0000ff,1,0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        TRY(IDirect3DDevice8_DrawIndexedPrimitiveUP(dev,D3DPT_TRIANGLELIST,
            4,64,64,indices,D3DFMT_INDEX16,data,stride));
        TRY(IDirect3DDevice8_EndScene(dev));
        IDirect3DSurface8 *bb;
        D3DLOCKED_RECT r;
        TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
        TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
        IDirect3DSurface8_Release(bb);
        TRY(IDirect3DSurface8_LockRect(copy,&r,NULL,D3DLOCK_READONLY));
        int wrong = 0;
        for (int y = 60; y < 420; y += 30)
            for (int x = 80; x < 560; x += 30)
                wrong += ((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x] != expected;
        TRY(IDirect3DSurface8_UnlockRect(copy));
        if (wrong) {
            if (bad < 8) printf("FAIL frame %d stride %u wrong %d\n", f, stride, wrong);
            ++bad;
        }
    }
    printf("device %d checked 64 indexed draws\n", pass);
}
