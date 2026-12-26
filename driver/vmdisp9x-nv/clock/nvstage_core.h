/* The memory clock switch 302 <-> 600 MHz of the T61's G86, built up in nine steps, each tested on its own. The driver
 * uses only 8 and 9. Measurements and t61/... files named in comments: see docs/CLOCKS.md.
 *   1  CPU side only: pause the GPU, sample the video memory, the three registers XP changes around a switch
 *   2  the memory controller off for 355 us inside the vertical blank, then on again; the CPU times its reads meanwhile
 *   3  the controller off, the memory asleep (self-refresh) for 11 us, woken, its clock loop reset, the controller on
 *   4  the same, asleep for 355 us, as long as a clock change needs
 *   5  while it sleeps: the memory clock to its bypass (100 MHz source, 0x4008 bit 9) for 355 us and back to the PLL
 *   6  the same in XP's full order, with bit 15 and the PLL's divider 0x400c written again: the same 302 MHz
 *   7  the real change: to 600 MHz (0x4008/0x400c as XP has them in games, and the memory's write recovery time in
 *      0x1002c4), the registers and the memory sample checked there, and back to 302 MHz. Needs 1.20 V before (nvclk).
 *      XP writes 0x1002c4 before the sleep too, but only when its termination bits change (0x288611). They do not here.
 *   8  up as in 7, and stay there with the GPU running. Anything wrong up there: back down at once.
 *   9  down again, from the state step 8 left. The voltage may only go back to 1.15 V after this (nvclk refuses before).
 * NOT in here: voltage, timings of the controller (they are XP's for 600 MHz already), or any display command.
 *
 * A first version stopped the display with 0x611200 (Nouveau's way). On the T61 the display did not come back from
 * it (t61/stage/2.txt). XP does not do that here either: with one head and a blank of 786 us it only waits for the
 * blank. The sequencer's delays are 2.77 times as long as written (same log). XP's and Nouveau's numbers go through
 * the same unit, so they are used as they are; only the total has to fit into the blank.
 *
 * While the controller is off, a CPU read of the GPU most likely waits until it is on again (t61/stage/v3-3.txt), or
 * for ever. So nothing the CPU does can help then. The program has to get back by itself, and in steps 3 to 7
 * the CPU keeps its hands off the GPU until the program must be over.
 *
 * nvstage_test.c simulates it. Rules as in nvmem_core.h. Also needed from the includer: nvstage_alarm(on). */
#include "nvmem_fb.h"

enum { NVSTAGE_OK, NVSTAGE_CHIP, NVSTAGE_ARG, NVSTAGE_STATE, NVSTAGE_BUSY, NVSTAGE_DISPLAY,  /* nothing was done */
       NVSTAGE_SAMPLE,          /* two samples of the paused memory differ, or the window does not work */
       NVSTAGE_AROUND,          /* one of XP's three registers does not take the value; all three are back */
       NVSTAGE_LOAD, NVSTAGE_REHEARSAL,
       NVSTAGE_UNDONE,          /* the step got stuck; the way back worked, memory as before. The picture may be off: restart */
       NVSTAGE_SHOWN,           /* memory fine, GPU runs, but the display ran out of data or its signals stand still: restart */
       NVSTAGE_LEFTOVER,        /* the sequencer, the window or a register is not back: GPU left paused, restart */
       NVSTAGE_LOST,          /* steps 2 to 7 only: the controller did not answer, or the memory is not as before. The
                                 * caller must stop there: Windows must not run on. */
       NVSTAGE_VOLTAGE,         /* step 7: not at 1.20 V, nothing done */
       NVSTAGE_WRONG };         /* step 7: the memory read wrong at 600 MHz; back at 302 with the contents as before */
#define M_STOP M_SLEEP          /* marker: the controller goes off now */

/* The CPU may write these registers, and only these values. */
static struct { unsigned long r200, rb0c, r619, mast; int known, clock; } nvstage_found;
static int nvstage_fast;                /* the memory runs at 600 MHz: the bypass source stays selected, as XP leaves it */
static int nvstage_why;                 /* which check ended in LOST: the caller beeps so many times */
static const struct nvmem_state nvstage_600 = { 0x8018e400ul, 0x2707ul, 0xc000ul, 0x001002b8ul };       /* t61/xp/x2-bridge.txt */
/* The sequencer programs: 2 to 6 belong to the steps of that number, 7 goes up (steps 7, 8), 8 goes down (steps 7, 9). */
#define NVSTAGE_UP 7
#define NVSTAGE_DOWN 8

