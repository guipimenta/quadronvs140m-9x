/*****************************************************************************
 * nv50_gpu.c - native G86 3D/2D engine bring-up (M5.x, hardware acceleration)
 *
 * M5.1b-step1 (this file, first flashable step): initialise PGRAPH and upload
 * the per-chip context microcode generated in M5.1a (nv50_grctx_g86.h), then
 * read back enough state to confirm the context controller accepted it. This
 * needs no GPU instance-memory VM (that comes with the channel), so it is the
 * smallest safe step that validates the context microcode on real hardware.
 *
 * Opt-in only (nvprobe grinit). Touches PGRAPH (0x400xxx) + PMC, never the EVO
 * display channel (PDISPLAY 0x610xxx), so the desktop keeps running. A PGRAPH
 * fault parks the graphics engine; recover with a cold boot. Derived from
 * nouveau v2.6.36 nv50_graph.c (see docs/HW3D_PLAN.md).
 *****************************************************************************/
#include "winhack.h"
#include "vmm.h"
#include "vxd.h"
#include "vxd_lib.h"
#include "3d_accel.h"
#include "vxd_nv.h"
#include "nv50_disp.h"
#include "nv50_evo.h"
#include "nv50_gpu.h"
#include "nv50_grctx_g86.h"
#include "nv50_grctx_g86_2636.h"
#include "nv50_grctx_g86_xp.h"
#include "code32.h"

extern nv_hwinfo_t nv_hwinfo;

/* --- registers (BAR0), from nouveau_reg.h / nv50_graph.c ------------------ */
#define PMC_ENABLE              0x00000200UL
#define  PMC_PGRAPH             (1UL << 12)
#define  PMC_PGRAPH_21          (1UL << 21)
#define PGRAPH_INTR             0x00400100UL
#define PGRAPH_INTR_138         0x00400138UL
#define PGRAPH_INTR_EN          0x0040013CUL
#define PGRAPH_DEBUG_3          0x0040008CUL
#define PGRAPH_CTXCTL_UCODE_IDX 0x00400324UL
#define PGRAPH_CTXCTL_UCODE_DAT 0x00400328UL
#define PGRAPH_CTXCTL_CUR       0x0040032CUL
#define  CTXCTL_CUR_LOADED      0x80000000UL
#define PGRAPH_CHANNEL_CTX_PTR  0x00400784UL
#define PGRAPH_STATUS           0x00400700UL
#define NV_UNITS                0x00001540UL
#define PGRAPH_CTXCTL_NEXT      0x00400330UL

/* GPU instance memory + context, physical VRAM byte offsets (NV50 instance
 * addresses are physical, like the EVO display channel - verified: nouveau
 * nouveau_object.c uses im_backing_start). Above the EVO reservations (<=32 MB). */
#define NVGPU_RAMIN   0x03000000UL   /* channel instance block (graph hdr @0x20) */
#define NVGPU_GRCTX   0x03100000UL   /* per-channel graphics context (grctx_size) */
#define NVGPU_VMPD    0x03000200UL   /* page directory @RAMIN+0x200 (only PDE 2   */
                                     /* used, inside the zeroed first 4 KiB)     */
#define NVGPU_RAMHT   0x03001000UL   /* channel RAMHT (4 KiB)  - 3061 layout     */
#define NVGPU_RAMFC   0x03002000UL   /* channel RAMFC (0x100)                    */
#define NVGPU_CACHE   0x03003000UL   /* FIFO cache (4 KiB)                       */
#define NVGPU_VRAMDMA 0x03004000UL   /* physical VRAM ctxdma (pushbuf + M5.1 DST)*/
#define NVGPU_OBJ2D   0x03004100UL   /* 2D engine object instance                */
#define NVGPU_OBJ3D   0x03004200UL   /* M5.4: NV84_3D engine object instance     */
#define NVGPU_VMDMA   0x03006000UL   /* M5.2 VM-target ctxdma (DMA_DST via VM)   */
#define NVGPU_OBJAREA 0x03008000UL   /* M5.3c: instances for Mesa-bound objects  */
#define NVGPU_OBJAREA_END 0x03010000UL /* (32 KiB, channel-relative <1MB)        */
#define NVGPU_VRAMPT  0x03010000UL   /* M5.2 VRAM page table (64 KiB)            */
#define NVGPU_PUSHBUF 0x03200000UL   /* command pushbuffer (data, physical)      */
#define NVGPU_SCRATCH 0x03400000UL   /* 2D fill destination (read back)          */
#define NVGPU_HEAP_BASE 0x03500000UL /* M5.2b VRAM heap (bump allocator) base     */
#define NVGPU_HEAP_END  0x03700000UL /* M5.2b VRAM heap end (2 MiB)               */
#define NVGPU_VM_VRAM_BASE 0x40000000UL  /* VRAM maps into the VM at +1 GiB      */
#define NVGPU_VM_SCRATCH   (NVGPU_VM_VRAM_BASE + NVGPU_SCRATCH)  /* VM addr of scratch */
/* NV50 engine/ctxdma instances are CHANNEL-RELATIVE: offset from the channel
 * RAMIN base (RAMFC 0x98 = ramin>>12), shifted. INST(x) keeps them small. */
#define NVGPU_INST(x) (((x) - NVGPU_RAMIN) >> 4)
/* gpu_2dfill_core flags */
#define NVF_VM     0x1   /* address the fill through the GPU VM (M5.2a)      */
#define NVF_FENCE  0x2   /* 2D-write fence stand-in: GPU writes a sequence (M5.2b) */
#define NVF_3D     0x4   /* M5.4: REAL NV84_3D QUERY_GET fence (the 3D engine runs) */
#define NVGPU_CHID    1UL            /* our channel id (avoid 0/127)             */
#define NV50_2D_CLASS_ 0x0000502dUL
#define NV84_3D_CLASS_ 0x00008297UL

/* PFIFO registers */
#define PFIFO_INTR_0        0x00002100UL
#define PFIFO_INTR_EN_0     0x00002140UL
#define PFIFO_CACHES        0x00002500UL
#define PFIFO_250C          0x0000250cUL
#define PFIFO_CTX_TABLE(c)  (0x00002600UL + (c)*4)
#define PFIFO_CACHE1_PUSH0  0x00003200UL
#define PFIFO_CACHE1_PUSH1  0x00003204UL
#define PFIFO_CACHE1_DMAPUSH 0x00003220UL
#define PFIFO_CACHE1_PULL0  0x00003250UL
#define PFIFO_PLAYLIST_32F4 0x000032f4UL
#define PFIFO_PLAYLIST_32EC 0x000032ecUL
#define PFIFO_USER(c)       (0x00c00000UL + (c)*0x2000UL)
#define PFIFO_USER_PUT(c)   (PFIFO_USER(c) + 0x40UL)
#define PFIFO_USER_GET(c)   (PFIFO_USER(c) + 0x44UL)
#define NVGPU_PLAYLIST 0x03310000UL  /* PFIFO playlist buffer (3092: was 0x03204000 = INSIDE the 1 MiB
                                      * pushbuffer data region, overwritten after 16 KiB of commands) */
#define NVGPU_NOTIFY   0x03320000UL  /* 3092: 4 KiB notifier block for Mesa's NOUVEAU_NOTIFIER_CLASS ctxdma
                                      * (M2MF BUFFER_NOTIFY wrote to VM address 0 before -> PROP/M2MF trap) */

/* append one (header,data...) batch to the pushbuffer; returns new dword index */
static unsigned long gpu_push(unsigned long i, unsigned long method,
                              unsigned long count, const unsigned long *data)
{
	unsigned long k;
	NV_vram_wr32(NVGPU_PUSHBUF + i*4, (count << 18) | (0 << 13) | method); i++;
	for(k = 0; k < count; k++)
	{ NV_vram_wr32(NVGPU_PUSHBUF + i*4, data[k]); i++; }
	return i;
}

/* build a class-0x3d ctxdma (6 dwords) at inst over [base,base+size) in VRAM */
/* M5.2b: a minimal VRAM heap. A bump allocator over NVGPU_HEAP_[BASE..END];
 * enough to hand the winsys buffer objects. (Free-list reuse is a later step.) */
static unsigned long nv_heap_ptr = 0;
void nv_heap_reset(void) { nv_heap_ptr = NVGPU_HEAP_BASE; }
unsigned long nv_heap_alloc(unsigned long size, unsigned long align)
{
	unsigned long a;
	if(nv_heap_ptr < NVGPU_HEAP_BASE) nv_heap_ptr = NVGPU_HEAP_BASE;
	if(align < 16) align = 16;
	a = (nv_heap_ptr + (align - 1)) & ~(align - 1);
	if(a + size > NVGPU_HEAP_END) return 0;          /* out of VRAM heap */
	nv_heap_ptr = a + size;
	return a;                                        /* physical VRAM offset */
}

static void gpu_ctxdma(unsigned long inst, unsigned long base, unsigned long size)
{
	NV_vram_wr32(inst + 0x00, 0x0019003dUL);     /* VRAM, R/W, class 0x3d */
	NV_vram_wr32(inst + 0x04, base + size - 1);
	NV_vram_wr32(inst + 0x08, base);
	NV_vram_wr32(inst + 0x0c, 0);
	NV_vram_wr32(inst + 0x10, 0);
	NV_vram_wr32(inst + 0x14, 0x00010000UL);
}

/* add a RAMHT entry: handle -> object at inst, with engine code (GR=1, SW=0). */
static unsigned long gpu_ramht_slot(unsigned long handle)
{
	unsigned long h = handle, hash = 0, mask = (1UL << 9) - 1UL;  /* 4KiB RAMHT */
	int b;
	for(b = 32; b > 0; b -= 9) { hash ^= (h & mask); h >>= 9; }
	return NVGPU_RAMHT + (hash << 3);
}

static void gpu_ramht(unsigned long handle, unsigned long inst, unsigned long engine)
{
	unsigned long slot = gpu_ramht_slot(handle);
	NV_vram_wr32(slot + 0, handle);
	NV_vram_wr32(slot + 4, (inst >> 4) | (engine << 20));
}


/* tiny local spin */
static unsigned long gpu_wait(unsigned long reg, unsigned long mask,
                              unsigned long want, unsigned long max)
{
	unsigned long g;
	for(g = 0; g < max; g++)
		if((NV_rd32(reg) & mask) == want)
			break;
	return g;
}

/* PGRAPH reset + register init + context-microcode upload.
 * Fills *out with before/after state so nvprobe can report it. */
int NV_gpu_grinit(nv_gpu_grinit_t *out)
{
	unsigned long units, i, pmc;

	memset(out, 0, sizeof(*out));
	out->build = NV_BUILD;

	if(!nv_hwinfo.found || !nv_hwinfo.mmio_ok)
		return 0;
	if((NV_rd32(0) & 0xFFFF0000UL) == 0xDEAD0000UL)   /* BAR0 sanity */
		return 0;

	out->units        = NV_rd32(NV_UNITS);
	out->units_built  = NV50_GRCTX_UNITS;
	out->ctxprog_len  = NV50_CTXPROG_LEN;
	out->grctx_size   = NV50_GRCTX_SIZE;
	out->pre_pmc      = NV_rd32(PMC_ENABLE);
	out->pre_ctxctl   = NV_rd32(PGRAPH_CTXCTL_CUR);
	out->pre_intr     = NV_rd32(PGRAPH_INTR);
	out->pre_status   = NV_rd32(PGRAPH_STATUS);

	/* 1. reset PGRAPH via PMC (nv50_graph_init_reset) */
	pmc = NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, pmc & ~(PMC_PGRAPH | PMC_PGRAPH_21));
	(void)NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, NV_rd32(PMC_ENABLE) | (PMC_PGRAPH | PMC_PGRAPH_21));
	(void)NV_rd32(PMC_ENABLE);
	out->stage = 1;

	/* 2. init_regs__nv (per-unit writes gated by the units mask; G86 chipset<0xa0) */
	units = out->units;
	NV_wr32(0x400804, 0xc0000000UL);
	NV_wr32(0x406800, 0xc0000000UL);
	NV_wr32(0x400c04, 0xc0000000UL);
	NV_wr32(0x401800, 0xc0000000UL);
	NV_wr32(0x405018, 0xc0000000UL);
	NV_wr32(0x402000, 0xc0000000UL);
	for(i = 0; i < 16; i++)
	{
		if(units & (1UL << i))
		{
			NV_wr32(0x408900 + (i << 12), 0xc0000000UL);
			NV_wr32(0x408e08 + (i << 12), 0xc0000000UL);
			NV_wr32(0x408314 + (i << 12), 0xc0000000UL);
		}
	}
	NV_wr32(0x400108, 0xffffffffUL);
	NV_wr32(0x400824, 0x00004000UL);
	NV_wr32(0x400500, 0x00010001UL);
	out->stage = 2;

	/* 3. init_regs */
	NV_wr32(PGRAPH_DEBUG_3, (1UL << 2));   /* HW_CONTEXT_SWITCH_ENABLED */
	NV_wr32(0x402ca8, 0x800UL);
	/* 4. init_intr */
	NV_wr32(PGRAPH_INTR,     0xffffffffUL);
	NV_wr32(PGRAPH_INTR_138, 0xffffffffUL);
	NV_wr32(PGRAPH_INTR_EN,  0xffffffffUL);
	out->stage = 3;

	/* 5. upload the context microcode (nv50_graph_init_ctxctl) */
	NV_wr32(PGRAPH_CTXCTL_UCODE_IDX, 0);
	for(i = 0; i < NV50_CTXPROG_LEN; i++)
		NV_wr32(PGRAPH_CTXCTL_UCODE_DAT, nv50_ctxprog[i]);
	NV_wr32(0x400320, 4);
	NV_wr32(PGRAPH_CTXCTL_CUR, 0);
	NV_wr32(PGRAPH_CHANNEL_CTX_PTR, 0);
	out->stage = 4;

	/* 6. read back the uploaded microcode to confirm the upload path */
	NV_wr32(PGRAPH_CTXCTL_UCODE_IDX, 0);
	for(i = 0; i < 8 && i < NV50_CTXPROG_LEN; i++)
		out->ucode_rb[i] = NV_rd32(PGRAPH_CTXCTL_UCODE_DAT);

	/* 7. final state */
	out->idle_loops = gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 200000UL);
	out->post_pmc     = NV_rd32(PMC_ENABLE);
	out->post_ctxctl  = NV_rd32(PGRAPH_CTXCTL_CUR);
	out->post_intr    = NV_rd32(PGRAPH_INTR);
	out->post_status  = NV_rd32(PGRAPH_STATUS);
	out->stage = 5;
	out->ok = 1;
	dbg_printf("NV_gpu_grinit: units=%lX ucode[0]=%lX rb[0]=%lX ctxctl %lX->%lX intr %lX->%lX status %lX->%lX\n",
		out->units, nv50_ctxprog[0], out->ucode_rb[0], out->pre_ctxctl, out->post_ctxctl,
		out->pre_intr, out->post_intr, out->pre_status, out->post_status);
	return 1;
}

