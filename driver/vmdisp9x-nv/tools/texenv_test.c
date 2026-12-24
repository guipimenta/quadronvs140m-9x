/* i686-w64-mingw32-gcc -O2 -Wall -s texenv_test.c -ld3d8 -o p1tex.exe
 * Compare sampled pixels across texture binds, stage changes and context resets.
 * The two textures are solid RGB565 to make readback independent of filtering.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>

static IDirect3DDevice8 *dev;
static IDirect3DSurface8 *copy;
static int bad;
#define TRY(call) do { HRESULT h_ = (call); if (FAILED(h_)) { \
    printf("line %d: %08lx\n", __LINE__, (unsigned long)h_); exit(2); } } while(0)
#define TSS(i,k,v) TRY(IDirect3DDevice8_SetTextureStageState(dev,i,D3DTSS_##k,v))
#define RS(k,v) TRY(IDirect3DDevice8_SetRenderState(dev,D3DRS_##k,v))
#define BIND(i,t) TRY(IDirect3DDevice8_SetTexture(dev,i,(IDirect3DBaseTexture8 *)(t)))
#define RED 0xf800
#define GREEN 0x07e0
#define BLUE 0x001f

static IDirect3DTexture8 *solid(WORD c)
{
    IDirect3DTexture8 *t;
    D3DLOCKED_RECT r;
    int x, y;
    TRY(IDirect3DDevice8_CreateTexture(dev,16,16,1,0,D3DFMT_R5G6B5,D3DPOOL_MANAGED,&t));
    TRY(IDirect3DTexture8_LockRect(t,0,&r,NULL,0));
    for(y=0;y<16;y++)
        for(x=0;x<16;x++) ((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x] = c;
    TRY(IDirect3DTexture8_UnlockRect(t,0));
    return t;
}

static void check_vertices(const char *label, WORD expected, const void *verts, UINT stride)
{
    IDirect3DSurface8 *bb;
    D3DLOCKED_RECT r;
    int x,y,wrong=0;
    WORD pixel;
    TRY(IDirect3DDevice8_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
    TRY(IDirect3DDevice8_BeginScene(dev));
    TRY(IDirect3DDevice8_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,verts,stride));
    TRY(IDirect3DDevice8_EndScene(dev));
    TRY(IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&bb));
    TRY(IDirect3DDevice8_CopyRects(dev,bb,NULL,0,copy,NULL));
    IDirect3DSurface8_Release(bb);
    TRY(IDirect3DSurface8_LockRect(copy,&r,NULL,D3DLOCK_READONLY));
    for(y=60;y<420;y+=30)
        for(x=80;x<560;x+=30) {
            pixel=((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x];
            if(pixel!=expected) ++wrong;
        }
    TRY(IDirect3DSurface8_UnlockRect(copy));
    printf("%s %s want=%04x last=%04x wrong=%d\n",wrong?"FAIL":"ok",label,expected,pixel,wrong);
    if(wrong) ++bad;
}

static void check(const char *label, WORD expected)
{
    struct vertex { float x,y,z,w; DWORD color; float u,v; };
    static const struct vertex verts[] = {
        {20,20,0,1,0xff0000ff,0,0},{620,20,0,1,0xff0000ff,1,0},
        {20,460,0,1,0xff0000ff,0,1},{620,460,0,1,0xff0000ff,1,1}};
    check_vertices(label, expected, verts, sizeof(verts[0]));
}

#ifdef NV_SUBMIT_TEST
static void check_arrays(IDirect3DTexture8 *red)
{
    struct xyz { float x,y,z; DWORD color; float u,v; };
    struct padded { struct xyz v; DWORD pad[2]; } moved[4];
    struct xyz verts[4];
    IDirect3DTexture8 *split = solid(RED);
    D3DLOCKED_RECT r;
    int i, x, y;
    TRY(IDirect3DTexture8_LockRect(split,0,&r,NULL,0));
    for(y=0;y<16;y++)
        for(x=8;x<16;x++) ((WORD *)((BYTE *)r.pBits+y*r.Pitch))[x] = GREEN;
    TRY(IDirect3DTexture8_UnlockRect(split,0));
    TRY(IDirect3DDevice8_SetVertexShader(dev,D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    for(i=0;i<4;i++) {
        verts[i]=(struct xyz){i&1?1:-1,i&2?-1:1,0.5f,0xff0000ff,1.25f,0.5f};
        moved[i].v=verts[i];
        moved[i].v.u=0.75f;
    }
    BIND(0,split);
    TSS(0,ADDRESSU,D3DTADDRESS_WRAP);
    check_vertices("wrap left",RED,verts,sizeof(*verts));
    TSS(0,ADDRESSU,D3DTADDRESS_CLAMP);
    check_vertices("clamp right",GREEN,verts,sizeof(*verts));
    TSS(0,ADDRESSU,D3DTADDRESS_WRAP);
    check_vertices("new pointer and stride",GREEN,moved,sizeof(*moved));
    check_vertices("restore pointer and stride",RED,verts,sizeof(*verts));
    for(i=0;i<4;i++) verts[i].u=0.75f;
    check_vertices("same pointer changed bytes",GREEN,verts,sizeof(*verts));
    BIND(0,red);
    check_vertices("bind previous texture",RED,verts,sizeof(*verts));
    BIND(0,split);
    check_vertices("rebind split texture",GREEN,verts,sizeof(*verts));
    TSS(0,COLORARG1,D3DTA_DIFFUSE);
    check_vertices("diffuse array",BLUE,verts,sizeof(*verts));
    BIND(0,NULL);
    IDirect3DTexture8_Release(split);
}
#endif

#ifdef NV_INTERLEAVED_TEST
static void indexed_stream(IDirect3DTexture8 *, int);
#endif

#ifdef NV_SAMPLER_TEST
static void sampler_test(int);
#endif

int main(void)
{
    WNDCLASSA wc={0};
    D3DPRESENT_PARAMETERS pp={0};
    HWND wnd;
    IDirect3D8 *d3d;
    int pass;
    wc.lpfnWndProc=DefWindowProcA; wc.hInstance=GetModuleHandleA(NULL); wc.lpszClassName="P1Tex";
    RegisterClassA(&wc);
    wnd=CreateWindowA("P1Tex","P1Tex",WS_POPUP|WS_VISIBLE,0,0,640,480,NULL,NULL,wc.hInstance,NULL);
    d3d=Direct3DCreate8(D3D_SDK_VERSION);
    if(!d3d || !wnd) return 2;
    pp.BackBufferWidth=640; pp.BackBufferHeight=480; pp.BackBufferFormat=D3DFMT_R5G6B5;
    pp.BackBufferCount=1; pp.SwapEffect=D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow=wnd;
    for(pass=0;pass<2;pass++) {
        IDirect3DTexture8 *r,*g;
        TRY(IDirect3D8_CreateDevice(d3d,0,D3DDEVTYPE_HAL,wnd,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev));
        TRY(IDirect3DDevice8_CreateImageSurface(dev,640,480,D3DFMT_R5G6B5,&copy));
        r=solid(RED); g=solid(GREEN);
        TRY(IDirect3DDevice8_SetVertexShader(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1));
        RS(LIGHTING,FALSE); RS(CULLMODE,D3DCULL_NONE); RS(ZENABLE,FALSE);
        TSS(0,COLOROP,D3DTOP_SELECTARG1); TSS(0,COLORARG1,D3DTA_TEXTURE);
        BIND(0,r); check("first",RED);
        BIND(0,g); check("new binding",GREEN);
        TSS(0,ADDRESSU,D3DTADDRESS_CLAMP); check("sampler only",GREEN);
        TSS(0,COLORARG1,D3DTA_DIFFUSE); check("diffuse",BLUE);
        TSS(0,COLORARG1,D3DTA_TFACTOR); RS(TEXTUREFACTOR,0xffff0000); check("factor red",RED);
        RS(TEXTUREFACTOR,0xff00ff00); check("factor green",GREEN);
        TSS(0,COLORARG1,D3DTA_TEXTURE); BIND(0,r); check("return to red",RED);
        TSS(1,TEXCOORDINDEX,0); TSS(1,COLOROP,D3DTOP_SELECTARG1);
        TSS(1,COLORARG1,D3DTA_TEXTURE); BIND(1,g); check("stage one",GREEN);
        TSS(1,COLOROP,D3DTOP_DISABLE); TSS(1,ALPHAOP,D3DTOP_DISABLE); BIND(1,NULL);
        check("stage zero again",RED);
#ifdef NV_SUBMIT_TEST
        check_arrays(r);
#endif
#ifdef NV_INTERLEAVED_TEST
        IDirect3DTexture8 *white = solid(0xffff);
        indexed_stream(white, pass);
        IDirect3DTexture8_Release(white);
#endif
#ifdef NV_SAMPLER_TEST
        sampler_test(pass);
#endif
        BIND(0,NULL); IDirect3DTexture8_Release(g); IDirect3DTexture8_Release(r);
        IDirect3DSurface8_Release(copy); IDirect3DDevice8_Release(dev);
    }
    IDirect3D8_Release(d3d); DestroyWindow(wnd);
    printf("%s: %d failures\n",bad?"FAIL":"PASS",bad);
    return bad!=0;
}
