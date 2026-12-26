/* evotry.vxd <-> evotry.exe */
#define EVOTRY_RUN    0x7101
#define EVOTRY_WR     1
#define EVOTRY_MASK   2        /* reg = (reg & ~mask) | val */
#define EVOTRY_WAIT   3        /* until (reg & mask) == val, mask 0: just wait */
#define EVOTRY_WAITSV 4        /* the same, supervisor stages acknowledged meanwhile */
#define EVOTRY_COPY   5        /* reg = the register at mask */
#define EVOTRY_SEEN   400
typedef struct { unsigned long op, reg, mask, val, ms; } evotry_step_t;
typedef struct { unsigned long step, us, stat, intr, sv, vga, get; } evotry_seen_t;
typedef struct { unsigned long n, failed; evotry_seen_t seen[EVOTRY_SEEN]; } evotry_out_t;