/* 3101: which PGRAPH context generation to load, HKLM\Software\vmdisp9x\vesa\GrCtx,
 * read at every PGRAPH init = every channel creation, so a GL program started after
 * editing the registry gets the new one without a reboot:
 *   0 = nouveau v2.6.36 generation (builds 3091-3099; the default up to 3110)
 *   1 = the same layout/ctxprog with current nouveau's three differing G86 values
 *   2 = current nouveau generation + the zcull/ctxctl zeroing (build 3100) - DEFAULT
 *       since 3111: 3110 is confirmed, and this is what nouveau runs today (the
 *       2.6.36 generation leaves tesla UNK1968 = 3 where nouveau now writes 0; 3100's
 *       "garbage" was the shared channel, fixed in 3104). grctx0.reg = the old one.
 * 3102 (M5.5 step 11), from NVIDIA's own XP miniport for this chip (nv4_mini.sys, see
 * analysis/xp_grctx/): its golden context agrees with nouveau's 3D-state defaults almost
 * entirely, but three PGRAPH unit registers differ - 0x401c00 (TRAST, the triangle
 * rasterizer: XP 0x042500df, nouveau 0x044d00df for the G86), 0x405000 (CCACHE: XP
 * 0x000e0080, nouveau 0x00000080) and 0x400844 (XP 0, nouveau 2) - the rasterizer one is
 * the candidate for the 1024x768-only corner holes (uncovered pixels of huge triangles):
 *   3 = the XP way: XP's context microcode, XP's golden context values, XP's MMIO list
 *       written to the registers at init, XP's unit init (TPC 0x408000=0x30, clock gating)
 *   4 = variant 0 (the proven 3099 context) with only the three XP register values */
static unsigned long g_grctx_variant = 2;
static const char GRCTX_conf_path[] = "Software\\vmdisp9x\\vesa";

/* variant 4: the three XP values on the 2.6.36 layout (MMIO part: 0x400828 at dword 1,
 * then 0x400808.. from dword 0x40 in ctxprog order; 0x401c00 = dword 171, 0x405000 = 189,
 * 0x400844 = 75 - checked against the 2636 ctxvals holding 0x044d00df / 0x80 / 2 there) */
static const unsigned long nv50_ctxvals_2636_xp[3][2] = {
	{171UL, 0x042500dfUL}, {189UL, 0x000e0080UL}, {75UL, 0x00000000UL},
};

static void grctx_read_variant(void)
{
	DWORD v = 0;
	g_grctx_variant = (RegReadConf(HKEY_LOCAL_MACHINE, (const char*)GRCTX_conf_path, "GrCtx", &v) && v <= 4) ? v : 2;
	dbg_printf("grctx variant %lu (%s)\n", g_grctx_variant,
		g_grctx_variant == 0 ? "nouveau 2.6.36 = 3099" :
		g_grctx_variant == 1 ? "2.6.36 layout + current nouveau values" :
		g_grctx_variant == 2 ? "current nouveau + zcull init = 3100 (default since 3111)" :
		g_grctx_variant == 3 ? "NVIDIA XP miniport context (ctxprog + golden values + MMIO init)" :
		"2.6.36 + XP's TRAST/CCACHE/0x400844 values");
}

/* zero a channel's grctx and write the selected generation's initial values */
static void grctx_fill(unsigned long grctx)
{
	unsigned long i;
	NV_vram_fill(grctx, NV50_GRCTX_DWORDS, 0);
	if(g_grctx_variant == 2)
	{
		for(i = 0; i < NV50_CTXVALS_CNT; i++)
			NV_vram_wr32(grctx + nv50_ctxvals[i][0] * 4, nv50_ctxvals[i][1]);
	}
	else if(g_grctx_variant == 3)
	{
		/* XP context create (nv4_mini 0x2a1780): zero 0x5bca0 bytes, write the 723 pairs;
		 * dword 0 (= ramin>>12, written by the caller) feeds the ctxprog's 0x406ff0 slot */
		for(i = 0; i < NV50_XP_CTXVALS_CNT; i++)
			NV_vram_wr32(grctx + nv50_ctxvals_xp[i][0] * 4, nv50_ctxvals_xp[i][1]);
	}
	else
	{
		for(i = 0; i < NV50_CTXVALS_2636_CNT; i++)
			NV_vram_wr32(grctx + nv50_ctxvals_2636[i][0] * 4, nv50_ctxvals_2636[i][1]);
		if(g_grctx_variant == 1)
			for(i = 0; i < NV50_CTXVALS_2636_FIX_CNT; i++)
				NV_vram_wr32(grctx + nv50_ctxvals_2636_fix[i][0] * 4, nv50_ctxvals_2636_fix[i][1]);
		if(g_grctx_variant == 4)
			for(i = 0; i < 3; i++)
				NV_vram_wr32(grctx + nv50_ctxvals_2636_xp[i][0] * 4, nv50_ctxvals_2636_xp[i][1]);
	}
}

/* 3102, variant 3: XP's per-chip PGRAPH unit init (nv4_mini.sys 0x2506c0, G86 method 0x2f)
 * beyond what nouveau does: the TPC register 0x408000 = 0x30 and the unit clock-gating
 * registers (envytools G80_CG: VFETCH, VATTR, VCLIP, STRMOUT, TRAST, RATTR, APLANE, ZCULL,
 * ENG2D, CCACHE, the two ROP partitions' CROP/ZROP, TPC MPC/GEOM/TEX/RAST/PROP). */
static const unsigned long nv50_unitinit_xp[][2] = {
	{0x408000UL, 0x00000030UL},
	{0x400c00UL, 0x00f0c242UL}, {0x401000UL, 0x00f0c242UL}, {0x401530UL, 0x00f0c242UL},
	{0x401818UL, 0x00f0c242UL}, {0x401c04UL, 0x00f0c242UL}, {0x402404UL, 0x00f0c242UL},
	{0x402804UL, 0x00f0c242UL}, {0x402cbcUL, 0x00f0c242UL}, {0x403000UL, 0x00f0c2c2UL},
	{0x405028UL, 0x00f0c242UL}, {0x40700cUL, 0x00f00042UL}, {0x40710cUL, 0x00f00042UL},
	{0x407090UL, 0x00f00042UL}, {0x407190UL, 0x00f00042UL}, {0x408310UL, 0x00f800c8UL},
	{0x408414UL, 0x00f0c545UL}, {0x408824UL, 0x00f0c242UL}, {0x40882cUL, 0x00f0c242UL},
	{0x408830UL, 0x00f0c242UL}, {0x408834UL, 0x00f0c242UL}, {0x408838UL, 0x00f0c242UL},
	{0x40883cUL, 0x00f0c242UL}, {0x408840UL, 0x00f0c242UL}, {0x408844UL, 0x00f0c242UL},
	{0x408848UL, 0x00f0c242UL}, {0x408c04UL, 0x00f0c242UL}, {0x408e28UL, 0x00f0c242UL},
};
#define NV50_UNITINIT_XP_CNT (sizeof(nv50_unitinit_xp) / sizeof(nv50_unitinit_xp[0]))

/* Shared: PGRAPH reset + register init + context-microcode upload.
 * Returns 1 on success. Leaves PGRAPH powered and idle. */
static int gpu_pgraph_init(void)
{
	unsigned long units, i, pmc;
	if(!nv_hwinfo.found || !nv_hwinfo.mmio_ok)
		return 0;
	grctx_read_variant();
	if((NV_rd32(0) & 0xFFFF0000UL) == 0xDEAD0000UL)
		return 0;
	pmc = NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, pmc & ~(PMC_PGRAPH | PMC_PGRAPH_21));
	(void)NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, NV_rd32(PMC_ENABLE) | (PMC_PGRAPH | PMC_PGRAPH_21));
	(void)NV_rd32(PMC_ENABLE);
	units = NV_rd32(NV_UNITS);
	NV_wr32(0x400804, 0xc0000000UL); NV_wr32(0x406800, 0xc0000000UL);
	NV_wr32(0x400c04, 0xc0000000UL); NV_wr32(0x401800, 0xc0000000UL);
	NV_wr32(0x405018, 0xc0000000UL); NV_wr32(0x402000, 0xc0000000UL);
	for(i = 0; i < 16; i++)
		if(units & (1UL << i))
		{
			NV_wr32(0x408900 + (i << 12), 0xc0000000UL);
			NV_wr32(0x408e08 + (i << 12), 0xc0000000UL);
			NV_wr32(0x408314 + (i << 12), 0xc0000000UL);
		}
	NV_wr32(0x400108, 0xffffffffUL);
	NV_wr32(0x400824, 0x00004000UL);
	NV_wr32(0x400500, 0x00010001UL);
	NV_wr32(PGRAPH_DEBUG_3, (1UL << 2));
	NV_wr32(0x402ca8, 0x800UL);
	NV_wr32(PGRAPH_INTR,     0xffffffffUL);
	NV_wr32(PGRAPH_INTR_138, 0xffffffffUL);
	NV_wr32(PGRAPH_INTR_EN,  0xffffffffUL);
	NV_wr32(PGRAPH_CTXCTL_UCODE_IDX, 0);
	if(g_grctx_variant == 2)
	{
		for(i = 0; i < NV50_CTXPROG_LEN; i++)
			NV_wr32(PGRAPH_CTXCTL_UCODE_DAT, nv50_ctxprog[i]);
		/* 3100: what current nouveau's nv50_gr_init does after the microcode upload
		 * and v2.6.36 did not: clear the ctxctl scratch registers (0x400824 keeps the
		 * 0x4000 our manual context load was proven with) and zero the eight zcull
		 * region descriptors. 3101: variant 2 only. */
		NV_wr32(0x400828, 0); NV_wr32(0x40082c, 0); NV_wr32(0x400830, 0);
		NV_wr32(0x40032c, 0); NV_wr32(0x400330, 0);
		for(i = 0; i < 8; i++)
		{
			NV_wr32(0x402c20 + i * 0x10, 0); NV_wr32(0x402c24 + i * 0x10, 0);
			NV_wr32(0x402c28 + i * 0x10, 0); NV_wr32(0x402c2c + i * 0x10, 0);
		}
	}
	else if(g_grctx_variant == 3)
	{
		/* 3102: the XP miniport's G86 sequence (nv4_mini.sys methods 0x2f, 0x06, 0x1f).
		 * Its context microcode, then the ctxctl flag registers cleared (0x400824 keeps
		 * our 0x4000 XFER_ENABLE: XP switches contexts through PFIFO, we load by hand
		 * with 0x40|RUN exactly as nouveau 2.6.33 did with these very blob ctxprogs),
		 * the zcull regions zeroed, the extra unit init, then every register of XP's
		 * MMIO list written with its init value (XP's engine init does this before the
		 * first channel; its ctxprog only context-switches the TPC registers when
		 * 0x400830 bit 0 is set, so this is the only way they get their values), and
		 * 0x400828 bit 0 set as XP's engine init ends. The 230 ICMD 3D-method writes
		 * XP's engine init also does are not replayed: the golden context carries the
		 * resulting 3D state. */
		for(i = 0; i < NV50_XP_CTXPROG_LEN; i++)
			NV_wr32(PGRAPH_CTXCTL_UCODE_DAT, nv50_ctxprog_xp[i]);
		NV_wr32(0x400824, 0x00004000UL); NV_wr32(0x40082c, 0); NV_wr32(0x400830, 0);
		for(i = 0; i < 8; i++)
		{
			NV_wr32(0x402c20 + i * 0x10, 0); NV_wr32(0x402c24 + i * 0x10, 0);
			NV_wr32(0x402c28 + i * 0x10, 0); NV_wr32(0x402c2c + i * 0x10, 0);
		}
		for(i = 0; i < NV50_UNITINIT_XP_CNT; i++)
			NV_wr32(nv50_unitinit_xp[i][0], nv50_unitinit_xp[i][1]);
		NV_wr32(0x405020, 1);
		for(i = 0; i < NV50_XP_MMIO_CNT; i++)
			NV_wr32(nv50_mmio_xp[i][0], nv50_mmio_xp[i][1]);
		NV_wr32(0x400828, NV_rd32(0x400828) | 1UL);
		dbg_printf("grctx xp: 0x400800=%lX (XP accepts 5049E8AC/7EE17CC6) 0x401c00=%lX 0x405000=%lX 0x400824=%lX\n",
			NV_rd32(0x400800), NV_rd32(0x401c00), NV_rd32(0x405000), NV_rd32(0x400824));
	}
	else
	{
		for(i = 0; i < NV50_CTXPROG_2636_LEN; i++)
			NV_wr32(PGRAPH_CTXCTL_UCODE_DAT, nv50_ctxprog_2636[i]);
	}
	NV_wr32(0x400320, 4);
	NV_wr32(PGRAPH_CTXCTL_CUR, 0);
	NV_wr32(PGRAPH_CHANNEL_CTX_PTR, 0);
	return 1;
}

/* M5.1b-step2a: build a channel instance + per-channel grctx in VRAM, then ask
 * PGRAPH to load that context (nv50_graph_do_load_context). CTXCTL_CUR going to
 * (ramin>>12)|LOADED proves the grctx layout + physical instance addressing +
 * the context microcode all work - the pivotal GPU validation before 2D. */
int NV_gpu_ctxtest(nv_gpu_ctxtest_t *out)
{
	unsigned long ramin = NVGPU_RAMIN;
	unsigned long grctx = NVGPU_GRCTX;
	unsigned long inst12, i, fifo;

	memset(out, 0, sizeof(*out));
	out->build      = NV_BUILD;
	out->ramin      = ramin;
	out->grctx      = grctx;
	out->grctx_size = NV50_GRCTX_SIZE;
	out->ctxvals    = NV50_CTXVALS_CNT;

	if(!gpu_pgraph_init())
		return 0;
	out->stage = 1;

	/* 1. channel RAMIN: zero, then the graph context header at byte 0x20 */
	NV_vram_fill(ramin, 0x1000 / 4, 0);
	NV_vram_wr32(ramin + 0x20 + 0x00, 0x00190002UL);
	NV_vram_wr32(ramin + 0x20 + 0x04, grctx + NV50_GRCTX_SIZE - 1);
	NV_vram_wr32(ramin + 0x20 + 0x08, grctx);
	NV_vram_wr32(ramin + 0x20 + 0x0c, 0);
	NV_vram_wr32(ramin + 0x20 + 0x10, 0);
	NV_vram_wr32(ramin + 0x20 + 0x14, 0x00010000UL);
	out->stage = 2;

	/* 2. per-channel grctx: zero the whole thing, apply the baked values,
	 *    then the channel back-pointer at grctx[0]. */
	grctx_fill(grctx);                               /* 3101: the selected generation */
	inst12 = ramin >> 12;
	NV_vram_wr32(grctx + 0, inst12);
	out->inst12 = inst12;
	out->stage = 3;

	out->pre_ctxctl = NV_rd32(PGRAPH_CTXCTL_CUR);
	out->pre_intr   = NV_rd32(PGRAPH_INTR);

	/* 3. load the context (nv50_graph_do_load_context) */
	fifo = NV_rd32(0x400500);
	NV_wr32(0x400500, fifo & ~1UL);
	NV_wr32(0x400784, inst12);
	NV_wr32(0x400824, NV_rd32(0x400824) | 0x40UL);
	NV_wr32(0x400320, NV_rd32(0x400320) | 0x11UL);
	NV_wr32(0x400040, 0xffffffffUL);
	(void)NV_rd32(0x400040);
	NV_wr32(0x400040, 0);
	NV_wr32(0x400304, NV_rd32(0x400304) | 1UL);
	out->idle_loops = gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 2000000UL);
	NV_wr32(PGRAPH_CTXCTL_CUR, inst12 | (1UL << 31));
	NV_wr32(0x400500, fifo);
	out->stage = 4;

	out->post_ctxctl = NV_rd32(PGRAPH_CTXCTL_CUR);
	out->post_next   = NV_rd32(PGRAPH_CTXCTL_NEXT);
	out->post_intr   = NV_rd32(PGRAPH_INTR);
	out->post_status = NV_rd32(PGRAPH_STATUS);
	out->loaded      = ((out->post_ctxctl & 0x80000000UL) &&
	                    ((out->post_ctxctl & 0x00ffffffUL) == inst12)) ? 1 : 0;
	out->stage = 5;
	out->ok    = 1;
	dbg_printf("NV_gpu_ctxtest: inst12=%lX ctxctl %lX->%lX intr %lX->%lX idle=%lu loaded=%lu\n",
		inst12, out->pre_ctxctl, out->post_ctxctl, out->pre_intr, out->post_intr,
		out->idle_loops, out->loaded);
	return 1;
}

