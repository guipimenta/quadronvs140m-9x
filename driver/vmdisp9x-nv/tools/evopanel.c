/*
 * evopanel.c - panel off/on followed by mode changes, with the display engine's
 * registers and the VxD's log lines printed at every stage (build 3136).
 *
 * The panel goes off and on the way Windows' power saving does it
 * (SC_MONITORPOWER). On build 3135 the next mode change stalled the EVO core
 * channel, and the second init left it broken until Windows was restarted.
 *
 *   evopanel [ROUNDS] [OFFSECS] [CHANGES]   rounds of: panel off, wait, on, mode changes
 *   evopanel regs                           registers only, changes nothing
 *
 * OFFSECS 0 leaves the panel alone (plain mode changes). Exit code 0 = every
 * mode change was accepted and the channel ended every round healthy.
 *
 * Build: i686-w64-mingw32-gcc -O2 -s -Wall tools/evopanel.c -o tools/evopanel.exe
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../vxd_nv.h"
#include "../dbgring.h"

static HANDLE vxd;
static char   ring[DBG_RING_SIZE + 16];
static DWORD  log_seen;

static DWORD rd(DWORD reg)
{
	DWORD in[2], v = 0xBAD0BAD0, n;
	in[0] = reg; in[1] = 1;
	DeviceIoControl(vxd, OP_NV_RD32, in, sizeof in, &v, sizeof v, &n, NULL);
	return v;
}

/* What the VxD logged since the last call; heartbeats are left out. */
static void newlog(int show)
{
	DWORD n = 0, total, delta;
	char *p, *e;
	if(!DeviceIoControl(vxd, OP_NV_DBGLOG2, NULL, 0, ring, DBG_RING_SIZE + 4, &n, NULL) || n < 4)
		return;
	total = *(DWORD *)ring;
	n -= 4;
	delta = total - log_seen;
	log_seen = total;
	if(delta > n) { if(show) printf("    (%lu bytes of log lost)\n", delta - n); delta = n; }
	ring[4 + n] = 0;
	if(!show) return;
	for(p = ring + 4 + (n - delta); *p; p = e)
	{
		e = p + strcspn(p, "\r\n");
		if(e != p && strncmp(p, "V> HB ", 6) && strncmp(p, "HB ", 3)) printf("    | %.*s\n", (int)(e - p), p);
		while(*e == '\r' || *e == '\n') e++;
	}
}

static int healthy(void)
{
	return (rd(0x610200) & 0x801F0013) == 0x000B0013 && rd(0x610030) == 0 && rd(0x640000) == rd(0x640004);
}

static void regs(const char *what)
{
	printf("  [%s] %s\n", what, healthy() ? "healthy" : "NOT HEALTHY");
	printf("    ch0 610200=%08lX 610204=%08lX put=%08lX get=%08lX objects=%08lX\n",
		rd(0x610200), rd(0x610204), rd(0x640000), rd(0x640004), rd(0x610010));
	printf("    intr0=%08lX intr1=%08lX en0=%08lX en1=%08lX sv=%08lX trap=%08lX/%08lX\n",
		rd(0x610020), rd(0x610024), rd(0x610028), rd(0x61002C), rd(0x610030), rd(0x610080), rd(0x610084));
	printf("    vga 6194e8=%08lX 619494=%08lX cur0=%08lX cur1=%08lX\n",
		rd(0x6194E8), rd(0x619494), rd(0x610270), rd(0x610280));
	printf("    sor0 ctl=%08lX dpms=%08lX state=%08lX evo arm/asy=%08lX/%08lX\n",
		rd(0x61C000), rd(0x61C004), rd(0x61C030), rd(0x610B74), rd(0x610B70));
	printf("    head0 clk arm/asy=%08lX/%08lX total=%08lX/%08lX pll=%08lX/%08lX\n",
		rd(0x610AD4), rd(0x610AD0), rd(0x610AFC), rd(0x610AF8), rd(0x614100), rd(0x614104));
	fflush(stdout);
}

static LONG mode(int w, int h, int b)
{
	DEVMODEA m;
	ZeroMemory(&m, sizeof m);
	m.dmSize = sizeof m;
	m.dmPelsWidth = w; m.dmPelsHeight = h; m.dmBitsPerPel = b;
	m.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
	return ChangeDisplaySettingsA(&m, CDS_FULLSCREEN);
}

int main(int argc, char **argv)
{
	static const int q[][3] = { {640,480,32}, {800,600,16}, {640,480,16}, {1024,768,32}, {800,600,32} };
	int rounds = argc > 1 ? atoi(argv[1]) : 1, off = argc > 2 ? atoi(argv[2]) : 5;
	int changes = argc > 3 ? atoi(argv[3]) : 20, r, i, bad = 0;
	HWND w;
	MSG g;

	vxd = CreateFileA("\\\\.\\nvmini.vxd", 0, 0, 0, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, 0);
	if(vxd == INVALID_HANDLE_VALUE) { printf("cannot open nvmini.vxd\n"); return 2; }
	newlog(0);
	regs("start");
	if(argc > 1 && !strcmp(argv[1], "regs")) return !healthy();

	w = CreateWindowExA(0, "STATIC", "evopanel", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
	for(r = 1; r <= rounds && !bad; r++)
	{
		int refused = 0;
		printf("round %d of %d\n", r, rounds);
		if(off > 0)
		{
			DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, 2);
			Sleep(off * 1000);
			regs("panel off");
			DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, -1);
			mouse_event(MOUSEEVENTF_MOVE, 5, 5, 0, 0);
			Sleep(4000);
			regs("panel on");
			newlog(1);
		}
		for(i = 0; i < changes && !refused; i++)
		{
			const int *m = q[i % 5];
			DWORD t = GetTickCount();
			LONG e = mode(m[0], m[1], m[2]);
			t = GetTickCount() - t;
			if(e) refused++;
			if(e || i == 0 || !healthy())
			{
				printf("  change %d %dx%dx%d: %ld, %lu ms\n", i + 1, m[0], m[1], m[2], e, t);
				regs("after change");
				newlog(1);
			}
			while(PeekMessageA(&g, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&g);
			Sleep(300);
		}
		printf("  back: %ld\n", ChangeDisplaySettingsA(NULL, 0));
		Sleep(500);
		regs("end of round");
		newlog(refused != 0);
		if(refused || !healthy()) bad = 1;
		printf("round %d: %d mode changes, %d refused, %s\n", r, i, refused, bad ? "FAILED" : "ok");
		fflush(stdout);
	}
	printf("%s\n", bad ? "RESULT: FAILED" : "RESULT: ok");
	return bad;
}
