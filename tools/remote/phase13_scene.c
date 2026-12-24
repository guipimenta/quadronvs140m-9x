/* Check changes of texture, addressing, contents and combiner in one scene.
 * Use distinct halves so that stale addressing changes the sampled color. */
#define NV_INTERLEAVED_TEST
#include "../../driver/vmdisp9x-nv/tools/texenv_test.c"

enum { COLS=32, ROWS=24, COUNT=COLS*ROWS };
struct vertex { float x,y,z; DWORD color; float u,v; };

static void fill_halves(IDirect3DTexture8 *t, int reverse)
{
    D3DLOCKED_RECT r;
    TRY(IDirect3DTexture8_LockRect(t,0,&r,NULL,0));
    for (int y=0; y<16; ++y) {
        WORD *row=(WORD *)((BYTE *)r.pBits+y*r.Pitch);
        for (int x=0; x<16; ++x) row[x]=((x>=8)^reverse)?GREEN:RED;
    }
    TRY(IDirect3DTexture8_UnlockRect(t,0));
}

static void indexed_stream(IDirect3DTexture8 *white, int pass)
{
    static const WORD quad[]={0,1,2,2,1,3};
    IDirect3DTexture8 *tex[]={solid(RED),solid(GREEN)};
    IDirect3DSurface8 *bb;
    WORD indices[96],want[COUNT];
    (void)white;
    for (int j=0; j<96; ++j) indices[j]=quad[j%6];
    TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
    TRY(IDirect3DDevice8_SetVertexShader(dev,D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TSS(0,COLOROP,D3DTOP_SELECTARG1);
    TSS(0,MINFILTER,D3DTEXF_POINT);
    TSS(0,MAGFILTER,D3DTEXF_POINT);
    for (int f=0; f<3; ++f) {
        int wrong=0;
        D3DLOCKED_RECT r;
        /* The first two scenes rely on the default projection. A negative
         * clip Z must be rejected even before the first SetTransform. */
        if (f==2) {
            D3DMATRIX proj={0};
            proj._11=proj._22=proj._44=1.f;
            proj._33=.75f;
            TRY(IDirect3DDevice8_SetTransform(dev,D3DTS_PROJECTION,&proj));
        }
        for (int k=0; k<2; ++k) fill_halves(tex[k],k^(f&1));
        TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        for (int i=0; i<COUNT; ++i) {
            struct vertex v[4];
            int k=((i/3)&1)^pass, clamp=(i/5)&1, diffuse=i%13==6;
            int clipped=f && i%7==2;
            for (int j=0; j<4; ++j) {
                int x=20*(i%COLS+(j&1)), y=20*(i/COLS+(j>>1));
                v[j]=(struct vertex){x/320.f-1.f,1.f-y/240.f,clipped?-.5f:.5f,
                                     0xff0000ff,1.25f,.5f};
            }
            BIND(0,tex[k]);
            TSS(0,ADDRESSU,clamp?D3DTADDRESS_CLAMP:D3DTADDRESS_WRAP);
            TSS(0,COLORARG1,diffuse?D3DTA_DIFFUSE:D3DTA_TEXTURE);
            /* Repeat one quad for alternating pairs to vary index density. */
            TRY(IDirect3DDevice8_DrawIndexedPrimitiveUP(dev,D3DPT_TRIANGLELIST,
                0,4,(i&2)?32:2,indices,D3DFMT_INDEX16,v,sizeof(*v)));
            want[i]=clipped?0:diffuse?BLUE:((k^(f&1)^clamp)?GREEN:RED);
        }
        TRY(IDirect3DDevice8_EndScene(dev));
        TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
        TRY(IDirect3DSurface8_LockRect(copy,&r,NULL,D3DLOCK_READONLY));
        for (int i=0; i<COUNT; ++i) {
            int x=20*(i%COLS)+10, y=20*(i/COLS)+10;
            WORD got=((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x];
            if (got!=want[i] && ++wrong<=4)
                printf("tile %d expected %04x got %04x\n",i,want[i],got);
        }
        TRY(IDirect3DSurface8_UnlockRect(copy));
        printf("%s device=%d frame=%d tiles=%d wrong=%d\n",
               wrong?"FAIL":"ok",pass,f,COUNT,wrong);
        if (wrong) ++bad;
        BIND(0,NULL);
    }
    IDirect3DSurface8_Release(bb);
    for (int k=0; k<2; ++k) IDirect3DTexture8_Release(tex[k]);
}
