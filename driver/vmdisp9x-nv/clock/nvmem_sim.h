/* A simulated G86 for nvmem_test.c and nvreh_test.c: registers, the sequencer with its own decoder, the display,
 * and a GDDR3 model that notes every broken rule. Nothing here touches hardware.
 * What it can show: our order, our timings, our reaction to failures. What it cannot: how the real chip
 * behaves where the model is a guess (position counter, flags, unknown registers). */
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#ifndef CYC
#define CYC 2400ul                                      /* CPU cycles per microsecond */
#endif
static unsigned reg[0x701000 / 4], good[0x701000 / 4];
static unsigned long long now;                          /* CPU cycles */
static int verbose;

/* faults */
static struct { int blank_dead, cpu_blank_dead, fb_no_off, fb_no_on, hang_at, resume, early_end, no_start, ram_bad, pll_dead,
    flip, busy_late, mr1_dead, drop_op, swap_op, hang_escape, slip, stop_dead, pos_div, mr1_quiet, wreck, two_heads, start_delay, status2, run_stuck, pll_quiet, down_dead, pause_shows_run, vid_drop, drop_write, late_flip, status3, phase, no_mark, cpu_flag_frozen, no_ack, release_dead, line_stuck, cpu_flag_late, nostall, read_dead, unit, unbypass_dead, coef_flip, pll_gone; } F;
static int sim_blank = 802;                /* the line where the blank signal turns: 800 in modes that are scaled up to the panel */

/* the memory */
static struct { int fb, wrecked, acked, sleep, refresh, bypass, precharged, nrefresh, dll, dead, mr1, bypassed; unsigned long long coef_t, wake_t, dll_t, off_t, ref_t, stop_t; } M;
static char rule[64][80]; static int rules;
static void broke(const char *s) { for (int i = 0; i < rules; i++) if (!strcmp(rule[i], s)) return;
    if (rules < 64) snprintf(rule[rules++], 80, "%s", s); if (verbose) printf("      ! %s\n", s); }

/* the sequencer */
static struct { int run, main, pos, entry, waiting, flag, val, paused, op; unsigned data, addr; unsigned long long t; } Q;

static int blank(unsigned long long t) { return t / CYC / 16760 & 1; }      /* flips once per frame: t61/memlook/1.txt */
static double mhz(void) { unsigned c = reg[0x400c / 4]; if (F.pll_gone && M.bypassed && !M.bypass) return 0; if (F.pll_quiet && c == 0x2707) return 0; return M.bypass ? 100 : 108.0 * (c >> 8) / (c & 255) / (1 << (reg[0x4008 / 4] >> 16 & 7)); }
static double us(unsigned long long since) { return (double)(Q.t - since) / CYC; }

