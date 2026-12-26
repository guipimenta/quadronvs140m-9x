/* Core and shader clock switch for the T61's G86. Shared by nvclk.c (ring 0) and
 * nvclk_test.c (simulated registers). Needs: rd32, wr32, wait_cycles, tsc_low.
 *
 * Order as NVIDIA's XP driver does it (nv4_mini.sys 0x26e0f0; facts only) and as in Nouveau's
 * clk/nv50.c: core and shader go to their bypass clocks, the PLLs change, settle, and the
 * clocks go back. XP passes through the same 416.67 MHz bypass at this voltage.
 * Above 275 MHz the chip needs 1.20 V (video BIOS level 0x22, voltage ID 4); 275 has 1.15 V (ID 2).
 * The ID is on GPIO lines 5, 6, 7, 9: 2 -> 4 changes lines 6 and 7, both in 0xe104, in one write.
 * Up: voltage, wait, clock. Down: clock, voltage. Memory clock and timings are not touched.
 * Nothing is kept across a reboot.
 *
 * Only the values below can be written. core MHz = 100 * N / 2 / 2, shader = 2 * core.
 * The 400 MHz row equals the registers read under XP in GTA III (t61/xp/x2-bridge.txt). */
#ifndef NVCLK_CORE_H
#define NVCLK_CORE_H

#define NVCLK_BOOT0 0x086900a2ul
enum { NVCLK_OK, NVCLK_NOGPU, NVCLK_CHIP, NVCLK_PRESET, NVCLK_STATE, NVCLK_BUSY, NVCLK_READBACK, NVCLK_VOLTAGE,
       NVCLK_PAUSED };  /* the GPU did not start again */

/* master routing (0xc040): the bits that belong to core and shader */
#define MAST_MASK   0x001000b3ul
#define MAST_STOCK  0x00000033ul    /* each from its own PLL (Win98 since power-on) */
#define MAST_TIED   0x000000a3ul    /* shader from the core PLL (XP) */
#define MAST_BYPASS 0x00100083ul
/* the rest of 0xc040 without the memory clock's bits 14-15, and the bypass divider */
#define MAST_REST   0x2ee01b00ul
#define MAST_KEEP   0xffef3f4cul
#define DIVS_WANT   0x80000121ul

/* GPIO: per line 4 bits, 1 = driven high, 2 = output, 4 = level on the pin */
#define VID_MASK    0xfff00000ul    /* lines 5-7 */
#define VID_2       0x27200000ul
#define VID_4       0x72200000ul
#define VID_DRIVE   0x33000000ul    /* what a change may write: drive and direction of lines 6, 7 */
#define NVCLK_VOLT_ONLY 1275ul      /* 275 MHz at 1.20 V: the voltage step alone */

struct nvclk_preset { unsigned long mhz, mast, spll, spll_coef, nvpll, nvpll_coef; };
static const struct nvclk_preset nvclk_presets[] = {
	{ 275, MAST_STOCK, 0x80010000ul, 0x0b01ul, 0xa0020000ul, 0x1602ul },    /* the power-on state */
	{ NVCLK_VOLT_ONLY, MAST_STOCK, 0x80010000ul, 0x0b01ul, 0xa0020000ul, 0x1602ul },
	{ 300, MAST_TIED,  0x80000000ul, 0x0b01ul, 0xa0090000ul, 0x0c02ul },
	{ 325, MAST_TIED,  0x80000000ul, 0x0b01ul, 0xa0090000ul, 0x0d02ul },
	{ 350, MAST_TIED,  0x80000000ul, 0x0b01ul, 0xa0090000ul, 0x0e02ul },
	{ 375, MAST_TIED,  0x80000000ul, 0x0b01ul, 0xa0090000ul, 0x0f02ul },
	{ 400, MAST_TIED,  0x80000000ul, 0x0b01ul, 0xa0090000ul, 0x1002ul }
};
#define NVCLK_NPRESET (sizeof(nvclk_presets) / sizeof(nvclk_presets[0]))

/* The only values nvclk_set writes, checked again right before each write. */
static int nvclk_may_write(unsigned long reg, unsigned long v)
{
	unsigned i;
	if(reg == 0x2504) return v <= 1;
	if(reg == 0xe104) return (v & VID_DRIVE) == (VID_2 & VID_DRIVE) || (v & VID_DRIVE) == (VID_4 & VID_DRIVE);
	if(reg == 0xc040) {
		if((v & MAST_KEEP & ~MAST_MASK) != (MAST_REST & MAST_KEEP & ~MAST_MASK)) return 0;
		v &= MAST_MASK;
		return v == MAST_STOCK || v == MAST_TIED || v == MAST_BYPASS;
	}
	for(i = 0; i < NVCLK_NPRESET; i++)
		if((reg == 0x4020 && v == nvclk_presets[i].spll) || (reg == 0x4024 && v == nvclk_presets[i].spll_coef)
		   || (reg == 0x4028 && v == nvclk_presets[i].nvpll) || (reg == 0x402c && v == nvclk_presets[i].nvpll_coef)) return 1;
	return 0;
}