/* M5.1b-step2b: full path - PGRAPH + a PFIFO channel + the 2D engine fill a
 * rectangle in VRAM scratch, read back. The first GPU-executed drawing. */
static int gpu_2dfill_core(nv_gpu_2dfill_t *out, int flags)
{
	const int do_fence = (flags & NVF_FENCE)  ? 1 : 0;
	const int do_3d    = (flags & NVF_3D)     ? 1 : 0;
	/* both fence paths write through the channel VM, so a fence implies use_vm */
	const int use_vm   = (flags & (NVF_VM | NVF_FENCE | NVF_3D)) ? 1 : 0;
	/* both the 2D-write stand-in and the real 3D QUERY need a VM-mapped fence BO */
	const int want_fence_bo = do_fence || do_3d;
	unsigned long fence_addr = 0, fence_vm = 0;
	const unsigned long fence_seq = do_3d ? 0x3d000001UL : 0xcafe0001UL;
	const unsigned long chid   = NVGPU_CHID;
	const unsigned long ramin  = NVGPU_RAMIN;
	const unsigned long grctx  = NVGPU_GRCTX;
	const unsigned long color  = 0x11223344UL;
	const unsigned long pitch  = 1024UL;              /* bytes (256 px * 4)    */
	const unsigned long w = 256UL, h = 256UL;
	unsigned long inst12, i, pushbytes, d[4], pmc, fifo;
	unsigned long dv[16];   /* M5.4: multi-dword method runs (DMA_ZETA/COLOR/RT) */
	unsigned long ecolor, epitch, ew, eh, edst;

	memset(out, 0, sizeof(*out));
	out->build   = NV_BUILD;
	out->scratch = NVGPU_SCRATCH;
	out->color   = color;

	if(!gpu_pgraph_init())
		return 0;
	out->stage = 1;

	/* channel RAMIN: chid, ramfc pointer, graph context header @0x20 */
	NV_vram_fill(ramin, 0x1000 / 4, 0);
	NV_vram_wr32(ramin + 0x00, chid);
	NV_vram_wr32(ramin + 0x04, NVGPU_RAMFC >> 8);
	NV_vram_wr32(ramin + 0x20 + 0x00, 0x00190002UL);
	NV_vram_wr32(ramin + 0x20 + 0x04, grctx + NV50_GRCTX_SIZE - 1);
	NV_vram_wr32(ramin + 0x20 + 0x08, grctx);
	NV_vram_wr32(ramin + 0x20 + 0x14, 0x00010000UL);

	/* per-channel grctx */
	grctx_fill(grctx);                               /* 3101: the selected generation */
	inst12 = ramin >> 12;
	NV_vram_wr32(grctx + 0, inst12);
	out->stage = 2;

	/* instance objects: a ctxdma over all VRAM (pushbuf fetch + DMA_DST),
	 * the FIFO cache, and the 2D engine object. */
	gpu_ctxdma(NVGPU_VRAMDMA, 0, 0x08000000UL);       /* 128 MiB VRAM (phys)   */
	if(use_vm)
	{
		unsigned long pg;
		/* VM-target ctxdma spanning the whole VM address space */
		NV_vram_wr32(NVGPU_VMDMA + 0x00, 0x7fc00000UL | 0x3dUL);
		NV_vram_wr32(NVGPU_VMDMA + 0x04, 0xffffffffUL);   /* limit low  */
		NV_vram_wr32(NVGPU_VMDMA + 0x08, 0);              /* base  low  */
		NV_vram_wr32(NVGPU_VMDMA + 0x0c, 0);
		NV_vram_wr32(NVGPU_VMDMA + 0x10, 0);
		NV_vram_wr32(NVGPU_VMDMA + 0x14, 0x00080000UL);   /* flags5 (VM) */
		/* VRAM page table: zero it, then map the 4 scratch pages 1:1 into
		 * the VM at (1 GiB + physical). PTE_lo = phys|present, PTE_hi = 0. */
		NV_vram_fill(NVGPU_VRAMPT, 0x10000 / 4, 0);
		for(pg = 0; pg < 4; pg++)
		{
			unsigned long phys = NVGPU_SCRATCH + pg * 0x10000UL;
			unsigned long idx  = ((NVGPU_VM_SCRATCH + pg * 0x10000UL - NVGPU_VM_VRAM_BASE) >> 16) << 1;
			NV_vram_wr32(NVGPU_VRAMPT + idx * 4 + 0, phys | 1UL);
			NV_vram_wr32(NVGPU_VRAMPT + idx * 4 + 4, 0);
		}
		/* channel page directory at RAMIN+0x200. Only PDE 2 (byte 0x10,
		 * VM 1 GiB) is needed; it maps to our VRAM page table. The rest of
		 * the PD lives in the already-zeroed first 4 KiB (invalid PDEs).
		 * 3108: PDE bits 5-6 tell the MMU how big the page table is (nouveau
		 * nv50_vm_map_pgt: 0x60 = up to 32 MiB of 64 KiB pages, 0x40 = 64 MiB,
		 * 0x20 = 128 MiB, 0 = the full 512 MiB of the PDE). Ours is the full
		 * 64 KiB table (8192 entries), so the flag is 0 - 0x60 (used since
		 * M5.2, when only 4 pages were mapped) told the MMU the table ends at
		 * 32 MiB, exactly where the shim's low heap region begins. */
		NV_vram_wr32(NVGPU_VMPD + 0x10, NVGPU_VRAMPT | 0x01UL);
		NV_vram_wr32(NVGPU_VMPD + 0x14, 0);
	}
	if(want_fence_bo)
	{
		/* allocate a fence BO from the VRAM heap, map its page into the VM
		 * (so the 3D engine can reach it), and pre-fill it with 0. The 3D
		 * QUERY_GET will write fence_seq there through the channel VM. */
		unsigned long fidx;
		nv_heap_reset();
		fence_addr = nv_heap_alloc(0x1000, 0x1000);       /* physical VRAM     */
		fence_vm   = NVGPU_VM_VRAM_BASE + fence_addr;      /* its VM address    */
		out->heap_addr = fence_addr;
		fidx = ((fence_vm - NVGPU_VM_VRAM_BASE) >> 16) << 1;
		NV_vram_wr32(NVGPU_VRAMPT + fidx * 4 + 0, fence_addr | 1UL);
		NV_vram_wr32(NVGPU_VRAMPT + fidx * 4 + 4, 0);
		NV_vram_wr32(fence_addr, 0);
	}
	NV_vram_fill(NVGPU_CACHE, 0x1000 / 4, 0);
	NV_vram_wr32(NVGPU_OBJ2D + 0,  NV50_2D_CLASS_);   /* 0x502d                */
	NV_vram_wr32(NVGPU_OBJ2D + 20, 0x00010000UL);     /* dword 5               */
	if(do_3d)
	{
		/* M5.4: the NV84_3D engine object. Same instance layout as 2D:
		 * dword0 = class, dword5 = 0x00010000 (engine = PGRAPH). */
		NV_vram_wr32(NVGPU_OBJ3D + 0,  NV84_3D_CLASS_);  /* 0x8297             */
		NV_vram_wr32(NVGPU_OBJ3D + 20, 0x00010000UL);
	}

	/* RAMHT: 2D object (graphics engine 1), VRAM ctxdma (SW engine 0) */
	NV_vram_fill(NVGPU_RAMHT, 0x1000 / 4, 0);
	gpu_ramht(0xbeef502dUL, NVGPU_OBJ2D   - NVGPU_RAMIN, 1);
	gpu_ramht(0xbeef0002UL, NVGPU_VRAMDMA - NVGPU_RAMIN, 0);
	if(use_vm)
		gpu_ramht(0xbeef0003UL, NVGPU_VMDMA - NVGPU_RAMIN, 0);
	if(do_3d)
		gpu_ramht(0xbeef8297UL, NVGPU_OBJ3D - NVGPU_RAMIN, 1);  /* 3D engine */

	/* RAMFC (G84/G86 layout) */
	NV_vram_fill(NVGPU_RAMFC, 0x100 / 4, 0);
	NV_vram_wr32(NVGPU_RAMFC + 0x48, (NVGPU_VRAMDMA - NVGPU_RAMIN) >> 4);
	NV_vram_wr32(NVGPU_RAMFC + 0x80, (0UL << 27) | (4UL << 24) | ((NVGPU_RAMHT - NVGPU_RAMIN) >> 4));
	NV_vram_wr32(NVGPU_RAMFC + 0x44, 0x2101ffffUL);
	NV_vram_wr32(NVGPU_RAMFC + 0x60, 0x7fffffffUL);
	NV_vram_wr32(NVGPU_RAMFC + 0x40, 0);
	NV_vram_wr32(NVGPU_RAMFC + 0x08, NVGPU_PUSHBUF);   /* DMA_PUT init (->0x3240) */
	NV_vram_wr32(NVGPU_RAMFC + 0x10, NVGPU_PUSHBUF);   /* DMA_GET init (->0x3244) */
	NV_vram_wr32(NVGPU_RAMFC + 0x7c, 0x30000001UL);
	NV_vram_wr32(NVGPU_RAMFC + 0x78, 0);
	NV_vram_wr32(NVGPU_RAMFC + 0x3c, 0x403f6078UL);
	NV_vram_wr32(NVGPU_RAMFC + 0x50, NVGPU_PUSHBUF);  /* pushbuf_base          */
	NV_vram_wr32(NVGPU_RAMFC + 0x54, 0);              /* no indirect buffer    */
	NV_vram_wr32(NVGPU_RAMFC + 0x88, NVGPU_CACHE >> 10);
	NV_vram_wr32(NVGPU_RAMFC + 0x98, ramin >> 12);
	out->stage = 3;

	/* PFIFO init: reset (PMC bit8), interrupts, clear the context table */
	pmc = NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, pmc & ~(1UL << 8));
	(void)NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, NV_rd32(PMC_ENABLE) | (1UL << 8));
	NV_wr32(PFIFO_INTR_0,    0xffffffffUL);
	NV_wr32(PFIFO_INTR_EN_0, 0xffffffffUL);
	for(i = 0; i < 128; i++)
		NV_wr32(PFIFO_CTX_TABLE(i), 0);
	NV_wr32(PFIFO_250C, 0x6f3cfc34UL);
	NV_wr32(PFIFO_CACHES, 0);
	NV_wr32(0x3250, 0); NV_wr32(0x3220, 0); NV_wr32(0x3204, 0);
	NV_wr32(0x3210, 0); NV_wr32(0x3270, 0);
	out->stage = 4;

	/* load our graph context so PGRAPH holds it */
	fifo = NV_rd32(0x400500);
	NV_wr32(0x400500, fifo & ~1UL);
	NV_wr32(0x400784, inst12);
	NV_wr32(0x400824, NV_rd32(0x400824) | 0x40UL);
	NV_wr32(0x400320, NV_rd32(0x400320) | 0x11UL);
	NV_wr32(0x400040, 0xffffffffUL); (void)NV_rd32(0x400040); NV_wr32(0x400040, 0);
	NV_wr32(0x400304, NV_rd32(0x400304) | 1UL);
	(void)gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 2000000UL);
	NV_wr32(PGRAPH_CTXCTL_CUR, inst12 | (1UL << 31));
	NV_wr32(0x400500, fifo);
	out->ctxctl = NV_rd32(PGRAPH_CTXCTL_CUR);

	/* enable the FIFO puller (nv04_fifo_enable), then our channel, then the
	 * runlist - which ends with CACHES=0x101 (nv50_fifo_playlist_update). The
	 * nv50 scheduler loads the channel; no manual CACHE1 poking. */
	NV_wr32(PFIFO_CACHE1_PUSH0, 1);
	NV_wr32(PFIFO_CACHE1_PULL0, 1);
	NV_wr32(PFIFO_CTX_TABLE(chid), (NVGPU_RAMFC >> 8) | (1UL << 31));
	NV_vram_wr32(NVGPU_PLAYLIST + 0, chid);
	NV_wr32(PFIFO_PLAYLIST_32F4, NVGPU_PLAYLIST >> 12);
	NV_wr32(PFIFO_PLAYLIST_32EC, 1);
	NV_wr32(PFIFO_CACHES, 0x101);
	out->stage = 5;

	/* The "fence" is a 2D write of a sequence value to the heap BO through the
	 * VM. 2D and 3D share the unified PGRAPH and the FIFO is in-order, so a 2D
	 * write ordered after a batch signals that batch's completion - a valid
	 * fence. (nouveau's native 3D QUERY fence needs full 3D-engine setup, which
	 * TRAPs until M5.4; this 2D fence works on the path we have proven.) */
	ecolor = do_fence ? fence_seq : color;
	epitch = do_fence ? 64UL      : pitch;        /* fits the 64 KiB fence page */
	ew     = do_fence ? 4UL       : w;
	eh     = do_fence ? 1UL       : h;
	edst   = do_fence ? fence_vm  : (use_vm ? NVGPU_VM_SCRATCH : NVGPU_SCRATCH);

	i = 0;
	if(do_3d)
	{
		/* M5.4: bind the REAL NV84_3D engine, do the BO-FREE PREFIX of
		 * nv50_screen_init_hwctx (DMA_NOTIFY/ZETA/COLOR + the ROP/raster enables,
		 * all pointing DMA at the VM ctxdma 0xbeef0003), THEN emit the QUERY_GET
		 * write-fence. A bare QUERY (build 3077) TRAPped (PGRAPH_INTR 0x00200000)
		 * because the CROP unit the fence waits on had no valid DMA_COLOR/ZETA or
		 * RT state. This prefix is exactly what nouveau runs before its first
		 * fence; everything here uses only the VRAM ctxdma + constants (no BOs -
		 * the BO-backed VP/FP/TLS/CB setup comes later with real allocations).
		 *   QUERY_GET value = WRITE_UNK0 | UNK4(0x10) | UNIT_CROP(0xf000) |
		 *                     TYPE_QUERY(0) | QUERY_SELECT_ZERO(0) | SHORT(0x10000000)
		 *                   = 0x1000f010  (the nouveau "short" write-fence). */
		for(i = 0; i < 16; i++) dv[i] = 0xbeef0003UL;   /* VM ctxdma handle run  */
		i = 0;
		d[0] = 0xbeef8297UL;             i = gpu_push(i, 0x0000, 1, d);  /* SET_OBJECT 3D      */
		d[0] = 1;                        i = gpu_push(i, 0x1558, 1, d);  /* COND_MODE ALWAYS   */
		d[0] = 0xbeef0003UL;             i = gpu_push(i, 0x0180, 1, d);  /* DMA_NOTIFY         */
		                                 i = gpu_push(i, 0x0184, 11, dv);/* DMA_ZETA (11)      */
		                                 i = gpu_push(i, 0x01c0, 8,  dv);/* DMA_COLOR(0) (8)   */
		d[0] = 2;                        i = gpu_push(i, 0x19a0, 1, d);  /* REG_MODE STRIPED   */
		d[0] = 0xf;                      i = gpu_push(i, 0x1400, 1, d);  /* UNK1400_LANES      */
		d[0] = 0x18;                     i = gpu_push(i, 0x0de4, 1, d);  /* WATCHDOG_TIMER     */
		d[0] = 0;                        i = gpu_push(i, 0x19cc, 1, d);  /* ZETA_COMP_ENABLE   */
		dv[0]=dv[1]=dv[2]=dv[3]=dv[4]=dv[5]=dv[6]=dv[7]=0;
		                                 i = gpu_push(i, 0x19e0, 8,  dv);/* RT_COMP_ENABLE (8) */
		d[0] = 1;                        i = gpu_push(i, 0x121c, 1, d);  /* RT_CONTROL = 1     */
		d[0] = 0;                        i = gpu_push(i, 0x15b4, 1, d);  /* CSAA_ENABLE        */
		d[0] = 0;                        i = gpu_push(i, 0x1534, 1, d);  /* MULTISAMPLE_ENABLE */
		d[0] = 0;                        i = gpu_push(i, 0x15d0, 1, d);  /* MULTISAMPLE_MODE MS1 */
		d[0] = 0;                        i = gpu_push(i, 0x153c, 1, d);  /* MULTISAMPLE_CTRL   */
		d[0] = 1;                        i = gpu_push(i, 0x0de8, 1, d);  /* PRIM_RESTART_W_DA  */
		d[0] = 1;                        i = gpu_push(i, 0x133c, 1, d);  /* BLEND_SEPARATE_ALPHA */
		d[0] = 0;                        i = gpu_push(i, 0x13ac, 1, d);  /* SCREEN_Y_CONTROL   */
		d[0] = 0; d[1] = 0;              i = gpu_push(i, 0x0df8, 2, d);  /* WINDOW_OFFSET_X/Y  */
		d[0] = 0x3f;                     i = gpu_push(i, 0x1590, 1, d);  /* ZCULL_REGION       */
		d[0] = 0;                                 /* QUERY_ADDRESS_HIGH (<4GiB)   */
		d[1] = (unsigned long)fence_vm;           /* QUERY_ADDRESS_LOW            */
		d[2] = fence_seq;                         /* QUERY_SEQUENCE               */
		d[3] = 0x1000f010UL;                      /* QUERY_GET (short write-fence)*/
		                                 i = gpu_push(i, 0x1b00, 4, d);  /* QUERY_* (4 dwords) */
	}
	else
	{
	/* method stream: bind 2D, set destination surface, fill the rectangle */
	d[0] = 0xbeef502dUL;             i = gpu_push(i, 0x0000, 1, d);  /* SET_OBJECT */
	d[0] = use_vm ? 0xbeef0003UL : 0xbeef0002UL; i = gpu_push(i, 0x0184, 1, d); /* DMA_DST */
	d[0] = 0xcfUL;                   i = gpu_push(i, 0x0200, 1, d);  /* DST_FORMAT */
	d[0] = 1;                        i = gpu_push(i, 0x0204, 1, d);  /* DST_LINEAR */
	d[0] = epitch;                   i = gpu_push(i, 0x0214, 1, d);  /* DST_PITCH  */
	d[0] = ew;                       i = gpu_push(i, 0x0218, 1, d);  /* DST_WIDTH  */
	d[0] = eh;                       i = gpu_push(i, 0x021c, 1, d);  /* DST_HEIGHT */
	d[0] = 0; d[1] = edst;           i = gpu_push(i, 0x0220, 2, d);  /* DST_ADDR hi,lo */
	d[0] = 0;                        i = gpu_push(i, 0x0290, 1, d);  /* CLIP_ENABLE=0 */
	d[0] = 3;                        i = gpu_push(i, 0x02ac, 1, d);  /* OPERATION SRCCOPY */
	d[0] = 4;                        i = gpu_push(i, 0x0580, 1, d);  /* DRAW_SHAPE RECT */
	d[0] = 0xcfUL;                   i = gpu_push(i, 0x0584, 1, d);  /* DRAW_COLOR_FORMAT */
	d[0] = ecolor;                   i = gpu_push(i, 0x0588, 1, d);  /* DRAW_COLOR */
	d[0] = 0; d[1] = 0; d[2] = ew; d[3] = eh;
	                                 i = gpu_push(i, 0x0600, 4, d);  /* POINT32 (0,0)-(w,h) */
	}
	pushbytes = i * 4;
	out->put_bytes = pushbytes;

	/* clear scratch to a different value so a successful fill is visible */
	if(!want_fence_bo)
	{
		NV_vram_fill(NVGPU_SCRATCH, (w * h), 0x99999999UL);
		out->pre_px[0] = NV_vram_rd32(NVGPU_SCRATCH + 0);
	}

	/* kick: GET starts at pushbuf_base, advance PUT past the stream */
	NV_wr32(PFIFO_INTR_0, 0xffffffffUL);
	NV_wr32(PFIFO_USER_PUT(chid), NVGPU_PUSHBUF + pushbytes);
	out->idle_loops = 0;
	for(i = 0; i < 2000000UL; i++)
	{
		out->idle_loops++;
		if(NV_rd32(PFIFO_USER_GET(chid)) == (NVGPU_PUSHBUF + pushbytes))
			break;
		if(NV_rd32(PFIFO_INTR_0) || NV_rd32(PGRAPH_INTR))
			break;
	}
	/* the pusher drained the commands; now wait for the 2D engine itself to
	 * finish rendering before reading the result (it is asynchronous). */
	out->gr_idle = gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 4000000UL);
	out->stage = 6;

	out->get        = NV_rd32(PFIFO_USER_GET(chid));
	out->put        = NV_rd32(PFIFO_USER_PUT(chid));
	out->c1_get     = NV_rd32(0x3244);      /* live CACHE1 DMA GET  */
	out->c1_put     = NV_rd32(0x3240);      /* live CACHE1 DMA PUT  */
	out->c1_push1   = NV_rd32(0x3204);      /* current channel id   */
	out->c1_dmast   = NV_rd32(0x3228);      /* CACHE1 DMA STATE     */
	out->caches     = NV_rd32(PFIFO_CACHES);
	out->ctxtable   = NV_rd32(PFIFO_CTX_TABLE(chid));
	out->dma_state  = NV_rd32(0x3228);   /* pusher state; (>>29)&7 = err: 6=MEM_FAULT */
	out->dma_push   = NV_rd32(0x3220);
	out->dma_fetch  = NV_rd32(0x3224);
	out->dma_inst   = NV_rd32(0x322c);
	out->punk1700   = NV_rd32(0x1700);   /* PRAMIN window */
	out->ctxdma_rb  = NV_vram_rd32(NVGPU_VRAMDMA + 0);   /* ctxdma dword0 as written */
	out->push_rb0   = NV_vram_rd32(NVGPU_PUSHBUF + 0);   /* 1st method header       */
	out->push_rb1   = NV_vram_rd32(NVGPU_PUSHBUF + 4);   /* 1st data (handle)       */
	out->pfifo_intr = NV_rd32(PFIFO_INTR_0);
	out->pgraph_intr= NV_rd32(PGRAPH_INTR);
	out->pgraph_stat= NV_rd32(PGRAPH_STATUS);
	/* M5.4: on a PGRAPH TRAP (PGRAPH_INTR 0x00200000) the per-unit trap status
	 * is at 0x400108 and the DISPATCH unit latches the faulting method/subc/data
	 * at 0x400808/0x40080c/0x400810 - capture them so a trap is diagnosable. */
	out->trap_status  = NV_rd32(0x400108);
	out->trap_regs[0] = NV_rd32(0x400808);  /* DISPATCH: bit31 valid, mthd/subc  */
	out->trap_regs[1] = NV_rd32(0x40080c);  /* DISPATCH: data                    */
	out->trap_regs[2] = NV_rd32(0x400810);  /* DISPATCH: more                    */
	out->trap_regs[3] = NV_rd32(0x400c04);  /* VFETCH unit trap                  */
	out->trap_regs[4] = NV_rd32(0x405018);  /* CCACHE unit trap                  */
	/* read back the fill */
	out->px[0] = NV_vram_rd32(NVGPU_SCRATCH + 0);
	out->px[1] = NV_vram_rd32(NVGPU_SCRATCH + (w/2)*4 + (h/2)*pitch);
	out->px[2] = NV_vram_rd32(NVGPU_SCRATCH + (w-1)*4 + (h-1)*pitch);
	out->filled = (out->px[0] == color && out->px[1] == color && out->px[2] == color) ? 1 : 0;
	if(want_fence_bo)
	{
		out->notify[0] = NV_vram_rd32(fence_addr + 0);  /* the value the GPU wrote */
		out->notify[1] = fence_seq;                     /* the value we asked for  */
		out->notify[2] = (unsigned long)fence_vm;       /* VM address used         */
		out->notify[3] = 0;
		out->notified  = (out->notify[0] == fence_seq) ? 1 : 0;
	}
	out->ok    = 1;
	dbg_printf("NV_gpu_2dfill: ctxctl=%lX get=%lX put=%lX pfi=%lX pgi=%lX px=%lX,%lX,%lX filled=%lu\n",
		out->ctxctl, out->get, out->put, out->pfifo_intr, out->pgraph_intr,
		out->px[0], out->px[1], out->px[2], out->filled);
	return 1;
}