static int nvstage_may_write(unsigned long reg, unsigned long v)
{
	switch(reg) {
	case 0x1098: case 0x1304: case 0x130c: case 0x1700: return 1;
	case 0x2504: return v <= 1;
	case 0x100200: return nvstage_found.known && (v == nvstage_found.r200 || v == (nvstage_found.r200 & ~0x800ul));
	case 0x100b0c: return nvstage_found.known && (v == nvstage_found.rb0c || v == ((nvstage_found.rb0c & ~0xfful) | 0x12ul));
	case 0xc040:   return nvstage_found.known && nvstage_found.clock && (v == nvstage_found.mast || v == (nvstage_found.mast | 0xc000ul));
	case 0x619f00: return nvstage_found.known && (v == nvstage_found.r619 || v == (nvstage_found.r619 & ~8ul));
	}
	return reg >= 0x1400 && reg < 0x1500 && !(reg & 3);
}

static const struct nvmem_state *nvstage_from(int step) { return step == NVSTAGE_DOWN ? &nvstage_600 : &nvmem_302; }
static const struct nvmem_state *nvstage_to(int step) { return step == 7 ? &nvstage_600 : &nvmem_302; }
#define NVSTAGE_ASLEEP(step) ((step) == 3 ? 4 : 100)    /* units; the encoding makes 128 of the 100, XP's settle time */
static void nvstage_build(int step)
{
	const struct nvmem_state *from = nvstage_from(step), *to = nvstage_to(step);
	nvmem_u.n = 0;
	nvmem_entry(0);
	nvmem_mark(M_STARTED);
	nvmem_wait(1, 0);
	nvmem_wait(1, 1);
	nvmem_mark(M_STOP);
	nvmem_flag(0x10, 0);                    /* memory controller off, wait until it is */
	nvmem_wait(0, 1);
	if(step == 2) {
		nvmem_us(128);
	} else {
		nvmem_us(2);
		nvmem_wr(0x1002d4, 1);          /* precharge */
		nvmem_wr(0x1002d0, 1);          /* refresh, twice */
		nvmem_wr(0x1002d0, 1);
		nvmem_wr(0x100210, 0);          /* automatic refresh off */
		nvmem_wr(0x1002dc, 1);          /* self-refresh: the memory keeps itself */
		if(step == 5) nvmem_wr(0x4008, nvmem_302.pll | 0x200ul);        /* bypass */
		if(step > 5) {
			nvmem_wr(0x4008, from->pll | 0x8200ul);
			nvmem_wr(0x400c, to->coef);
			nvmem_wr(0x4008, to->pll | 0x200ul);
		}
		nvmem_us(NVSTAGE_ASLEEP(step));
		if(step > 4) nvmem_wr(0x4008, to->pll);                   /* back on the PLL, before the memory wakes */
		nvmem_wr(0x1002dc, 0);          /* awake. Nouveau precharges again here, XP does not on this laptop */
		nvmem_wr(0x100210, 0x80000000ul);
		nvmem_us(12);
		if(step > 6) nvmem_wr(0x1002c4, to->mr1);
		nvmem_wr(0x1002c0, NVMEM_MR0 | 0x100ul);        /* reset the memory's own clock loop */
		nvmem_wr(0x1002c0, NVMEM_MR0);
		nvmem_us(40);
	}
	nvmem_flag(0x10, 1);                    /* and on, wait until it is */
	nvmem_wait(0, 0);
	nvmem_mark(M_DONE);
	nvmem_byte(0x7f);

	/* The way back, for step 2 only, when "off" was never confirmed. */
	nvmem_entry(1);
	nvmem_flag(0x10, 1);
	nvmem_us(4);
	nvmem_wait(0, 0);
	nvmem_mark(M_UNDONE);
	nvmem_byte(0x7f);
}

/* What the GPU holds must be exactly this, the rest "end": written out here, so that a mistake in the builder
 * cannot reach the chip either. */
#define NVSTAGE_BEGIN \
	0xe2, M_STARTED, 0, 0, 0,  0xe0, 0x00, 0x17, 0, 0,      /* 0: 0x1700 = "started" */ \
	0x5f, 1, 0,  0x5f, 1, 1,                                /* 10: a new blank begins */ \
	0x42, M_STOP, 0,  0x40, 0x00, 0x17,                     /* 16: 0x1700 = "stop" */ \
	0xb0,  0x5f, 0, 1                                       /* 22: controller off, wait until it is */
#define NVSTAGE_END \
	0xd0,  0x05,  0x5f, 0, 0,                               /* way back: controller on, wait until it is */ \
	0xe2, M_UNDONE, 0, 0, 0,  0xe0, 0x00, 0x17, 0, 0,  0x7f /* 0x1700 = "undone", end */
