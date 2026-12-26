/* Runs the rules of nv50_boost.h against the simulated GPU: programs that start, draw, end and crash, mode changes,
 * sleep, the end of Windows, heat, and every fault of the memory switch. "boost_test PART" with PART 0 to 9. */
#include <stdlib.h>
#define NVSTAGE_SPOTS 8
#include "nvmem_sim.h"
static unsigned long long busy_until, evo_until, vga_until;     /* the GPU draws, a mode change runs, a full-screen DOS box */
static unsigned game;                                           /* a program draws: every release starts new work, up to so many us */
static int temp = 74, cli, problems, frozen, alarm_on; static unsigned long long cli_since, cli_max;
static int broken;                                              /* the program in the GPU is damaged on purpose */
static void problem(const char *s) { if (problems++ < 12 && !broken) printf("PROBLEM: %s\n", s); }

static int differs;                                             /* the memory reads wrong at 600 */
static int fast_mem(void) { return reg[0x400c / 4] == 0x2707; }
static int volts(void) { return reg[0xe104 / 4] >> 20 == 0x722; }
static void nvstage_alarm(int on) { alarm_on = on; }
static int nvstage_may_write(unsigned long r, unsigned long v);
static int nvclk_may_write(unsigned long r, unsigned long v);
static unsigned long t_rd32(unsigned long r)
{
    if (r == 0x400700) { rd32(r); return reg[r / 4] | (now < busy_until); }
    if (r == 0x640000 && now < evo_until) return 0x40;
    if (r == 0x616340 && now < vga_until) return (rd32(r) & 0xffff) / 2;
    if (r == 0x20400) return temp;
    if (r == 0x700100 && differs && !reg[0x1700 / 4] && fast_mem()) return rd32(r) ^ 4;
    return rd32(r);
}
static void t_wr32(unsigned long r, unsigned long v)
{
    if (!cli) problem("a write with interrupts on");
    if (!nvstage_may_write(r, v) && !nvclk_may_write(r, v)) { printf("%06lx = %08lx: ", r, v); problem("not an allowed write"); }
    if (r == 0x2504 && !v && (reg[r / 4] & 1) && game) busy_until = now + rand() % game * CYC;
    if (r == 0xe104) { v = (v & 0x33333333) | (v & 0x11111111) << 2 | (reg[r / 4] & 0x00044400); if (fast_mem() && v >> 20 != 0x722) problem("less than 1.20 V with the memory at 600"); }
    if (r == 0x402c && v != 0x1602 && !volts()) problem("a faster core without 1.20 V");
    if ((r == 0x4028 || r == 0x402c || r == 0xc040) && t_rd32(0x400700) & 1) problem("clock changed while the GPU draws");
    wr32(r, v);
}
static unsigned long flags_off(void) { if (!cli++) cli_since = now; return 0; }
static void flags_back(unsigned long f) { (void)f; if (!--cli && now - cli_since > cli_max) cli_max = now - cli_since; }
static unsigned long long timer; static int says, verbose_says;
static void boost_timer(unsigned long ms) { timer = ms ? now + ms * 1000ull * CYC : 0; }
static void boost_say(const char *s, unsigned long v) { says++; if (cli) problem("log with interrupts off"); if (verbose_says) printf("    %9.3f s  %s %lu\n", now / CYC / 1e6, s, v); }
static jmp_buf stop;
static void boost_lost(void) { frozen = 1; longjmp(stop, 1); }
#define rd32 t_rd32
#define wr32 t_wr32
#include "nvstage_core.h"
#include "nvclk_core.h"
#include "nv50_boost.h"
#undef rd32
#undef wr32