/* ===================== M5.3: persistent channel + ring-3 submit ===============
 * The winsys needs ONE long-lived channel that ring-3 (Mesa) submits command
 * streams to, repeatedly. nv_chan_init() brings the channel up once (VM enabled,
 * a 1:1 map of the first 128 MiB of VRAM into the VM at +1 GiB, both ctxdmas and
 * the 2D object bound). NV_gpu_submit() appends a ring-3-built method stream to
 * the pushbuffer and kicks the scheduler. This is the same proven bring-up as
 * gpu_2dfill_core, kept separate so the verified gpu2d/vmtest/fence tests are
 * untouched. */
static int           g_chan_ready = 0;
static unsigned long g_chan_put   = 0;    /* next free byte offset in the command region */
static unsigned long g_ib_put     = 0;    /* next free IB ring entry index */
static unsigned long g_drain_off    = 0;  /* 3098: pusher/cache drain latched off after a timeout */
static unsigned long g_drain_logged = 0;
static unsigned long g_nsub       = 0;    /* 3095: submits so far (log gating) */
/* 3122: where a synchronous submit's time goes, in units of 256 TSC cycles:
 * copying the stream into the VRAM pushbuffer through BAR1, waiting for the
 * pusher (IB GET), draining the pusher/cache, waiting for PGRAPH idle. One
 * 'S> perf' line per 1024 submits (nvtail). */
static DWORD perf_tsc(void);
#pragma aux perf_tsc = "rdtsc" "shrd eax, edx, 8" value [eax] modify exact [eax edx];
static unsigned long g_pf_n, g_pf_dw, g_pf_copy, g_pf_ib, g_pf_drain, g_pf_gr;
static int           nsub_verbose = 0;
#define NVGPU_PUSHBUF_SIZE 0x00100000UL   /* 1 MiB command data region            */
#define NVGPU_IB          0x03300000UL    /* IB ring (indirect-buffer entries)     */
#define NVGPU_IB_ENTRIES  256UL           /* must be a power of two                 */
#define NVGPU_IB_ORDER    8UL             /* log2(NVGPU_IB_ENTRIES)                 */
#define PFIFO_USER_IBPUT(c) (PFIFO_USER(c) + 0x8cUL)  /* nv50 IB put index         */
#define PFIFO_USER_IBGET(c) (PFIFO_USER(c) + 0x88UL)  /* nv50 IB get index         */

