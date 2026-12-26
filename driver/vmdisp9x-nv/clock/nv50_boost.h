/* Fast clocks while a 3D program runs, normal clocks otherwise. The rules only, shared by nv50_clock.c (the driver)
 * and boost_test.c (simulated GPU).
 *
 *   normal: core 275, shader 550, memory 302 MHz at 1.15 V     (Win98 since power-on)
 *   fast:   core 400, shader 800, memory 600 MHz at 1.20 V     (what NVIDIA's XP driver uses in games)
 *
 * Up:   when a program takes the GPU, before it draws. Voltage, memory, core.
 * Down: BOOST_LINGER after the last one let go, and before Windows ends or sleeps. Memory, then core and voltage.
 * The order is the one tested on the T61 (docs/CLOCKS.md). nvstage_core.h and nvclk_core.h do the work
 * and refuse any other chip, memory setup or state. What the GPU is doing is always read from it, never remembered.
 *
 * Needs from the includer, besides what those two need: flags_off(), flags_back(f), and
 *   boost_timer(ms)  calls boost_tick() once after that time, instead of an earlier request; 0 = never
 *   boost_say(text, value)
 *   boost_lost()     does not return: the video memory can't be trusted, nothing may touch the GPU any more */
#ifndef NV50_BOOST_H
#define NV50_BOOST_H

#define BOOST_LINGER 5000ul             /* a program that starts another, or tests the GPU a few times, switches once */
#define BOOST_RETRY  2000ul
#define BOOST_WATCH  5000ul
#define BOOST_TRIES  10                 /* per program: then it runs at normal clocks */
#define BOOST_SLOW   30000ul            /* the way down is never given up, but after as many tries it takes its time */
#define BOOST_HOT    95ul               /* degrees C, twice in a row. Nouveau's default for lowering the clocks */

enum { BOOST_DONE, BOOST_AGAIN, BOOST_NEVER };
static struct {
	int want;                       /* a program has the GPU */
	int off;                        /* a result that should not be: normal until restart */
	int paused;                     /* the GPU could not be let go again: no 3D until restart */
	int leaving;                    /* Windows ends or sleeps */
	int skip;                       /* this program runs at normal clocks: too hot, or no way up */
	int busy, tries, hot;
	int waiting;                    /* a retry is due */
	int downs, said;                /* tries down in a row; the last result in the log, each is said once in a row */
} boost;

static int boost_mem_fast(void) { return nvmem_is(&nvstage_600); }
static int boost_core_fast(void) { const struct nvclk_preset *p = nvclk_current(); return p && p->mhz == 400; }

static int boost_clk(unsigned long mhz)
{
	unsigned long f = flags_off();
	int rc = nvclk_set(mhz);
	flags_back(f);
	if(rc != NVCLK_OK) boost_say("clock: core step refused, result", rc);
	if(rc == NVCLK_PAUSED) boost.paused = 1;
	return rc == NVCLK_OK ? BOOST_DONE : rc == NVCLK_BUSY ? BOOST_AGAIN : BOOST_NEVER;
}

static int boost_mem(int step)          /* 8 up, 9 down */
{
	unsigned long f = flags_off();
	int rc = nvstage_go(step);
	if(rc == NVSTAGE_LOST) boost_lost();
	flags_back(f);
	if(rc != NVSTAGE_OK && rc != boost.said) boost_say(step == 8 ? "clock: memory up, result" : "clock: memory down, result", rc);
	if(rc == NVSTAGE_DISPLAY && rc != boost.said) { boost_say("clock: display check, part", nvstage_no); boost_say("clock: it saw", nvstage_saw); }
	boost.said = rc;
	if(rc == NVSTAGE_LEFTOVER) boost.paused = 1;
	return rc;
}

static int boost_up(void)
{
	int rc;
	if(!boost_mem_fast()) {
		if(!nvmem_is(&nvmem_302) || !nvclk_current()) return BOOST_NEVER;
		if(nvclk_current()->mhz == 275 && (rc = boost_clk(NVCLK_VOLT_ONLY)) != BOOST_DONE) return rc;
		rc = boost_mem(8);
		/* these three: nothing was done, a mode change or a full queue passes */
		if(rc == NVSTAGE_BUSY || rc == NVSTAGE_DISPLAY || rc == NVSTAGE_STATE) return BOOST_AGAIN;
		if(rc != NVSTAGE_OK) return BOOST_NEVER;
	}
	return boost_core_fast() ? BOOST_DONE : boost_clk(400);
}

