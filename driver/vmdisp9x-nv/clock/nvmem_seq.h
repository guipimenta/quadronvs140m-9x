/* The GPU's hardware sequencer on the T61's G86: load a small program, start it, stop it, know how it ended.
 * Used by the rehearsal (nvreh.c, nothing else in it) and by the memory switch draft (nvmem_core.h).
 * Writes only 0x1098, 0x1304, 0x130c, 0x1400-0x14ff and 0x1700. Encoding as in Nouveau's subdev/bus/hwsq.h.
 *
 * Needs rd32, wr32, wait_cycles, tsc_low. Call with interrupts off, one CPU, nobody else using 0x1700 (the
 * CPU's window into video memory, where the program leaves its markers) or the sequencer. */
#ifndef NVMEM_SEQ_H
#define NVMEM_SEQ_H

#define NVMEM_UMAX 256
static struct {
	unsigned char b[NVMEM_UMAX];
	unsigned n, entry[2];                   /* length; start, undo */
	unsigned long data, addr; int fresh;
} nvmem_u;

static void nvmem_byte(unsigned long v)
{
	if(nvmem_u.n < NVMEM_UMAX) nvmem_u.b[nvmem_u.n] = (unsigned char)(v & 0xff);
	nvmem_u.n++;
}
static void nvmem_op(int op, unsigned long v, unsigned long old)
{
	if(nvmem_u.fresh || ((v ^ old) & 0xffff0000ul)) {
		nvmem_byte(op | 0xa0); nvmem_byte(v); nvmem_byte(v >> 8); nvmem_byte(v >> 16); nvmem_byte(v >> 24);
	} else {
		nvmem_byte(op); nvmem_byte(v); nvmem_byte(v >> 8);
	}
}
static void nvmem_wr(unsigned long reg, unsigned long v)
{
	if(nvmem_u.fresh || v != nvmem_u.data) nvmem_op(0x42, v, nvmem_u.data);
	nvmem_op(0x40, reg, nvmem_u.addr);
	nvmem_u.data = v; nvmem_u.addr = reg; nvmem_u.fresh = 0;
}
static void nvmem_wait(int flag, int v) { nvmem_byte(0x5f); nvmem_byte(flag); nvmem_byte(v); }

enum { M_NONE, M_STARTED, M_SLEEP, M_DONE, M_UNDONE, M_WAITING, M_REHEARSED };
static void nvmem_mark(int m) { nvmem_wr(0x1700, m); }
static void nvmem_entry(int e) { nvmem_u.entry[e] = nvmem_u.n; nvmem_u.fresh = 1; }

/* Loaded alone, so that no way through it can reach a memory command. */
static void nvmem_build_rehearsal(int head)
{
	int blank = head ? 3 : 1;
	nvmem_u.n = 0;
	nvmem_entry(0);
	nvmem_u.entry[1] = 0;
	nvmem_mark(M_WAITING);
	nvmem_wait(blank, 0);
	nvmem_wait(blank, 1);
	nvmem_mark(M_REHEARSED);
	nvmem_byte(0x7f);
}

static struct { unsigned long r1098, r1304, code[NVMEM_UMAX / 4]; } nvmem_old;
static void nvmem_save(void)
{
	unsigned i;
	nvmem_old.r1098 = rd32(0x1098);
	nvmem_old.r1304 = rd32(0x1304);
	for(i = 0; i < NVMEM_UMAX / 4; i++) nvmem_old.code[i] = rd32(0x1400 + 4 * i);
}
static int nvmem_running(void) { return (rd32(0x1308) & 0x300) != 0; }  /* or unknown: only 0 is known to be idle */

