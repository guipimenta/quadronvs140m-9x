/* 3135: fast clocks while a 3D program runs, normal clocks otherwise. The rules are in clock/nv50_boost.h, the work
 * is in clock/nvstage_core.h (memory) and clock/nvclk_core.h (core, voltage); all three also run against a simulated
 * GPU (clock/Makefile). Here: the registers, the timer, the registry, and the calls from the rest of the driver.
 *
 * HKLM\Software\vmdisp9x\vesa   ClockBoost  0 = always normal clocks; missing or 1 = as above */
#include "winhack.h"
#include "vmm.h"
#include "vxd_lib.h"
#include "vxd_nv.h"
#include "nv50_gpu.h"
#include "code32.h"

static volatile unsigned long *clk_mmio = 0;
#define CLK_WINDOW 0x701000UL

extern unsigned long tsc_low(void);
#pragma aux tsc_low = 0x0f 0x31 value [eax] modify [edx];
extern unsigned long flags_off(void);
#pragma aux flags_off = "pushfd" "pop eax" "cli" value [eax];
extern void flags_back(unsigned long f);
#pragma aux flags_back = "push eax" "popfd" parm [eax];
extern unsigned long clk_in8(unsigned long port);
#pragma aux clk_in8 = "xor eax, eax" "in al, dx" parm [edx] value [eax];
extern void clk_out8(unsigned long port, unsigned long v);
#pragma aux clk_out8 = "out dx, al" parm [edx] [eax];

static int nvstage_may_write(unsigned long reg, unsigned long v);
static int nvclk_may_write(unsigned long reg, unsigned long v);

static unsigned long rd32(unsigned long reg)
{
	return reg < CLK_WINDOW ? clk_mmio[reg >> 2] : 0xffffffffUL;
}
static void wr32(unsigned long reg, unsigned long value)
{
	if(reg < CLK_WINDOW && (nvstage_may_write(reg, value) || nvclk_may_write(reg, value)))
		clk_mmio[reg >> 2] = value;
}
static void wait_cycles(unsigned long n)
{
	unsigned long t = tsc_low();
	while(tsc_low() - t < n) ;
}

static void clk_tone(int on)            /* 880 Hz */
{
	if(on)
	{
		clk_out8(0x43, 0xb6);
		clk_out8(0x42, 1356 & 0xff);
		clk_out8(0x42, 1356 >> 8);
	}
	clk_out8(0x61, on ? clk_in8(0x61) | 3 : clk_in8(0x61) & ~3UL);
}
static void nvstage_alarm(int on) { (void)on; }         /* the test tool sounds a tone here; a game should start quietly */

#include "clock/nvstage_core.h"
#include "clock/nvclk_core.h"

static void boost_timer(unsigned long ms);
static void boost_say(const char *text, unsigned long value) { dbg_printf("%s %lu\n", text, value); }

/* The video memory can't be trusted and Windows would use it at once. Stop here, interrupts off, and beep: one to five
 * short tones tell which check it was. The PC has to be switched off. */
static void boost_lost(void)
{
	int i;
	for(;;)
	{
		for(i = 0; i < nvstage_why || !i; i++)
		{
			clk_tone(1);
			wait_cycles(500000000UL);
			clk_tone(0);
			wait_cycles(500000000UL);
		}
		wait_cycles(3500000000UL);
	}
}
#include "clock/nv50_boost.h"

static const char CLK_conf_path[] = "Software\\vmdisp9x\\vesa";
static DWORD clk_timer = 0;
static int clk_ready = 0;               /* 0 not looked yet, 1 yes, -1 no */

static void __cdecl clk_tick(void)
{
	clk_timer = 0;
	boost_tick();
}
/* a global time-out calls with registers only and may use none of them for good */
static void __declspec(naked) clk_time_out(void)
{
	_asm {
		pushfd
		pushad
		cld
		call clk_tick
		popad
		popfd
		ret
	}
}
static void boost_timer(unsigned long ms)
{
	if(clk_timer) Cancel_Time_Out(clk_timer);
	clk_timer = ms ? Set_Global_Time_Out(ms, 0, clk_time_out) : 0;
}

static int clk_look(void)               /* once, in the context of the first 3D program */
{
	DWORD v = 1;
	unsigned long bar;
	if(clk_ready) return clk_ready > 0;
	clk_ready = -1;
	if(RegReadConf(HKEY_LOCAL_MACHINE, CLK_conf_path, "ClockBoost", &v) && !v)
	{
		dbg_printf("clock: switched off by ClockBoost=0\n");
		return 0;
	}
	if(NV_rd32(0) != NVCLK_BOOT0) return 0;
	bar = nv_hwinfo.bar0_phys;
	if(!bar) return 0;
	bar = _MapPhysToLinear(bar, CLK_WINDOW, 0);
	if(!bar || bar == 0xffffffffUL) return 0;
	clk_mmio = (volatile unsigned long *)bar;
	clk_ready = 1;
	return 1;
}

/* From NV_gpu_acquire: a new program has the GPU and has not used it yet. 0 = it must do without (software). */
int NV_clock_start(void)
{
	if(!clk_look()) return 1;
	return boost_start();
}
void NV_clock_stop(void)          { if(clk_ready > 0) boost_stop(); }
void NV_clock_leave(int leaving)  { if(clk_ready > 0) boost_leave(leaving); }

#ifdef CLOCK_STEPS
void NV_clock_see(unsigned long *out)           /* only reads: what the display check says now */
{
	unsigned long f;
	if(!clk_look()) return;
	f = flags_off();
	out[0] = NV_rd32(0x400700);
	out[1] = NV_rd32(0x616308);
	out[2] = nvstage_screen_ok(8) ? 0 : nvstage_no;
	out[3] = nvstage_saw;
	out[4] = nvstage_period;
	out[5] = NV_rd32(0x640000);
	out[6] = NV_rd32(0x640004);
	out[7] = NV_rd32(0x616308);
	flags_back(f);
}
#endif
#ifdef CLOCK_STEPS                      /* clock/boosttest.c: the way up and down one piece at a time */
int NV_clock_step(int n)
{
	if(!clk_look()) return -1;
	return n == 1 ? boost_clk(NVCLK_VOLT_ONLY) : n == 2 ? boost_mem(8) : n == 3 ? boost_clk(400) : n == 4 ? boost_mem(9) : boost_clk(275);
}
#endif
