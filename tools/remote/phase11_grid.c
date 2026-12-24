/* Independent D3D8 workload for T61. Exercise the same indexed draw and
 * sampler paths without loading the game. Reuse the two-device pixel suite.
 * Each frame covers the surface with 960 indexed 20 x 16 tiles. QPC times
 * end after synchronizing and locking the copy, before inspecting pixels. */
#define NV_INTERLEAVED_TEST
#include "../../driver/vmdisp9x-nv/tools/texenv_test.c"

enum { COLS = 32, ROWS = 30, TILES = COLS*ROWS, TEX = 32, REPS = 10 };
struct vertex { float x,y,z; DWORD color; float u,v; };
static struct vertex mesh[TILES][64];
static WORD index_data[96];

static void prepare(void)
{
    static const WORD quad[] = {0,1,2, 2,1,3};
    for (int i=0; i<96; ++i)
        index_data[i] = (i/6)*4+quad[i%6];
    for (int tile=0; tile<TILES; ++tile) {
        for (int i=0; i<64; ++i) {
            int x = 20*(tile%COLS) + 5*((i/4)%4 + (i&1));
            int y = 16*(tile/COLS) + 4*(i/16 + ((i>>1)&1));
            mesh[tile][i]=(struct vertex){x/320.f-1.f, 1.f-y/240.f,
                0.5f, 0xffffffff, .25f, .5f};
        }
    }
}

static void now(LARGE_INTEGER *t)
{
    if (!QueryPerformanceCounter(t)) exit(3);
}

static void indexed_stream(IDirect3DTexture8 *white, int pass)
{
    IDirect3DTexture8 *tex[TEX];
    IDirect3DSurface8 *bb;
    LARGE_INTEGER freq;
    struct timing { int mode; LONGLONG batch, finish; } result[REPS*4];
    (void)white;
    if (!QueryPerformanceFrequency(&freq) || freq.QuadPart<=0) exit(3);
    prepare();
    for (int i=0; i<TEX; ++i) tex[i]=solid((i&1)?GREEN:RED);
    TRY(IDirect3DDevice8_SetVertexShader(dev, D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TSS(0,COLOROP,D3DTOP_MODULATE);
    TSS(0,COLORARG1,D3DTA_TEXTURE);
    TSS(0,COLORARG2,D3DTA_DIFFUSE);
    TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
    for (int f=-8; f<REPS*4; ++f) {
        /* Balance order across devices. Bit 0 varies binds. Bit 1 varies
         * filter and addressing. Both paths use the same geometry. */
        int frame=f+8;
        int mode=((frame+frame/4+pass)%4) ^ (pass?3:0);
        LARGE_INTEGER start, end, locked;
        D3DLOCKED_RECT r;
        int wrong=0;
        now(&start);
        TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff0000ff,1,0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        for (int i=0; i<TILES; ++i) {
            if (!i || (mode&1)) BIND(0,tex[((mode&1)?i+frame:frame)%TEX]);
            if (!i || (mode&2)) {
                int toggle=(mode&2) && ((i/7)&1);
                TSS(0,ADDRESSU,toggle?D3DTADDRESS_CLAMP:D3DTADDRESS_WRAP);
                TSS(0,MINFILTER,toggle?D3DTEXF_LINEAR:D3DTEXF_POINT);
                TSS(0,MAGFILTER,toggle?D3DTEXF_LINEAR:D3DTEXF_POINT);
            }
            TRY(IDirect3DDevice8_DrawIndexedPrimitiveUP(dev,D3DPT_TRIANGLELIST,
                0,64,32,index_data,D3DFMT_INDEX16,mesh[i],sizeof(struct vertex)));
        }
        TRY(IDirect3DDevice8_EndScene(dev));
        now(&end);
        TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
        TRY(IDirect3DSurface8_LockRect(copy,&r,NULL,D3DLOCK_READONLY));
        now(&locked);
        for (int i=0; i<TILES; ++i) {
            int x=(i%COLS)*20+8, y=(i/COLS)*16+6;
            WORD pixel=((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x];
            WORD expected=(((mode&1)?i+frame:frame)&1)?GREEN:RED;
            if (pixel!=expected) ++wrong;
        }
        TRY(IDirect3DSurface8_UnlockRect(copy));
        if (wrong) {
            printf("FAIL device %d frame %d mode %d wrong %d\n",pass,f,mode,wrong);
            ++bad;
            break;
        }
        if (f>=0) result[f]=(struct timing){mode,end.QuadPart-start.QuadPart,
                                             locked.QuadPart-end.QuadPart};
    }
    if (!bad) for (int f=0; f<REPS*4; ++f)
        printf("grid %d %d %d %lld %lld %lld\n", pass,f,result[f].mode,
               result[f].batch,result[f].finish,freq.QuadPart);
    IDirect3DSurface8_Release(bb);
    BIND(0,NULL);
    for (int i=0; i<TEX; ++i) IDirect3DTexture8_Release(tex[i]);
}
