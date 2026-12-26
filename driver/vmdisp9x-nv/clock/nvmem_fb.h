/* What the stage tests (nvstage.c) and the memory switch draft (nvmem_core.h) share: the state Win98 runs in, a
 * check of it, a sample of the video memory, and the two sequencer commands for the memory controller. */
#ifndef NVMEM_FB_H
#define NVMEM_FB_H
#include "nvmem_seq.h"

struct nvmem_state { unsigned long pll, coef, mast, mr1; };
static const struct nvmem_state nvmem_302 = { 0x80016400ul, 0x1c05ul, 0x0000ul, 0x00100218ul };
#define NVMEM_MR0 0x222ul       /* CAS 10, the same in both */
/* What 0x611200 reads on the T61 while the picture is on (t61/memlook/1.txt). XP and Nouveau write 0x3330 for
 * that. That 0x3330 reads back as 0x31 again is an assumption; if not, the switch ends as LOST. */
#define NVMEM_SHOWN 0x31ul

/* Must read exactly so in both states, or the switch refuses. {register, mask, value} */
static const unsigned long nvmem_same[][3] = {
	{ 0x100220, 0xfffffffful, 0x09162728ul }, { 0x100224, 0xfffffffful, 0x0c01080cul },
	{ 0x100228, 0xfffffffful, 0x0008080cul }, { 0x10022c, 0xfffffffful, 0x1e160909ul },
	{ 0x100230, 0xfffffffful, 0x28000808ul }, { 0x100234, 0xfffffffful, 0x270c0c09ul },
	{ 0x100238, 0xfffffffful, 0x00320137ul }, { 0x10023c, 0xfffffffful, 0x04090202ul },
	{ 0x100240, 0xfffffffful, 0x110f0308ul }, { 0x1002c0, 0xfffffffful, NVMEM_MR0 },
	{ 0x10053c, 0xfffffffful, 0x00001000ul }, { 0x100710, 0xfffffffful, 0x00000011ul },
	{ 0x100714, 0xfffffffful, 0x00033122ul }, { 0x100718, 0xfffffffful, 0x00100077ul },
	{ 0x10071c, 0xfffffffful, 0x00022077ul },
	{ 0x100200, 0x00000004ul, 0 },                  /* one rank: one set of mode registers */
	{ 0x100210, 0x80000000ul, 0x80000000ul },       /* refresh is on */
	{ 0x00e108, 0x00000300ul, 0x00000200ul },       /* reference-voltage line: output, low, as XP at 600 */
	{ 0x004700, 0xfffffffful, 0x80000121ul },
	{ 0x004108, 0x00000003ul, 0 }           /* XP clears these two; they are clear on Win98 already */
};

static void nvmem_flag(int flag, int on) { nvmem_byte((on ? 0xc0 : 0xa0) | flag); }
static void nvmem_us(unsigned us)               /* rounds up */
{
	unsigned shift = 0, k;
	while((3u << 2 * shift) < us) shift++;
	for(k = 1; (k << 2 * shift) < us; k++) ;
	nvmem_byte(shift << 2 | k);
}

#define NVMEM_SPOTS 32
static int nvmem_sum(unsigned long *result)     /* a sample: 64 words every 4 MB of the 128, 8 KB in all */
{
	unsigned long keep = rd32(0x1700), sum = 0;
	unsigned i, k;
	for(i = 0; i < NVMEM_SPOTS; i++) {
		wr32(0x1700, (unsigned long)i << 6);
		if(rd32(0x1700) != (unsigned long)i << 6) return 0;
		for(k = 0; k < 64; k++) sum = ((sum ^ rd32(0x700000 + 4 * k)) * 16777619ul) & 0xfffffffful;
	}
	wr32(0x1700, keep);
	*result = sum;
	return rd32(0x1700) == keep;
}

static int nvmem_is(const struct nvmem_state *s)
{
	unsigned i;
	for(i = 0; i < sizeof(nvmem_same) / sizeof(nvmem_same[0]); i++)
		if((rd32(nvmem_same[i][0]) & nvmem_same[i][1]) != nvmem_same[i][2]) return 0;
	return rd32(0x4008) == s->pll && rd32(0x400c) == s->coef && (rd32(0xc040) & 0xc000ul) == s->mast && rd32(0x1002c4) == s->mr1;
}
#endif