static int boost_down(void)
{
	const struct nvclk_preset *p;
	unsigned long f;
	if(boost.paused) return BOOST_NEVER;
	if(boost_mem_fast()) {
		if(!nvstage_volts()) {          /* never seen: put it back before the memory is used for the check */
			f = flags_off();
			nvclk_volt(VID_4);
			flags_back(f);
		}
		boost_mem(9);
		if(boost.paused) return BOOST_NEVER;
		if(boost_mem_fast()) return BOOST_AGAIN;        /* the voltage stays up with it */
	}
	p = nvclk_current();
	if(!nvmem_is(&nvmem_302)) return BOOST_NEVER;
	return p && p->mhz == 275 ? BOOST_DONE : boost_clk(275);
}

/* One attempt to be where we want to be. */
static void boost_work(void)
{
	int rc;
	if(boost.busy) { boost_timer(BOOST_RETRY); return; }
	boost.busy = 1;
	boost.waiting = 0;
	if(boost.want && !boost.off && !boost.leaving && !boost.skip) {
		rc = boost_up();
		if(rc == BOOST_DONE) {
			boost_say("clock: fast, core 400, memory 600 MHz, degrees", rd32(0x20400));
			boost_timer(BOOST_WATCH);
			boost.busy = 0;
			return;
		}
		if(rc == BOOST_NEVER) { boost.off = 1; boost_say("clock: off until restart", 0); }
		else if(++boost.tries >= BOOST_TRIES) { boost.skip = 1; boost_say("clock: no way up for this program", boost.tries); }
		else if(boost_mem_fast()) { boost_timer(BOOST_RETRY); boost.waiting = 1; boost.busy = 0; return; }
	}
	rc = boost_down();
	if(rc == BOOST_DONE) boost_say("clock: normal, core 275, memory 302 MHz, degrees", rd32(0x20400));
	if(rc == BOOST_NEVER) boost.off = 1;
	boost.waiting = rc == BOOST_AGAIN || (boost.want && !boost.off && !boost.leaving && !boost.skip);
	boost.downs = rc == BOOST_AGAIN ? boost.downs + 1 : 0;
	boost_timer(!boost.waiting ? 0 : boost.downs > BOOST_TRIES ? BOOST_SLOW : BOOST_RETRY);
	boost.busy = 0;
}

/* A program takes the GPU. 0: it cannot have it. */
static int boost_start(void)
{
	if(boost.paused) return 0;
	boost.want = 1;
	boost.leaving = 0;              /* a sleep that was announced and did not come */
	boost.skip = boost.tries = boost.hot = 0;
	if(boost.off || boost.busy) return 1;
	if(boost_mem_fast() && boost_core_fast()) { boost_timer(BOOST_WATCH); return 1; }       /* the last one ended just now */
	boost_work();
	return !boost.paused;
}

/* The program let go or ended. */
static void boost_stop(void)
{
	boost.want = 0;
	if(boost.leaving) boost_work();
	else if(boost_mem_fast() || !nvclk_current() || nvclk_current()->mhz != 275) boost_timer(BOOST_LINGER);
	else boost_timer(0);
}

static void boost_tick(void)
{
	unsigned long t;
	if(boost.want && !boost.off && !boost.leaving && !boost.skip && !boost.busy && boost_mem_fast() && boost_core_fast()) {
		t = rd32(0x20400) & 0x1ff;
		boost.hot = t >= BOOST_HOT ? boost.hot + 1 : 0;
		if(boost.hot < 2) { boost_timer(BOOST_WATCH); return; }
		boost.skip = 1;
		boost_say("clock: too hot, degrees", t);
	}
	boost_work();
}

/* Windows ends or sleeps (1), or is back (0). No timer runs any more then: try at once, a mode change may be under way. */
static void boost_leave(int leaving)
{
	int k;
	boost.leaving = leaving;
	if(!leaving) { if(boost.want) boost_timer(BOOST_WATCH); return; }
	if(boost.busy || boost.paused) return;
	for(k = 0; k < 5 && (boost_mem_fast() || boost_core_fast()); k++) {
		if(k) wait_cycles(100000000ul);
		boost_work();
	}
	boost_timer(0);
}
#endif
