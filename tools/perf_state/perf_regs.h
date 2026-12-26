/* Every GPU register perfstat may read, and nothing else. The XP driver refuses
 * any other address. Shared by perfstat.c and nvread.c. */
#ifndef PERF_REGS_H
#define PERF_REGS_H

#define PMC_BOOT_0    0x000000u
#define PGRAPH_STATUS 0x400700u   /* bit 0: any graphics unit busy */

/* The 64 KiB blocks of BAR0 that hold them: all the XP driver maps. */
#define NVREAD_BLOCKS { 0x000000, 0x020000, 0x100000, 0x400000 }

/* Request: register, 1. Answer: its value. The driver has no other request. */
#define NVREAD_RD32 CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)

static const unsigned long regs[] = {
    PMC_BOOT_0, 0x101000,                                /* chip, straps       */
    0xc040, 0xe18c, 0xe81c, 0x4700,                      /* clock routing      */
    0x4008, 0x400c, 0x4020, 0x4024, 0x4028, 0x402c,      /* mem, shader, core  */
    0x4030, 0x4034,                                      /* video              */
    0xe100, 0xe104, 0xe108, 0xe28c,                      /* GPIO: voltage ID   */
    0x20008, 0x2000c, 0x20400,                           /* temperature        */
    0x100200, 0x100204, 0x10020c, 0x100210, 0x10021c,    /* memory controller  */
    0x100220, 0x100224, 0x100228, 0x10022c, 0x100230,    /* memory timings     */
    0x100234, 0x100238, 0x10023c, 0x100240,
    0x1002c0, 0x1002c4, 0x1002e0, 0x1002e4,              /* mode registers     */
    0x10053c, 0x1005a0, 0x1005a4,
    0x100710, 0x100714, 0x100718, 0x10071c,
    0x100760, 0x100764, 0x100780, 0x100784,              /* drive and delay:   */
    0x1007a0, 0x1007a4, 0x1007c0, 0x1007c4,              /* what the BIOS sets */
    0x1007e0, 0x1007e4, 0x100800, 0x100804,              /* for the high level */
    0x100820, 0x100824, 0x100840, 0x100844,
    0x100860, 0x100864, 0x100880, 0x100884,
    0x1009c0, 0x1009c4, 0x1009c8, 0x1009cc, 0x1009d0, 0x1009d4,
    0x1009d8, 0x1009dc, 0x1009e0, 0x1009e4, 0x1009e8, 0x1009ec,
    0x001540, 0x001308                                   /* units, sequencer   */
};
#define NREGS (sizeof(regs) / sizeof(regs[0]))

#endif