static void gart_pt_init(void);   /* 3115 */
static unsigned long nv_chan_init(void)
{
	const unsigned long chid = NVGPU_CHID, ramin = NVGPU_RAMIN, grctx = NVGPU_GRCTX;
	unsigned long inst12, i, pmc, fifo, ctxctl;

	if(!gpu_pgraph_init())
		return 0;

	/* channel RAMIN: chid, ramfc pointer, graph context header @0x20 */
	NV_vram_fill(ramin, 0x1000 / 4, 0);
	NV_vram_wr32(ramin + 0x00, chid);
	NV_vram_wr32(ramin + 0x04, NVGPU_RAMFC >> 8);
	NV_vram_wr32(ramin + 0x20 + 0x00, 0x00190002UL);
	NV_vram_wr32(ramin + 0x20 + 0x04, grctx + NV50_GRCTX_SIZE - 1);
	NV_vram_wr32(ramin + 0x20 + 0x08, grctx);
	NV_vram_wr32(ramin + 0x20 + 0x14, 0x00010000UL);

	/* per-channel grctx */
	grctx_fill(grctx);                               /* 3101: the selected generation */
	inst12 = ramin >> 12;
	NV_vram_wr32(grctx + 0, inst12);

	/* ctxdmas: physical VRAM (pushbuf fetch + physical DST) and VM-target */
	gpu_ctxdma(NVGPU_VRAMDMA, 0, 0x08000000UL);
	NV_vram_wr32(NVGPU_VMDMA + 0x00, 0x7fc00000UL | 0x3dUL);
	NV_vram_wr32(NVGPU_VMDMA + 0x04, 0xffffffffUL);
	NV_vram_wr32(NVGPU_VMDMA + 0x08, 0);
	NV_vram_wr32(NVGPU_VMDMA + 0x0c, 0);
	NV_vram_wr32(NVGPU_VMDMA + 0x10, 0);
	NV_vram_wr32(NVGPU_VMDMA + 0x14, 0x00080000UL);

	/* VRAM page table: 1:1 map the first 128 MiB of VRAM into the VM at +1 GiB
	 * (2048 x 64 KiB pages), so any physical offset P has VM address 1GiB+P. */
	NV_vram_fill(NVGPU_VRAMPT, 0x10000 / 4, 0);
	for(i = 0; i < 2048; i++)
	{
		NV_vram_wr32(NVGPU_VRAMPT + i * 8 + 0, (i * 0x10000UL) | 1UL);
		NV_vram_wr32(NVGPU_VRAMPT + i * 8 + 4, 0);
	}
	/* 3108: PDE size flag 0 = full 512 MiB table (see the M5.2 path above);
	 * 0x60 declared a 32 MiB table while the 1:1 window maps 128 MiB. */
	NV_vram_wr32(NVGPU_VMPD + 0x10, NVGPU_VRAMPT | 0x01UL);   /* PDE 2 -> the PT */
	NV_vram_wr32(NVGPU_VMPD + 0x14, 0);
	gart_pt_init();                                           /* 3115: PDE 1 -> the 4 KiB-page GART table */

	NV_vram_fill(NVGPU_CACHE, 0x1000 / 4, 0);
	NV_vram_wr32(NVGPU_OBJ2D + 0,  NV50_2D_CLASS_);
	NV_vram_wr32(NVGPU_OBJ2D + 20, 0x00010000UL);

	NV_vram_fill(NVGPU_RAMHT, 0x1000 / 4, 0);
	gpu_ramht(0xbeef502dUL, NVGPU_OBJ2D   - NVGPU_RAMIN, 1);
	gpu_ramht(0xbeef0002UL, NVGPU_VRAMDMA - NVGPU_RAMIN, 0);
	gpu_ramht(0xbeef0003UL, NVGPU_VMDMA   - NVGPU_RAMIN, 0);

	NV_vram_fill(NVGPU_RAMFC, 0x100 / 4, 0);
	/* 3123: the pushbuffer ctxdma is the VM one, as nouveau's channels have it
	 * (nv50_fifo_chan: the push dmaobj targets the channel VM): IB entries and
	 * the IB ring itself are VM addresses, so a command stream can sit in GART
	 * (the shim's ring, OP_NV_SUBMIT_IB) or in VRAM through the 1:1 window. */
	NV_vram_wr32(NVGPU_RAMFC + 0x48, (NVGPU_VMDMA - NVGPU_RAMIN) >> 4);
	NV_vram_wr32(NVGPU_RAMFC + 0x80, (0UL << 27) | (4UL << 24) | ((NVGPU_RAMHT - NVGPU_RAMIN) >> 4));
	NV_vram_wr32(NVGPU_RAMFC + 0x44, 0x2101ffffUL);
	NV_vram_wr32(NVGPU_RAMFC + 0x60, 0x7fffffffUL);
	NV_vram_wr32(NVGPU_RAMFC + 0x40, 0);
	NV_vram_wr32(NVGPU_RAMFC + 0x08, NVGPU_VM_VRAM_BASE + NVGPU_PUSHBUF);
	NV_vram_wr32(NVGPU_RAMFC + 0x10, NVGPU_VM_VRAM_BASE + NVGPU_PUSHBUF);
	NV_vram_wr32(NVGPU_RAMFC + 0x7c, 0x30000001UL);
	NV_vram_wr32(NVGPU_RAMFC + 0x78, 0);
	NV_vram_wr32(NVGPU_RAMFC + 0x3c, 0x403f6078UL);
	/* IB (indirect buffer) mode: 0x50 = IB ring base, 0x54 = log2(entries)<<16. */
	NV_vram_wr32(NVGPU_RAMFC + 0x50, NVGPU_VM_VRAM_BASE + NVGPU_IB);
	NV_vram_wr32(NVGPU_RAMFC + 0x54, NVGPU_IB_ORDER << 16);
	NV_vram_wr32(NVGPU_RAMFC + 0x88, NVGPU_CACHE >> 10);
	NV_vram_wr32(NVGPU_RAMFC + 0x98, ramin >> 12);

	pmc = NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, pmc & ~(1UL << 8));
	(void)NV_rd32(PMC_ENABLE);
	NV_wr32(PMC_ENABLE, NV_rd32(PMC_ENABLE) | (1UL << 8));
	NV_wr32(PFIFO_INTR_0,    0xffffffffUL);
	NV_wr32(PFIFO_INTR_EN_0, 0xffffffffUL);
	for(i = 0; i < 128; i++)
		NV_wr32(PFIFO_CTX_TABLE(i), 0);
	NV_wr32(PFIFO_250C, 0x6f3cfc34UL);
	NV_wr32(PFIFO_CACHES, 0);
	NV_wr32(0x3250, 0); NV_wr32(0x3220, 0); NV_wr32(0x3204, 0);
	NV_wr32(0x3210, 0); NV_wr32(0x3270, 0);

	fifo = NV_rd32(0x400500);
	NV_wr32(0x400500, fifo & ~1UL);
	NV_wr32(0x400784, inst12);
	NV_wr32(0x400824, NV_rd32(0x400824) | 0x40UL);
	NV_wr32(0x400320, NV_rd32(0x400320) | 0x11UL);
	NV_wr32(0x400040, 0xffffffffUL); (void)NV_rd32(0x400040); NV_wr32(0x400040, 0);
	NV_wr32(0x400304, NV_rd32(0x400304) | 1UL);
	(void)gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 2000000UL);
	NV_wr32(PGRAPH_CTXCTL_CUR, inst12 | (1UL << 31));
	NV_wr32(0x400500, fifo);
	ctxctl = NV_rd32(PGRAPH_CTXCTL_CUR);

	NV_wr32(PFIFO_CACHE1_PUSH0, 1);
	NV_wr32(PFIFO_CACHE1_PULL0, 1);
	NV_wr32(PFIFO_CTX_TABLE(chid), (NVGPU_RAMFC >> 8) | (1UL << 31));
	NV_vram_wr32(NVGPU_PLAYLIST + 0, chid);
	NV_wr32(PFIFO_PLAYLIST_32F4, NVGPU_PLAYLIST >> 12);
	NV_wr32(PFIFO_PLAYLIST_32EC, 1);
	NV_wr32(PFIFO_CACHES, 0x101);
	return ctxctl;
}

/* Submit a ring-3-built method stream (count dwords). On the first call the
 * channel is brought up. Appends to the pushbuf, advances PUT, waits for the
 * engine to drain and go idle, and fills diagnostics. */
static unsigned long g_gpu_wedged = 0;   /* 3087: latched by a trap or an unconsumed kick */

/* 3091: PGRAPH trap handling, after nouveau's nv50_gr_trap_handler. Dumps the
 * faulting unit's registers (DISPATCH 0x400804.., M2MF 0x406800.., VFETCH
 * 0x400c00.., STRMOUT 0x401800.., CCACHE 0x405000.., and per TP (0x1540 bits
 * 16+): TEXTURE 0x408900, MP 0x408314, PROP 0x408e08 - PROP's e10/e14 are the
 * fault address, ustatus 0x10 = 2D dst, 0x40 = render target, 0x80 = CUDA
 * memory), clears each unit's status (0xc0000000), acks 0x400108/0x400100
 * and restarts PGRAPH (0x400500 = 0x10001). The kick then continues, so one
 * T61 run reports EVERY fault instead of stopping at the first. */
