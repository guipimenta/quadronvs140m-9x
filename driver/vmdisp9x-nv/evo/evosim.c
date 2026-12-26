/* evosim.exe EVODRV.VXD EVODRV.MAP [old]: the driver's compiled nv50_evo.c against a simulated display engine.
 *
 * The engine's rules are what evotry.exe recorded on the T61 on 26 December 2026 (docs/EVO_POWER.md), nothing more:
 *   boot      state 7, stat 49070009, PIO; intr1 0x100 and 0x6194e8 = 0x803 while the VBIOS has the display
 *   take back clear intr1 0x100, then 0x6194e8 bit 0: state 7 -> 2; the two recovery bits: 2 -> 3 -> released, or, when the DMA
 *             channel is still allocated, straight back to B with GET where it was
 *   state 7   PUT moves, the engine fetches, nothing is executed
 *   fini      only from B: supervisor stage 1, acknowledged, 11 ms, state 0. From 7 and 2 nothing moves.
 *   init      from 0: GET = 0, 9, A. On a live channel: PUT = 0 with GET elsewhere runs through stale memory, trap 90021000,
 *             state E, and nothing brings it back
 * "old": build 3135 is expected to break the channel. That proves that the simulation shows the bug. */
#include "evoload.h"
#include "../nv50_evo.h"
#include "evodrv.h"
#define PUSH 0x1800000
#define NOTE 0x1810000
static unsigned char *vram; static DWORD reg[0x701000 / 4]; static DWORD ns, due, dead, stage, notify_on, note_due, update, wedge_fini, reads, shut;
static DWORD st(void) { return (reg[0x610200 / 4] >> 16) & 31; }
static void state(DWORD s) { reg[0x610200 / 4] = (reg[0x610200 / 4] & ~0x1f0000) | s << 16; }
static DWORD vr(DWORD o) { return *(DWORD *)(vram + o); }
static int stuck;                       /* the channel stops reading until it is shut down */
static int lose_note;                   /* the next update never answers */
static void raise_sv(DWORD bit) { stage = bit; reg[0x610024 / 4] |= bit; reg[0x610030 / 4] = 0x2b0; }
static void fetch(void)                 /* run the ring from GET to PUT */
{
	DWORD get = reg[0x640004 / 4], put = reg[0x640000 / 4], n = 0;
	if(dead || update || shut || stuck) return;
	if(st() == 7) { if(get != put) reg[0x640004 / 4] = put > 0x3c && get < put - 0x3c ? put - 0x3c : get; return; }
	if(st() != 0xa && st() != 0xb) return;
	while(get != put && !update)
	{
		DWORD h = vr(PUSH + get), cnt = h >> 18 & 0x7ff, m = h & 0x3ffff, i;
		if(get >= 4096 || ++n > 3000) { dead = 1; state(0xe); reg[0x610080 / 4] = 0x90021000; reg[0x640004 / 4] = 0; return; }
		if(h == 0x20000000) { get = 0; continue; }
		get += 4;
		for(i = 0; i < cnt; i++, get += 4, m += 4)
		{
			DWORD d = vr(PUSH + get);
			if(m == 0x84) notify_on = d >> 31;
			if(m == 0x80) { update = 1; note_due = notify_on; }
		}
	}
	reg[0x640004 / 4] = get;
	if(update) { if(st() == 0xa) { state(0xd); raise_sv(0x10); } else { state(0xc); due = ns + 5000000; stage = 0; } }
}
static void tick(void)
{
	if(shut && !stage && ns >= due) { shut = 0; stuck = 0; state(0); reg[0x610030 / 4] = 0x2a0; }
	if(update && !stage && ns >= due) { update = 0; reg[0x610030 / 4] = 0; state(0xb); if(note_due && !lose_note) *(DWORD *)(vram + NOTE) = 0x12340001; fetch(); }
}
static unsigned long __cdecl rd(unsigned long r)
{
	reads++; ns += 350; tick();
	if(r == 0x9400) return ns;
	return reg[r / 4];
}
static void __cdecl wr(unsigned long r, unsigned long v)
{
	DWORD old = reg[r / 4]; ns += 350; tick();
	switch(r)
	{
	case 0x610024: reg[r / 4] = old & ~v; return;
	case 0x610020: reg[r / 4] = old & ~v; return;
	case 0x610030:
		if(!(v >> 31) || (reg[0x610024 / 4] & 0x70)) return;    /* acknowledge first, then go on */
		if(shut && stage == 0x10) { stage = 0; due = ns + 10800000; }
		else if(stage == 0x10) raise_sv(0x20); else if(stage == 0x20) raise_sv(0x40); else if(stage == 0x40) { stage = 0; due = ns + 6000000; }
		return;
	case 0x6194e8:
		if((old & 1) && !(v & 1)) { if(reg[0x610024 / 4] & 0x100) { reg[r / 4] = old; return; } reg[r / 4] = 0; if(st() == 7) state(2); return; }
		reg[r / 4] = v; return;
	case 0x610200:
		if(v == 0x01000013)
		{
			if(st() == 0 || st() == 8) { reg[r / 4] = 0x4900001b; state(0xa); reg[0x640004 / 4] = 0; }
			else if(st() == 0xb || st() == 0xc || st() == 0xd) fetch();
			return;
		}
		reg[r / 4] = (old & 0x1f0000) | (v & ~0xff1f0000) | (old & 0xff000000);
		if(st() == 2 && (v & 0x800000)) { state(3); reg[r / 4] &= ~0x800000; }
		else if(st() == 3 && (v & 0x600000) == 0x600000) { reg[r / 4] &= ~0x600000; if((v & 0x13) == 0x13) { state(0xb); fetch(); } else state(0); }
		else if((old & 3) && !(v & 3) && st() == 0xb && !dead && !wedge_fini) { shut = 1; update = 0; state(0xf); raise_sv(0x10); }
		return;
	case 0x610270: case 0x610280: reg[r / 4] = v & 1 ? 0x10001 : v & ~0x30000; return;
	case 0x640000: reg[r / 4] = v; fetch(); return;
	}
	reg[r / 4] = v;
}
static evosim_t sim = { rd, wr, 0 };
static evodrv_out_t o;
static void boot(void)
{
	memset(reg, 0, sizeof reg); reg[0x610200 / 4] = 0x49070009; reg[0x610204 / 4] = 1; reg[0x610010 / 4] = 1; reg[0x610024 / 4] = 0x104; reg[0x6194e8 / 4] = 0x803; reg[0x619494 / 4] = 0xe8;
	dead = stage = update = shut = wedge_fini = lose_note = stuck = 0;
}
static void bios(void)          /* the panel goes off or INT 10h: the VBIOS takes the display */
{
	reg[0x610200 / 4] = (reg[0x610200 / 4] & 0xffff) | 0x0d070000; reg[0x610024 / 4] |= 0x100; reg[0x6194e8 / 4] = 0x803;
}
static int mode(DWORD w, DWORD h, DWORD bpp, const char *when)
{
	DWORD in[3] = { w, h, bpp }, e; reads = 0;
	if((e = ioctl(EVODRV_MODE, in, sizeof in, &o, sizeof o))) fail("the call failed", e);
	printf("  %-52s %s stat=%08lx get=%lx put=%lx sv=%lx failures=%lu reads=%lu\n", when, o.result ? "ok    " : "FAILED", o.stat, o.get, o.put, o.sv, o.first.count, reads); fflush(stdout);
	return o.result && (o.stat & 0x801f0013) == 0x000b0013 && o.get == o.put && !o.sv && !dead;
}
static void good(DWORD w, DWORD h, DWORD bpp, const char *when) { if(!mode(w, h, bpp, when)) { fail(when, o.stat); puts(o.log); } }
static void round_of_modes(int n) { static const int q[][3] = { { 640, 480, 32 }, { 800, 600, 16 }, { 640, 480, 16 }, { 1024, 768, 32 }, { 800, 600, 32 }, { 640, 480, 8 } }; for(int i = 0; i < n; i++) good(q[i % 6][0], q[i % 6][1], q[i % 6][2], "plain mode change"); }
int main(int argc, char **argv)
{
	int k, fails;
	if(argc < 3 || !load(argv[1], argv[2], "EVODRV_control")) { puts("PROBLEM: not loaded"); return 1; }
	sim.vram = vram = VirtualAlloc(NULL, 0x2100000, MEM_COMMIT, PAGE_READWRITE);
	if(guarded(0x1b, 0, 0) || ioctl(0, 0, 0, 0, 0) || ioctl(EVODRV_SIM, &sim, sizeof sim, 0, 0)) fail("start", 0);
	boot();
	if(argc > 3)            /* build 3135 */
	{
		if(!mode(1024, 768, 32, "boot") || !mode(1024, 768, 32, "boot, second call")) fail("3135 must boot", o.stat);
		for(k = 0; k < 40; k++) if(!mode(640, 480, 32, "plain mode change")) fail("3135 must change modes", o.stat);
		bios(); k = mode(1024, 768, 32, "panel off and on"); k = mode(640, 480, 32, "first mode change") && k; k = mode(800, 600, 16, "second mode change") && k;
		printf("build 3135 in the simulation: %s\n", k ? "PROBLEM: works, the simulation does not show the bug" : "breaks, as on the T61"); return k || bad;
	}
	good(1024, 768, 32, "boot");
	if(strstr(o.log, "core fini")) fail("the boot path must not change", 0);
	good(1024, 768, 32, "boot, second call"); round_of_modes(60);
	for(k = 0; k < 25; k++)
	{
		bios(); good(1024, 768, 32, "panel off and on");
		if(!strstr(o.log, "LOST") || !strstr(o.log, "core fini") || strstr(o.log, "stalled") || o.first.count) { fail("expected: loss seen, no stalled append", k); puts(o.log); }
		round_of_modes(k % 7);
	}
	/* an update that never answers, on a channel that otherwise works: the retry goes through the shutdown */
	round_of_modes(3); lose_note = 1; mode(800, 600, 16, "an append without an answer, retry without one too");
	if(o.result || o.first.count != 2 || !o.first.append || o.first.w != 800 || o.first.diag.put_bytes == 0x14c) fail("first failure not kept", o.first.count);
	lose_note = 0; good(640, 480, 32, "and the next one"); if(o.first.count != 2 || o.first.w != 800) fail("first failure lost", o.first.count);
	round_of_modes(12);
	/* the channel stops reading: in the middle of the ring, and exactly where the ring starts over */
	stuck = 1; good(640, 480, 32, "the channel stops reading"); round_of_modes(2);
	while(o.put < 0xe20) good(800, 600, 16, "plain mode change");
	stuck = 1; good(640, 480, 16, "the channel stops where the ring starts over"); if(!strstr(o.log, "wrap timeout")) fail("not at the wrap, put", o.put);
	round_of_modes(25);
	/* a channel that is dead for good: every attempt fails, the first one stays on record, nothing hangs */
	dead = 1; state(0xe); fails = o.first.count;
	for(k = 0; k < 3; k++) if(mode(640, 480, 16, "a dead channel")) fail("a dead channel cannot work", o.stat);
	if(o.first.count != fails + 4 || o.first.w != 640 || o.first.bpp != 16 || !o.first.append || !strstr(o.log, "TIMEOUT")) fail("first failure of a dead channel", o.first.count);
	/* resume from standby: the chip was set up by the VBIOS again */
	boot(); good(1024, 768, 32, "after a POST"); if(strstr(o.log, "core fini")) fail("nothing to shut down after a POST", 0); round_of_modes(6);
	printf("done: %d problems\n", bad); return bad != 0;
}
