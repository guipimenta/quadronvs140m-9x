/* Additional IDirect3DDevice3 cases, built into zorder6.c with -DNV_PHASE2.
 * p2scene.bin is produced by tools/remote/phase2_scene.py. */
struct tl_vertex { float x, y, z, rhw; DWORD color; float u, v; };
struct tl_batch {
	DWORD n, ni, cull, ztest, zwrite, zfunc;
	struct tl_vertex *vertices;
	WORD *indices;
};
static struct tl_batch batches[1024];

static int tl_tests(void)
{
	struct v2 quad[130] = {0};
	WORD list[] = {1,2,3, 3,2,129}, strip[] = {1,2,3,129}, fan[] = {1,2,129,3};
	FILE *input;
	DWORD i, j, num, tris = 0;
	LARGE_INTEGER now, freq;
	quad[1] = (struct v2){0,480,0.3f,1,RED};
	quad[2] = (struct v2){0,0,0.3f,0.5f,RED};
	quad[3] = (struct v2){640,480,0.3f,1,RED};
	quad[129] = (struct v2){640,0,0.3f,2,RED};
	rs(D3DRENDERSTATE_SHADEMODE, D3DSHADE_GOURAUD);
	rs(D3DRENDERSTATE_ZBIAS, 0);
#define DRAW(type, ix) TRY(IDirect3DDevice3_DrawIndexedPrimitive(dev,D3DPT_##type,F2,quad,130,ix,sizeof(ix)/sizeof(WORD),DP))
	begin(); DRAW(TRIANGLELIST,list); check("sparse indexed quad, different RHW",20,20,620,460,'r');
	begin(); DRAW(TRIANGLESTRIP,strip); check("indexed strip",20,20,620,460,'r');
	begin(); DRAW(TRIANGLEFAN,fan); check("indexed fan",20,20,620,460,'r');
	begin(); DRAW(TRIANGLELIST,list);
	for(i = 0; i < 130; i++) { quad[i].z = 0.1f; quad[i].c = GREEN; }
	DRAW(TRIANGLELIST,list); check("same pointer, new depth and colour",20,20,620,460,'g');
	rs(D3DRENDERSTATE_CULLMODE, D3DCULL_CW);
	begin(); DRAW(TRIANGLELIST,list); check("clockwise triangles culled",20,20,620,460,'b');
	rs(D3DRENDERSTATE_CULLMODE, D3DCULL_CCW);
	begin(); DRAW(TRIANGLELIST,list); check("counterclockwise culling keeps quad",20,20,620,460,'g');
	rs(D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
	rs(D3DRENDERSTATE_SHADEMODE, D3DSHADE_FLAT);
	quad[1].c = RED;
	begin(); DRAW(TRIANGLELIST,list); check("varying flat colour uses first vertex",40,320,120,400,'r');
#undef DRAW
	input = fopen("p2scene.bin","rb");
	if (!input || fread(&num,4,1,input) != 1 || !num || num > 1024) return 1;
	for (i = 0; i < num; ++i) {
		struct tl_batch *b = batches+i;
		if(fread(b,4,6,input) != 6 || b->n < 3 || b->n > 65536 || b->ni > 196608 || b->ni%3) return 1;
		b->vertices = malloc(sizeof(*b->vertices)*b->n);
		if(!b->vertices || fread(b->vertices,sizeof(*b->vertices),b->n,input) != b->n) return 1;
		if(b->ni) {
			b->indices = malloc(b->ni*2);
			if(!b->indices || fread(b->indices,2,b->ni,input) != b->ni) return 1;
			for(j=0;j<b->ni;j++) if(b->indices[j]>=b->n) return 1;
		}
		tris += b->ni ? b->ni/3 : b->n-2;
	}
	fclose(input);
	fprintf(lg, "%lu batches %lu triangles\n",num,tris);
	QueryPerformanceFrequency(&freq);
	fprintf(lg,"frequency %.0f\n",(double)freq.QuadPart);
	for(j=0;j<260;j++) {
		DDSURFACEDESC2 sd;
		begin();
		for(i=0;i<num;i++) {
			struct tl_batch *b = batches+i;
			rs(D3DRENDERSTATE_CULLMODE,b->cull);
			rs(D3DRENDERSTATE_ZENABLE,b->ztest);
			rs(D3DRENDERSTATE_ZWRITEENABLE,b->zwrite);
			rs(D3DRENDERSTATE_ZFUNC,b->zfunc);
			if(b->ni) {
				TRY(IDirect3DDevice3_DrawIndexedPrimitive(dev,D3DPT_TRIANGLELIST,
					F2|D3DFVF_TEX1,b->vertices,b->n,b->indices,b->ni,DP));
			} else {
				TRY(IDirect3DDevice3_DrawPrimitive(dev,D3DPT_TRIANGLEFAN,
					F2|D3DFVF_TEX1,b->vertices,b->n,DP));
			}
		}
		TRY(IDirect3DDevice3_EndScene(dev));
		memset(&sd,0,sizeof(sd)); sd.dwSize = sizeof(sd);
		TRY(IDirectDrawSurface4_Lock(back,NULL,&sd,DDLOCK_WAIT|DDLOCK_READONLY,NULL));
		if(!j || j==259) {
			DWORD hash=2166136261U, covered=0, x,y;
			for(y=0;y<480;y++) {
				WORD *row = (WORD *)((BYTE *)sd.lpSurface + sd.lPitch*y);
				for(x=0;x<640;x++) {
					hash = (hash ^ row[x])*16777619U;
					covered += row[x]!=31;
				}
			}
			fprintf(lg,"image %08lx nonblue %lu\n",hash,covered);
			if(!covered) bad++;
		}
		TRY(IDirectDrawSurface4_Unlock(back,NULL));
		QueryPerformanceCounter(&now);
		fprintf(lg,"tick %.0f\n",(double)now.QuadPart);
	}
	for(i=0;i<num;i++) { free(batches[i].vertices); free(batches[i].indices); }
	return 0;
}