#define NVSTAGE_BACK     16ul           /* length of the way back, the last part */
#define NVSTAGE_WAIT_TURN 15ul          /* the position the status shows while it waits for the turn, */
#define NVSTAGE_WAIT_OFF 25ul           /* and the position while it waits for the answer */
static const unsigned char nvstage_off[] = {
	NVSTAGE_BEGIN,
	0x0e,                                                   /* 26: 128 units */
	0xd0,  0x5f, 0, 0,                                      /* controller on, wait until it is */
	0x42, M_DONE, 0,  0x40, 0x00, 0x17,  0x7f,              /* 0x1700 = "done", end */
	NVSTAGE_END
};
#define NVSTAGE_TO_SLEEP \
	0x02,                                                   /* 26: 2 units */ \
	0x42, 0x01, 0x00,  0xe0, 0xd4, 0x02, 0x10, 0x00,        /* 0x1002d4 = 1 precharge */ \
	0x40, 0xd0, 0x02,  0x40, 0xd0, 0x02,                    /* 0x1002d0 = 1 refresh, twice */ \
	0x42, 0x00, 0x00,  0x40, 0x10, 0x02,                    /* 0x100210 = 0 */ \
	0x42, 0x01, 0x00,  0x40, 0xdc, 0x02                     /* 0x1002dc = 1 asleep, up to byte 52 */
#define NVSTAGE_AWAKE \
	0xe2, 0x00, 0x00, 0x00, 0x80,  0x40, 0x10, 0x02,        /* 0x100210 = 0x80000000 */ \
	0x07,                                                   /* 12 units */ \
	0xe2, 0x22, 0x03, 0x00, 0x00,  0x40, 0xc0, 0x02,        /* 0x1002c0 = 0x322 */ \
	0x42, 0x22, 0x02,  0x40, 0xc0, 0x02,                    /* 0x1002c0 = 0x222 */ \
	0x0b,                                                   /* 48 units */ \
	0xd0,  0x5f, 0, 0, \
	0x42, M_DONE, 0,  0xe0, 0x00, 0x17, 0, 0,  0x7f
static const unsigned char nvstage_sleep[] = {
	NVSTAGE_BEGIN, NVSTAGE_TO_SLEEP,
	0x0e,                                                   /* 53: step 4: 128 units; step 3: 0x05, 4 units */
	0x42, 0x00, 0x00,  0x40, 0xdc, 0x02,                    /* 0x1002dc = 0 awake */
	NVSTAGE_AWAKE, NVSTAGE_END
};
static const unsigned char nvstage_bypass[] = {
	NVSTAGE_BEGIN, NVSTAGE_TO_SLEEP,
	0xe2, 0x00, 0x66, 0x01, 0x80,  0xe0, 0x08, 0x40, 0, 0,  /* 0x4008 = 0x80016600 bypass */
	0x0e,                                                   /* 128 units */
	0x42, 0x00, 0x64,  0x40, 0x08, 0x40,                    /* 0x4008 = 0x80016400 PLL */
	0xe2, 0, 0, 0, 0,  0xe0, 0xdc, 0x02, 0x10, 0x00,        /* 0x1002dc = 0 awake */
	NVSTAGE_AWAKE, NVSTAGE_END
};
static const unsigned char nvstage_pll[] = {
	NVSTAGE_BEGIN, NVSTAGE_TO_SLEEP,
	0xe2, 0x00, 0xe6, 0x01, 0x80,  0xe0, 0x08, 0x40, 0, 0,  /* 0x4008 = 0x8001e600 bypass, bit 15 */
	0xe2, 0x05, 0x1c, 0x00, 0x00,  0x40, 0x0c, 0x40,        /* 0x400c = 0x1c05, as before */
	0xe2, 0x00, 0x66, 0x01, 0x80,  0x40, 0x08, 0x40,        /* 0x4008 = 0x80016600 */
	0x0e,                                                   /* 128 units, XP's settle time */
	0x42, 0x00, 0x64,  0x40, 0x08, 0x40,                    /* 0x4008 = 0x80016400 PLL */
	0xe2, 0, 0, 0, 0,  0xe0, 0xdc, 0x02, 0x10, 0x00,        /* 0x1002dc = 0 awake */
	NVSTAGE_AWAKE, NVSTAGE_END
};
#define NVSTAGE_AWAKE_MR1(low) \
	0xe2, 0, 0, 0, 0,  0xe0, 0xdc, 0x02, 0x10, 0x00,        /* 0x1002dc = 0 awake */ \
	0xe2, 0x00, 0x00, 0x00, 0x80,  0x40, 0x10, 0x02,        /* 0x100210 = 0x80000000 */ \
	0x07,                                                   /* 12 units */ \
	0xe2, low, 0x02, 0x10, 0x00,  0x40, 0xc4, 0x02,         /* 0x1002c4 = 0x1002b8 or 0x100218 */ \
	0xe2, 0x22, 0x03, 0x00, 0x00,  0x40, 0xc0, 0x02,        /* 0x1002c0 = 0x322 */ \
	0x42, 0x22, 0x02,  0x40, 0xc0, 0x02,                    /* 0x1002c0 = 0x222 */ \
	0x0b,                                                   /* 48 units */ \
	0xd0,  0x5f, 0, 0, \
	0x42, M_DONE, 0,  0xe0, 0x00, 0x17, 0, 0,  0x7f
