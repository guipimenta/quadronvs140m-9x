/* host helper: assemble the test's shaders with Wine's d3dx9 into shaders.h */
#include <windows.h>
#include <d3dx9.h>
#include <stdio.h>
#include <string.h>
static const struct { const char *name, *src; } s[] = {
{"vs_light", "vs_1_1\ndcl_position v0\ndcl_normal v3\ndcl_texcoord v7\nm4x4 oPos, v0, c0\ndp3 r0.x, v3, c4\nmax r0.x, r0.x, c5.x\nmul r1, r0.x, c6\nadd oD0, r1, c7\nmov oT0, v7\nmov oT1, v7\n"},
{"vs_pal",   "vs_1_1\ndcl_position v0\ndcl_normal v3\ndcl_texcoord v7\nmov a0.x, v3.x\nadd r0, v0, c[a0.x + 10]\nm4x4 oPos, r0, c0\nmov oD0, c[a0.x + 14]\nmov oT0, v7\nmov oT1, v7\n"},
{"ps_mod",   "ps_1_1\ndef c0, 0.5, 0.25, 1, 1\ntex t0\ntex t1\nmul r0, t0, v0\nmad_sat r0, r0, c0, t1\n"},
{"ps_cnd",   "ps_1_1\ntex t0\ntex t1\nmov r0, t0\ncnd r0, r0.a, t1, v0\nlrp r0, c1, r0, t0\n"},
{"ps_bem",   "ps_1_1\ntex t0\ntexbem t1, t0\nmov r0, t1\n"},
{"ps_14",    "ps_1_4\ntexld r0, t0\nmad r1.rgb, r0, c2, c2\nphase\ntexld r1, r1\ntexld r0, t0\nmul_x2 r0, r0, r1\nadd_sat r0, r0, c3\n"},
};
int main(void)
{
	unsigned i, k;
	FILE *f = fopen("shaders.h", "w");
	for(i = 0; i < sizeof s / sizeof *s; i++)
	{
		ID3DXBuffer *b = NULL, *e = NULL;
		HRESULT h = D3DXAssembleShader(s[i].src, strlen(s[i].src), NULL, NULL, 0, &b, &e);
		if(FAILED(h)) { printf("%s: %08lx %s\n", s[i].name, h, e ? (char *)ID3DXBuffer_GetBufferPointer(e) : ""); return 1; }
		{
			DWORD *p = ID3DXBuffer_GetBufferPointer(b); unsigned n = ID3DXBuffer_GetBufferSize(b) / 4;
			fprintf(f, "static const DWORD %s[] = {", s[i].name);
			for(k = 0; k < n; k++)
			{
				if((p[k] & 0xffff) == 0x1f && k && (p[k] >> 24) <= 2 && i < 2) { k += 2; continue; }   /* dcl: Direct3D 8 has a declaration array */
				if((p[k] & 0xffff) == 0xfffe) { k += p[k] >> 16; continue; }                           /* comment */
				fprintf(f, "0x%08lx,", p[k]);
			}
			fprintf(f, "};\n");
		}
	}
	fclose(f); puts("ok"); return 0;
}
