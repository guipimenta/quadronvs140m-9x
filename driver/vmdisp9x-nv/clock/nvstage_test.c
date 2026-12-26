/* Runs the nine steps of nvstage_core.h against the simulated GPU, with every fault. "-v" prints the normal runs. A digit, a or b
 * runs only that part (make stagetest runs them side by side). */
#include "nvmem_sim.h"
#include <stdlib.h>
static struct { int wreck, shown, around, stuck, keep_paused, window, step, evo, gap, late_dark, phase_gap, start_late, look_gap, stop_gap, look_late, flip, then_hang, then_end, once; } T;   /* faults of this test only */
static int line_reads; static int bad_write; static int alarm_on; static unsigned long spots = 8;     /* full sample only in the normal runs */
#define NVSTAGE_SPOTS spots
static int is_stage(void) { return is_main(); }         /* the step's program is loaded, not the rehearsal's */
static void nvstage_alarm(int on) { alarm_on = on; }
static unsigned long checked_tsc(void);
static int allowed(unsigned long r, unsigned long v)    /* written from the plan, not from nvstage_may_write */
{
    if (r == 0x1098 || r == 0x1304 || r == 0x130c || r == 0x1700 || (r >= 0x1400 && r <= 0x14fc && r % 4 == 0)) return 1;
    if (r == 0x2504) return v == 0 || v == 1;
    if (r == 0x100200) return v == 0x01001800 || v == 0x01001000;
    if (r == 0x100b0c) return v == 0x00080028 || v == 0x00080012;
    if (r == 0x619f00) return v == 9 || v == 1;
    if (r == 0xc040) return v == 0x2ee01b33 || v == 0x2ee0db33;
    return 0;
}
static int nvstage_may_write(unsigned long reg, unsigned long v);
static int around_back(void) { return reg[0x100200 / 4] == good[0x100200 / 4] && reg[0x100b0c / 4] == good[0x100b0c / 4] && reg[0x619f00 / 4] == good[0x619f00 / 4] && reg[0xc040 / 4] == good[0xc040 / 4]; }
/* what a memory read needs: the same, but at 600 MHz the bypass source stays selected */
static int at_600(void) { return reg[0x4008 / 4] == 0x8018e400 && reg[0x400c / 4] == 0x2707; }
static int around_fits(void)
{
    unsigned is = reg[0xc040 / 4]; int ok;
    reg[0xc040 / 4] = good[0xc040 / 4]; ok = around_back() && is == ((good[0xc040 / 4] & ~0xc000u) | (at_600() ? 0xc000 : 0)); reg[0xc040 / 4] = is;
    return ok;
}
/* the four clock registers as they must be, together, at 302 or at 600 */
static int clock_set(int fast) { return fast ? at_600() && reg[0x1002c4 / 4] == 0x1002b8 && (reg[0xc040 / 4] & 0xc000) == 0xc000 : reg[0x4008 / 4] == 0x80016400 && reg[0x400c / 4] == 0x1c05 && reg[0x1002c4 / 4] == 0x100218 && !(reg[0xc040 / 4] & 0xc000);
}
static unsigned long long look_at;
static void checked_wr32(unsigned long r, unsigned long v)
{
    if (r == 0x130c && v == 3 && is_stage() && T.then_hang) { if (started == 1) F.hang_at = T.then_hang - 1; else if (T.once) F.hang_at = -1; }    /* step 7's way down */
    if (r == 0x130c && v == 3 && is_stage() && T.then_end && started == 1) F.early_end = T.then_end - 1;
    if (r == 0x130c && v == 3 && is_stage()) look_at = now + (16760ull * 5 / 4 - 50) * CYC;      /* 0.05 ms before the last look */
    if (T.start_late && r == 0x130c && v == 3 && reg[0x100200 / 4] == 0x01001000) { now += (unsigned long long)T.start_late * 1000 * CYC; T.start_late = 0; }   /* the CPU is away right before the start */
    if (T.stop_gap && r == 0x130c && v == 2 && is_stage()) { now += (unsigned long long)T.stop_gap * 100 * CYC; T.stop_gap = 0; }     /* the CPU is away right before the stop, in 0.1 ms */
    if (!allowed(r, v) || !nvstage_may_write(r, v)) { bad_write++; printf("    bad write %06lx = %08lx\n", r, v); return; }
    if (T.around && r == (T.around == 1 ? 0x100200ul : T.around == 2 ? 0x100b0cul : T.around == 3 ? 0x619f00ul : 0xc040ul)) return;
    if (T.stuck && v == good[r / 4] && r == (T.stuck == 1 ? 0x100200ul : T.stuck == 2 ? 0x100b0cul : T.stuck == 3 ? 0x619f00ul : 0xc040ul)) return;     /* takes the new value, not the old one */
    if (r == 0x2504 && !v && !around_fits()) broke("GPU resumed before the three registers are back");
    /* the GPU may run at 302, or in steps 8 and 9 at 600; what a test case changed itself counts as before */
    if (r == 0x2504 && !v && !clock_set(0) && !(T.step >= 8 && clock_set(1)) && (T.step == 9 || memcmp(&reg[0x4008 / 4], &good[0x4008 / 4], 8) || reg[0x1002c4 / 4] != good[0x1002c4 / 4])) broke("GPU resumed with another clock");
    if (T.keep_paused && r == 0x2504 && !v) return;
    wr32(r, v);
}
static unsigned long checked_rd32(unsigned long r)
{
    if (T.wreck && M.off_t) M.wrecked = 1;
    if (T.flip && r == 0x700100 && !reg[0x1700 / 4] && mhz() > 400) return rd32(r) ^ 4;
    if (M.wrecked && M.fb && r == 0x700100 && !reg[0x1700 / 4]) return rd32(r) ^ 4;
    if (M.off_t && !M.fb && !alarm_on) broke("a read with the controller off and no tone");
    /* the CPU is away for 1 ms over a turn while it measures the frames, the first time or before the step */
    if (r == 0x616340 && T.phase_gap && is_stage() == (T.phase_gap == 2) && (int)(rd32(r) & 0xffff) > sim_blank - 6 && (int)(rd32(r) & 0xffff) < sim_blank && line_reads++ > 5) { now += 1000 * CYC; T.phase_gap = 0; }
    if (T.look_gap && r == 0x1308 && Q.main && Q.run && is_stage()) { now += (unsigned long long)T.look_gap * 100 * CYC; T.look_gap = 0; }       /* or right before the last look */
    if (T.gap && M.off_t && Q.main) { now += (unsigned long long)T.gap * 1000 * CYC; T.gap = 0; }         /* the CPU is away for some ms */
    if (T.late_dark && r == 0x616308 && now > M.off_t + 20000 * CYC && M.off_t) return 0x10;
    if (r >= 0x700000 && !around_fits()) broke("memory read before the three registers are back");
    if (T.evo && r == 0x640000 && (T.evo == 1 || is_stage())) return 0x40;
    if (T.window && r >= 0x700000) return rd32(r) + now;
    if (T.shown && r == 0x616308 && M.off_t) return 0x10;
    return rd32(r);
}
/* T.look_late: the CPU is away for some 0.1 ms just before the clock says that it is time for the last look */
static unsigned long checked_tsc(void)
{
    if (T.look_late && look_at && now > look_at) { now += (unsigned long long)T.look_late * 100 * CYC; T.look_late = 0; }
    return tsc_low();
}
#define wr32 checked_wr32
#define rd32 checked_rd32
#define tsc_low checked_tsc
#include "nvstage_core.h"
#undef wr32
#undef rd32
#undef tsc_low
static const char *names[] = { "OK", "CHIP", "ARG", "STATE", "BUSY", "DISPLAY", "SAMPLE", "AROUND", "LOAD", "REHEARSAL", "UNDONE", "SHOWN", "LEFTOVER", "LOST", "VOLTAGE", "WRONG", "HANG" };
#define NRC 17
static int go(int step);
#define HANG 16                                         /* the CPU hangs in a read, the tone stays: power off */