static const unsigned char nvstage_up[] = {
	NVSTAGE_BEGIN, NVSTAGE_TO_SLEEP,
	0xe2, 0x00, 0xe6, 0x01, 0x80,  0xe0, 0x08, 0x40, 0, 0,  /* 0x4008 = 0x8001e600 bypass */
	0xe2, 0x07, 0x27, 0x00, 0x00,  0x40, 0x0c, 0x40,        /* 0x400c = 0x2707: 39/7 */
	0xe2, 0x00, 0xe6, 0x18, 0x80,  0x40, 0x08, 0x40,        /* 0x4008 = 0x8018e600: not halved */
	0x0e,                                                   /* 128 units */
	0x42, 0x00, 0xe4,  0x40, 0x08, 0x40,                    /* 0x4008 = 0x8018e400 PLL */
	NVSTAGE_AWAKE_MR1(0xb8), NVSTAGE_END
};
static const unsigned char nvstage_down[] = {
	NVSTAGE_BEGIN, NVSTAGE_TO_SLEEP,
	0xe2, 0x00, 0xe6, 0x18, 0x80,  0xe0, 0x08, 0x40, 0, 0,  /* 0x4008 = 0x8018e600 bypass */
	0xe2, 0x05, 0x1c, 0x00, 0x00,  0x40, 0x0c, 0x40,        /* 0x400c = 0x1c05: 28/5 */
	0xe2, 0x00, 0x66, 0x01, 0x80,  0x40, 0x08, 0x40,        /* 0x4008 = 0x80016600: halved */
	0x0e,                                                   /* 128 units */
	0x42, 0x00, 0x64,  0x40, 0x08, 0x40,                    /* 0x4008 = 0x80016400 PLL */
	NVSTAGE_AWAKE_MR1(0x18), NVSTAGE_END
};
static int nvstage_program_ok(int step)
{
	static const struct { const unsigned char *b; unsigned long n; } P[] = {
		{ nvstage_off, sizeof(nvstage_off) }, { nvstage_sleep, sizeof(nvstage_sleep) }, { nvstage_sleep, sizeof(nvstage_sleep) },
		{ nvstage_bypass, sizeof(nvstage_bypass) }, { nvstage_pll, sizeof(nvstage_pll) }, { nvstage_up, sizeof(nvstage_up) }, { nvstage_down, sizeof(nvstage_down) } };
	const unsigned char *want;
	unsigned long n, i, v;
	if(step < 2 || step > NVSTAGE_DOWN) return 0;
	want = P[step - 2].b;
	n = P[step - 2].n;
	for(i = 0; i < NVMEM_UMAX; i++) {
		v = i >= n ? 0x7f : step == 3 && i == 53 ? 0x05 : want[i];
		if((rd32(0x1400 + (i & ~3ul)) >> 8 * (i & 3) & 0xff) != v) return 0;
	}
	return rd32(0x1304) == ((n - NVSTAGE_BACK) << 8 | n << 16 | n << 24);
}
/* From the turn on, the CPU keeps away for this long. The longest program takes 529 us, and would still fit if the
 * delays were 7 units long instead of the 2.77 measured. */
#define NVSTAGE_QUIET 1500ul

/* A wider sample than nvmem_sum: 16 words in each 64 KB of the 128 MB, at changing places, 32768 words, about 45 ms. */
#ifndef NVSTAGE_SPOTS
#define NVSTAGE_SPOTS 2048
#endif
static int nvstage_sampling;            /* the includer does not log these */
static int nvstage_sum(unsigned long *result)
{
	unsigned long keep = rd32(0x1700), sum = 0, i, k;
	int ok = 1;
	nvstage_sampling = 1;
	for(i = 0; i < NVSTAGE_SPOTS && ok; i++) {
		wr32(0x1700, i * (2048 / NVSTAGE_SPOTS));
		ok = rd32(0x1700) == i * (2048 / NVSTAGE_SPOTS);
		for(k = 0; k < 16 && ok; k++) sum = ((sum ^ rd32(0x700000 + ((k * 0x100 + i * 0x94) & 0xffc))) * 16777619ul) & 0xfffffffful;
	}
	wr32(0x1700, keep);
	ok = rd32(0x1700) == keep && ok;
	nvstage_sampling = 0;
	*result = sum;
	return ok;
}