static int stages; static int hidden_damage; static unsigned long long shown_t, off_max;   /* nvstage_test.c: there the program turns the display on, and the GPU may run without a picture */
static void broke_if(int c, const char *s) { if (c) broke(s); }
static void seq_write(unsigned r, unsigned v)
{
    unsigned old = reg[r / 4];
    if (verbose) printf("      %8.1f us  %06x = %08x\n", (double)Q.t / CYC, r, v);
    if (r >= 0x100000 && r < 0x101000 && (M.fb || !M.acked)) broke("memory command while the controller is on");
    switch (r) {
    case 0x611200: if (stages && v == 0x3330) { broke_if(!M.fb || !M.acked, "display on before the controller"); shown_t = Q.t; reg[r / 4] = 0x31; return; }
        if (v != 0x3300) broke("display on by the program"); M.stop_t = Q.t; reg[r / 4] = 1; return;
    case 0x1002d4: if (v != 1) broke("precharge value"); if (M.sleep) broke("precharge while asleep"); M.precharged = 1; return;
    case 0x1002d0: if (v != 1) broke("refresh value"); if (!M.precharged || M.sleep) broke("refresh without precharge"); M.nrefresh++; return;
    case 0x100210: if (v & 0x7fffffff) broke("refresh control value"); M.refresh = v >> 31; M.ref_t = Q.t; if (M.refresh && M.sleep) broke("refresh on while asleep");
        reg[r / 4] = v; return;
    case 0x1002dc: if (v > 1) broke("sleep value");
        if (v && !M.sleep) { if (!M.precharged || M.nrefresh < 2) broke("sleep without precharge and two refreshes"); if (M.refresh) broke("sleep with refresh on"); }
        if (!v && M.sleep) { if (M.bypass && !F.unbypass_dead) broke("woken on the bypass clock"); if (us(M.coef_t) < 100) broke("woken before the PLL settled");
            M.wake_t = Q.t; M.dll = 0; M.precharged = stages; }     /* XP on the T61: no precharge after waking */
        M.sleep = v; break;
    case 0x4008: case 0x400c:
        if (F.pll_dead && r == 0x400c) return;
        if (F.coef_flip && r == 0x400c) v ^= 0x100;
        if (F.unbypass_dead && r == 0x4008 && !(v & 0x200)) return;
        if (!M.sleep) broke("clock changed while the memory is awake");
        if (r == 0x400c || ((v ^ old) & 0x7f0000)) { if (!M.bypass && !(r == 0x4008 && v & 0x200)) broke("PLL changed without bypass"); M.coef_t = Q.t; }
        if (r == 0x4008) { if (!(v & 0x80000000u)) broke("PLL off"); if ((v & 0x200) && (reg[0xc040 / 4] & 0xc000) != 0xc000) broke("bypass source not set"); M.bypass = v >> 9 & 1; M.bypassed |= M.bypass; }
        reg[r / 4] = v;
        if ((reg[0xe104 / 4] >> 20) != 0x722 && !M.bypass && mhz() > 400 && !(stages && F.vid_drop)) broke("fast without the voltage");
        return;
    case 0x1002c4: case 0x1002c0:
        if (M.sleep || !M.refresh || us(M.wake_t) < 12 || us(M.ref_t) < 12 || !M.precharged) broke("mode register too early");
        if (r == 0x1002c0 && (v & ~0x100u) != 0x222) broke("mode register 0 value"); if (r == 0x1002c4) { if (F.mr1_dead) return; if (!F.mr1_quiet) M.mr1 = v; }
        else if ((old & 0x100) && !(v & 0x100)) { M.dll = 1; M.dll_t = Q.t; }
        break;
    case 0x1700: if (v > 7) broke("marker value"); if (F.no_mark && v == 2) return; break;
    default: broke("unexpected register");
    }
    reg[r / 4] = v;
}
static void seq_flag(int f, int on)
{
    if (verbose) printf("      %8.1f us  controller %s\n", (double)Q.t / CYC, on ? "on" : "off");
    if (f != 0x10) { broke("unexpected flag"); return; }
    if (!on && stages) { if (Q.t % (16760 * CYC) > 30 * CYC || !blank(Q.t)) broke("memory off outside the blank"); if (!(reg[0x2504 / 4] & 1)) broke("memory off with the GPU not paused"); if (reg[0x100200 / 4] & 0x800) broke("100200 bit 11 set"); M.fb = M.acked = 0; M.off_t = Q.t; return; }
    if (!on) { if (reg[0x611200 / 4] != 1) broke("memory off while the display reads"); else if (us(M.stop_t) < 8) broke("display stopped too late");
        if (!(reg[0x2504 / 4] & 1)) broke("memory off with the GPU not paused"); if (reg[0x100200 / 4] & 0x800) broke("100200 bit 11 set"); M.fb = M.acked = 0; M.off_t = Q.t; return; }
    if (M.sleep) broke("on while asleep");
    if (!M.refresh) broke("on without refresh");
    if (M.bypass && !F.unbypass_dead) broke("on while bypassed");
    if (!M.dll || us(M.dll_t) < 40) broke("on before the memory's clock loop settled");
    /* without a clock, or on the bypass, M.dead below already says it */
    if ((!stages || (mhz() && !M.bypass)) && M.mr1 != (mhz() > 400 ? 0x1002b8 : 0x100218) && !(stages && (F.mr1_dead || F.mr1_quiet))) broke("mode register does not fit the clock");
    M.dead = !mhz() || (F.down_dead && mhz() < 400) || M.sleep || !M.refresh || M.bypass || !M.dll || us(M.dll_t) < 40 || M.mr1 != (mhz() > 400 ? 0x1002b8 : 0x100218);
    if (F.wreck && mhz() > 400) M.wrecked = 1;
    if (stages) { if (Q.t - M.off_t > off_max && !M.fb) off_max = Q.t - M.off_t;
        if (!M.fb && Q.t % (16760 * CYC) > 786 * CYC) reg[0x616308 / 4] |= 0x10;     /* the display ran out of data */
        if (!M.fb && us(M.off_t) > 8000) hidden_damage = 1; }   /* worst case: no refresh while the controller is off, damage the sample does not show */
    M.fb = 1; M.acked = 0; if (verbose) printf("      memory was out of use for %.1f us\n", us(M.off_t));
}
static int level(int f)
{
    if (f == 1) return F.blank_dead ? 0 : blank(Q.t);
    if (f == 0) return M.fb ? ((F.fb_no_on && M.wake_t) || F.fb_no_on == 2 ? 1 : 0) : F.fb_no_off ? 0 : us(M.off_t) >= 1;
    broke("unexpected wait"); return 0;
}
static unsigned char ram(int i) { return reg[0x1400 / 4 + i / 4] >> 8 * (i & 3); }
static int is_main(void) { if (stages) { for (int i = 0; i < 252; i++) if (ram(i) == 0xb0 && ram(i + 1) == 0x5f) return 1; return 0; }
    for (int i = 0; i < 252; i++) if (ram(i) == 0 && ram(i + 1) == 0x12 && ram(i + 2) == 0x61) return 1; return 0; }