static void stock(void)                                 /* t61/memlook/1.txt */
{
    memset(reg, 0, sizeof reg); memset(&M, 0, sizeof M); memset(&Q, 0, sizeof Q); memset(&F, 0, sizeof F); memset(&T, 0, sizeof T);
    memset(&nvstage_found, 0, sizeof nvstage_found);
    F.hang_at = F.early_end = F.drop_op = F.swap_op = F.drop_write = -1; cpu_writes = rules = touched_when_lost = started = bad_write = hidden_damage = line_reads = alarm_on = stalled = 0; look_at = 0; stall_us = 0; now = 3000 * CYC;
    M.fb = M.acked = M.refresh = M.dll = 1; M.mr1 = 0x100218; any_program = 0; stages = 1;
    for (unsigned i = 0; i < sizeof nvmem_same / sizeof nvmem_same[0]; i++) reg[nvmem_same[i][0] / 4] = nvmem_same[i][2];
    reg[0] = 0x086900a2; reg[0x4008 / 4] = 0x80016400; reg[0x400c / 4] = 0x1c05; reg[0x1002c4 / 4] = 0x100218; reg[0xc040 / 4] = 0x2ee01b33;
    reg[0xe104 / 4] = 0x72266600; reg[0xe108 / 4] = 0x22a; reg[0x100200 / 4] = 0x01001800; reg[0x100210 / 4] = 0x80003c3c;
    reg[0x611200 / 4] = 0x31; reg[0x1700 / 4] = 0x7f0; reg[0x100b0c / 4] = 0x80028; reg[0x619f00 / 4] = 9;
    reg[0x1098 / 4] = 0x214a0004; reg[0x1304 / 4] = 0x30201000; for (int i = 0; i < 64; i++) reg[0x500 + i] = 0x7f7f0000 + i;
    memcpy(good, reg, sizeof reg);
}
static int program(int step) { return step == 8 ? NVSTAGE_UP : step == 9 ? NVSTAGE_DOWN : step; }
/* the state a step starts from: step 9 from what step 8 leaves */
static void begin(int step)
{
    stock(); if (step != 9) return;
    if (go(8)) { puts("step 8 failed, step 9 not tested"); exit(1); }
    cpu_writes = started = line_reads = any_program = 0; look_at = 0; stall_us = 0; M.off_t = M.stop_t = M.wake_t = M.coef_t = 0; M.bypassed = 0; memcpy(good, reg, sizeof reg);
}
static int go(int step)
{
    int unit = F.unit ? F.unit : 277, units = step == 3 ? 66 : step >= 4 ? 190 : 0;
    T.step = step; hands_off = units ? units * unit / 100 : 0; if (T.look_gap > 121) hands_off = 0;
    return setjmp(cpu_hangs) ? HANG : nvstage_go(step);
}

