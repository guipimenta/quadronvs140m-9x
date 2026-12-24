/* i686-w64-mingw32-gcc -O2 -Wall -Werror -s sampler_test.c -ld3d8 -o p10tex.exe
 * Sample a constant coordinate a quarter texel to the right of a color edge.
 * Point filtering returns green. Linear must also pick up the left neighbor.
 */
#define NV_SAMPLER_TEST
#include "texenv_test.c"

static void edge(IDirect3DTexture8 *t, WORD left)
{
    D3DLOCKED_RECT lock;
    TRY(IDirect3DTexture8_LockRect(t, 0, &lock, NULL, 0));
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            ((WORD *)((BYTE *)lock.pBits + y * lock.Pitch))[x] = x < 8 ? left : GREEN;
    TRY(IDirect3DTexture8_UnlockRect(t, 0));
}

static void sampler_test(int pass)
{
    struct vertex { float x,y,z; DWORD color; float u,v; } v[4];
    IDirect3DTexture8 *t[2] = {solid(RED), solid(BLUE)};
    unsigned signature = 0;
    edge(t[0], RED);
    edge(t[1], BLUE);
    for (int i = 0; i < 4; i++)
        v[i] = (struct vertex){i&1 ? 1.f : -1.f, i&2 ? -1.f : 1.f,
                               .5f, 0xffffffff, 8.25f/16.f, .5f};
    TRY(IDirect3DDevice8_SetVertexShader(dev,D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TSS(0,COLOROP,D3DTOP_SELECTARG1);
    TSS(0,COLORARG1,D3DTA_TEXTURE);
    TSS(0,MIPFILTER,D3DTEXF_NONE);
    for (int f = 0; f < 64; f++) {
        unsigned i = ((f >> 1) ^ (f >> 4) ^ pass) & 1;
        int linear = ((f >> 2) ^ f ^ pass) & 1;
        int blue = i ^ (f >= 32);
        if (f == 32) {
            BIND(0,NULL);
            edge(t[0], BLUE);
            edge(t[1], RED);
        }
        BIND(0,t[i]);
        TSS(0,MAGFILTER,linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        TSS(0,MINFILTER,linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        TRY(IDirect3DDevice8_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof(v[0])));
        TRY(IDirect3DDevice8_EndScene(dev));
        IDirect3DSurface8 *bb;
        D3DLOCKED_RECT lock;
        TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
        TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
        IDirect3DSurface8_Release(bb);
        TRY(IDirect3DSurface8_LockRect(copy,&lock,NULL,D3DLOCK_READONLY));
        int wrong = 0;
        WORD pixel = 0;
        for (int y = 60; y < 420; y += 30)
            for (int x = 80; x < 560; x += 30) {
                pixel = ((WORD *)((BYTE *)lock.pBits + y * lock.Pitch))[x];
                unsigned g = (pixel >> 5) & 63;
                unsigned red = pixel >> 11, b = pixel & 31;
                unsigned neighbor = blue ? b : red;
                wrong += linear ? (g < 44 || g > 50 || neighbor < 6 || neighbor > 10 ||
                                   (blue ? red : b) != 0) : pixel != GREEN;
                signature = signature * 31u + pixel;
            }
        TRY(IDirect3DSurface8_UnlockRect(copy));
        if (wrong) {
            if (bad < 8)
                printf("FAIL frame %d linear %d blue %d pixel %04x wrong %d\n",
                       f,linear,blue,pixel,wrong);
            ++bad;
        }
    }
    BIND(0,NULL);
    IDirect3DTexture8_Release(t[0]);
    IDirect3DTexture8_Release(t[1]);
    printf("device %d checked 64 draws, pixel signature %08x\n", pass, signature);
}
