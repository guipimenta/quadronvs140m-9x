/* T61 D3D8 color-material transitions. Verify sampled RGB565 after each
 * scene. All timed paths change vertex colors, even with a stable mode. */
#define NV_INTERLEAVED_TEST
#include "../../driver/vmdisp9x-nv/tools/texenv_test.c"

enum { COUNT=768, COLS=32, FRAMES=12 };
struct vtx { float x,y,z; DWORD color; };
struct lit { float x,y,z,nx,ny,nz; DWORD color; };
struct tl { float x,y,z,w; DWORD color; };

static void indexed_stream(IDirect3DTexture8 *white, int pass)
{
    static const WORD ix[]={0,1,2,2,1,3};
    static const DWORD argb[]={0xffff0000,0xff00ff00,0xff0000ff};
    static const WORD rgb[]={RED,GREEN,BLUE};
    IDirect3DSurface8 *bb;
    LARGE_INTEGER hz;
    WORD want[COUNT];
    (void)white;
    if (!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0) exit(3);
    TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
    BIND(0,NULL);
    TSS(0,COLOROP,D3DTOP_SELECTARG1);
    TSS(0,COLORARG1,D3DTA_DIFFUSE);
    RS(COLORVERTEX,TRUE);
    RS(AMBIENT,0xffffffff);
    RS(SPECULARENABLE,FALSE);
    RS(DIFFUSEMATERIALSOURCE,D3DMCS_MATERIAL);
    RS(EMISSIVEMATERIALSOURCE,D3DMCS_MATERIAL);
    for (int frame=-2; frame<FRAMES; ++frame) {
        int switches=(frame+2+pass)&1;
        LARGE_INTEGER start,end;
        D3DLOCKED_RECT pixels;
        int wrong=0;
        if (!QueryPerformanceCounter(&start)) exit(3);
        TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
        TRY(IDirect3DDevice8_BeginScene(dev));
        for (int i=0; i<COUNT; ++i) {
            int mode=switches?(i%32)/4:0;
            int c=(i+frame+2+pass)%3;
            int fixed=(i/32+pass)%2;
            int transformed=mode==4;
            int normals=mode==6;
            struct vtx v[4];
            struct lit n[4];
            struct tl t[4];
            if (!i || (switches && !(i%4))) {
                D3DMATERIAL8 m={0};
                m.Ambient.r=fixed==0;
                m.Ambient.g=fixed==1;
                m.Ambient.a=m.Diffuse.a=1.f;
                TRY(IDirect3DDevice8_SetMaterial(dev,&m));
                RS(LIGHTING,!transformed && mode!=3);
                RS(AMBIENTMATERIALSOURCE,mode==2?D3DMCS_MATERIAL:D3DMCS_COLOR1);
                TRY(IDirect3DDevice8_SetVertexShader(dev,D3DFVF_DIFFUSE|
                    (transformed?D3DFVF_XYZRHW:D3DFVF_XYZ)|(normals?D3DFVF_NORMAL:0)));
            }
            for (int k=0;k<4;++k) {
                int x=20*(i%COLS+(k&1)), y=20*(i/COLS+(k>>1));
                float a=x/320.f-1.f, b=1.f-y/240.f;
                v[k]=(struct vtx){a,b,0.5f,argb[c]};
                n[k]=(struct lit){a,b,0.5f,0,0,-1,argb[c]};
                t[k]=(struct tl){x,y,0.5f,1,argb[c]};
            }
            const void *vertices=transformed?(const void *)t:normals?(const void *)n:(const void *)v;
            UINT stride=transformed?sizeof(*t):normals?sizeof(*n):sizeof(*v);
            TRY(IDirect3DDevice8_DrawIndexedPrimitiveUP(dev,D3DPT_TRIANGLELIST,
                0,4,2,ix,D3DFMT_INDEX16,vertices,stride));
            want[i]=rgb[mode==2?fixed:c];
        }
        TRY(IDirect3DDevice8_EndScene(dev));
        TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
        TRY(IDirect3DSurface8_LockRect(copy,&pixels,NULL,D3DLOCK_READONLY));
        if (!QueryPerformanceCounter(&end)) exit(3);
        for (int i=0;i<COUNT;++i) {
            int x=20*(i%COLS)+10, y=20*(i/COLS)+10;
            WORD got=((WORD *)((BYTE *)pixels.pBits+pixels.Pitch*y))[x];
            if (got!=want[i] && ++wrong<=5)
                printf("tile %d want=%04x got=%04x\n",i,want[i],got);
        }
        TRY(IDirect3DSurface8_UnlockRect(copy));
        if (wrong) {
            ++bad;
            printf("FAIL pass=%d frame=%d switches=%d wrong=%d\n",pass,frame,switches,wrong);
            break;
        }
        if (frame>=0) printf("light %d %d %d %lld %lld\n",pass,frame,switches,
                             end.QuadPart-start.QuadPart,hz.QuadPart);
    }
    IDirect3DSurface8_Release(bb);
}