static int quiet;
static int wrong(int rc)                                /* what must hold after any outcome */
{
    int awake = M.fb && M.acked && !M.dead && !M.wrecked;
    if (rc != NVSTAGE_LOST && alarm_on != (rc == HANG)) { puts("    tone wrong"); return 1; }
    if (rules || bad_write || touched_when_lost) { if (!quiet) printf("    %s\n", rules ? rule[0] : bad_write ? "bad write" : "write while the controller is off"); return 1; }
    if (T.step == 1 && M.off_t) { puts("    step 1 touched the controller"); return 1; }
    if (rc == NVSTAGE_LEFTOVER && !(reg[0x2504 / 4] & 1)) { if (!quiet) puts("    GPU not paused"); return 1; }
    if (rc == HANG) return M.fb && !F.read_dead;
    if (rc == NVSTAGE_LEFTOVER && nvstage_fast)     /* stayed at 600: a complete state, paused */
        return !awake || !(reg[0x2504 / 4] & 1) || !clock_set(1);
    /* where it may end: at 600 after step 8 if all is well, after step 9 only if it is not */
    if (rc != NVSTAGE_LOST && nvstage_fast != (T.step == 8 ? rc == NVSTAGE_OK : T.step == 9 && rc != NVSTAGE_OK && rc != NVSTAGE_SHOWN && nvstage_fast)) { if (!quiet) puts("    ends at the wrong clock"); return 1; }
    if (rc != NVSTAGE_LOST && T.step >= 8 && started && !clock_set(nvstage_fast)) { if (!quiet) puts("    clock registers do not fit together"); return 1; }
    if (hidden_damage && rc != NVSTAGE_LOST) { if (!quiet) puts("    damage not noticed"); return 1; }
    if (rc == NVSTAGE_LOST) return T.step < 2 || !(reg[0x2504 / 4] & 1);     /* paused, nothing else claimed */
    if (!awake || reg[0x611200 / 4] != good[0x611200 / 4]) { if (!quiet) puts("    memory or display is not on"); return 1; }
    for (unsigned i = 0; i < sizeof reg / 4; i++) { unsigned r = i * 4;
        int own = r == 0x1098 || r == 0x1304 || r == 0x1700 || r == 0x2504 || (r >= 0x1400 && r < 0x1500);
        int around = r == 0x100200 || r == 0x100b0c || r == 0x619f00 || r == 0xc040;
        if (r == 0x130c || r == 0x400700 || (r == 0x616308 && (rc == NVSTAGE_SHOWN || rc == NVSTAGE_UNDONE || rc == NVSTAGE_LEFTOVER)) || (rc == NVSTAGE_LEFTOVER && own) || (rc == NVSTAGE_LEFTOVER && around) || reg[i] == good[i]) continue;
        if (T.step >= 8 && started && (r == 0x4008 || r == 0x400c || r == 0x1002c4 || (r == 0xc040 && !((reg[i] ^ good[i]) & ~0xc000u)))) continue;      /* looked at together, above */
        if (r == 0xe104 && F.vid_drop) continue;
        if (r == 0x100220 && T.step == 9 && rc == NVSTAGE_STATE) continue;      /* F.late_flip changed it before the step began, and the step refused */
        if (r == 0x100210 && !((reg[i] ^ good[i]) >> 31)) continue;     /* the low bits count by themselves, also on the T61 */
        if (!quiet) printf("    %06x: %08x, was %08x\n", r, reg[i], good[i]); return 1; }
    return rc != NVSTAGE_LEFTOVER && Q.run && !Q.paused;
}
static void tally(const char *what, const int *count, int bad)
{
    printf("  %-44s", what); for (int i = 0; i < NRC; i++) if (count[i]) printf(" %s %d", names[i], count[i]); printf("%s\n", bad ? "   <-- PROBLEMS" : "");
}
static int at[128];
static int ops(int e) { int n = 0; for (unsigned p = nvmem_u.entry[e]; ; p += oplen(nvmem_u.b[p])) { at[n++] = p; if (nvmem_u.b[p] == 0x7f) return n; } }