static void nvstage_around(int on)
{
	if(nvstage_found.clock) wr32(0xc040, on || nvstage_fast ? nvstage_found.mast | 0xc000ul : nvstage_found.mast);  /* source for the bypass: 100 MHz */
	wr32(0x100200, on ? nvstage_found.r200 & ~0x800ul : nvstage_found.r200);
	wr32(0x100b0c, on ? (nvstage_found.rb0c & ~0xfful) | 0x12ul : nvstage_found.rb0c);
	wr32(0x619f00, on ? nvstage_found.r619 & ~8ul : nvstage_found.r619);
}
static int nvstage_around_is(int on)
{
	unsigned long a = rd32(0x100200), b = rd32(0x100b0c), c = rd32(0x619f00);
	return a == (on ? nvstage_found.r200 & ~0x800ul : nvstage_found.r200)
	    && b == (on ? (nvstage_found.rb0c & ~0xfful) | 0x12ul : nvstage_found.rb0c)
	    && c == (on ? nvstage_found.r619 & ~8ul : nvstage_found.r619)
	    && (!nvstage_found.clock || rd32(0xc040) == (on || nvstage_fast ? nvstage_found.mast | 0xc000ul : nvstage_found.mast));
}
static int nvstage_put_back(void)       /* must have worked before the CPU reads memory or the GPU runs again */
{
	nvstage_around(0);
	if(nvstage_around_is(0)) return 1;
	nvstage_around(0);
	return nvstage_around_is(0);
}

/* The display's command channel is empty and no supervised update waits for the driver (0x610024 bits 4-6). An update
 * ends with a write to video memory at a frame's end; the rehearsal before the step took four frames without the CPU. */
static int nvstage_evo_quiet(void) { return rd32(0x640000) == rd32(0x640004) && !(rd32(0x610024) & 0x70); }

/* The display gets its data: "ran out" (0x616308 bit 4) is not set, and head 0's signal moves. */
static int nvstage_display_ok(void) { return !(rd32(0x616308) & 0x10) && nvmem_head() == 0 && !(rd32(0x616308) & 0x10); }

/* The signal must turn where the blank begins: our mode has 806 lines, blank from 802 over 805 to 34 (nv50_evo.c),
 * 38 lines = 786 us. Measured on the T61: 29 of 29 turns at line 802 (t61/memlook/5). Three turns or more in equal
 * distances, the line counter moving through the picture between them. Returns 1 right after a turn to 1. */
/* With the scaler on (640x480 and 800x600 on the 1024x768 panel) the turn is at line 800, 30 of 30 in each such mode
 * (t61/memlook/modes). The panel's timing is the same in all modes; probably the scaler is done with the memory two
 * lines ahead. Everything is timed from the turn, not from the line. */
#define NVSTAGE_BLANK_FIRST 800
static unsigned long nvstage_turn, nvstage_period;      /* time of that turn, length of a frame, in CPU cycles */
/* Which part of the display check said no, and what it saw: 1 ran out of data, 2 head, 3 turn at a wrong line,
 * 4 the line counter stands, 5 uneven frames, 6 no turns, 7 commands wait, 8 length of a frame. For the log. */
static int nvstage_no;
static unsigned long nvstage_saw;
static int nvstage_not(int part, unsigned long v) { nvstage_no = part; nvstage_saw = v; return 0; }
static int nvstage_phase_ok(void)
{
	unsigned long t = tsc_low(), line, last = rd32(0x1578) & 2, now, at, before = 0, d, old;
	int turns = 0, moved = 0;
	nvstage_period = 0;
	while(((tsc_low() - t) & 0xfffffffful) < 200000000ul) {
		at = tsc_low();
		now = rd32(0x1578) & 2;
		line = rd32(0x616340) & 0xffff;
		if(line > 200 && line < 600) moved = 1;
		if(now == last) continue;
		last = now;
		if(!((line >= NVSTAGE_BLANK_FIRST && line < 806) || line < 2)) return nvstage_not(3, line);
		if(++turns > 1) {
			if(!moved) return nvstage_not(4, line);
			d = (at - before) & 0xfffffffful;
			old = nvstage_period;
			nvstage_period = d;
			if(turns > 2 && (d > old ? d - old : old - d) > old / 256) return nvstage_not(5, d > old ? d - old : old - d);
			if(turns > 2 && now) { nvstage_turn = at; return 1; }
		}
		before = at;
		moved = 0;
	}
	return nvstage_not(6, turns);
}
/* step 9: that the display once ran out of data is no reason to stay at 600 (SHOWN in the end) */
static int nvstage_screen_ok(int step)
{
	nvstage_no = 0;
	if(step == 9 ? nvmem_head() != 0 : !nvstage_display_ok()) return nvstage_not(rd32(0x616308) & 0x10 ? 1 : 2, rd32(0x616308));
	if(!nvstage_phase_ok()) return 0;
	if(!nvstage_evo_quiet()) return nvstage_not(7, rd32(0x610024));
	/* the waits are in CPU cycles: the length of a frame tells the CPU's speed, 1.5 to 2.3 GHz */
	return (nvstage_period >= 25000000ul && nvstage_period <= 38700000ul) || nvstage_not(8, nvstage_period);
}