static void gpu_dump8(const char *tag, unsigned long base, unsigned long n)
{
	unsigned long v[8], k;
	for(k = 0; k < 8; k++) v[k] = (k < n) ? NV_rd32(base + k * 4) : 0;
	dbg_printf("S> %s @%06lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX\n", tag, base,
	           v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
}
static int gpu_trap_recover(unsigned long stat, unsigned long *units_acc)
{
	unsigned long trap = NV_rd32(0x400108UL), units = NV_rd32(0x001540UL), i;
	dbg_printf("S> TRAP intr=%08lX trap=%08lX taddr=%08lX tdata=%08lX class=%08lX cur=%08lX units=%08lX\n",
	           stat, trap, NV_rd32(0x400704UL), NV_rd32(0x400708UL), NV_rd32(0x400814UL),
	           NV_rd32(PGRAPH_CTXCTL_CUR), units);
	*units_acc |= trap;
	if(!(stat & 0x00200000UL))
	{
		NV_wr32(PGRAPH_INTR, stat);          /* not a trap: just acknowledge */
		return 1;
	}
	if(trap & 0x001UL)
	{
		gpu_dump8("dispatch", 0x400804UL, 5); gpu_dump8("dispatch2", 0x400848UL, 6);
		NV_wr32(0x400500UL, 0); NV_wr32(0x400808UL, 0); NV_wr32(0x40084cUL, 0);
		NV_wr32(0x400804UL, 0xc0000000UL); NV_wr32(0x400108UL, 0x001UL);
	}
	if(trap & 0x002UL)
	{
		gpu_dump8("m2mf", 0x406800UL, 5);
		NV_wr32(0x400040UL, 2); NV_wr32(0x400040UL, 0);
		NV_wr32(0x406800UL, 0xc0000000UL); NV_wr32(0x400108UL, 0x002UL);
	}
	if(trap & 0x004UL)
	{
		gpu_dump8("vfetch", 0x400c00UL, 5);
		NV_wr32(0x400c04UL, 0xc0000000UL); NV_wr32(0x400108UL, 0x004UL);
	}
	if(trap & 0x008UL)
	{
		gpu_dump8("strmout", 0x401800UL, 5);
		NV_wr32(0x400040UL, 0x80); NV_wr32(0x400040UL, 0);
		NV_wr32(0x401800UL, 0xc0000000UL); NV_wr32(0x400108UL, 0x008UL);
	}
	if(trap & 0x010UL)
	{
		gpu_dump8("ccache", 0x405000UL, 8);
		NV_wr32(0x405018UL, 0xc0000000UL); NV_wr32(0x400108UL, 0x010UL);
	}
	if(trap & 0x020UL)
	{
		gpu_dump8("unk402000", 0x402000UL, 1);
		NV_wr32(0x402000UL, 0xc0000000UL); NV_wr32(0x400108UL, 0x020UL);
	}
	for(i = 0; i < 8; i++)
	{
		if(!(units & (1UL << (16 + i)))) continue;
		if(trap & 0x040UL) { gpu_dump8("tp-texture", 0x408900UL + (i << 12), 5); NV_wr32(0x408900UL + (i << 12), 0xc0000000UL); }
		if(trap & 0x080UL) { gpu_dump8("tp-mp",      0x408314UL + (i << 12), 6); NV_wr32(0x408314UL + (i << 12), 0xc0000000UL); }
		if(trap & 0x100UL) { gpu_dump8("tp-prop",    0x408e08UL + (i << 12), 8); NV_wr32(0x408e08UL + (i << 12), 0xc0000000UL); }
	}
	if(trap & 0x040UL) NV_wr32(0x400108UL, 0x040UL);
	if(trap & 0x080UL) NV_wr32(0x400108UL, 0x080UL);
	if(trap & 0x100UL) NV_wr32(0x400108UL, 0x100UL);
	if(trap & ~0x1ffUL) NV_wr32(0x400108UL, trap & ~0x1ffUL);
	NV_wr32(PGRAPH_INTR, stat);
	NV_wr32(0x400500UL, 0x00010001UL);
	if(NV_rd32(0x400824UL) & 0x80000000UL)
		NV_wr32(0x400824UL, NV_rd32(0x400824UL) & 0x7fffffffUL);
	dbg_printf("S> TRAP acked; status=%08lX intr=%08lX trap=%08lX\n", NV_rd32(PGRAPH_STATUS), NV_rd32(PGRAPH_INTR), NV_rd32(0x400108UL));
	return 1;
}

/* 3091: write the storage kind (nouveau's PTE bits 40-46 = high dword bits
 * 8-14) into the 64 KiB PTEs covering [phys, phys+size), then invalidate
 * PGRAPH's TLB (0x100c80, engine id 0, after nv50_vmm_flush). Tiled surfaces
 * (RT_TILE_MODE/ZETA_TILE_MODE != 0) need the PTE kind that matches their
 * format or the ROP path faults (3090 on the T61: PROP trap at the first RT). */
static void gpu_tlb_flush(void);   /* 3115 */
int NV_gpu_vmkind(unsigned long phys, unsigned long size, unsigned long kind)
{
	unsigned long first, last, i;
	if(!g_chan_ready)
	{
		if(!nv_chan_init()) return 0;
		g_chan_ready = 1; g_chan_put = 0; g_ib_put = 0;
	}
	if(size == 0) return 0;
	first = phys >> 16;
	last  = (phys + size - 1) >> 16;
	if(last >= 2048UL || first > last) return 0;
	for(i = first; i <= last; i++)
		NV_vram_wr32(NVGPU_VRAMPT + i * 8 + 4, (kind & 0x7fUL) << 8);
	(void)NV_vram_rd32(NVGPU_VRAMPT + last * 8 + 4);
	gpu_tlb_flush();
	{	/* 3122: one line in 256 - a fight makes hundreds of these a second */
		static unsigned long nk = 0;
		if(nk++ < 64UL || (nk & 255UL) == 0)
			dbg_printf("S> vmkind phys=%08lX size=%08lX kind=%02lX pages=%lu\n",
			           phys, size, kind, last - first + 1);
	}
	return 1;
}

/* ===================== 3115: GART - system-memory buffer objects ============
 * nouveau's way. The channel VM gets a second page directory entry: PDE 1 (VM
 * 512 MiB - 1 GiB, dword pair at PD + 0x08) points at a 4 KiB-page table of
 * 1 MiB in VRAM at 55 MiB (NVGPU_GARTPT: 131072 PTEs x 8 bytes = the whole
 * 512 MiB window, so the PDE size flag is 0). Encodings from
 * nvkm/subdev/mmu/vmmnv50.c: PDE lo = table | 0x03 (present, 4 KiB pages,
 * target VRAM; 0x01 is the 64 KiB-page VRAM table at PDE 2), PTE lo =
 * page physical | 0x21 (bit 0 valid, aperture 2 = snooped system memory in
 * bits 4-5; 0x30 would be non-snooped), PTE hi = storage kind << 8 (bits
 * 40-46), 0 = linear. Pages come from the Win9x memory manager the way
 * vxd_halloc.c gets its ring-3 heaps: _PageReserve in the SHARED arena +
 * _PageCommit PD_FIXED with PC_FIXED | PC_USER | PC_WRITEABLE, i.e. locked,
 * physically resident, zeroed here, and mapped at ONE linear address every
 * process sees from ring 3 - the GL process writes its buffers straight into
 * the pages the GPU reads (no shadow, no bounce ioctl). Physical addresses
 * from _CopyPageTable. A TLB flush after every table change, as NV_gpu_vmkind
 * does (0x100c80, PGRAPH = engine 0, bounded wait). Bus mastering is on since
 * NV_probe (PCI_SetMemEnable sets command bits 0-2). The shim sub-allocates
 * BOs inside the slabs it gets here; everything a process allocated is freed
 * when it closes its VxD handle (NV_gart_release from DIOC_CLOSEHANDLE), the
 * same moment the GPU channel is released. */
#define NVGPU_GARTPT        0x03700000UL  /* 1 MiB 4 KiB-page table (55-56 MiB, kept free since 3112) */
#define NVGPU_VM_GART_BASE  0x20000000UL  /* PDE 1: GART BO at page p has VM address 512 MiB + p * 4 KiB */
#define NV_GART_PAGES_MAX   98304UL       /* 384 MiB of system memory at most (the shim caps itself at half of RAM) */
#define NV_GART_MAXALLOC    512           /* live slabs (the shim asks for 4 MiB ones) */

static struct { unsigned long lin, page, npages, tag; } g_gart[NV_GART_MAXALLOC];
static unsigned long g_gart_map[NV_GART_PAGES_MAX / 32];   /* VM page bitmap, bit set = in use */
static unsigned long g_gart_pages = 0;                      /* pages in use */
static unsigned long g_gart_ptbuf[64];                      /* _CopyPageTable chunk */

/* 3124: nouveau's g84_gr_tlb_flush (the G86 is a g84_gr chip): flushing
 * PGRAPH's TLB while its units are busy is a hardware bug on G84+, so PGRAPH
 * FIFO access goes off (0x400500 bit 0), the flush waits until no unit in
 * 0x400380/384/388 reads busy (3-bit fields, 1 = busy), then flushes and turns
 * access back on. Until 3121 every submit waited for idle, so the flush hit an
 * idle PGRAPH by luck; the asynchronous submits of 3122+ flush mid-render
 * (Soldier of Fortune's tsr1 cutscene: ~200 VM kind changes a second) and the
 * GPU hung, then every later flush spun its full poll in ring 0 = Windows
 * frozen. A PGRAPH still busy (PGRAPH_STATUS) after the bounded wait latches
 * the GPU as wedged, and a wedged GPU gets no more waits (each would only
 * stall ring 0); unit fields busy under an idle status switch the wait off. */
static void gpu_dump_stall(unsigned long chid);
static unsigned long g_tlb_timeouts = 0;
static int g_tlb_idle_off = 0;           /* unit fields read busy while PGRAPH_STATUS is idle: stop waiting on them */
static int gpu_gr_units_idle(void)
{
	static const unsigned long reg[3] = { 0x400380UL, 0x400384UL, 0x400388UL };
	unsigned long tmp; int r;
	for(r = 0; r < 3; r++)
		for(tmp = NV_rd32(reg[r]); tmp; tmp >>= 3)
			if((tmp & 7UL) == 1UL) return 0;
	return 1;
}
static void gpu_tlb_flush(void)
{
	unsigned long t, fifo;
	if(g_gpu_wedged)
	{
		NV_wr32(0x100c80UL, (0UL << 16) | 1UL);   /* nothing runs any more: no waits */
		return;
	}
	fifo = NV_rd32(0x400500UL);
	NV_wr32(0x400500UL, fifo & ~1UL);
	for(t = 0; t < 400000UL && !g_tlb_idle_off; t++)
		if(gpu_gr_units_idle()) break;
	if(t >= 400000UL)
	{
		unsigned long st = NV_rd32(PGRAPH_STATUS);
		if(g_tlb_timeouts++ < 8UL)
			dbg_printf("S> PGRAPH TLB flush idle TIMEOUT: status=%08lX 380=%08lX 384=%08lX 388=%08lX -> %s\n",
			           st, NV_rd32(0x400380UL), NV_rd32(0x400384UL), NV_rd32(0x400388UL),
			           st ? "GPU wedged" : "unit wait off");
		if(st) { g_gpu_wedged = 1; gpu_dump_stall(NVGPU_CHID); }
		else g_tlb_idle_off = 1;
	}
	NV_wr32(0x100c80UL, (0UL << 16) | 1UL);
	for(t = 0; t < 1000000UL; t++)
		if(!(NV_rd32(0x100c80UL) & 1UL)) break;
	if(t >= 1000000UL)
	{
		if(g_tlb_timeouts++ < 8UL)
			dbg_printf("S> PGRAPH TLB flush TIMEOUT (0x100c80=%08lX)\n", NV_rd32(0x100c80UL));
	}
	NV_wr32(0x400500UL, fifo);
}

/* 3123: the pusher now fetches command streams through the VM (the shim's GART
 * ring), so a slab whose VM pages an earlier process used gets the FIFO's TLB
 * flushed too - engine 5, as nouveau's nv50_fifo_tlb_flush did before the VMM
 * rewrite. Logged once; switched off if the flush never completes. */
static int g_fifo_flush = 1;
static void gpu_tlb_flush_fifo(void)
{
	unsigned long t;
	if(!g_fifo_flush) return;
	NV_wr32(0x100c80UL, (5UL << 16) | 1UL);
	for(t = 0; t < 200000UL; t++)
		if(!(NV_rd32(0x100c80UL) & 1UL)) break;
	if(g_fifo_flush == 1)
		dbg_printf("S> FIFO TLB flush (engine 5): %s after %lu polls\n", t < 200000UL ? "done" : "NOT DONE", t);
	g_fifo_flush = t < 200000UL ? 2 : 0;
}

/* write the PTEs of one slab (physical addresses re-read from the page table) */
static int gart_map_entry(int e, unsigned long kind_keep)
{
	unsigned long done = 0, i, lin = g_gart[e].lin, n = g_gart[e].npages, page = g_gart[e].page;
	while(done < n)
	{
		unsigned long chunk = n - done; if(chunk > 64) chunk = 64;
		memset(g_gart_ptbuf, 0, sizeof(g_gart_ptbuf));
		if(!_CopyPageTable((lin >> 12) + done, chunk, (DWORD *)g_gart_ptbuf, 0))
			return 0;
		for(i = 0; i < chunk; i++)
		{
			unsigned long pte = g_gart_ptbuf[i], off = NVGPU_GARTPT + (page + done + i) * 8;
			if(!(pte & 1UL)) return 0;                 /* not present: cannot hand it to the GPU */
			NV_vram_wr32(off + 0, (pte & 0xFFFFF000UL) | 0x21UL);
			if(!kind_keep) NV_vram_wr32(off + 4, 0);
		}
		done += chunk;
	}
	return 1;
}

/* nv_chan_init: the table from scratch, PDE 1, then every live slab again (a
 * channel rebuilt under a running process keeps its GART) */
static int g_gart_pt_zeroed = 0;
static void gart_pt_init(void)
{
	int e;
	if(!g_gart_pt_zeroed) { NV_vram_fill(NVGPU_GARTPT, 0x100000UL / 4, 0); g_gart_pt_zeroed = 1; }
	NV_vram_wr32(NVGPU_VMPD + 0x08, NVGPU_GARTPT | 0x03UL);   /* PDE 1 -> 4 KiB-page table, full size */
	NV_vram_wr32(NVGPU_VMPD + 0x0c, 0);
	for(e = 0; e < NV_GART_MAXALLOC; e++)                     /* VRAM keeps the table: lo words refreshed, kinds kept */
		if(g_gart[e].lin) (void)gart_map_entry(e, 1);
}

static int gart_find_run(unsigned long npages, unsigned long *first)
{
	unsigned long p, run = 0;
	for(p = 0; p < NV_GART_PAGES_MAX; p++)
	{
		if(g_gart_map[p >> 5] & (1UL << (p & 31))) { run = 0; continue; }
		if(++run == npages) { *first = p + 1 - npages; return 1; }
	}
	return 0;
}
static void gart_mark(unsigned long first, unsigned long npages, int set)
{
	unsigned long p;
	for(p = first; p < first + npages; p++)
	{
		if(set) g_gart_map[p >> 5] |= (1UL << (p & 31));
		else    g_gart_map[p >> 5] &= ~(1UL << (p & 31));
	}
}

int NV_gart_alloc(unsigned long npages, unsigned long tag, nv_gart_alloc_t *out)
{
	unsigned long lin, first;
	int e;

	memset(out, 0, sizeof(*out));
	out->build = NV_BUILD;
	out->total_pages = NV_GART_PAGES_MAX;
	out->used_pages  = g_gart_pages;
	if(npages == 0 || npages > NV_GART_PAGES_MAX - g_gart_pages) return 0;
	if(!g_chan_ready)
	{
		if(!nv_chan_init()) return 0;
		g_chan_ready = 1; g_chan_put = 0; g_ib_put = 0;
	}
	for(e = 0; e < NV_GART_MAXALLOC && g_gart[e].lin; e++) ;
	if(e >= NV_GART_MAXALLOC) { dbg_printf("S> gart: slab table full\n"); return 0; }
	if(!gart_find_run(npages, &first)) { dbg_printf("S> gart: no VM run of %lu pages\n", npages); return 0; }

	lin = _PageReserve(PR_SHARED, npages, PR_FIXED);
	if(lin == 0 || lin == 0xFFFFFFFFUL) { dbg_printf("S> gart: _PageReserve(%lu) failed\n", npages); return 0; }
	if(!_PageCommit(lin >> 12, npages, PD_FIXED, 0, PC_FIXED | PC_WRITEABLE | PC_USER))
	{
		dbg_printf("S> gart: _PageCommit(%lu) failed\n", npages);
		_PageFree((PVOID)lin, 0);
		return 0;
	}
	memset((void *)lin, 0, npages << 12);           /* present + zeroed before the GPU sees them */

	g_gart[e].lin = lin; g_gart[e].page = first; g_gart[e].npages = npages; g_gart[e].tag = tag;
	if(!gart_map_entry(e, 0))
	{
		dbg_printf("S> gart: page table read failed (lin %08lX)\n", lin);
		g_gart[e].lin = 0;
		_PageDecommit(lin >> 12, npages, 0);
		_PageFree((PVOID)lin, 0);
		return 0;
	}
	(void)NV_vram_rd32(NVGPU_GARTPT + (first + npages - 1) * 8);
	gpu_tlb_flush();
	gpu_tlb_flush_fifo();
	gart_mark(first, npages, 1);
	g_gart_pages += npages;
	out->ok = 1; out->lin = lin; out->vmoff = NVGPU_VM_GART_BASE + (first << 12);
	out->npages = npages; out->used_pages = g_gart_pages;
	dbg_printf("S> gart alloc tag=%lX lin=%08lX vm=%08lX pages=%lu (used %lu of %lu)\n",
	           tag, lin, out->vmoff, npages, g_gart_pages, NV_GART_PAGES_MAX);
	return 1;
}

static void gart_free_entry(int e)
{
	unsigned long i;
	for(i = 0; i < g_gart[e].npages; i++)
	{
		NV_vram_wr32(NVGPU_GARTPT + (g_gart[e].page + i) * 8 + 0, 0);
		NV_vram_wr32(NVGPU_GARTPT + (g_gart[e].page + i) * 8 + 4, 0);
	}
	(void)NV_vram_rd32(NVGPU_GARTPT + g_gart[e].page * 8);
	gpu_tlb_flush();
	gart_mark(g_gart[e].page, g_gart[e].npages, 0);
	g_gart_pages -= g_gart[e].npages;
	_PageDecommit(g_gart[e].lin >> 12, g_gart[e].npages, 0);
	_PageFree((PVOID)g_gart[e].lin, 0);
	dbg_printf("S> gart free tag=%lX lin=%08lX pages=%lu (used %lu)\n",
	           g_gart[e].tag, g_gart[e].lin, g_gart[e].npages, g_gart_pages);
	g_gart[e].lin = 0; g_gart[e].npages = 0;
}

int NV_gart_free(unsigned long lin, unsigned long tag)
{
	int e;
	for(e = 0; e < NV_GART_MAXALLOC; e++)
		if(g_gart[e].lin == lin && g_gart[e].tag == tag) { gart_free_entry(e); return 1; }
	return 0;
}

/* DIOC_CLOSEHANDLE: everything the process allocated goes with it */
void NV_gart_release(unsigned long tag)
{
	int e;
	for(e = 0; e < NV_GART_MAXALLOC; e++)
		if(g_gart[e].lin && g_gart[e].tag == tag) gart_free_entry(e);
}

/* the storage kind of the 4 KiB PTEs covering [vmoff, vmoff+size) - a tiled
 * texture that fell back to GART keeps its kind, as nouveau's nv50_vm_map_sg
 * writes mem->memtype into system-page PTEs */
int NV_gart_kind(unsigned long vmoff, unsigned long size, unsigned long kind)
{
	unsigned long first, last, i;
	if(vmoff < NVGPU_VM_GART_BASE || size == 0) return 0;
	first = (vmoff - NVGPU_VM_GART_BASE) >> 12;
	last  = (vmoff - NVGPU_VM_GART_BASE + size - 1) >> 12;
	if(last >= NV_GART_PAGES_MAX || first > last) return 0;
	for(i = first; i <= last; i++)
		NV_vram_wr32(NVGPU_GARTPT + i * 8 + 4, (kind & 0x7fUL) << 8);
	(void)NV_vram_rd32(NVGPU_GARTPT + last * 8 + 4);
	gpu_tlb_flush();
	return 1;
}

/* 3089: when a kick wedges, dump the PFIFO pusher/puller and PGRAPH state so the
 * stall point is visible: DMA GET/PUT (how far the pusher fetched), CACHE1
 * GET/PUT (cache fill; PUT-GET == cache size means the puller is stuck), PULL0
 * (bit 4 = puller hung on a method it cannot deliver), the cache entries around
 * CACHE1 GET (the method the puller is stuck on; NV40+ cache RAM at 0x90000,
 * 512 entries of method/data), and the PGRAPH context/trap registers. */
#define PFIFO_CACHE1_MTHD(i) (0x00090000UL + (i) * 8UL)
#define PFIFO_CACHE1_DATA(i) (0x00090004UL + (i) * 8UL)
static void gpu_dump_stall(unsigned long chid)
{
	unsigned long c1get, c1put, k, idx;

	dbg_printf("S> pfifo intr=%08lX en=%08lX pmc=%08lX caches=%08lX ctxtab=%08lX ibput=%lu ibget=%lu 3330=%08lX 3334=%08lX\n",
	           NV_rd32(PFIFO_INTR_0), NV_rd32(PFIFO_INTR_EN_0), NV_rd32(0x000100UL), NV_rd32(PFIFO_CACHES),
	           NV_rd32(PFIFO_CTX_TABLE(chid)), NV_rd32(PFIFO_USER_IBPUT(chid)), NV_rd32(PFIFO_USER_IBGET(chid)),
	           NV_rd32(0x3330UL), NV_rd32(0x3334UL));
	dbg_printf("S> c1 push0=%08lX push1=%08lX dmapush=%08lX fetch=%08lX state=%08lX inst=%08lX ctl=%08lX\n",
	           NV_rd32(0x3200UL), NV_rd32(0x3204UL), NV_rd32(0x3220UL), NV_rd32(0x3224UL),
	           NV_rd32(0x3228UL), NV_rd32(0x322cUL), NV_rd32(0x3230UL));
	c1put = NV_rd32(0x3210UL);
	c1get = NV_rd32(0x3270UL);
	dbg_printf("S> c1 dmaput=%08lX dmaget=%08lX ref=%08lX sub=%08lX c1put=%08lX c1get=%08lX pull0=%08lX pull1=%08lX eng=%08lX\n",
	           NV_rd32(0x3240UL), NV_rd32(0x3244UL), NV_rd32(0x3248UL), NV_rd32(0x324cUL),
	           c1put, c1get, NV_rd32(0x3250UL), NV_rd32(0x3254UL), NV_rd32(0x3280UL));
	for(k = 0; k < 8; k++)
	{
		idx = ((c1get >> 2) + k + 510UL) & 511UL;   /* two before GET, then six from GET */
		dbg_printf("S> cache[%03lX] mthd=%08lX data=%08lX%s\n", idx,
		           NV_rd32(PFIFO_CACHE1_MTHD(idx)), NV_rd32(PFIFO_CACHE1_DATA(idx)), k == 2 ? "  <- GET" : "");
	}
	dbg_printf("S> gr intr=%08lX trap=%08lX status=%08lX taddr=%08lX tdata=%08lX cur=%08lX ctxptr=%08lX class=%08lX\n",
	           NV_rd32(PGRAPH_INTR), NV_rd32(0x400108UL), NV_rd32(PGRAPH_STATUS), NV_rd32(0x400704UL),
	           NV_rd32(0x400708UL), NV_rd32(PGRAPH_CTXCTL_CUR), NV_rd32(PGRAPH_CHANNEL_CTX_PTR), NV_rd32(0x400814UL));
	dbg_printf("S> gr 320=%08lX 500=%08lX 804=%08lX 808=%08lX 80c=%08lX 810=%08lX 824=%08lX 13c=%08lX\n",
	           NV_rd32(0x400320UL), NV_rd32(0x400500UL), NV_rd32(0x400804UL), NV_rd32(0x400808UL),
	           NV_rd32(0x40080cUL), NV_rd32(0x400810UL), NV_rd32(0x400824UL), NV_rd32(PGRAPH_INTR_EN));
}

/* 3122: pusher done with every queued IB entry and its data (the region may be reused) */
static int gpu_pusher_drain(unsigned long chid)
{
	unsigned long k;
	for(k = 0; k < 4000000UL; k++)
	{
		if(NV_rd32(PFIFO_USER_IBGET(chid)) == g_ib_put && NV_rd32(0x3244) == NV_rd32(0x3240))
			return 1;
		if(NV_rd32(PFIFO_INTR_0))
			return 0;
		{
			unsigned long pgi = NV_rd32(PGRAPH_INTR), u = 0;
			if(pgi && !gpu_trap_recover(pgi, &u)) return 0;
		}
	}
	return 0;
}
static void gpu_wedge_async(nv_gpu_submit_t *out, const char *why)
{
	g_gpu_wedged = 1;
	out->wedged = 1;
	out->ok = 0;
	out->pfifo_intr  = NV_rd32(PFIFO_INTR_0);
	out->pgraph_intr = NV_rd32(PGRAPH_INTR);
	out->get = NV_rd32(PFIFO_USER_IBGET(NVGPU_CHID));
	out->put = g_ib_put;
	dbg_printf("S> async submit WEDGED (%s) get=%lu put=%lu pfi=%08lX pgi=%08lX status=%08lX\n",
	           why, out->get, out->put, out->pfifo_intr, out->pgraph_intr, NV_rd32(PGRAPH_STATUS));
	gpu_dump_stall(NVGPU_CHID);
}
static void gpu_perf_line(void)
{
	if(g_pf_n >= 1024UL)
	{
		dbg_printf("S> perf n=%lu dw=%lu copy=%lu ib=%lu drain=%lu gr=%lu (x256 cyc)\n",
		           g_pf_n, g_pf_dw, g_pf_copy, g_pf_ib, g_pf_drain, g_pf_gr);
		g_pf_n = g_pf_dw = g_pf_copy = g_pf_ib = g_pf_drain = g_pf_gr = 0;
	}
}

/* 3122: wait until everything submitted so far has run: the pusher took every
 * IB entry, drained its data and the method cache, PGRAPH is idle; traps raised
 * on the way are recovered (bounded), a hang latches g_gpu_wedged. The tail of
 * a synchronous submit, and OP_NV_GPU_IDLE after asynchronous ones. */
static int gpu_idle_wait(nv_gpu_submit_t *out)
{
	const unsigned long chid = NVGPU_CHID;
	unsigned long i;
	DWORD pf_t1 = perf_tsc(), pf_t2, pf_t3, pf_t4;
	for(i = 0; i < 2000000UL; i++)
	{
		unsigned long pgi;
		if(NV_rd32(PFIFO_USER_IBGET(chid)) == g_ib_put)
			break;
		if(NV_rd32(PFIFO_INTR_0))
			break;
		pgi = NV_rd32(PGRAPH_INTR);
		if(pgi)
		{
			/* 3091: recover the trap and keep going (bounded) */
			if(++out->traps > 16UL || !gpu_trap_recover(pgi, &out->trap_units))
				break;
		}
	}
	out->idle_loops = i;
	pf_t2 = perf_tsc();
	/* 3098: IBGET==put only says the pusher TOOK this kick's IB entries; it may
	 * still be fetching their pushbuffer data (CACHE1 DMA_GET 0x3244 behind
	 * DMA_PUT 0x3240) and the puller may still hold methods in the cache (CACHE1
	 * GET 0x3270 behind PUT 0x3210) while PGRAPH reads idle between two methods,
	 * so a "synchronous" submit could return before the engines had read all of
	 * it - and ring 3 then overwrites staging VRAM (reused for the next texture
	 * patch) under them. Drain the pusher and the method cache before the PGRAPH
	 * idle wait. Latched off after one timeout, so a misread register costs one
	 * slow kick, not every kick; the first kicks report their drain loops. */
	if(!g_drain_off)
	{
		unsigned long j;
		for(j = 0; j < 400000UL; j++)
		{
			if(NV_rd32(0x3244) == NV_rd32(0x3240) && NV_rd32(0x3270) == NV_rd32(0x3210))
				break;
			if(NV_rd32(PFIFO_INTR_0) || NV_rd32(PGRAPH_INTR))
				break;
		}
		if(j >= 400000UL)
		{
			g_drain_off = 1;
			dbg_printf("S> drain TIMEOUT - disabled: dmaget/put %08lx/%08lx c1get/put %08lx/%08lx\n",
			           NV_rd32(0x3244), NV_rd32(0x3240), NV_rd32(0x3270), NV_rd32(0x3210));
		}
		else if(g_drain_logged < 16UL)
		{
			g_drain_logged++;
			dbg_printf("S> drain loops %lu (ib loops %lu)\n", j, i);
		}
		out->idle_loops += j;
	}
	pf_t3 = perf_tsc();
	out->gr_idle = gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 4000000UL);
	pf_t4 = perf_tsc();
	g_pf_ib += pf_t2 - pf_t1; g_pf_drain += pf_t3 - pf_t2; g_pf_gr += pf_t4 - pf_t3;
	for(i = 0; i < 4; i++)
	{
		unsigned long pgi = NV_rd32(PGRAPH_INTR);   /* traps raised while draining */
		if(!pgi || out->traps >= 16UL) break;
		out->traps++;
		gpu_trap_recover(pgi, &out->trap_units);
		out->gr_idle = gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 4000000UL);
	}

	out->get         = NV_rd32(PFIFO_USER_IBGET(chid));  /* IB get index */
	out->put         = g_ib_put;                          /* IB put index */
	out->pfifo_intr  = NV_rd32(PFIFO_INTR_0);
	out->pgraph_intr = NV_rd32(PGRAPH_INTR);
	out->dma_state   = NV_rd32(0x3228);
	out->c1_push1    = NV_rd32(0x3204);   /* current channel id (loaded chan) */
	out->caches      = NV_rd32(PFIFO_CACHES);
	out->c1_get      = NV_rd32(0x3244);   /* live CACHE1 DMA GET */
	out->c1_put      = NV_rd32(0x3240);   /* live CACHE1 DMA PUT */
	out->ctxtable    = NV_rd32(PFIFO_CTX_TABLE(chid));
	out->dma_push    = NV_rd32(0x3220);   /* CACHE1_DMA_PUSH (bit0 ACCESS, bit4 STATE) */
	out->push0       = NV_rd32(0x3200);   /* CACHE1_PUSH0 */
	out->pull0       = NV_rd32(0x3250);   /* CACHE1_PULL0 */
	out->dma_get_rb  = NV_rd32(0x3244);
	/* 3087: a PGRAPH trap or an IB entry the pusher never consumed latches the
	 * GPU as wedged; the caller sees ok=0 (PFIFO_INTR alone is only reported). */
	/* 3088: a graphics engine still busy after the idle wait (gr_idle hit its
	 * bound) is a silent hang - 3087's T61 run showed the frame kick "consumed"
	 * while the engine never finished, so the NEXT 3D method stalled the pusher. */
	if(out->pgraph_intr || out->get != out->put || out->gr_idle >= 4000000UL || out->traps >= 16UL)
	{
		g_gpu_wedged = 1;
		out->wedged  = 1;
		out->ok      = 0;
		dbg_printf("S> submit WEDGED get=%lu put=%lu pfi=%08lX pgi=%08lX loops=%lu gridle=%lu status=%08lX\n",
		           out->get, out->put, out->pfifo_intr, out->pgraph_intr, out->idle_loops,
		           out->gr_idle, NV_rd32(PGRAPH_STATUS));
		gpu_dump_stall(chid);
		return 1;
	}
	out->ok          = 1;
	if(out->traps)
		dbg_printf("S> submit end with %lu TRAP(s) recovered, units=%08lX\n", out->traps, out->trap_units);
	if(nsub_verbose)
		dbg_printf("S> submit end get=%lu pfi=%08lX loops=%lu gridle=%lu dmaget=%08lX c1put=%08lX c1get=%08lX pull0=%08lX\n",
		           out->get, out->pfifo_intr, out->idle_loops, out->gr_idle, out->c1_get,
		           NV_rd32(0x3210UL), NV_rd32(0x3270UL), out->pull0);
	return 1;
}


