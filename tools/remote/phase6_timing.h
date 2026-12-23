/* Private, single-render-thread build only. Included after shim_wait_seq().
 * A CPU clock observes the existing submission fences. No new GPU packets
 * are constructed here. All modes retain the original BO map and its wait.
 */
#pragma pack(push, 1)
struct p6_row {
    LARGE_INTEGER qpc, frequency;
    uint32_t tick_ms, width, height, frame, mode, draws, copies, bytes;
    uint32_t prepare, kick, drain, transfer, tail, wait_before, wait_copy;
    uint32_t boundary, marker, last, seen, flags, tsc;
#ifdef P6_BOTH
    uint32_t blit_prepare, blit_kick, blit_wait;
#endif
};
#pragma pack(pop)
static struct p6_row p6_rows[16];
static unsigned p6_frame, p6_pos, p6_stage;
static uint32_t p6_start, p6_prev, p6_submit, p6_seq;
#define P6 p6_rows[p6_pos]

static inline uint32_t p6_now(void)
{
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return lo;
}

static uint32_t p6_step(void)
{
    uint32_t t = p6_now(), delta = t - p6_prev;
    p6_prev = t;
    return delta;
}

void p6_draw(void) { ++P6.draws; }

void p6_begin(unsigned w, unsigned h)
{
    /* Each ordered pair occurs once per cycle including the wrap. */
    static const unsigned modes[] = {0,0,1,1,2,2,0,2,1};
    P6.frame = p6_frame++;
    P6.mode = modes[P6.frame % 9];
#ifdef P6_ENTRY
    P6.flags = 0x100; /* bits 0..7 errors, bit 8 location, bits 16..31 blits */
#endif
#ifdef P6_BOTH
    P6.flags |= 0x200; /* extended row with an additional fence in drained mode */
#endif
    P6.width = w;
    P6.height = h;
    p6_stage = 1;
    p6_start = p6_prev = p6_now();
}

/* Whenever the ordinary poll/spin loop sees progress, record the first
 * completion of the pre-copy submission. Flag a jump past that sequence
 * separately, since in that case the split is only an upper bound. */
static void p6_progress(void)
{
    if (p6_stage == 3 && P6.mode == 1 && !P6.seen && !shim_seq_busy(P6.marker)) {
        P6.boundary = p6_now() - p6_submit;
        P6.seen = g_seq_done == P6.marker ? 1 : 2;
    }
}

static void p6_waited(uint32_t since)
{
    if (p6_stage == 3)
        P6.wait_copy += p6_now() - since;
    else if (p6_stage)
        P6.wait_before += p6_now() - since;
}

#ifdef P6_ENTRY
void p6_blit(void)
{
    if (p6_stage) P6.flags += 1u << 16;
}

void p6_copy_size(unsigned bytes)
{
    if (!p6_stage) return;
    if (++P6.copies != 1) P6.flags |= 1;
    P6.bytes = bytes;
}
#endif

int p6_before(unsigned bytes)
{
    if (!p6_stage) return 0;
#ifdef P6_ENTRY
    if (p6_stage != 1) { P6.flags |= 1; return 0; }
    (void)bytes;
#else
    if (++P6.copies != 1) { P6.flags |= 1; return 0; }
    P6.bytes = bytes;
#endif
    P6.prepare = p6_step();
    p6_seq = g_seq_sub;
    p6_stage = 2;
    return P6.mode != 0;
}

void p6_after_kick(void)
{
    if (p6_stage != 2) return;
    P6.marker = g_seq_sub;
    if (P6.mode) {
        P6.kick = p6_step();
        if (g_async <= 0 || !P6.marker || g_gpu_dead) P6.flags |= 2;
        if (p6_seq == g_seq_sub) P6.flags |= 4; /* empty submission */
    }
    if (P6.mode == 2) {
        shim_wait_seq(P6.marker);
        P6.drain = p6_step();
        if (shim_seq_busy(P6.marker)) P6.flags |= 8;
    }
    p6_submit = p6_prev;
    p6_stage = 3;
    p6_progress();
}

#ifdef P6_BOTH
/* Only drain both boundaries on mode 2 frames. Modes 0 and 1 retain the
 * same command sequence as the independent entry measurement. */
static uint32_t p6_blit_start;
int p6_before_blit_kick(void)
{
    if (p6_stage != 3 || P6.mode != 2) return 0;
    p6_blit_start = p6_now();
    P6.blit_prepare = p6_blit_start - p6_submit;
    p6_seq = g_seq_sub;
    return 1;
}

void p6_after_blit_kick(void)
{
    uint32_t seq = g_seq_sub, start = p6_now();
    P6.blit_kick = start - p6_blit_start;
    if (seq == p6_seq || g_async <= 0 || !seq) P6.flags |= 64;
    shim_wait_seq(seq);
    P6.blit_wait = p6_now() - start;
    if (shim_seq_busy(seq)) P6.flags |= 128;
}
#endif

void p6_mapped(void)
{
    if (p6_stage != 3) return;
    p6_progress();
    P6.transfer = p6_step();
    P6.last = g_seq_sub;
    if (g_async <= 0 || g_gpu_dead || P6.last == P6.marker) P6.flags |= 16;
    p6_stage = 4;
}

void p6_end(void)
{
    if (!p6_stage) return;
    P6.tail = p6_step();
    P6.tsc = p6_prev;
    if (p6_stage != 4 || P6.tsc - p6_start !=
        P6.prepare + P6.kick + P6.drain + P6.transfer + P6.tail) P6.flags |= 32;
    p6_stage = 0;
    QueryPerformanceCounter(&P6.qpc);
    QueryPerformanceFrequency(&P6.frequency);
    P6.tick_ms = GetTickCount();
    if (++p6_pos == 16) {
        HANDLE log = CreateFileA("C:\\REMOTE\\p6frames.bin", GENERIC_WRITE,
            FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (log != INVALID_HANDLE_VALUE) {
            DWORD n;
            SetFilePointer(log, 0, NULL, FILE_END);
            WriteFile(log, p6_rows, sizeof(p6_rows), &n, NULL);
            CloseHandle(log);
        }
        p6_pos = 0;
        memset(p6_rows, 0, sizeof(p6_rows));
    }
}
#undef P6