#define NVSTAGE_DRAIN 250000000ul       /* 109 to 167 ms */
/* Pause and release of the GPU's command unit, as read on the T61: 0x11 when it has stopped, 0 when it runs. */
static int nvstage_fifo(int run)
{
	unsigned long t = tsc_low();
	wr32(0x2504, run ? 0 : 1);
	while(rd32(0x2504) != (run ? 0ul : 0x11ul))
		if(((tsc_low() - t) & 0xfffffffful) >= (run ? 2000000ul : NVSTAGE_DRAIN)) return 0;
	return 1;
}
/* A game may be drawing: paused, the GPU finishes what it has begun. */
static int nvstage_drained(void)
{
	unsigned long t = tsc_low();
	while(rd32(0x400700) & 1)
		if(((tsc_low() - t) & 0xfffffffful) >= NVSTAGE_DRAIN) return 0;
	return 1;
}

/* Time is short on purpose: we do not know whether the memory is refreshed while the controller is off. The program
 * is started right after a turn of the signal to 1. It waits for 0 and for 1 again, so the controller goes off two
 * frames after that turn, and never earlier. So everything is known before the start, and nothing read while the
 * program runs can move it. */
#define NVSTAGE_MS     2000000ul        /* 0.9 to 1.3 ms at 2.3 to 1.5 GHz, nvstage.exe refuses others */
/* From the first possible "off" to the reading that confirms "on": 4 to 7 ms. Longer, or earlier than possible, and
 * the memory counts as lost, also when the sample is fine: it is only a part of the 128 MB. */
#define NVSTAGE_BUDGET 10000000ul
static unsigned long nvstage_first_off(void) { return (nvstage_turn + 2 * nvstage_period - nvstage_period / 32) & 0xfffffffful; }
static unsigned long nvstage_after_turn(void) { return (tsc_low() - nvstage_turn) & 0xfffffffful; }

static int nvstage_ended(unsigned long want) { return !nvmem_running() && rd32(0x1700) == want && !nvmem_running(); }
static unsigned long nvstage_gap;       /* step 2: the longest time between two readings of the status, in cycles */

static int nvstage_idle(void)           /* within about 1 ms */
{
	unsigned long t = tsc_low();
	while(nvmem_running())
		if(((tsc_low() - t) & 0xfffffffful) >= NVSTAGE_MS) return 0;
	return 1;
}