/* 3123: post one IB entry (VM address, bytes) and advance IB_PUT. dw0 = address
 * low, dw1 = address bits 32-39 | (byte length << 8), the hw size field. */
static void gpu_ib_post(unsigned long vm, unsigned long bytes)
{
	const unsigned long chid = NVGPU_CHID;
	NV_vram_wr32(NVGPU_IB + g_ib_put * 8 + 0, vm);
	NV_vram_wr32(NVGPU_IB + g_ib_put * 8 + 4, (bytes << 8));
	g_ib_put = (g_ib_put + 1) & (NVGPU_IB_ENTRIES - 1);
	NV_wr32(PFIFO_INTR_0, 0xffffffffUL);
	(void)NV_vram_rd32(NVGPU_IB);              /* flush the IB write to VRAM */
	NV_wr32(PFIFO_USER_IBPUT(chid), g_ib_put); /* kick: advance the IB put index */
}

/* the checks every submit makes before it queues anything: 0 = refuse */
static int gpu_submit_prep(unsigned long count, unsigned long bytes, nv_gpu_submit_t *out, int async)
{
	const unsigned long chid = NVGPU_CHID;

	memset(out, 0, sizeof(*out));
	out->build = NV_BUILD;
	if(count == 0 || bytes > NVGPU_PUSHBUF_SIZE)
		return 0;

	/* 3087: once the GPU trapped or stopped consuming, refuse further kicks at
	 * once instead of re-spinning the multi-second polls in ring 0 for every
	 * frame of a render loop (that is what froze the T61 after 3086's first
	 * frames). A reboot clears it (the channel is rebuilt from cold). */
	if(g_gpu_wedged)
	{
		out->wedged      = 1;
		out->ok          = 0;
		out->pfifo_intr  = NV_rd32(PFIFO_INTR_0);
		out->pgraph_intr = NV_rd32(PGRAPH_INTR);
		out->get         = NV_rd32(PFIFO_USER_IBGET(chid));
		out->put         = g_ib_put;
		dbg_printf("S> submit REFUSED (wedged) cnt=%lu pgi=%08lX\n", count, out->pgraph_intr);
		return 0;
	}
	/* 3095: the per-kick begin/end lines are kept for the first 64 kicks and
	 * then one in 256 - Half-Life makes hundreds of kicks a frame and the
	 * ring + the nvprobe tail writer were a per-kick cost; wedges, traps and
	 * failures are always logged. */
	nsub_verbose = (g_nsub < 64UL || (g_nsub & 255UL) == 0) ? 1 : 0;
	g_nsub++;

	if(!g_chan_ready)
	{
		out->ctxctl = nv_chan_init();
		if(!out->ctxctl) return 0;
		g_chan_ready = 1;
		g_chan_put   = 0;
		g_ib_put     = 0;
	}
	else
		out->ctxctl = NV_rd32(PGRAPH_CTXCTL_CUR);

	if(async)
	{
		/* 3122: traps raised by earlier queued work */
		unsigned long pgi = NV_rd32(PGRAPH_INTR), k;
		for(k = 0; pgi && k < 4 && out->traps < 16UL; k++)
		{
			out->traps++;
			gpu_trap_recover(pgi, &out->trap_units);
			pgi = NV_rd32(PGRAPH_INTR);
		}
	}
	if(async)
	{
		/* 3122: never let the IB put index catch up with get (a full ring) */
		unsigned long next = (g_ib_put + 1) & (NVGPU_IB_ENTRIES - 1), k;
		for(k = 0; k < 4000000UL && NV_rd32(PFIFO_USER_IBGET(chid)) == next; k++)
			if(NV_rd32(PGRAPH_INTR) || NV_rd32(PFIFO_INTR_0)) break;
		if(NV_rd32(PFIFO_USER_IBGET(chid)) == next)
		{
			gpu_wedge_async(out, "ib full");
			return 0;
		}
	}
	return 1;
}

static int gpu_submit_done(nv_gpu_submit_t *out, int async)
{
	if(async)
	{
		out->ok = 1;
		out->get = NV_rd32(PFIFO_USER_IBGET(NVGPU_CHID));
		out->put = g_ib_put;
		return 1;
	}
	return gpu_idle_wait(out);
}

static int gpu_submit(unsigned long *methods, unsigned long count, nv_gpu_submit_t *out, int async)
{
	const unsigned long chid = NVGPU_CHID;
	unsigned long i, bytes = count * 4;
	DWORD pf_t0 = 0;

	if(!gpu_submit_prep(count, bytes, out, async))
		return 0;
	if(nsub_verbose)
		dbg_printf("S> submit begin cnt=%lu m0=%08lX m1=%08lX ibput=%lu\n", count, methods[0],
		           count > 1 ? methods[1] : 0, g_ib_put);

	/* IB mode: place the command stream in the data region (wrap if needed),
	 * then post an indirect-buffer entry pointing at it and advance IB_PUT. */
	if(g_chan_put + bytes > NVGPU_PUSHBUF_SIZE)
	{
		/* 3122: queued kicks may still be fetching from the start of the region:
		 * let the pusher take everything before overwriting it */
		if(async && !gpu_pusher_drain(chid))
		{
			gpu_wedge_async(out, "wrap");
			return 0;
		}
		g_chan_put = 0;
	}
	pf_t0 = perf_tsc();
	for(i = 0; i < count; i++)
		NV_vram_wr32(NVGPU_PUSHBUF + g_chan_put + i * 4, methods[i]);
	out->put_off = NVGPU_PUSHBUF + g_chan_put;
	gpu_ib_post(NVGPU_VM_VRAM_BASE + NVGPU_PUSHBUF + g_chan_put, bytes);
	g_chan_put += bytes;
	{
		DWORD pf_t1 = perf_tsc();
		g_pf_n++; g_pf_dw += count; g_pf_copy += pf_t1 - pf_t0;
		gpu_perf_line();
	}
	return gpu_submit_done(out, async);
}

