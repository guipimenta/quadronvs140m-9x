/* Loads a compiled test VxD into a normal Windows process (Wine) and calls it the way Windows 98 does, for evorun.c and evosim.c.
 * As in ../clock/vxdrun.c. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
static unsigned char *obj[2]; static unsigned osize[2]; static int bad; static DWORD control;
static void fail(const char *s, DWORD v) { printf("PROBLEM: %s %08lx\n", s, v); fflush(stdout); if(++bad > 10) ExitProcess(1); }
static int load(const char *name, const char *map, const char *entry)
{
	static unsigned char f[200000]; FILE *h = fopen(name, "rb"); if(!h) return 0; fread(f, 1, sizeof f, h); fclose(h);
	unsigned char *le = f + *(DWORD *)(f + 0x3c); DWORD n = *(DWORD *)(le + 0x44), psize = *(DWORD *)(le + 0x28); if(n != 2) return 0;
	DWORD *o = (DWORD *)(le + *(DWORD *)(le + 0x40)), first[2], pages[2];
	for(int i = 0; i < 2; i++) { osize[i] = o[6 * i]; first[i] = o[6 * i + 3]; pages[i] = o[6 * i + 4]; obj[i] = VirtualAlloc(NULL, osize[i] + 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE); }
	DWORD total = *(DWORD *)(le + 0x14), last = *(DWORD *)(le + 0x2c); unsigned char *data = f + *(DWORD *)(le + 0x80);
	DWORD *fpt = (DWORD *)(le + *(DWORD *)(le + 0x68)); unsigned char *frt = le + *(DWORD *)(le + 0x6c);
	for(int i = 0; i < 2; i++) for(DWORD p = 0; p < pages[i]; p++) { DWORD k = first[i] + p, len = k == total ? last : psize; if(len > osize[i] - p * psize) len = osize[i] - p * psize; memcpy(obj[i] + p * psize, data + (k - 1) * psize, len); }
	for(int i = 0; i < 2; i++) for(DWORD p = 0; p < pages[i]; p++)
	{
		DWORD k = first[i] + p; unsigned char *r = frt + fpt[k - 1], *end = frt + fpt[k];
		while(r < end)
		{
			int src = r[0], fl = r[1], cnt = 1; short off = 0; if(src & 0x20) { cnt = r[2]; r += 3; } else { off = *(short *)(r + 2); r += 4; }
			if(fl & 3) { printf("PROBLEM: fixup kind %x\n", fl); return 0; }
			int to = r[0]; r++; DWORD at = fl & 0x10 ? *(DWORD *)r : *(WORD *)r; r += fl & 0x10 ? 4 : 2;
			for(int j = 0; j < cnt; j++) { if(src & 0x20) { off = *(short *)r; r += 2; } unsigned char *w = obj[i] + p * psize + off; DWORD v = (DWORD)obj[to - 1] + at; if((src & 15) == 7) *(DWORD *)w = v; else if((src & 15) == 8) *(DWORD *)w = v - (DWORD)w - 4; else { printf("PROBLEM: fixup type %x\n", src); return 0; } }
		}
	}
	char line[300]; unsigned s, a; h = fopen(map, "r"); while(h && fgets(line, 300, h)) { char *q = strstr(line, entry); if(q && sscanf(line, "%x:%x", &s, &a) == 2 && s == 1) control = (DWORD)obj[0] + a; } if(h) fclose(h);
	return control != 0;
}
static DWORD guarded(DWORD eax, DWORD ebx, DWORD esi)
{
	static DWORD in[4], sp0, sp1, rd, rp, ra, keep[2]; in[0] = eax; in[1] = ebx; in[2] = esi; in[3] = control;
	asm volatile("movl %%ebp, %[k]\n movl %%ebx, 4+%[k]\n movl %%esp, %[s0]\n movl %[i], %%eax\n movl 4+%[i], %%ebx\n movl 8+%[i], %%esi\n movl $0x5a5a0001, %%edi\n movl $0x5a5a0002, %%ebp\n call *12+%[i]\n"
		"movl %%eax, %[a]\n movl %%edi, %[d]\n movl %%ebp, %[p]\n movl %%esp, %[s1]\n movl %[s0], %%esp\n movl %[k], %%ebp\n movl 4+%[k], %%ebx\n"
		: [k] "=m" (keep), [s0] "=m" (sp0), [a] "=m" (ra), [d] "=m" (rd), [p] "=m" (rp), [s1] "=m" (sp1) : [i] "m" (in) : "eax", "ecx", "edx", "esi", "edi", "memory", "cc");
	if(sp1 != sp0) fail("the stack does not fit, off by", sp1 - sp0);
	if(rd != 0x5a5a0001 || rp != 0x5a5a0002) fail("edi or ebp changed", rd);
	return ra;
}
static DWORD ioctl(DWORD code, void *in, DWORD nin, void *out, DWORD nout)
{
	static struct { DWORD Internal1, VMHandle, Internal2, code, in, nin, out, nout, ret, ovl, hdev, tag; } p;
	memset(&p, 0, sizeof p); p.code = code; p.in = (DWORD)in; p.nin = nin; p.out = (DWORD)out; p.nout = nout; p.tag = 0x777;
	return guarded(0x23, 0xc0de0000, (DWORD)&p);
}