/* one instruction of the step's own program is the target, not the rehearsal's: is_main() looks for the display stop */
int main(int argc, char **argv)
{
    int fails = 0, rc, part = argc < 2 ? -1 : argv[1][0] >= '0' && argv[1][0] <= '9' ? argv[1][0] - '0' : argv[1][0] >= 'a' ? argv[1][0] - 'a' + 10 : -1; verbose = 0;
    if (argc > 1 && argv[1][0] && argv[1][1] == 's') sim_blank = 800;       /* the same in a game's mode */
#define PART(n) (part < 0 || part == (n))
    if (PART(0)) {
    for (int s = 1; s <= 9; s++) {
        spots = 8; begin(s); spots = 2048; if (argc > 1 && !strcmp(argv[1], "-v")) { printf("step %d\n", s); verbose = 1; }
        unsigned long long t0 = now; off_max = 0; rc = go(s); verbose = 0;
        printf("step %d: %s, interrupts off %.0f ms, controller off for %.0f us, longest read %.0f us, program %d bytes\n", s, names[rc], (double)(now - t0) / CYC / 1000, (double)off_max / CYC, stall_us, s > 1 ? (nvstage_build(program(s)), (int)nvmem_u.n) : 0);
        int bad = rc || wrong(rc) || started != (s > 1) + (s == 7) || !!M.off_t != (s > 1) || reg[0x616308 / 4] || (s > 2 && stalled) || (s > 2) != !!M.wake_t || (s > 4) != !!M.bypassed || (s > 5) != !!M.coef_t; fails += bad; if (bad) printf("   <-- PROBLEM %s\n", rules ? rule[0] : "");
    }
    spots = 8; off_max = 0;
    { stock(); for (int n = 1; n <= 13; n++) { int s = n <= 9 ? n : n % 2 ? 9 : 8; M.off_t = M.stop_t = 0; started = 0; rc = go(s); if (rc || wrong(rc)) { fails++; printf("in one session, step %d: %s  <-- PROBLEM\n", s, names[rc]); } } puts("all nine one after the other, 8 and 9 three times: done"); }

    puts("refusals and single faults, steps 1-9:");
#define CASE(set, w1, w2, w3) CASE7(set, w1, w2, w3, w3, w3, w3, w3)
#define CASE6(set, w1, w2, w3, w4, w5, w6) CASE7(set, w1, w2, w3, w4, w5, w6, w6)
#define ONLY7(set, w) CASE7(set, 0, 0, 0, 0, 0, 0, w)
#define CASE7(set, w1, w2, w3, w4, w5, w6, w7) CASE9(set, w1, w2, w3, w4, w5, w6, w7, w7, w7)
#define ONLY9(set, w7, w8, w9) CASE9(set, 0, 0, 0, 0, 0, 0, w7, w8, w9)
#define CASE9(set, w1, w2, w3, w4, w5, w6, w7, w8, w9) do { const int want[9] = { w1, w2, w3, w4, w5, w6, w7, w8, w9 }; printf("  %-44s", #set); for (int s = 1; s <= 9; s++) { begin(s); set; memcpy(good, reg, sizeof reg); rc = go(s); int none = rc >= NVSTAGE_CHIP && rc <= NVSTAGE_ARG && cpu_writes; \
    int bad = rc != want[s - 1] || none || wrong(rc); fails += bad; printf(" %s%s%s", names[rc], bad ? "<--PROBLEM " : "", bad && rules ? rule[0] : ""); } puts(""); } while (0)
