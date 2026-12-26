/* nv50_gpu.h - native G86 3D/2D engine bring-up (M5.x). See nv50_gpu.c. */
#ifndef NV50_GPU_H
#define NV50_GPU_H

/* OP_NV_GPU_GRINIT (0x500E) result: PGRAPH init + context-microcode upload. */
typedef struct nv_gpu_grinit
{
	unsigned long build;         /* NV_BUILD                                 */
	unsigned long ok;            /* 1 = ran to the end                       */
	unsigned long stage;         /* last stage reached (0..5)                */
	unsigned long units;         /* 0x1540 read now                          */
	unsigned long units_built;   /* 0x1540 the baked context was built for   */
	unsigned long ctxprog_len;   /* microcode length (dwords)                */
	unsigned long grctx_size;    /* per-channel context size (bytes)         */
	unsigned long pre_pmc,    post_pmc;
	unsigned long pre_ctxctl, post_ctxctl;
	unsigned long pre_intr,   post_intr;
	unsigned long pre_status, post_status;
	unsigned long ucode_rb[8];   /* first 8 microcode dwords read back       */
	unsigned long idle_loops;    /* spins waiting PGRAPH status -> 0          */
} nv_gpu_grinit_t;

int NV_gpu_grinit(nv_gpu_grinit_t *out);

/* OP_NV_GPU_CTXTEST (0x500F): build a channel + per-channel grctx and load it. */
typedef struct nv_gpu_ctxtest
{
	unsigned long build, ok, stage, loaded;
	unsigned long ramin, grctx, grctx_size, ctxvals, inst12;
	unsigned long pre_ctxctl, post_ctxctl, post_next;
	unsigned long pre_intr,   post_intr,   post_status;
	unsigned long idle_loops;
} nv_gpu_ctxtest_t;

int NV_gpu_ctxtest(nv_gpu_ctxtest_t *out);

/* OP_NV_GPU_2DFILL (0x5010): PFIFO channel + 2D engine fill a VRAM rectangle. */
typedef struct nv_gpu_2dfill
{
	unsigned long build, ok, stage, filled;
	unsigned long scratch, color, ctxctl, put_bytes;
	unsigned long get, put, pfifo_intr, pgraph_intr, pgraph_stat, idle_loops;
	unsigned long c1_get, c1_put, c1_push1, c1_dmast, caches, ctxtable;
	unsigned long dma_state, dma_push, dma_fetch, dma_inst, punk1700, ctxdma_rb, push_rb0, push_rb1;
	unsigned long gr_idle;
	unsigned long pre_px[1], px[3];
	unsigned long heap_addr, notified, notify[4];  /* M5.2b fence */
	unsigned long trap_status, trap_regs[5];        /* M5.4: PGRAPH 0x400108 + unit trap regs */
} nv_gpu_2dfill_t;

int NV_gpu_2dfill(nv_gpu_2dfill_t *out);
int NV_gpu_vmtest(nv_gpu_2dfill_t *out);  /* M5.2a: fill via a GPU VIRTUAL address */
int NV_gpu_fence (nv_gpu_2dfill_t *out);  /* M5.2b: VRAM heap + 2D-write fence stand-in */
int NV_gpu_3dtest(nv_gpu_2dfill_t *out);  /* M5.4: REAL NV84_3D QUERY_GET fence (3D engine) */

/* M5.3: persistent channel + ring-3 command submission */
typedef struct nv_gpu_submit
{
	unsigned long build, ok, ctxctl, put_off, gr_idle;
	unsigned long get, put, pfifo_intr, pgraph_intr, dma_state;
	unsigned long c1_push1, caches, c1_get, c1_put, ctxtable;
	unsigned long dma_push, push0, pull0, dma_get_rb;
	unsigned long wedged, idle_loops;   /* 3087: 1 = GPU latched dead (trap/timeout), poll iterations */
	unsigned long traps, trap_units;   /* 3091: PGRAPH traps recovered during this kick, OR of 0x400108 bits */
} nv_gpu_submit_t;

typedef struct nv_gpu_vread
{
	unsigned long build, ok, offset, count;
	unsigned long data[64];
} nv_gpu_vread_t;

int NV_gpu_submit(unsigned long *methods, unsigned long count, nv_gpu_submit_t *out);
int NV_gpu_submit_async(unsigned long *methods, unsigned long count, nv_gpu_submit_t *out);   /* 3122 */
int NV_gpu_idle(nv_gpu_submit_t *out);                                                          /* 3122 */
int NV_gpu_submit_ib(unsigned long vm, unsigned long count, nv_gpu_submit_t *out, int async);   /* 3123 */
void NV_gpu_quiesce(void);                                                                      /* 3122 */
int NV_gpu_vram_read(unsigned long offset, unsigned long count, nv_gpu_vread_t *out);

/* M5.3c: bind an object at a caller-chosen handle (Mesa's RAMHT handle set) */
typedef struct nv_gpu_bind
{
	unsigned long build, ok, handle, oclass, inst, engine, ctxctl;
} nv_gpu_bind_t;

int NV_gpu_bind(unsigned long handle, unsigned long oclass, nv_gpu_bind_t *out);
int NV_gpu_vmkind(unsigned long phys, unsigned long size, unsigned long kind);  /* 3091 */
/* 3115: GART (system-memory BOs through PDE 1 of the channel VM) */
typedef struct nv_gart_alloc
{
	unsigned long build, ok, lin, vmoff, npages, total_pages, used_pages;
} nv_gart_alloc_t;
int  NV_gart_alloc(unsigned long npages, unsigned long tag, nv_gart_alloc_t *out);
int  NV_gart_free(unsigned long lin, unsigned long tag);
void NV_gart_release(unsigned long tag);                      /* DIOC_CLOSEHANDLE */
int  NV_gart_kind(unsigned long vmoff, unsigned long size, unsigned long kind);
int NV_gpu_acquire(unsigned long tag, unsigned long *owner);   /* 3110: 1 = tag owns the channel, 0 = busy */
void NV_gpu_release(unsigned long tag);                        /* 3110: DIOC_CLOSEHANDLE of the owner */
void NV_proc_open(unsigned long tag);                          /* 3117: DIOC_OPEN */
int  NV_proc_close(unsigned long tag);                         /* 3117: DIOC_CLOSEHANDLE; 1 = that was the process's last handle */

/* 3135, nv50_clock.c: fast clocks while a program has the GPU */
int  NV_clock_start(void);                                     /* 0 = the GPU cannot be used until restart */
void NV_clock_stop(void);
void NV_clock_leave(int leaving);                              /* Windows ends or sleeps (1), or is back (0) */

#endif /* NV50_GPU_H */