static void stock(void)                                         /* as in nvstage_test.c, core at 275, 1.15 V */
{
    memset(reg, 0, sizeof reg); memset(&M, 0, sizeof M); memset(&Q, 0, sizeof Q); memset(&F, 0, sizeof F); memset(&boost, 0, sizeof boost); memset(&nvstage_found, 0, sizeof nvstage_found);
    F.hang_at = F.early_end = F.drop_op = F.swap_op = F.drop_write = -1; cpu_writes = rules = touched_when_lost = started = hidden_damage = stalled = any_program = 0; now = 3000 * CYC;
    busy_until = evo_until = vga_until = timer = 0; game = 0; temp = 74; cli = frozen = differs = 0; nvstage_fast = 0; cli_max = 0;
    M.fb = M.acked = M.refresh = M.dll = 1; M.mr1 = 0x100218; stages = 1;
    for (unsigned i = 0; i < sizeof nvmem_same / sizeof nvmem_same[0]; i++) reg[nvmem_same[i][0] / 4] = nvmem_same[i][2];
    reg[0] = 0x086900a2; reg[0x4008 / 4] = 0x80016400; reg[0x400c / 4] = 0x1c05; reg[0x1002c4 / 4] = 0x100218; reg[0xc040 / 4] = 0x2ee01b33;
    reg[0x4020 / 4] = 0x80010000; reg[0x4024 / 4] = 0xb01; reg[0x4028 / 4] = 0xa0020000; reg[0x402c / 4] = 0x1602;
    reg[0xe104 / 4] = 0x27266600; reg[0xe108 / 4] = 0x22a; reg[0x100200 / 4] = 0x01001800; reg[0x100210 / 4] = 0x80003c3c;
    reg[0x611200 / 4] = 0x31; reg[0x1700 / 4] = 0x7f0; reg[0x100b0c / 4] = 0x80028; reg[0x619f00 / 4] = 9;
    reg[0x1098 / 4] = 0x214a0004; reg[0x1304 / 4] = 0x30201000; for (int i = 0; i < 64; i++) reg[0x500 + i] = 0x7f7f0000 + i;
    memcpy(good, reg, sizeof reg);
}
static int normal(void)                                         /* every register as after the start, except what counts by itself */
{
    for (unsigned i = 0; i < sizeof reg / 4; i++)
        if (reg[i] != good[i] && i * 4 != 0x130c && i * 4 != 0x616308 && !(i * 4 == 0x100210 && !((reg[i] ^ good[i]) >> 31))) return 0;
    return 1;
}
static int is_fast(void) { return fast_mem() && reg[0x4008 / 4] == 0x8018e400 && reg[0x1002c4 / 4] == 0x1002b8 && reg[0x402c / 4] == 0x1002 && volts() && (reg[0xc040 / 4] & 0xc0b3) == 0xc0a3; }
static int runs(void) { return !reg[0x2504 / 4] && M.fb && M.acked && !M.sleep && !M.bypass && !M.dead && !M.wrecked; }
static void check(const char *when)                             /* between two events */
{
    char s[120];
#define NEED(c, t) if (!(c)) { snprintf(s, 120, "%s: %s", when, t); problem(s); }
    NEED(!cli, "interrupts are off") NEED(!rules || broken, rules ? rule[0] : "") NEED(!alarm_on, "the tone is on")
    NEED(runs() || boost.paused, "the GPU does not run") NEED(volts() || !fast_mem(), "voltage") NEED(volts() || reg[0x402c / 4] == 0x1602, "core voltage")
}
static void pass(double s) { unsigned long long end = now + (unsigned long long)(s * 1e6) * CYC; while (timer && timer <= end) { if (timer > now) now = timer; timer = 0; boost_tick(); check("tick"); } if (end > now) now = end; if (game) busy_until = now + rand() % game * CYC; }