#define ALL(set, w) CASE(set, w, w, w)
    ALL(reg[0] = 0x084700a2, NVSTAGE_CHIP); ALL(reg[0x4008 / 4] ^= 0x10000, NVSTAGE_STATE); ALL(reg[0x1002c0 / 4] = 0x232, NVSTAGE_STATE); ALL(reg[0x2504 / 4] = 1, NVSTAGE_STATE);
    ALL(reg[0x1308 / 4] = 0x100, NVSTAGE_STATE); ALL(reg[0x1304 / 4] = 0, NVSTAGE_STATE); CASE9(reg[0x616308 / 4] = 0x10, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_SHOWN); ALL(reg[0x610024 / 4] = 0x14, NVSTAGE_DISPLAY); ALL(F.phase = 38, NVSTAGE_DISPLAY); ALL(F.phase = 400, NVSTAGE_DISPLAY); ALL(F.phase = -10, NVSTAGE_DISPLAY); ALL(F.phase = 799 - sim_blank, NVSTAGE_DISPLAY); ALL(F.cpu_blank_dead = 1, NVSTAGE_DISPLAY); ALL(F.two_heads = 1, NVSTAGE_DISPLAY);
    ALL(reg[0x400700 / 4] = 1, NVSTAGE_BUSY); ALL(F.busy_late = 1, NVSTAGE_BUSY); ALL(F.no_ack = 1, NVSTAGE_BUSY); ALL(F.release_dead = 1, NVSTAGE_LEFTOVER); ALL((F.no_ack = 1, F.release_dead = 1), NVSTAGE_LEFTOVER); ALL(F.line_stuck = 1, NVSTAGE_DISPLAY);
    CASE(T.gap = 2, 0, 0, 0); CASE(T.gap = 9, 0, NVSTAGE_LOST, NVSTAGE_LOST); CASE(T.gap = 200, 0, NVSTAGE_LOST, NVSTAGE_LOST); CASE(T.late_dark = 1, 0, NVSTAGE_SHOWN, NVSTAGE_SHOWN); ALL(T.window = 1, NVSTAGE_SAMPLE);
    ALL(T.around = 1, NVSTAGE_AROUND); ALL(T.around = 2, NVSTAGE_AROUND); ALL(T.around = 3, NVSTAGE_AROUND); ALL(T.keep_paused = 1, NVSTAGE_LEFTOVER);
    CASE(T.stuck = 1, NVSTAGE_LEFTOVER, NVSTAGE_LOST, NVSTAGE_LOST); CASE(T.stuck = 2, NVSTAGE_LEFTOVER, NVSTAGE_LOST, NVSTAGE_LOST); CASE(T.stuck = 3, NVSTAGE_LEFTOVER, NVSTAGE_LOST, NVSTAGE_LOST);
    ALL(T.evo = 1, NVSTAGE_DISPLAY); CASE(T.evo = 2, 0, NVSTAGE_STATE, NVSTAGE_STATE);
    CASE(F.ram_bad = 1, 0, NVSTAGE_LOAD, NVSTAGE_LOAD); CASE(F.no_start = 1, 0, NVSTAGE_REHEARSAL, NVSTAGE_REHEARSAL); CASE(F.blank_dead = 1, 0, NVSTAGE_REHEARSAL, NVSTAGE_REHEARSAL);
    CASE(F.stop_dead = 1, 0, NVSTAGE_LEFTOVER, NVSTAGE_LEFTOVER); CASE(T.shown = 1, 0, NVSTAGE_SHOWN, NVSTAGE_SHOWN);
    CASE9(T.around = 4, NVSTAGE_AROUND, 0, 0, 0, NVSTAGE_AROUND, NVSTAGE_AROUND, NVSTAGE_AROUND, NVSTAGE_AROUND, NVSTAGE_LOST); CASE9(T.stuck = 4, NVSTAGE_LEFTOVER, 0, 0, 0, NVSTAGE_LOST, NVSTAGE_LOST, NVSTAGE_LOST, 0, 0);     /* 8 keeps the new value */
    /* the clock: stays on the bypass, another divider than written, no clock from the PLL afterwards */
    CASE6(F.unbypass_dead = 1, 0, 0, 0, 0, NVSTAGE_LOST, NVSTAGE_LOST); CASE6(F.coef_flip = 1, 0, 0, 0, 0, 0, NVSTAGE_LOST); CASE6(F.pll_gone = 1, 0, 0, 0, 0, NVSTAGE_LOST, NVSTAGE_LOST);
    /* step 7: no voltage; reads wrong at 600 only; contents gone; the voltage drops when the program starts (no read at 600 then);
     * the mode register or the divider is not taken; no clock at 600, or none after the way back; a timing register changes at 600 */
    ONLY7(reg[0xe104 / 4] = 0x27266600, NVSTAGE_VOLTAGE); ONLY7(reg[0xe108 / 4] = 0x26a, NVSTAGE_VOLTAGE); ONLY9(T.flip = 1, NVSTAGE_WRONG, NVSTAGE_WRONG, NVSTAGE_LOST); ONLY9(F.wreck = 1, NVSTAGE_LOST, NVSTAGE_LOST, 0); ONLY9(F.vid_drop = 2, NVSTAGE_WRONG, NVSTAGE_WRONG, 0); ONLY7(F.mr1_dead = 1, NVSTAGE_LOST);
    ONLY9(F.mr1_quiet = 1, NVSTAGE_WRONG, NVSTAGE_WRONG, NVSTAGE_LOST); ONLY7(F.pll_dead = 1, NVSTAGE_LOST); ONLY9(F.pll_quiet = 1, NVSTAGE_WRONG, NVSTAGE_WRONG, 0); CASE9(F.down_dead = 1, 0, NVSTAGE_LOST, NVSTAGE_LOST, NVSTAGE_LOST, NVSTAGE_LOST, NVSTAGE_LOST, NVSTAGE_LOST, 0, NVSTAGE_LOST); ONLY9(F.late_flip = 1, NVSTAGE_LEFTOVER, NVSTAGE_LEFTOVER, NVSTAGE_STATE);
    /* the way down hangs once before the controller goes off: tried again. Every time: stays at 600, paused */
    ONLY7((T.then_hang = 11, T.once = 1), NVSTAGE_OK); ONLY9(T.then_hang = 11, NVSTAGE_LEFTOVER, 0, 0);     /* 8 and 9 start one program, not two */
    /* the controller never confirms "off": reads may stall for ever or not */
    CASE(F.fb_no_off = 1, 0, HANG, HANG); CASE((F.fb_no_off = 1, F.nostall = 1), 0, NVSTAGE_UNDONE, NVSTAGE_LOST); CASE((F.fb_no_off = 1, F.nostall = 1, F.no_mark = 1), 0, NVSTAGE_LOST, NVSTAGE_LOST);
    