/* Puts the sequencer back and reads it back. Writes nothing while it is not known to be idle. */
static int nvmem_unload(void)
{
	unsigned i;
	int ok = 1;
	if(nvmem_running()) return 0;
	wr32(0x1098, rd32(0x1098) & ~0x8ul);
	for(i = 0; i < NVMEM_UMAX / 4; i++) wr32(0x1400 + 4 * i, nvmem_old.code[i]);
	wr32(0x1304, nvmem_old.r1304);
	wr32(0x1098, nvmem_old.r1098);
	for(i = 0; i < NVMEM_UMAX / 4; i++) ok &= rd32(0x1400 + 4 * i) == nvmem_old.code[i];
	return ok && rd32(0x1304) == nvmem_old.r1304 && !((rd32(0x1098) ^ nvmem_old.r1098) & 0x18);
}
/* Load it and read it back before anything is started. The rest of the RAM and the unused entries are "end". */
static int nvmem_load(void)
{
	unsigned i;
	unsigned long w, e;
	if(nvmem_u.n >= NVMEM_UMAX || nvmem_running()) return 0;
	e = nvmem_u.entry[0] | (unsigned long)nvmem_u.entry[1] << 8 | (unsigned long)nvmem_u.n << 16 | (unsigned long)nvmem_u.n << 24;
	while(nvmem_u.n < NVMEM_UMAX) nvmem_byte(0x7f);
	wr32(0x1098, rd32(0x1098) & ~0x8ul);
	wr32(0x1304, e);
	if(rd32(0x1304) != e) return 0;
	for(i = 0; i < NVMEM_UMAX; i += 4) {
		w = nvmem_u.b[i] | (unsigned long)nvmem_u.b[i + 1] << 8 | (unsigned long)nvmem_u.b[i + 2] << 16 | (unsigned long)nvmem_u.b[i + 3] << 24;
		wr32(0x1400 + i, w);
		if(rd32(0x1400 + i) != w) return 0;
	}
	wr32(0x1098, rd32(0x1098) | 0x18ul);
	return (rd32(0x1098) & 0x18) == 0x18;
}

/* Start an entry and wait for its marker AND the end. Returns the marker; M_NONE when anything does not fit.
 * On the time limit the program is stopped: the status must say so, and marker and status must hold for two frames.
 * Ended or stopped means status 0, running 0x100 (measured, t61/rehearsal/1.txt); anything else is not trusted. */
static int nvmem_run(int entry, int want, unsigned long limit)
{
	unsigned long t, m;
	wr32(0x1700, M_NONE);
	if(rd32(0x1700) != M_NONE) return M_NONE;
	wr32(0x130c, (unsigned long)entry << 2 | 3);
	t = tsc_low();
	do {
		if(!(rd32(0x1308) & 0x300) && rd32(0x1700) == (unsigned long)want && !(rd32(0x1308) & 0x300)) return want;
	} while(((tsc_low() - t) & 0xfffffffful) < limit);
	wr32(0x130c, 2);
	wait_cycles(2500000ul);
	if(nvmem_running()) return M_NONE;
	m = rd32(0x1700);
	wait_cycles(100000000ul);               /* 40 ms or more */
	/* "want" without the end is not a success either */
	return rd32(0x1700) == m && !nvmem_running() && m != (unsigned long)want ? (int)m : M_NONE;
}

static int nvmem_head(void)                     /* the only head whose blank signal moves, or -1 */
{
	unsigned long first = rd32(0x1578), moved = 0, t = tsc_low();
	while(((tsc_low() - t) & 0xfffffffful) < 100000000ul) moved |= rd32(0x1578) ^ first;  /* 40 ms or more */
	return (moved & 0xa) == 2 ? 0 : (moved & 0xa) == 8 ? 1 : -1;
}

#define NVMEM_FRAMES 250000000ul                /* 100 ms at 2.5 GHz */
static int nvmem_rehearse(void)
{
	return nvmem_run(0, M_REHEARSED, NVMEM_FRAMES) == M_REHEARSED   /* start, blank signal, markers, end */
	    && nvmem_run(0, M_REHEARSED, 2500000ul) == M_WAITING        /* the next flip is 16 ms away: stopped in */
	                                                                /* the wait, and two flips later still there */
	    && nvmem_run(0, M_REHEARSED, NVMEM_FRAMES) == M_REHEARSED;  /* and started again afterwards */
}
#endif