/* 3123: a command stream the shim already wrote into its GART ring (VM address
 * vm, count dwords): only the IB entry is written - no copy through BAR1. The
 * shim does not touch those dwords again before the kick's fence has passed. */
int NV_gpu_submit_ib(unsigned long vm, unsigned long count, nv_gpu_submit_t *out, int async)
{
	unsigned long bytes = count * 4;
	if(!gpu_submit_prep(count, bytes, out, async))
		return 0;
	if(vm < NVGPU_VM_GART_BASE || vm + bytes > NVGPU_VM_GART_BASE + (NV_GART_PAGES_MAX << 12) || (vm & 3UL))
	{
		dbg_printf("S> submit_ib REFUSED vm=%08lX cnt=%lu\n", vm, count);
		return 0;
	}
	if(nsub_verbose)
		dbg_printf("S> submit_ib cnt=%lu vm=%08lX ibput=%lu\n", count, vm, g_ib_put);
	out->put_off = vm;
	gpu_ib_post(vm, bytes);
	g_pf_n++; g_pf_dw += count;
	gpu_perf_line();
	return gpu_submit_done(out, async);
}

int NV_gpu_submit(unsigned long *methods, unsigned long count, nv_gpu_submit_t *out)
{
	return gpu_submit(methods, count, out, 0);
}

/* 3122: asynchronous submit - queue the stream and return; completion is
 * tracked by the caller's own fence write (shim) or OP_NV_GPU_IDLE */
int NV_gpu_submit_async(unsigned long *methods, unsigned long count, nv_gpu_submit_t *out)
{
	return gpu_submit(methods, count, out, 1);
}

int NV_gpu_idle(nv_gpu_submit_t *out)
{
	memset(out, 0, sizeof(*out));
	out->build = NV_BUILD;
	if(!g_chan_ready || g_gpu_wedged)
	{
		out->ok = g_chan_ready ? 0 : 1;
		out->wedged = g_gpu_wedged ? 1 : 0;
		return 1;
	}
	return gpu_idle_wait(out);
}

/* 3122: a process lets go of the channel (last handle closed): let its queued
 * work finish before its system-memory pages are freed under the GPU */
void NV_gpu_quiesce(void)
{
	nv_gpu_submit_t sb;
	memset(&sb, 0, sizeof(sb));          /* gpu_idle_wait counts traps in it */
	if(g_chan_ready && !g_gpu_wedged)
		(void)gpu_idle_wait(&sb);
}

/* Read up to 64 dwords of VRAM back to ring-3 (result readback for tests). */
int NV_gpu_vram_read(unsigned long offset, unsigned long count, nv_gpu_vread_t *out)
{
	unsigned long i;
	memset(out, 0, sizeof(*out));
	out->build = NV_BUILD;
	if(count > 64) count = 64;
	out->offset = offset;
	out->count  = count;
	for(i = 0; i < count; i++)
		out->data[i] = NV_vram_rd32(offset + i * 4);
	out->ok = 1;
	return 1;
}

int NV_gpu_2dfill(nv_gpu_2dfill_t *out) { return gpu_2dfill_core(out, 0); }
int NV_gpu_vmtest(nv_gpu_2dfill_t *out) { return gpu_2dfill_core(out, NVF_VM); }
int NV_gpu_fence (nv_gpu_2dfill_t *out) { return gpu_2dfill_core(out, NVF_FENCE); }
int NV_gpu_3dtest(nv_gpu_2dfill_t *out) { return gpu_2dfill_core(out, NVF_3D); }

/* ===================== M5.3c: bind an object at a caller's handle ============
 * The Mesa nouveau winsys creates channel objects with ITS OWN handles (vram
 * 0xbeef0201, gart 0xbeef0202, notifier 0xbeef0301, M2MF 0xbeef5039, 2D
 * 0xbeef502d, 3D 0xbeef5097). The shim's nouveau_object_new routes each here so
 * the persistent channel's RAMHT gains an entry for that handle. Graphics engine
 * classes (2D/M2MF/3D) get a small gfx-object instance (engine GR=1); everything
 * else (DMA/notifier) gets a VM-target ctxdma (engine 0). Instances come from a
 * bump area inside the channel's 1 MiB window. Additive - the fixed nv_chan_init
 * bindings (used by nvprobe gpu2d/submit) are untouched. */
static unsigned long g_obj_next = 0;

/* 3104: the handles the GL processes bound through NV_gpu_bind since the channel
 * was (re)built. 3103 asked the RAMHT whether a handle was "bound again", but
 * nv_chan_init pre-seeds the RAMHT with the VxD's OWN 0xbeef502d (the blitter's
 * 2D object), so Mesa's first 0xbeef502d of the very first process already
 * looked like a second process: the channel was rebuilt in the middle of the
 * screen setup, the object area restarted and the new 2D/3D/compute instances
 * overwrote the vram/gart/notifier ctxdmas bound just before -> the first 3D
 * submit hung PGRAPH (T61: gray nvsky window, Half-Life died in Mesa once the
 * shim heap filled with buffers no fence could ever retire). Only handles that
 * went through THIS function count now. */
#define NV_GL_HANDLES 32
static unsigned long g_gl_handles[NV_GL_HANDLES];
static int           g_gl_nh = 0;

static int gl_handle_seen(unsigned long handle)
{
	int i;
	for(i = 0; i < g_gl_nh; i++)
		if(g_gl_handles[i] == handle) return 1;
	return 0;
}

static int nv_class_is_gfx(unsigned long oclass)
{
	switch(oclass)
	{
	case 0x502dUL: case 0x5039UL: case 0x5097UL:
	case 0x8297UL: case 0x8597UL: case 0x8697UL:
	case 0x50c0UL: case 0x85c0UL:            /* 3089: COMPUTE runs on PGRAPH too */
		return 1;
	}
	return 0;
}

/* 3110: tear the live channel down so the next bind builds it from cold (PGRAPH
 * reset + context with the variant re-read, RAMIN/RAMHT/RAMFC, PFIFO, pushbuffer
 * and IB indices, object area, wedge and drain latches, bound-handle table). */
static void gpu_chan_restart(void)
{
	(void)gpu_wait(PGRAPH_STATUS, 0xffffffffUL, 0, 2000000UL);
	NV_wr32(PFIFO_CACHES, 0);
	g_chan_ready   = 0;
	g_gpu_wedged   = 0;
	g_drain_off    = 0;
	g_drain_logged = 0;
	g_nsub         = 0;
	g_obj_next     = NVGPU_OBJAREA;
	g_gl_nh        = 0;
}

/* 3110: ONE GL process owns the GPU channel at a time. The shim asks for it at
 * device_new (OP_NV_GPU_ACQUIRE, tag = the caller's ring-3 process from the
 * DIOCParams); the owner is released when that process closes its VxD handle
 * (DIOC_CLOSEHANDLE arrives at CloseHandle and at process exit, crash
 * included). A second GL process while the first lives is told "busy" and
 * Mesa falls back to llvmpipe in that process, instead of two processes
 * pushing into one channel (garbage, hangs). Needed once the hardware path
 * is the registry default for every OpenGL program (a 3D screensaver can
 * start while a game runs). A new owner gets a cold channel. */
static unsigned long g_gpu_owner = 0;

int NV_gpu_acquire(unsigned long tag, unsigned long *owner)
{
	if(owner) *owner = g_gpu_owner;
	if(g_gpu_owner && g_gpu_owner != tag)
	{
		dbg_printf("NV_gpu_acquire: tag %lX refused, channel owned by %lX\n", tag, g_gpu_owner);
		return 0;
	}
	if(g_gpu_owner != tag)
	{
		dbg_printf("NV_gpu_acquire: tag %lX takes the channel (was %lX, ready=%d)\n", tag, g_gpu_owner, g_chan_ready);
		g_gpu_owner = tag;
		if(!NV_clock_start())           /* 3135: fast clocks, before the program draws */
		{
			dbg_printf("NV_gpu_acquire: the GPU stays paused, no 3D until restart\n");
			g_gpu_owner = 0;
			if(owner) *owner = 0;
			return 0;
		}
		if(g_chan_ready) gpu_chan_restart();
	}
	return 1;
}

void NV_gpu_release(unsigned long tag)
{
	if(g_gpu_owner && g_gpu_owner == tag)
	{
		dbg_printf("NV_gpu_release: tag %lX closed its handle, channel free\n", tag);
		g_gpu_owner = 0;
		NV_clock_stop();                /* 3135: normal clocks, in a few seconds */
	}
}

/* 3117: the GPU channel and the GART pages belong to the process until its LAST
 * handle to this VxD closes. DIOCParams.tagProcess is per process, not per
 * handle (probed on the T61: two CreateFile handles of one process carry the
 * same tag), and a process can hold several: Mesa's shim keeps one for the
 * screen's lifetime while vmhal3d.dll opens its own in DLL_PROCESS_ATTACH and
 * closes it in DLL_PROCESS_DETACH. dxdiag unloads vmhal3d.dll after its
 * Direct3D 7 test, so releasing at every close freed the GART pages under the
 * live nouveau screen (its fence page among them) and the DirectX 8 test's first
 * kick read the fence through a dead mapping (mesa3d nv50_screen_fence_update,
 * access violation caught by the HAL; dxdiag then quit with code -1). nouveau
 * ties these resources to the open DRM file; with only a process tag on 9x,
 * counting the process's opens is the equivalent: released when the process
 * closes its last handle, which Windows does for every handle at exit. */
#define NV_PROC_MAX 64
static struct { unsigned long tag, opens; } g_proc[NV_PROC_MAX];

void NV_proc_open(unsigned long tag)
{
	int i, free_slot = -1;
	if(!tag) return;
	for(i = 0; i < NV_PROC_MAX; i++)
	{
		if(g_proc[i].opens && g_proc[i].tag == tag) { g_proc[i].opens++; return; }
		if(!g_proc[i].opens && free_slot < 0) free_slot = i;
	}
	if(free_slot >= 0) { g_proc[free_slot].tag = tag; g_proc[free_slot].opens = 1; }
	/* table full: that process is not counted and its first close releases (the 3115 rule) */
}

int NV_proc_close(unsigned long tag)
{
	int i;
	for(i = 0; i < NV_PROC_MAX; i++)
		if(g_proc[i].opens && g_proc[i].tag == tag)
		{
			if(--g_proc[i].opens) return 0;     /* the process still holds a handle */
			g_proc[i].tag = 0;
			return 1;
		}
	return 1;
}

int NV_gpu_bind(unsigned long handle, unsigned long oclass, nv_gpu_bind_t *out)
{
	unsigned long inst;

	memset(out, 0, sizeof(*out));
	out->build  = NV_BUILD;
	out->handle = handle;
	out->oclass = oclass;

	/* 3103: one channel per GL process, the way nouveau gives every process its own.
	 * Until now the channel built by the first GL program after boot lived on and
	 * every later program reused it (instances kept bumping, RAMHT got the same
	 * handles twice, the context, pusher and caches carried the dead process's
	 * state): on the T61 only the FIRST GL process after a boot ever rendered
	 * correctly - 3099's Half-Life, the first nvsky of 3100 and 3102 - and every
	 * second one (nvsky 800x600, Half-Life after nvsky) was garbage at 9 fps,
	 * whatever the context variant, which the registry could not even switch
	 * (read at channel creation = once per boot). Mesa binds the same handles in
	 * the same order in every process (0xbeef0201 first), so a handle that is
	 * already bound by a GL process (3104: tracked in g_gl_handles, NOT the RAMHT,
	 * which nv_chan_init pre-seeds with the VxD's own 0xbeef502d) means a new
	 * process: rebuild the channel from cold - PGRAPH reset + context (the variant
	 * is re-read), RAMIN/RAMHT/RAMFC, PFIFO, pushbuffer and IB indices, object
	 * area, wedge and drain latches. */
	if(g_chan_ready && gl_handle_seen(handle))
	{
		dbg_printf("NV_gpu_bind: handle %lX bound again -> new GL process, rebuilding the channel\n", handle);
		gpu_chan_restart();
	}
	if(!g_chan_ready)
	{
		out->ctxctl = nv_chan_init();
		if(!out->ctxctl) return 0;
		g_chan_ready = 1;
		g_chan_put   = 0;
		g_ib_put     = 0;
		g_gl_nh      = 0;
	}
	if(g_gl_nh < NV_GL_HANDLES) g_gl_handles[g_gl_nh++] = handle;
	if(g_obj_next < NVGPU_OBJAREA) g_obj_next = NVGPU_OBJAREA;

	inst = (g_obj_next + 0xffUL) & ~0xffUL;        /* 256-byte aligned instance */
	if(inst + 0x100UL > NVGPU_OBJAREA_END) return 0;   /* object area full */
	g_obj_next = inst + 0x100UL;
	out->inst  = inst;

	NV_vram_fill(inst, 0x100 / 4, 0);
	if(oclass == 0x80000002UL)
	{
		/* 3092: notifier object: a real linear ctxdma over a zeroed 4 KiB block
		 * in physical VRAM (nouveau's notifier). The VM-window ctxdma used
		 * before made M2MF's notify write land at VM address 0 (unmapped). */
		NV_vram_fill(NVGPU_NOTIFY, 0x1000 / 4, 0);
		gpu_ctxdma(inst, NVGPU_NOTIFY, 0x1000UL);
		gpu_ramht(handle, inst - NVGPU_RAMIN, 0);
		out->engine = 0;
	}
	else if(nv_class_is_gfx(oclass))
	{
		/* nv50 graphics object: obj[0]=class, obj[5]=0x00010000; engine GR=1 */
		NV_vram_wr32(inst + 0,  oclass);
		NV_vram_wr32(inst + 20, 0x00010000UL);
		gpu_ramht(handle, inst - NVGPU_RAMIN, 1);
		out->engine = 1;
	}
	else
	{
		/* VM-target ctxdma (covers the whole 1:1 VM window), engine 0 */
		NV_vram_wr32(inst + 0x00, 0x7fc00000UL | 0x3dUL);
		NV_vram_wr32(inst + 0x04, 0xffffffffUL);
		NV_vram_wr32(inst + 0x08, 0);
		NV_vram_wr32(inst + 0x0c, 0);
		NV_vram_wr32(inst + 0x10, 0);
		NV_vram_wr32(inst + 0x14, 0x00080000UL);
		gpu_ramht(handle, inst - NVGPU_RAMIN, 0);
		out->engine = 0;
	}
	out->ok = 1;
	dbg_printf("NV_gpu_bind: handle=%lX class=%lX -> inst=%lX engine=%lu\n",
		handle, oclass, inst, out->engine);
	return 1;
}