/* one whole life with a fault: start, play, end. Returns 1 if the PC stopped with beeps */
static int life(int hang) {
    if (setjmp(stop)) return 1;
    if (setjmp(cpu_hangs)) return 2;
    int ok = boost_start(); check("start"); if (!ok && !boost.paused) problem("refused, but the GPU is not paused");
    if (ok && boost.paused) problem("given away although paused");
    game = 20000; pass(hang ? 40 : 60); boost_stop(); game = 0; check("stop"); pass(120);
    return 0;
}
int main(int argc, char **argv)
{
    int part = argc > 1 ? atoi(argv[1]) : 0; srand(part + 1); setvbuf(stdout, NULL, _IOLBF, 0);
    if (part == 0) {                                            /* the ordinary evening */
        verbose_says = 1;
        stock(); assert(boost_start() && is_fast()); check("start"); printf("  up took %.0f ms, longest without interrupts %.0f ms\n", now / CYC / 1e3 - 3, cli_max / CYC / 1e3);
        game = 15000; pass(600); assert(is_fast() && timer); boost_stop(); game = 0; assert(is_fast()); pass(4.5); assert(is_fast()); pass(2); assert(normal() && !timer);
        puts("  a launcher ends, the game starts within the 5 s: no switch in between");
        stock(); boost_start(); int s = started; boost_stop(); pass(3); boost_start(); assert(started == s && is_fast()); pass(30); assert(is_fast()); boost_stop(); pass(6); assert(normal());
        puts("  a game's mode, scaled up to the panel: set before it takes the GPU, gone before it lets go");
        stock(); sim_blank = 800; assert(boost_start() && is_fast()); check("scaled"); game = 15000; pass(60); assert(is_fast()); sim_blank = 802; pass(1); boost_stop(); game = 0; pass(6); assert(normal());
        stock(); boost_start(); sim_blank = 800; game = 15000; pass(60); boost_leave(1); assert(!fast_mem() && !volts() && !timer); boost_stop(); game = 0; assert(normal()); sim_blank = 802;
        puts("  a mode change right at the start: the way up comes 2 s later, while the game draws");
        stock(); evo_until = now + 900000ull * CYC; boost_start(); assert(!fast_mem() && runs()); game = 40000; pass(1.9); assert(!fast_mem()); pass(1); assert(is_fast()); check("late"); boost_stop(); game = 0; pass(6); assert(normal());
        puts("  a full-screen DOS box when the game ends: down as soon as it is gone");
        stock(); boost_start(); boost_stop(); vga_until = now + 60000000ull * CYC; pass(50); assert(is_fast()); pass(45); assert(normal());
        puts("  too hot: normal clocks in the middle of the game, fast again for the next one");
        stock(); boost_start(); game = 30000; pass(60); temp = 97; pass(4); assert(is_fast()); pass(12); assert(normal() || (!fast_mem() && !volts())); temp = 80; pass(100); assert(!fast_mem()); boost_stop(); game = 0; pass(6); assert(normal()); boost_start(); assert(is_fast());
        puts("  one hot reading alone changes nothing");
        stock(); boost_start(); pass(1); temp = 99; pass(5); temp = 80; pass(30); assert(is_fast());
        puts("  Windows ends with the game running; sleep and back");
        stock(); boost_start(); game = 20000; pass(9); boost_leave(1); assert(!fast_mem() && !volts() && !timer); boost_stop(); game = 0; assert(normal());
        stock(); boost_start(); game = 20000; pass(9); boost_leave(1); assert(!fast_mem() && !timer); boost_leave(0); pass(8); assert(is_fast()); boost_stop(); game = 0; pass(6); assert(normal());
        puts("  sleep took the power away and the BIOS set the GPU up again");
        stock(); boost_start(); int en = boost.want; boost.leaving = 1; stock(); boost.want = en; boost_leave(0); pass(8); assert(is_fast());
        puts("  switched off: nothing is touched");
        stock(); boost.off = 1; assert(boost_start() && normal() && !started); pass(30); boost_stop(); pass(30); assert(normal() && !started);
        puts("  another chip, or another memory setup");
        stock(); reg[0] = 0x084700a2; good[0] = reg[0]; assert(boost_start()); pass(30); boost_stop(); pass(30); assert(!fast_mem() && !started);
        stock(); reg[0x100220 / 4] ^= 1; good[0x100220 / 4] = reg[0x100220 / 4]; assert(boost_start() && boost.off); pass(30); boost_stop(); pass(30); assert(normal() && !started);
    } else if (part <= 5) {                                     /* random lives, no hardware faults */
        int up = 0, lives = 0;
        for (int n = 0; n < 60; n++) {
            stock(); int have = 0, away = 0;
            for (int e = 0; e < 40; e++) {
                int k = rand() % 12;
                if (k < 3 && !have && !away) { if (rand() % 2) sim_blank = 800; if (!boost_start()) problem("refused"); have = 1; game = rand() % 3 ? 1000 + rand() % 60000 : 0; lives++; }
                else if (k < 5 && have) { if (rand() % 3) sim_blank = 802; boost_stop(); have = 0; game = 0; }
                else if (k == 5) evo_until = now + rand() % 3000000 * (unsigned long long)CYC;
                else if (k == 6 && !(rand() % 3)) vga_until = now + rand() % 20000000 * (unsigned long long)CYC;
                else if (k == 7 && !(rand() % 4)) { boost_leave(1); away = 1; }
                else if (k == 8 && away) { boost_leave(0); away = 0; }
                else if (k == 9) temp = 70 + rand() % 30;
                check("event"); pass((rand() % 100) / 8.0); up += is_fast();
            }
            if (away) boost_leave(0); if (have) { if (rand() % 2) { temp = 74; boost_stop(); boost_start(); game = 5000; pass(60); if (!is_fast()) problem("a quiet game is not fast after a minute"); } boost_stop(); game = 0; }
            pass(120); if (!normal()) problem("not normal a minute after the last program"); if (timer) problem("a timer runs for nothing"); if (boost.off || boost.paused) problem("switched off without a fault");
        }
        printf("  %d program starts, fast after %d of the events, longest without interrupts %.0f ms\n", lives, up, cli_max / CYC / 1e3);
    } else {                                                    /* one hardware fault per life, from the first or the second program run on */
        static const char *what[] = { "nothing", "the program stops at a byte", "never off", "never on", "blank signal dead", "bad code RAM", "clock coefficient dead", "no clock at 600", "memory differs at 600",
            "mode register dead", "an instruction missing", "two swapped", "a CPU write lost", "voltage drops", "no clock at 302 on the way back", "two heads", "release dead", "the pause is not confirmed", "ends early", "does not start" };
        int count[20][6] = { { 0 } };
        for (int f = part - 6; f < 20; f += 4) for (int n = 0; n < 110; n++) {
            stock(); int late = n & 1, v = n / 2; sim_blank = n / 2 % 3 ? 802 : 800;
            if (late) { if (life(1)) problem("a fault-free life ended badly"); if (!normal()) problem("not normal before the fault"); started = 0; if (n & 2) { if (!boost_start()) problem("refused"); check("before"); game = 0; } }
            switch (f) { case 1: F.hang_at = v * 2; break; case 2: F.fb_no_off = 1; break; case 3: F.fb_no_on = 1 + v % 2; break; case 4: F.blank_dead = 1; break; case 5: F.ram_bad = 1; break; case 6: F.pll_dead = 1; break; case 7: F.pll_quiet = 1; break;
                case 8: differs = 1; break; case 9: F.mr1_dead = 1; break; case 10: F.drop_op = v % 50; break; case 11: F.swap_op = v % 45; break; case 12: F.drop_write = cpu_writes + v * 7; break; case 13: F.vid_drop = 1 + v % 2; break;
                case 14: F.down_dead = 1; break; case 15: F.two_heads = 1; break; case 16: F.release_dead = 1; break; case 17: F.no_ack = 1; break; case 18: F.early_end = v * 2; break; case 19: F.no_start = 1; break; }
            broken = f == 10 || f == 11; int p0 = problems, r = life(0);
            /* what may be: stopped with beeps, hung (tone), 3D refused, off until restart, or no difference */
            int k = r ? r : boost.paused ? 3 : boost.off ? 4 : is_fast() || fast_mem() ? 5 : 0; count[f][k]++;
            if (r) { if (!(reg[0x2504 / 4] & 1)) problem("stopped, but the GPU is not paused"); }
            else if (k != 3 && !runs()) problem("the GPU does not run at the end");
            else if (k == 0 && f != 12 && !normal()) problem("no fault seen, but not normal at the end");
            if (hidden_damage && !r) problem("damage nobody noticed");
            /* the GPU ran another program than the one checked byte by byte right before: only counted */
            if (broken) problems = p0;
            if (problems > p0) printf("    ^ fault \"%s\" value %d, from the %s\n", what[f], v, !late ? "start" : n & 2 ? "way down" : "second program");
            broken = 0; differs = 0;
        }
        printf("  %-34s %7s %7s %7s %7s %7s %7s\n", "fault, lives that ended", "as ever", "beeps", "hung", "no 3D", "off", "at 600");
        for (int f = part - 6; f < 20; f += 4) printf("  %-34s %7d %7d %7d %7d %7d %7d\n", what[f], count[f][0], count[f][1], count[f][2], count[f][3], count[f][4], count[f][5]);
    }
    printf("done part %d: %d problems\n", part, problems); return problems != 0;
}
