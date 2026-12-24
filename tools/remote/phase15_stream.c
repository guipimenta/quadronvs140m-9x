/* Check managed RGB565 and ARGB8888 textures. Hold both sets while loading,
 * then release the first set, reuse the holes, and verify surviving images.
 * The shared D3D8 test runs this twice with fresh devices. */
#define NV_INTERLEAVED_TEST
#include "../../driver/vmdisp9x-nv/tools/texenv_test.c"

#ifdef P15_CROSSING
/* Match the two largest populations in the failed allocation dump, then
 * add 241 more images while every earlier texture is still referenced. */
#define P15_SCENES 2
enum { COLS=80, ROWS=60, LARGE=99, FIRST=4460+LARGE };
#else
#ifndef P15_SCENES
#define P15_SCENES 6
#endif
enum { COLS=40, ROWS=48, LARGE=0, FIRST=COLS*ROWS/2 };
#endif
enum { COUNT=COLS*ROWS, W=640/COLS, H=480/ROWS };
static IDirect3DTexture8 *textures[COUNT];
static WORD expected[COUNT][4];

static void load_texture(int i, int generation)
{
    static const WORD rgb[]={RED, GREEN, BLUE, RED|BLUE, RED|GREEN, GREEN|BLUE, 0xffff};
    D3DLOCKED_RECT r;
    int width=i<LARGE ? 256 : 16 << ((i+generation)%3);
    D3DFORMAT format=i<LARGE ? D3DFMT_A8R8G8B8 : D3DFMT_R5G6B5;
    unsigned pattern=(i*269u+generation*719u)%2401u;
    for(int q=0;q<4;q++) {
        expected[i][q]=rgb[pattern%7];
        pattern/=7;
    }
    TRY(IDirect3DDevice8_CreateTexture(dev,width,width,1,0,format,
                                      D3DPOOL_MANAGED,&textures[i]));
    TRY(IDirect3DTexture8_LockRect(textures[i],0,&r,NULL,0));
    for(int y=0;y<width;y++) {
        WORD *row=(WORD *)((BYTE *)r.pBits+y*r.Pitch);
        for(int x=0;x<width;x++) {
            WORD c=expected[i][2*(y>=width/2)+(x>=width/2)];
            if(i<LARGE) {
                ((DWORD *)row)[x]=D3DCOLOR_XRGB((c&RED)?255:0,(c&GREEN)?255:0,(c&BLUE)?255:0);
            } else row[x]=c;
        }
    }
    TRY(IDirect3DTexture8_UnlockRect(textures[i],0));
}

static void indexed_stream(IDirect3DTexture8 *white, int pass)
{
    static const WORD quad[]={0,1,2,2,1,3};
    struct vertex { float x,y,z,w; DWORD color; float u,v; };
    IDirect3DSurface8 *bb;
    if(bad) return;
    BIND(0,white);
    TSS(0,MINFILTER,D3DTEXF_POINT);
    TSS(0,MAGFILTER,D3DTEXF_POINT);
    TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
    for(int f=0;f<P15_SCENES;f++) {
        D3DLOCKED_RECT r;
        int count=f ? COUNT : FIRST, wrong=0;
        for(int i=0;i<count;i++) {
            if(f==1 && i<FIRST) continue;
            if(f>=2) {
                if((i&1)!=(f&1)) continue;
                IDirect3DTexture8_Release(textures[i]);
            }
            load_texture(i,f+pass*P15_SCENES);
        }
        TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        for(int j=0;j<count;j++) {
            int i=f&1 ? count-j-1 : j;
            struct vertex v[4];
            for(int k=0;k<4;k++) {
                float x=(float)(W*(i%COLS+(k&1))), y=(float)(H*(i/COLS+(k>>1)));
                v[k]=(struct vertex){x,y,.5f,1,0xffffffff,(float)(k&1),(float)(k>>1)};
            }
            BIND(0,textures[i]);
            TRY(IDirect3DDevice8_DrawIndexedPrimitiveUP(dev,D3DPT_TRIANGLELIST,
                0,4,2,quad,D3DFMT_INDEX16,v,sizeof(*v)));
        }
        TRY(IDirect3DDevice8_EndScene(dev));
        BIND(0,NULL);
        TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
        TRY(IDirect3DSurface8_LockRect(copy,&r,NULL,D3DLOCK_READONLY));
        for(int i=0;i<count;i++) for(int q=0;q<4;q++) {
            int x=W*(i%COLS)+(q&1 ? W*3/4 : W/4);
            int y=H*(i/COLS)+(q&2 ? H*3/4 : H/4);
            WORD actual=((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x];
            if(actual!=expected[i][q] && ++wrong<5)
                printf("texture %d quadrant %d got %04x want %04x\n",i,q,actual,expected[i][q]);
        }
        TRY(IDirect3DSurface8_UnlockRect(copy));
        printf("device %d scene %d textures %d samples %d wrong %d\n",pass,f,count,count*4,wrong);
        fflush(stdout);
        if(wrong) ++bad;
#if P15_SCENES > 6 || defined(P15_CROSSING)
        MEMORYSTATUS mem={0};
        mem.dwLength=sizeof(mem);
        GlobalMemoryStatus(&mem);
        printf("free physical MiB %lu\n",mem.dwAvailPhys>>20);
        if(wrong || mem.dwAvailPhys < 96UL*1024*1024) {
            printf("Stopping extended run on pixel error or memory pressure\n");
            ++bad;
            for(int i=0;i<count;i++) IDirect3DTexture8_Release(textures[i]);
            IDirect3DSurface8_Release(bb);
            return;
        }
#endif
    }
    for(int i=0;i<COUNT;i++) IDirect3DTexture8_Release(textures[i]);
    IDirect3DSurface8_Release(bb);
}