enum { RUN_DONE, RUN_NEVER_OFF, RUN_STUCK };
/* Starts the step's program and sees it through. RUN_NEVER_OFF: stopped before the controller went off. */
static int nvstage_run(int step)
{
	unsigned long blank = 2 * nvstage_period, look = nvstage_period / 4 * 3, over = blank + NVSTAGE_QUIET * (nvstage_period / 16760), s, t, u;
	int rc = RUN_STUCK;
	wr32(0x1700, M_NONE);
	if(rd32(0x1700) != M_NONE) return RUN_NEVER_OFF;
	if(nvstage_after_turn() > nvstage_period / 2) return RUN_NEVER_OFF;     /* the CPU was away: too late to start */
	nvstage_alarm(1);                       /* a tone that does not stop: a read below never came back, power off */
	wr32(0x130c, 3);
	/* The only look, three quarters of a frame (at least 12.3 ms) before the controller goes off: the program must wait for this
	 * turn, otherwise it is stopped. Not later: were the CPU away between the clock and the read, the read could fall into
	 * the time without a controller. A CPU that is late for the look or for the stop keeps away. */
	while(nvstage_after_turn() < blank - look) ;
	if(nvstage_after_turn() < blank - look + look / 64) {
		s = rd32(0x1308);
		if(((s & 0x300) != 0x100 || (s & 0xff) != NVSTAGE_WAIT_TURN) && nvstage_after_turn() < blank - look + look / 64) {
			wr32(0x130c, 2);
			if(!nvmem_running() && nvstage_after_turn() < blank - look / 2) rc = RUN_NEVER_OFF;
		}
	}
	if(rc != RUN_NEVER_OFF) {
		if(step == 2) {
			nvstage_gap = 0;
			t = tsc_low();
			do {
				s = rd32(0x1308);
				u = tsc_low();
				if(((u - t) & 0xfffffffful) > nvstage_gap) nvstage_gap = (u - t) & 0xfffffffful;
				t = u;
			} while((s & 0x300) && nvstage_after_turn() < over);
		}
		while(nvstage_after_turn() < over) ;    /* hands off */
		do if(nvstage_ended(M_DONE)) rc = RUN_DONE; while(rc != RUN_DONE && nvstage_after_turn() < over + NVSTAGE_MS);
		if(rc != RUN_DONE) {
			wr32(0x130c, 2);
			/* still waiting for a turn, and the marker before "off" was never written: nothing happened */
			if(nvstage_idle() && ((s = rd32(0x1308) & 0xff) == NVSTAGE_WAIT_TURN || s == NVSTAGE_WAIT_TURN - 3) && rd32(0x1700) == M_STARTED) rc = RUN_NEVER_OFF;
		}
	}
	if(rc != RUN_STUCK) nvstage_alarm(0);   /* stuck: the tone stays until the way back has worked */
	return rc;
}
/* Step 2 only, its program has no memory command. Stuck where it waits for "off": turn the controller on again and see that confirmed. */
static int nvstage_way_back(void)
{
	unsigned long t;
	if(!nvstage_idle() || rd32(0x1700) != M_STOP || (rd32(0x1308) & 0xff) != NVSTAGE_WAIT_OFF) return 0;
	wr32(0x1700, M_NONE);
	if(rd32(0x1700) != M_NONE) return 0;
	wr32(0x130c, 1 << 2 | 3);
	t = tsc_low();
	do if(nvstage_ended(M_UNDONE)) return 1; while(((tsc_low() - t) & 0xfffffffful) < NVSTAGE_MS);
	wr32(0x130c, 2);
	return 0;
}

/* 1.20 V, as nvclk leaves it and XP has it at 600 MHz. */
static int nvstage_volts(void) { return (rd32(0xe104) & 0xfff00000ul) == 0x72200000ul && (rd32(0xe108) & 0xf0) == 0x20; }

static int nvstage_lost(int why) { nvstage_why = why; return NVSTAGE_LOST; }

/* One program, started and checked. The GPU is paused, the sequencer rehearsed, "sum" is the sample from before. */
static int nvstage_step(int step, unsigned long sum)
{
	const struct nvmem_state *is = nvstage_to(step);
	unsigned long now;
	int rc = NVSTAGE_OK, how, sampled;
	nvstage_build(step);
	if(!nvmem_load() || !nvstage_program_ok(step)) return NVSTAGE_LOAD;
	if(!nvmem_is(nvstage_from(step)) || (rd32(0x400700) & 1) || rd32(0x2504) != 0x11 || !nvstage_evo_quiet() || !nvstage_phase_ok()) return NVSTAGE_STATE;
	if((rd32(0x616308) & 0x10) && step != NVSTAGE_DOWN) return NVSTAGE_STATE;       /* a dark picture is no reason to stay at 600 */
	if(step == NVSTAGE_UP && !nvstage_volts()) return NVSTAGE_VOLTAGE;
	nvstage_around(1);
	if(!nvstage_around_is(1)) return nvstage_put_back() ? NVSTAGE_AROUND : NVSTAGE_LEFTOVER;
	how = nvstage_run(step);
	if(how == RUN_STUCK) {                  /* steps 3 to 7: the memory may be asleep, no guesses */
		if(step != 2 || !nvstage_way_back()) return nvstage_lost(1);    /* the caller beeps on */
		nvstage_alarm(0);
	}
	if(how != RUN_DONE) {
		rc = NVSTAGE_UNDONE;
		is = nvstage_from(step);
	}
	if(how != RUN_NEVER_OFF && ((tsc_low() - nvstage_first_off()) & 0xfffffffful) > NVSTAGE_BUDGET) return nvstage_lost(2);
	/* still on the bypass: its source must stay, and the memory is not usable */
	if(nvstage_found.clock && (rd32(0x4008) & 0x200)) return nvstage_lost(3);
	/* the controller is on. Registers first, then the memory, then the picture. */
	nvstage_fast = is == &nvstage_600;
	if(!nvstage_put_back() || !nvmem_is(is)) return nvstage_lost(4);
	if(nvstage_fast && !nvstage_volts()) return NVSTAGE_WRONG;      /* not even a read: back first */
	sampled = nvstage_sum(&now);
	if(nvstage_fast && (!sampled || now != sum)) return NVSTAGE_WRONG;      /* only the way back can tell more */
	if(!sampled || now != sum) return nvstage_lost(5);
	return !nvstage_display_ok() && !rc ? NVSTAGE_SHOWN : rc;       /* checked after UNDONE too, for the log */
}