static unsigned long nvclk_vid(void)
{
	return (rd32(0xe108) & 0xf0) == 0x20 ? rd32(0xe104) & VID_MASK : 0;
}

/* 1.15 V only with the memory at its power-on 302 MHz: nvstage may have it at 600, and that needs 1.20 V. */
static int nvclk_volt(unsigned long vid)
{
	unsigned long v = rd32(0xe104);
	if((v & VID_MASK) == vid) return 1;
	if(vid != VID_4 && (rd32(0x4008) != 0x80016400ul || rd32(0x400c) != 0x1c05ul)) return 0;
	wr32(0xe104, (v & ~VID_DRIVE) | (vid & VID_DRIVE));
	wait_cycles(3000000ul);                         /* 600 us or more up to 5 GHz */
	return nvclk_vid() == vid;
}

static int nvclk_matches(const struct nvclk_preset *p)
{
	return (rd32(0xc040) & MAST_MASK) == p->mast && rd32(0x4020) == p->spll && rd32(0x4024) == p->spll_coef
	    && rd32(0x4028) == p->nvpll && rd32(0x402c) == p->nvpll_coef;
}

/* The preset the GPU is in now, or NULL when it is none of them. */
static const struct nvclk_preset *nvclk_current(void)
{
	unsigned i;
	if((rd32(0xc040) & MAST_KEEP & ~MAST_MASK) != (MAST_REST & MAST_KEEP & ~MAST_MASK) || rd32(0x4700) != DIVS_WANT)
		return 0;
	for(i = 0; i < NVCLK_NPRESET; i++)
		if(nvclk_matches(&nvclk_presets[i]) && nvclk_vid() == (nvclk_presets[i].mhz == 275 ? VID_2 : VID_4))
			return &nvclk_presets[i];
	return 0;
}

/* The GPU is paused and idle. */
static int nvclk_change(const struct nvclk_preset *to, const struct nvclk_preset *from)
{
	unsigned long mast;
	if(to->mhz != 275 && !nvclk_volt(VID_4)) {      /* never a higher clock without the voltage */
		if(from->mhz == 275) nvclk_volt(VID_2);
		return NVCLK_VOLTAGE;
	}
	if(to->nvpll_coef != from->nvpll_coef) {        /* else the voltage is the only difference */
		mast = rd32(0xc040) & ~MAST_MASK;
		wr32(0xc040, mast | MAST_BYPASS);
		wr32(0x4024, to->spll_coef);
		wr32(0x4020, to->spll);
		wr32(0x4028, to->nvpll);
		wr32(0x402c, to->nvpll_coef);
		wait_cycles(500000ul);                  /* 100 us or more up to 5 GHz: the PLL settles */
		wr32(0xc040, mast | to->mast);
		(void)rd32(0xc040);
		if(!nvclk_matches(to)) return NVCLK_READBACK;
	}
	return to->mhz == 275 && !nvclk_volt(VID_2) ? NVCLK_VOLTAGE : NVCLK_OK;
}

#define NVCLK_DRAIN 250000000ul         /* a game may be drawing: paused, the GPU finishes what it has begun */
/* Call with interrupts off. */
static int nvclk_set(unsigned long mhz)
{
	const struct nvclk_preset *to = 0;
	const struct nvclk_preset *from;
	unsigned long t;
	unsigned i;
	int rc;
	if(rd32(0) != NVCLK_BOOT0) return NVCLK_CHIP;
	for(i = 0; i < NVCLK_NPRESET; i++)
		if(nvclk_presets[i].mhz == mhz) to = &nvclk_presets[i];
	if(!to) return NVCLK_PRESET;
	from = nvclk_current();
	/* the way to the normal clocks is open at any voltage */
	for(i = 0; !from && mhz == 275 && i < NVCLK_NPRESET; i++)
		if(nvclk_matches(&nvclk_presets[i])) from = &nvclk_presets[i];
	if(!from) return NVCLK_STATE;
	if(rd32(0x2504)) return NVCLK_BUSY;             /* somebody else has paused it */
	wr32(0x2504, 1);                                /* no new work */
	wait_cycles(40000ul);                           /* 8 us or more */
	t = tsc_low();
	while((rd32(0x400700) & 1) && ((tsc_low() - t) & 0xfffffffful) < NVCLK_DRAIN) ;
	rc = rd32(0x400700) & 1 ? NVCLK_BUSY : nvclk_change(to, from);
	wr32(0x2504, 0);
	t = tsc_low();
	while(rd32(0x2504))
		if(((tsc_low() - t) & 0xfffffffful) >= 2000000ul) return NVCLK_PAUSED;
	return rc;
}
#endif