static int any_program;                                 /* faults for the main program hit every program */
static int oplen(int c) { return c == 0xe2 || c == 0xe0 ? 5 : c == 0x42 || c == 0x40 || c == 0x5f ? 3 : 1; }
static void seq_to(unsigned long long t)               /* run the program up to this time */
{
    while (Q.run && !Q.paused && Q.t <= t) {
        int p = Q.pos, c;
        if (p > 255) { broke("ran past the end"); Q.run = 0; break; }
        if ((F.hang_at == p && Q.main) || (F.hang_escape && Q.entry == 1)) {
            if (F.resume && Q.t >= (unsigned long long)F.resume * CYC * 100) F.hang_at = -1; else { Q.t = t + 1; if (F.resume) { Q.t = (unsigned long long)F.resume * CYC * 100; if (Q.t > t) return; } else return; continue; } }
        if (F.early_end == p && Q.main) { Q.run = 0; break; }
        c = ram(p);
        if (c == 0x5f) { if (level(ram(p + 1)) != ram(p + 2)) { Q.waiting = 1; Q.t += CYC / 2; continue; } Q.waiting = 0; if (!ram(p + 1)) M.acked = 1; }
        Q.t += CYC / 20;
        if (c == 0x7f) { Q.run = 0; if (verbose) printf("      %8.1f us  end at %#x\n", (double)Q.t / CYC, p); break; }
        else if (c == 0xe2) Q.data = ram(p + 1) | ram(p + 2) << 8 | ram(p + 3) << 16 | (unsigned)ram(p + 4) << 24;
        else if (c == 0x42) Q.data = (Q.data & 0xffff0000u) | ram(p + 1) | ram(p + 2) << 8;
        else if (c == 0xe0 || c == 0x40) { Q.addr = c == 0xe0 ? (ram(p + 1) | ram(p + 2) << 8 | ram(p + 3) << 16 | (unsigned)ram(p + 4) << 24) : ((Q.addr & 0xffff0000u) | ram(p + 1) | ram(p + 2) << 8); seq_write(Q.addr, Q.data); }
        else if ((c & 0xe0) == 0xa0) seq_flag(c & 0x1f, 0);
        else if ((c & 0xe0) == 0xc0) seq_flag(c & 0x1f, 1);
        else if (c < 0x40) Q.t += ((unsigned long long)(c & 3) * CYC << 2 * (c >> 2)) * (F.unit ? F.unit : stages ? 277 : 100) / 100;   /* measured: t61/stage/2.txt */
        else if (c != 0x5f) broke("unknown opcode");
        Q.pos = p + oplen(c);
    }
    if (Q.t < t) Q.t = t;
}
static int touched_when_lost, started, cpu_writes; static unsigned long dropped;
static unsigned long tsc_low(void) { now += 50; return now & 0xfffffffful; }
static void wait_cycles(unsigned long n) { now += n; }
static jmp_buf cpu_hangs; static int hands_off, stalled; static double stall_us;
/* t61/stage/v3-3.txt: a CPU read of the GPU waits until the controller is on again. When it never is, the CPU hangs. */
static void stall(void)
{
    unsigned long long t = now;
    if (!stages || F.nostall || M.fb) return;
    stalled++;
    if (hands_off && us(M.off_t) < hands_off) broke("the CPU reads while the memory is asleep");
    if (F.read_dead) longjmp(cpu_hangs, 1);
    while (!M.fb) { now += CYC / 2; seq_to(now); if (now - t > 300000ull * CYC) longjmp(cpu_hangs, 1); }
    if ((double)(now - t) / CYC > stall_us) stall_us = (double)(now - t) / CYC;
}
static unsigned long rd32(unsigned long r)
{
    now += CYC / 2; seq_to(now); stall();
    if (r >= 0x700000) {
        if (mhz() > 400 && reg[0xe104 / 4] >> 20 != 0x722) broke("memory read at 600 with too little voltage");
        if (M.bypass) broke("memory read on the bypass clock");
        if (F.late_flip && mhz() > 400) { reg[0x100220 / 4] ^= 1; F.late_flip = 0; }
        if (!M.fb || !M.acked || M.sleep || (Q.run && !Q.paused)) broke("the CPU reads sleeping memory");
        unsigned x = reg[0x1700 / 4] * 2654435761u ^ (unsigned)r * 40503u;
        return (F.flip && mhz() > 400 && r == 0x700010) || M.dead || (M.wrecked && r == 0x700020) ? x ^ 4 : x;
    }
    if (r == 0x1308) return reg[r / 4] | ((Q.run && (!Q.paused || F.pause_shows_run)) || (F.run_stuck && Q.t > 4000 * CYC) ? F.status3 && Q.main ? 0x300 : 0x100 : F.status2 ? 0x200 : 0) | (((Q.waiting && Q.run ? Q.pos + 2 : Q.pos) / (F.pos_div ? F.pos_div : 1)) & 0xff);
    if (r == 0x1578 && F.cpu_flag_late && Q.main) return blank(now - F.cpu_flag_late * 1000ull * CYC) ? 2 : 0;
    if (r == 0x1578) return F.cpu_blank_dead || (F.cpu_flag_frozen && Q.main) ? 0 : (blank(now) ? F.two_heads ? 10 : 2 : 0) | (now / CYC / 22 & 1) << 2;
    if (r == 0x616340 && stages && F.line_stuck) return 0x39750000u;
    if (r == 0x616340 && stages) return (sim_blank + F.phase + (unsigned)(now % (16760 * CYC) * 806 / (16760 * CYC))) % 806 | 0x39750000u;
    return reg[r / 4];
}
static void wr32(unsigned long r, unsigned long v)
{
    now += CYC / 2; seq_to(now);
    if (!M.fb && stages && !F.nostall) broke("the CPU writes while the controller is off");
    if (!M.fb && r != 0x130c && r != 0x1700 && r != 0x2504) touched_when_lost = 1;
    if (cpu_writes++ == F.drop_write) { dropped = r; return; }
    if (r == 0x130c) {
        if (v == 2) { if (F.stop_dead == 1 || (F.stop_dead == 2 && Q.main)) return; if (F.slip && Q.run && Q.main) { F.hang_at = -1; F.blank_dead = 0; seq_to(now + F.slip * CYC / 2); } Q.paused = 1; if (verbose) printf("      %8.1f us  CPU stops it at %#x\n", (double)now / CYC, (int)Q.pos); return; }
        assert((v & 3) == 3);
        int e = v >> 2 & 3;
        Q.main = !e && (any_program || is_main()); started += Q.main; if ((F.vid_drop == 1 && !e) || (F.vid_drop == 2 && Q.main)) reg[0xe104 / 4] = 0x27266600;
        Q.entry = e; Q.pos = reg[0x1304 / 4] >> 8 * e & 255; Q.run = !F.no_start; Q.paused = Q.waiting = 0; Q.t = now + F.start_delay * CYC;
        if (verbose) printf("    start entry %d at %#x\n", e, Q.pos);
        if (Q.main && (F.drop_op >= 0 || F.swap_op >= 0)) {       /* mutate the loaded program */
            unsigned char b[256], o[256]; int at[128], n = 0, p = 0; for (int i = 0; i < 256; i++) b[i] = o[i] = ram(i);
            while (1) { at[n++] = p; if (b[p] == 0x7f) break; p += oplen(b[p]); }
            if (F.drop_op >= 0) { int k = F.drop_op; memset(o + at[k], 0, oplen(b[at[k]])); }
            else { int k = F.swap_op, a = at[k], l1 = oplen(b[a]), l2 = oplen(b[a + l1]); memcpy(o + a, b + a + l1, l2); memcpy(o + a + l2, b + a, l1); }
            for (int i = 0; i < 64; i++) reg[0x1400 / 4 + i] = o[4 * i] | o[4 * i + 1] << 8 | o[4 * i + 2] << 16 | (unsigned)o[4 * i + 3] << 24;
        }
        return;
    }
    if (r == 0x1400 + 40 && F.ram_bad) return;
    if (r == 0xc040 && M.bypass && (v & 0xc000) != 0xc000) broke("bypass source taken away while in use");
    if (r == 0x611200) broke_if(v != 0x3330 || !M.fb || !M.acked || M.sleep || M.dead || M.wrecked, "display on over a bad state");
    if (r == 0x2504 && !v) broke_if(!M.fb || !M.acked || M.sleep || M.dead || M.wrecked || (reg[0x611200 / 4] != 0x31 && !stages), "GPU resumed over a bad state");
    if (r == 0x2504 && stages) { if (!v && F.release_dead) return; if (v && !F.no_ack) v = 0x11; }
    if (r == 0x2504 && F.busy_late && v) reg[0x400700 / 4] = 1;
    reg[r / 4] = r == 0x611200 && v == 0x3330 ? 0x31 : (unsigned)v;
}