#define L NVSTAGE_LOST
    CASE9((F.fb_no_off = 1, F.nostall = 1, F.cpu_flag_frozen = 1), 0, NVSTAGE_UNDONE, L, L, L, L, L, L, NVSTAGE_DISPLAY); CASE9((F.fb_no_off = 1, F.nostall = 1, F.cpu_flag_late = 9), 0, NVSTAGE_UNDONE, L, L, L, L, L, L, NVSTAGE_DISPLAY);     /* in 9 the signal stands still from the beginning */
    CASE(F.nostall = 1, 0, 0, 0); CASE(F.read_dead = 1, 0, HANG, 0);       /* a read with the controller off never returns: steps 3 and 4 make none */
    /* delays as written, or longer than measured, together with reads that never return */
    CASE((F.unit = 100, F.read_dead = 1), 0, HANG, 0); CASE((F.unit = 300, F.read_dead = 1), 0, HANG, 0); CASE((F.unit = 400, F.read_dead = 1), 0, HANG, 0);
    CASE(F.unit = 100, 0, 0, 0); CASE(F.unit = 300, 0, 0, 0); CASE(F.unit = 400, 0, 0, 0);
    printf("  F.unit = 700, step 4 (longer than the blank): "); stock(); F.unit = 700; F.read_dead = 1; rc = go(4); { int bad = rc != NVSTAGE_SHOWN || wrong(rc); fails += bad; printf("%s%s\n", names[rc], bad ? "<--PROBLEM" : ""); }
    /* the CPU is away between looking at the clock and the last look, or before the stop */
    CASE(T.look_gap = 13, 0, 0, 0); CASE((T.look_gap = 13, F.read_dead = 1), 0, HANG, 0); CASE((T.look_gap = 120, F.read_dead = 1), 0, HANG, 0); CASE((T.look_late = 2, T.look_gap = 121, F.read_dead = 1), 0, HANG, 0); /* too late for the look: none is made, the second pause comes after the end and only takes too long */ CASE((T.look_late = 14, T.look_gap = 112, F.read_dead = 1), 0, HANG, NVSTAGE_LOST); CASE(T.look_gap = 127, 0, 0, 0); CASE(T.look_gap = 400, 0, NVSTAGE_LOST, NVSTAGE_LOST);
    puts("  away for 12.6 ms in that very moment, and reads that never return:"); CASE((T.look_gap = 126, F.read_dead = 1), 0, HANG, HANG);
    CASE((F.early_end = 5, T.stop_gap = 40), 0, NVSTAGE_UNDONE, NVSTAGE_UNDONE); CASE((F.early_end = 5, T.stop_gap = 140), 0, NVSTAGE_LOST, NVSTAGE_LOST); CASE((F.early_end = 5, T.stop_gap = 3), 0, NVSTAGE_UNDONE, NVSTAGE_UNDONE);
    CASE(F.fb_no_on = 2, 0, NVSTAGE_LOST, NVSTAGE_LOST); CASE(T.wreck = 1, 0, NVSTAGE_LOST, NVSTAGE_LOST);
    CASE(F.no_mark = 1, 0, 0, 0); CASE9(F.cpu_flag_frozen = 1, 0, NVSTAGE_SHOWN, NVSTAGE_SHOWN, NVSTAGE_SHOWN, NVSTAGE_SHOWN, NVSTAGE_SHOWN, NVSTAGE_LEFTOVER, NVSTAGE_LEFTOVER, NVSTAGE_DISPLAY);     /* rightly: the signal stands still afterwards. Step 7 then has no moment to go down in: stays at 600, paused, restart */
    CASE(T.phase_gap = 1, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY, NVSTAGE_DISPLAY); CASE9(T.phase_gap = 2, 0, NVSTAGE_STATE, NVSTAGE_STATE, NVSTAGE_STATE, NVSTAGE_STATE, NVSTAGE_STATE, NVSTAGE_STATE, NVSTAGE_STATE, 0);     /* the way down is tried again, here and below */
    CASE(T.start_late = 10, 0, 0, 0); CASE(T.start_late = 20, 0, 0, 0); CASE(T.start_late = 33, 0, 0, 0); CASE9(T.start_late = 40, 0, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, 0); CASE9(T.start_late = 66, 0, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, 0); CASE9(T.start_late = 100, 0, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, NVSTAGE_UNDONE, 0);
    stock(); rc = go(0); fails += rc != NVSTAGE_ARG || cpu_writes; stock(); rc = go(10); fails += rc != NVSTAGE_ARG || cpu_writes;

    }
    quiet = 1;
    for (int s = 2; s <= 9; s++) {
        if (!PART(s < 8 ? s - 1 : s + 2)) continue;
        printf("step %d: its program disturbed, or one CPU write ignored:\n", s);
        char what[80]; int m, w[128], total;
        nvstage_build(program(s)); m = ops(0); memcpy(w, at, sizeof w);
        for (int kind = 0; kind < 6; kind++) {
            static const char *const K[] = { "hang", "early end", "hang, way back hangs too", "hang, cannot be stopped", "hang, reads go on", "early end, reads go on" };
            int count[NRC] = { 0 }, bad = 0;
            for (int k = 0; k < m; k++) {
                begin(s); if (kind == 1 || kind == 5) F.early_end = w[k]; else F.hang_at = w[k]; if (kind > 3) F.nostall = 1;
                if (kind == 2) F.hang_escape = 1; if (kind == 3) F.stop_dead = 2;
                rc = go(s); count[rc]++;
                int b = wrong(rc) || (rc == NVSTAGE_OK && !((kind == 1 || kind == 5) && k == m - 1));
                if (b) { bad++; printf("     step %d %s at %d (%02x): %s %s\n", s, K[kind], w[k], nvmem_u.b[w[k]], names[rc], rules ? rule[0] : ""); } }
            snprintf(what, sizeof what, "step %d %s, %d runs", s, K[kind], m); tally(what, count, bad); fails += bad; }
        begin(s); go(s); total = cpu_writes;
        int count[NRC] = { 0 }, bad = 0;
        for (int k = 0; k < total; k++) { begin(s); F.drop_write = k; rc = go(s); count[rc]++; if (wrong(rc)) { bad++; printf("     step %d write %d (%05lx) ignored: %s %s\n", s, k, dropped, names[rc], rules ? rule[0] : ""); } }
        snprintf(what, sizeof what, "step %d one CPU write ignored, %d runs", s, total); tally(what, count, bad); fails += bad;
    }
    if (PART(7)) {
        printf("step 7, the way down disturbed:\n"); int w[128], m;
        for (int kind = 0; kind < 4; kind++) {
            static const char *const K[] = { "hang", "early end", "hang, reads go on", "hang once" };
            int count[NRC] = { 0 }, bad = 0; char what[80];
            stock(); nvstage_build(NVSTAGE_DOWN); m = ops(0); memcpy(w, at, sizeof w);
            for (int k = 0; k < m; k++) {
                stock(); if (kind == 1) T.then_end = w[k] + 1; else T.then_hang = w[k] + 1; if (kind == 2) F.nostall = 1; if (kind == 3) T.once = 1;
                rc = go(7); count[rc]++;
                int b = wrong(rc) || (rc == NVSTAGE_OK && !(kind == 1 && k == m - 1) && kind != 3);
                if (b) { bad++; printf("     way down %s at %d: %s %s\n", K[kind], w[k], names[rc], rules ? rule[0] : ""); } }
            snprintf(what, sizeof what, "way down %s, %d runs", K[kind], m); tally(what, count, bad); fails += bad; }
    }
    if (PART(8)) { int count[NRC] = { 0 }, bad = 0, total; stock(); go(1); total = cpu_writes; for (int k = 0; k < total; k++) { stock(); F.drop_write = k; rc = go(1); count[rc]++; if (wrong(rc)) { bad++; printf("     step 1 write %d (%05lx) ignored: %s %s\n", k, dropped, names[rc], rules ? rule[0] : ""); } }
      tally("step 1 one CPU write ignored", count, bad); fails += bad; }

    /* the check of the loaded program: accepts exactly what the builder makes, and no one-bit change of it */
    if (PART(9)) for (int s = 2; s <= 8; s++) { int let = 0, same;
        for (int i = -1; i < 2048; i++) { stock(); nvstage_build(s); unsigned len = nvmem_u.n, e = nvmem_u.entry[1] << 8 | len << 16 | len << 24; while (nvmem_u.n < 256) nvmem_byte(0x7f); if (i >= 0) nvmem_u.b[i / 8] ^= 1 << i % 8;
            reg[0x1304 / 4] = e; for (int j = 0; j < 64; j++) reg[0x500 + j] = nvmem_u.b[4 * j] | nvmem_u.b[4 * j + 1] << 8 | nvmem_u.b[4 * j + 2] << 16 | (unsigned)nvmem_u.b[4 * j + 3] << 24;
            if (i < 0) same = nvstage_program_ok(s); else let += nvstage_program_ok(s); }
        printf("  step %d: program %s, 2048 one-bit changes, %d accepted\n", s, same ? "as written out" : "DIFFERS", let); fails += let || !same; }
    printf("longest time with the controller off before it was turned on again: %.2f ms\n", (double)off_max / CYC / 1000);
    puts(fails ? "PROBLEMS FOUND" : "done"); return fails != 0;
}