/* Steps 7 to 9. Whatever is wrong at 600 MHz, the way down is tried, and tried again if it did not begin. */
static int nvstage_trip(int step, unsigned long sum)
{
	int rc = NVSTAGE_OK, down = NVSTAGE_OK, k;
	if(step != 9) {
		rc = nvstage_step(NVSTAGE_UP, sum);
		if(rc == NVSTAGE_LOST || !nvstage_fast) return rc;
		/* staying: look once more, the GPU is about to run on this */
		if(step == 8 && rc == NVSTAGE_OK && nvmem_is(&nvstage_600) && nvstage_volts()) return rc;
	}
	for(k = 0; k < 3 && nvstage_fast && down != NVSTAGE_LOST; k++) down = nvstage_step(NVSTAGE_DOWN, sum);      /* LOST: hands off, no second try */
	if(down == NVSTAGE_LOST) return down;
	/* still at 600, a state XP works in. Step 9 found the GPU running there and leaves it so; else paused, restart. */
	if(nvstage_fast) return step == 9 ? down : NVSTAGE_LEFTOVER;
	return rc ? rc : down;
}

/* The caller owns the GPU: interrupts off, one CPU, nobody else using 0x1700 or the sequencer. */
static int nvstage_go(int step)
{
	unsigned long window, sum, again;
	int rc;
	nvstage_fast = step == 9;
	nvstage_why = 0;
	nvstage_gap = 0;                        /* the driver stays loaded: not the value of an earlier step 2 */
	if(rd32(0) != 0x086900a2ul) return NVSTAGE_CHIP;
	if(step < 1 || step > 9) return NVSTAGE_ARG;
	if((rd32(0x1308) & 0x300) || (rd32(0x1098) & 0x18) || rd32(0x1304) != 0x30201000ul || rd32(0x2504) || !nvmem_is(step == 9 ? &nvstage_600 : &nvmem_302)) return NVSTAGE_STATE;
	if(step > 6 && !nvstage_volts()) return NVSTAGE_VOLTAGE;
	if(!nvstage_screen_ok(step)) return NVSTAGE_DISPLAY;
	if(!nvstage_fifo(0) || !nvstage_drained()) return nvstage_fifo(1) ? NVSTAGE_BUSY : NVSTAGE_LEFTOVER;
	window = rd32(0x1700);
	nvstage_found.r200 = rd32(0x100200);
	nvstage_found.rb0c = rd32(0x100b0c);
	nvstage_found.r619 = rd32(0x619f00);
	nvstage_found.mast = rd32(0xc040) & ~0xc000ul;  /* the value for 302 MHz */
	nvstage_found.clock = step == 1 || step > 4;    /* step 1 tries it with the PLL in use, where it has no effect */
	nvstage_found.known = 1;

	if(!nvstage_sum(&sum) || !nvstage_sum(&again) || sum != again) rc = NVSTAGE_SAMPLE;
	else if(step == 1) {
		nvstage_around(1);
		rc = nvstage_around_is(1) ? NVSTAGE_OK : NVSTAGE_AROUND;
		wait_cycles(1000000ul);                 /* half a millisecond, as around a switch */
		if(!nvstage_put_back()) rc = NVSTAGE_LEFTOVER;
		else if(!nvmem_is(&nvmem_302) || !nvstage_sum(&again) || sum != again) rc = NVSTAGE_SAMPLE;
	} else {
		nvmem_save();
		nvmem_build_rehearsal(0);
		rc = !nvmem_load() ? NVSTAGE_LOAD : !nvmem_rehearse() ? NVSTAGE_REHEARSAL : step > 6 ? nvstage_trip(step, sum) : nvstage_step(step, sum);
		if(rc == NVSTAGE_LOST) return rc;       /* hands off: GPU paused, no more memory access, the caller stops */
		if(rc != NVSTAGE_OK && rc != NVSTAGE_SHOWN) {
			wr32(0x130c, 2);
			wait_cycles(2500000ul);
		}
		if(!nvmem_unload()) rc = NVSTAGE_LEFTOVER;
	}
	wr32(0x1700, window);
	if(rd32(0x1700) != window) rc = NVSTAGE_LEFTOVER;
	if(rc == NVSTAGE_LEFTOVER || !nvstage_around_is(0)) return NVSTAGE_LEFTOVER;
	return nvstage_fifo(1) ? rc : NVSTAGE_LEFTOVER;
}
