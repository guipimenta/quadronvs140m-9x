/* evotry.exe LIST...: runs lists of register steps through evotry.vxd in the same folder and prints what the display core channel did.
 *   see     nothing but a look            sv      50 ms of acknowledging supervisor stages
 *   fini    nouveau's core channel fini   steal   nouveau's "steal display away from vbios"
 *   caps    the display capabilities handed to the engine, DACs     curs   both cursor channels, interrupt enables
 *   unstick nouveau's two recovery writes     chan   core channel init, objects     fire:PUT  runs the ring in video memory up to PUT
 *   w:REG:VAL   m:REG:MASK:VAL   p:REG:MASK:VAL:MS   one write, one masked write, one wait (hexadecimal, MS decimal); a + joins steps
 *   off / on   switches the panel off / on through Windows        sleep N   waits N ms */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "evotry.h"
#define W(r, v) { EVOTRY_WR, r, 0, v, 0 }
#define M(r, m, v) { EVOTRY_MASK, r, m, v, 0 }
#define C(r, from) { EVOTRY_COPY, r, from, 0, 0 }
#define SV(r, m, v, ms) { EVOTRY_WAITSV, r, m, v, ms }
static evotry_step_t see[] = { { EVOTRY_WAIT, 0x610200, 0, 0, 1 } }, sv[] = { SV(0x610200, 0, 0, 50) },
	fini[] = { M(0x610200, 0x10, 0), M(0x610200, 0x03, 0), SV(0x610200, 0x001e0000, 0, 500) },
	steal[] = { W(0x610024, 0x100), M(0x6194e8, 1, 0), SV(0x6194e8, 2, 0, 500), SV(0x610200, 0, 0, 5) },
	caps[] = { C(0x610184, 0x614004), C(0x610190, 0x616100), C(0x610194, 0x616104), C(0x610198, 0x616108), C(0x61019c, 0x61610c), C(0x6101a0, 0x616900), C(0x6101a4, 0x616904), C(0x6101a8, 0x616908), C(0x6101ac, 0x61690c),
		C(0x6101d0, 0x61a000), C(0x6101d4, 0x61a800), C(0x6101d8, 0x61b000), C(0x6101e0, 0x61c000), C(0x6101e4, 0x61c800), C(0x6101f0, 0x61e000), C(0x6101f4, 0x61e800), C(0x6101f8, 0x61f000),
		W(0x61a004, 0x80550000), W(0x61a010, 1), W(0x61a804, 0x80550000), W(0x61a810, 1), W(0x61b004, 0x80550000), W(0x61b010, 1) },
	curs[] = { W(0x610270, 0x2000), SV(0x610270, 0x30000, 0, 100), W(0x610270, 1), SV(0x610270, 0x30000, 0x10000, 100), W(0x610280, 0x2000), SV(0x610280, 0x30000, 0, 100), W(0x610280, 1), SV(0x610280, 0x30000, 0x10000, 100),
		W(0x610300, 0), W(0x610028, 0), W(0x61002c, 0x70) },
	unstick[] = { M(0x610200, 0x00800000, 0x00800000), M(0x610200, 0x00600000, 0x00600000), SV(0x610200, 0, 0, 1) },
	chan[] = { W(0x610204, 0x18001), W(0x610208, 0x10000), W(0x61020c, 0), M(0x610200, 0x10, 0x10), W(0x640000, 0), W(0x610200, 0x01000013), SV(0x610200, 0x80000000, 0, 500), W(0x610010, 0x20009), SV(0x610200, 0, 0, 1) },
	fire[] = { W(0x610020, 0x10000), W(0x610080, 0x90000000), W(0x640000, 0), SV(0x640004, 0xffffffff, 0, 500), SV(0x610200, 0x801f0000, 0x000b0000, 500), SV(0x610200, 0, 0, 40) };
static const struct { const char *name; evotry_step_t *s; int n; } list[] = { { "see", see, 1 }, { "sv", sv, 1 }, { "fini", fini, 3 }, { "steal", steal, 4 },
	{ "caps", caps, 23 }, { "curs", curs, 11 }, { "unstick", unstick, 3 }, { "chan", chan, 9 } };
static int parse(char *t, evotry_step_t *s)        /* w:610020:10000+p:610200:1e0000:0:500 */
{
	int n = 0; char *q;
	for(q = strtok(t, "+"); q; q = strtok(NULL, "+"), n++)
	{
		int c = 0;
		if(n == 64) return 0;
		ZeroMemory(&s[n], sizeof s[n]);
		if(*q == 'w') { s[n].op = EVOTRY_WR; c = sscanf(q, "w:%lx:%lx", &s[n].reg, &s[n].val) == 2; }
		if(*q == 'm') { s[n].op = EVOTRY_MASK; c = sscanf(q, "m:%lx:%lx:%lx", &s[n].reg, &s[n].mask, &s[n].val) == 3; }
		if(*q == 'p') { s[n].op = EVOTRY_WAITSV; c = sscanf(q, "p:%lx:%lx:%lx:%lu", &s[n].reg, &s[n].mask, &s[n].val, &s[n].ms) == 4; }
		if(!c) return 0;
	}
	return n;
}
int main(int argc, char **argv)
{
	static evotry_step_t own[64];
	static char path[MAX_PATH + 16] = "\\\\.\\"; static evotry_out_t o; char *slash; DWORD got; int i, k; unsigned long j; HWND w; HANDLE h;
	GetModuleFileNameA(NULL, path + 4, MAX_PATH);
	if(!(slash = strrchr(path, '\\'))) return 22;
	strcpy(slash + 1, "evotry.vxd"); GetShortPathNameA(path + 4, path + 4, MAX_PATH);
	h = CreateFileA(path, 0, 0, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if(h == INVALID_HANDLE_VALUE) { printf("cannot load %s (error %lu)\n", path, GetLastError()); return 23; }
	w = CreateWindowExA(0, "STATIC", "evotry", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
	for(i = 1; i < argc; i++)
	{
		printf("%s\n", argv[i]); fflush(stdout);
		if(!strcmp(argv[i], "off")) { DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, 2); continue; }
		if(!strcmp(argv[i], "on")) { DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, -1); mouse_event(MOUSEEVENTF_MOVE, 5, 5, 0, 0); continue; }
		if(!strcmp(argv[i], "sleep") && i + 1 < argc) { Sleep(atoi(argv[++i])); continue; }
		for(k = 0; k < 8 && strcmp(argv[i], list[k].name); k++) ;
		evotry_step_t *run = k < 8 ? list[k].s : own; int n = k < 8 ? list[k].n : parse(argv[i], own);
		if(!strncmp(argv[i], "fire:", 5)) { run = fire; n = 6; fire[2].val = fire[3].val = strtoul(argv[i] + 5, NULL, 16); }
		if(!n) { puts("  unknown"); return 20; }
		ZeroMemory(&o, sizeof o);
		if(!DeviceIoControl(h, EVOTRY_RUN, run, n * sizeof(evotry_step_t), &o, sizeof o, &got, NULL)) { printf("  error %lu\n", GetLastError()); return 24; }
		for(j = 0; j < o.n; j++) printf("  step %lu %7lu us  stat=%08lX intr1=%08lX sv=%08lX vga=%08lX get=%08lX\n", o.seen[j].step, o.seen[j].us, o.seen[j].stat, o.seen[j].intr, o.seen[j].sv, o.seen[j].vga, o.seen[j].get);
		if(o.failed) printf("  a wait ran out, step mask %lX\n", o.failed);
	}
	CloseHandle(h);
	return 0;
}
