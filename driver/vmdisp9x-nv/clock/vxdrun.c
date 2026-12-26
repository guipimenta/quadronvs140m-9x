/* vxdrun.exe NVBST.VXD NVBST.MAP PART (1 to 5): runs the compiled test driver (boosttest.c + nv50_clock.c) in a normal Windows
 * process (Wine), against the simulated GPU and a few simulated VMM services. It finds what boost_test.c cannot see:
 * wrong calls into Windows, a stack that does not fit, registers that are not kept.
 * int 20h, cli, in and out fault in a normal process; the GPU's registers are a page range without access rights.
 * rdtsc is replaced by an instruction that faults: all time is simulated, each look at the clock takes 5000 cycles. */
#include <windows.h>
#include <stdlib.h>
#define CYC 1795ul
#include "nvmem_sim.h"
static unsigned char *obj[2], *win; static unsigned osize[2]; static int bad, trace;
static DWORD step_reg = 0xffffffff; static int step_write;
static struct { DWORD due, proc, on; } tmo[8]; static DWORD conf_boost = 1, clock_ms, pci_address; static int conf_there;
static void fail(const char *s, DWORD v) { printf("PROBLEM: %s %08lx\n", s, v); fflush(stdout); if (++bad > 10) ExitProcess(1); }
static DWORD sim_rd(DWORD r) { if (r == 0x20400) return 74; return rd32(r); }
static void sim_wr(DWORD r, DWORD v) { if (r == 0xe104) v = (v & 0x33333333) | (v & 0x11111111) << 2 | (reg[r / 4] & 0x00044400); wr32(r, v); }

static DWORD service(DWORD id, CONTEXT *c, DWORD *a)            /* a = the arguments on the stack */
{
    switch (id) {
    case 63: return clock_ms;                                                           /* Get_System_Time */
    case 108: if (a[0] == 0xd0000000) return (DWORD)win; fail("map of another address", a[0]); return 0xffffffff;       /* _MapPhysToLinear */
    case 328: *(DWORD *)a[2] = 0x1234; return a[0] == 0x80000002 && !strcmp((char *)a[1], "Software\\vmdisp9x\\vesa") ? 0 : 2;
    case 329: return a[0] == 0x1234 ? 0 : 6;
    case 337: if (strcmp((char *)a[1], "ClockBoost") || !conf_there) return 2; *(DWORD *)a[3] = 4; *(DWORD *)a[4] = conf_boost; *(DWORD *)a[5] = 4; return 0;
    }
    fail("unknown service", id); (void)c; return 0;
}
static LONG CALLBACK handler(EXCEPTION_POINTERS *e)
{
    CONTEXT *c = e->ContextRecord; unsigned char *ip = (unsigned char *)c->Eip; DWORD code = e->ExceptionRecord->ExceptionCode, old;
    if (code == EXCEPTION_SINGLE_STEP && step_reg != 0xffffffff) {
        DWORD page = step_reg & ~0xfffu; if (step_write) sim_wr(step_reg, *(DWORD *)(win + step_reg));
        VirtualProtect(win + page, 4096, PAGE_NOACCESS, &old); step_reg = 0xffffffff; c->EFlags &= ~0x100; return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2 && ip[0] != 0xcd) {
        DWORD at = e->ExceptionRecord->ExceptionInformation[1] - (DWORD)win;
        if (at < 0x701000 && !(at & 3)) {
            VirtualProtect(win + (at & ~0xfffu), 4096, PAGE_READWRITE, &old);
            step_reg = at; step_write = e->ExceptionRecord->ExceptionInformation[0] == 1; if (!step_write) *(DWORD *)(win + at) = sim_rd(at);
            c->EFlags |= 0x100; return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    if (ip >= obj[0] && ip < obj[0] + osize[0]) {
        if (ip[0] == 0xcd && ip[1] == 0x20) {
            DWORD id = *(DWORD *)(ip + 2), n = id & 0x7fff, jump = id & 0x8000, *sp = (DWORD *)c->Esp; int i;
            if (id >> 16 != 1) fail("not a VMM service", id);
            if (trace) printf("    service %lu%s\n", n, jump ? " (jump)" : "");
            if (jump) { DWORD ret = sp[0];      /* the service returns by itself, to what is on the stack now */
                if (ret < (DWORD)obj[0] || ret >= (DWORD)obj[0] + osize[0]) { fail("a jump service returns to nowhere", ret); ExitProcess(1); }
                c->Eax = service(n, c, sp + 1); c->Eip = ret; c->Esp += 4; }
            else if (n == 60) {                      /* Set_Global_Time_Out: eax ms, edx data, esi procedure */
                if (c->Esi < (DWORD)obj[0] || c->Esi >= (DWORD)obj[0] + osize[0] || !c->Eax || c->Eax > 60000) fail("time-out with strange registers, esi", c->Esi);
                for (i = 0; i < 8 && tmo[i].on; i++) ; if (i == 8) { fail("too many time-outs", 0); i = 0; }
                tmo[i].on = 1; tmo[i].due = clock_ms + c->Eax; tmo[i].proc = c->Esi; c->Esi = 0x100 + i; c->Eip += 6; }
            else if (n == 62) {                      /* Cancel_Time_Out: esi handle */
                if (c->Esi < 0x100 || c->Esi >= 0x108 || !tmo[c->Esi - 0x100].on) fail("a time-out that is not there is cancelled", c->Esi); else tmo[c->Esi - 0x100].on = 0; c->Eip += 6; }
            else { fail("unknown service", id); c->Eip += 6; }
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (ip[0] == 0xcd && ip[1] == 0x31) { now += 5000; c->Eax = (DWORD)now; c->Edx = (DWORD)(now >> 32); c->Eip += 2; return EXCEPTION_CONTINUE_EXECUTION; }
        if (ip[0] == 0xfa || ip[0] == 0xfb) { c->Eip++; return EXCEPTION_CONTINUE_EXECUTION; }
        if (ip[0] == 0xef && (c->Edx & 0xffff) == 0xcf8) { pci_address = c->Eax; c->Eip++; return EXCEPTION_CONTINUE_EXECUTION; }
        if (ip[0] == 0xed && (c->Edx & 0xffff) == 0xcfc) { c->Eax = pci_address == 0x80010000 ? 0x042910de : pci_address == 0x80010010 ? 0xd0000000 : 0; c->Eip++; return EXCEPTION_CONTINUE_EXECUTION; }
        if (ip[0] == 0xec || ip[0] == 0xee) { puts("PROBLEM: the driver beeps (LOST)"); fflush(stdout); ExitProcess(3); }
    }
    printf("PROBLEM: exception %08lx at %08lx (code offset %lx) esp %08lx\n", code, c->Eip, c->Eip - (DWORD)obj[0], c->Esp); fflush(stdout); ExitProcess(2); return 0;
}

static unsigned char *load(const char *name, const char *map, DWORD *entry)
{
    static unsigned char f[200000]; FILE *h = fopen(name, "rb"); if (!h) return 0; fread(f, 1, sizeof f, h); fclose(h);
    unsigned char *le = f + *(DWORD *)(f + 0x3c); DWORD n = *(DWORD *)(le + 0x44), psize = *(DWORD *)(le + 0x28); if (n != 2) return 0;
    DWORD *o = (DWORD *)(le + *(DWORD *)(le + 0x40)), first[2], pages[2];
    for (int i = 0; i < 2; i++) { osize[i] = o[6 * i]; first[i] = o[6 * i + 3]; pages[i] = o[6 * i + 4]; obj[i] = VirtualAlloc(NULL, osize[i] + 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE); }
    DWORD total = *(DWORD *)(le + 0x14), last = *(DWORD *)(le + 0x2c); unsigned char *data = f + *(DWORD *)(le + 0x80);
    DWORD *fpt = (DWORD *)(le + *(DWORD *)(le + 0x68)); unsigned char *frt = le + *(DWORD *)(le + 0x6c); int fixups = 0;
    for (int i = 0; i < 2; i++) for (DWORD p = 0; p < pages[i]; p++) {
        DWORD k = first[i] + p, len = k == total ? last : psize; if (len > osize[i] - p * psize) len = osize[i] - p * psize; memcpy(obj[i] + p * psize, data + (k - 1) * psize, len); }
    for (int i = 0; i < 2; i++) for (DWORD p = 0; p < pages[i]; p++) {
        DWORD k = first[i] + p; unsigned char *r = frt + fpt[k - 1], *end = frt + fpt[k];
        while (r < end) {
            int src = r[0], fl = r[1], cnt = 1; short off = 0; if (src & 0x20) { cnt = r[2]; r += 3; } else { off = *(short *)(r + 2); r += 4; }
            if (fl & 3) { printf("PROBLEM: fixup kind %x\n", fl); return 0; }
            int to = r[0]; r++; DWORD at = fl & 0x10 ? *(DWORD *)r : *(WORD *)r; r += fl & 0x10 ? 4 : 2;
            for (int j = 0; j < cnt; j++) { if (src & 0x20) { off = *(short *)r; r += 2; } unsigned char *w = obj[i] + p * psize + off; DWORD v = (DWORD)obj[to - 1] + at;
                if ((src & 15) == 7) *(DWORD *)w = v; else if ((src & 15) == 8) *(DWORD *)w = v - (DWORD)w - 4; else { printf("PROBLEM: fixup type %x\n", src); return 0; } fixups++; }
        }
    }
    int clocks = 0; for (DWORD i = 0; i + 1 < osize[0]; i++) if (obj[0][i] == 0x0f && obj[0][i + 1] == 0x31) { obj[0][i] = 0xcd; clocks++; }
    char line[300]; unsigned s, a; h = fopen(map, "r"); while (h && fgets(line, 300, h)) { char *q = strstr(line, "NVBST_control"); if (q && sscanf(line, "%x:%x", &s, &a) == 2 && s == 1) *entry = (DWORD)obj[0] + a; } if (h) fclose(h);
    printf("loaded: %u + %u bytes, %d fixups, %d rdtsc, entry %lx\n", osize[0], osize[1], fixups, clocks, *entry - (DWORD)obj[0]); return obj[0];
}
static DWORD control;
/* calls with marked registers and looks whether they and the stack come back */
static DWORD guarded(DWORD proc, DWORD eax, DWORD ebx, DWORD esi, int all)
{
    static DWORD in[6], sp0, sp1, rb, rs, rd, rp, ra; in[0] = eax; in[1] = ebx; in[2] = esi; in[3] = proc; static DWORD keep[2];
    asm volatile("movl %%ebp, %[k]\n movl %%ebx, 4+%[k]\n movl %%esp, %[s0]\n movl %[i], %%eax\n movl 4+%[i], %%ebx\n movl 8+%[i], %%esi\n movl $0x5a5a0001, %%edi\n movl $0x5a5a0002, %%ebp\n movl $0x5a5a0003, %%ecx\n movl $0x5a5a0004, %%edx\n call *12+%[i]\n"
        "movl %%eax, %[a]\n movl %%ebx, %[b]\n movl %%esi, %[s]\n movl %%edi, %[d]\n movl %%ebp, %[p]\n movl %%esp, %[s1]\n movl %[s0], %%esp\n movl %[k], %%ebp\n movl 4+%[k], %%ebx\n"
        : [k] "=m" (keep), [s0] "=m" (sp0), [a] "=m" (ra), [b] "=m" (rb), [s] "=m" (rs), [d] "=m" (rd), [p] "=m" (rp), [s1] "=m" (sp1) : [i] "m" (in) : "eax", "ecx", "edx", "esi", "edi", "memory", "cc");
    if (sp1 != sp0) fail("the stack does not fit, off by", sp1 - sp0); if (rd != 0x5a5a0001 || rp != 0x5a5a0002) fail("edi or ebp changed", rd);
    if (all && (rb != ebx || rs != esi)) fail("ebx or esi changed", rb);
    return ra;
}
struct dioc { DWORD Internal1, VMHandle, Internal2, code, in, nin, out, nout, ret, ovl, hdev, tag; };
static DWORD ioctl(DWORD code, void *in, DWORD nin, void *out, DWORD nout)
{
    static struct dioc p; memset(&p, 0, sizeof p); p.code = code; p.in = (DWORD)in; p.nin = nin; p.out = (DWORD)out; p.nout = nout; p.tag = 0x777;
    return guarded(control, 0x23, 0xc0de0000, (DWORD)&p, 0);
}
static void pass(DWORD ms) { DWORD end = clock_ms + ms; for (;;) { int k = -1; for (int i = 0; i < 8; i++) if (tmo[i].on && tmo[i].due <= end && (k < 0 || tmo[i].due < tmo[k].due)) k = i; if (k < 0) break; clock_ms = tmo[k].due; tmo[k].on = 0; guarded(tmo[k].proc, 0, 0x11, 0x22, 1); } clock_ms = end; }
static int timers(void) { int n = 0; for (int i = 0; i < 8; i++) n += tmo[i].on; return n; }
static const char *state(void) { return reg[0x400c / 4] == 0x2707 && reg[0x402c / 4] == 0x1002 && reg[0xe104 / 4] >> 20 == 0x722 ? "FAST" : !memcmp(reg, good, 0x700000) ? "NORMAL" : reg[0x400c / 4] == 0x1c05 && reg[0x402c / 4] == 0x1602 && reg[0xe104 / 4] >> 20 == 0x272 ? "NORMAL" : "OTHER"; }
static void need(const char *s, const char *when) { printf("  %-46s %s, time-outs %d\n", when, state(), timers()); if (strcmp(s, state())) fail(when, 0); }
static void stock(void)
{
    F.hang_at = F.early_end = F.drop_op = F.swap_op = F.drop_write = -1; M.fb = M.acked = M.refresh = M.dll = 1; M.mr1 = 0x100218; stages = 1;
    static const DWORD v[][2] = { { 0, 0x086900a2 }, { 0x4008, 0x80016400 }, { 0x400c, 0x1c05 }, { 0x1002c4, 0x100218 }, { 0xc040, 0x2ee01b33 }, { 0x4020, 0x80010000 }, { 0x4024, 0xb01 }, { 0x4028, 0xa0020000 }, { 0x402c, 0x1602 }, { 0xe104, 0x27266600 }, { 0xe108, 0x22a }, { 0x100200, 0x01001800 },
        { 0x100210, 0x80003c3c }, { 0x611200, 0x31 }, { 0x1700, 0x7f0 }, { 0x100b0c, 0x80028 }, { 0x619f00, 9 }, { 0x1098, 0x214a0004 }, { 0x1304, 0x30201000 }, { 0x100220, 0x09162728 }, { 0x100224, 0x0c01080c }, { 0x100228, 0x0008080c }, { 0x10022c, 0x1e160909 }, { 0x100230, 0x28000808 },
        { 0x100234, 0x270c0c09 }, { 0x100238, 0x00320137 }, { 0x10023c, 0x04090202 }, { 0x100240, 0x110f0308 }, { 0x1002c0, 0x222 }, { 0x10053c, 0x1000 }, { 0x100710, 0x11 }, { 0x100714, 0x33122 }, { 0x100718, 0x100077 }, { 0x10071c, 0x22077 }, { 0x4700, 0x80000121 } };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) reg[v[i][0] / 4] = v[i][1]; for (int i = 0; i < 64; i++) reg[0x500 + i] = 0x7f7f0000 + i; memcpy(good, reg, sizeof reg);
}
int main(int argc, char **argv)
{
    static char log[4097]; DWORD out = 0, n, r[9]; if (argc < 3 || !load(argv[1], argv[2], &control) || !control) { puts("PROBLEM: not loaded"); return 1; }
    int part = argc > 3 ? atoi(argv[3]) : 0; trace = argc > 4; stock(); clock_ms = 25000; win = VirtualAlloc(NULL, 0x701000, MEM_COMMIT, PAGE_NOACCESS); now = 3000 * CYC;
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS); AddVectoredExceptionHandler(1, handler);
    if (setjmp(cpu_hangs)) { puts("PROBLEM: the CPU hangs in a read"); return 4; }
    if (ioctl(0, 0, 0, 0, 0)) fail("open", 0);
    if (ioctl(0x7006, 0, 0, r, sizeof r) || r[0] != 0x80016400) fail("reading the registers", r[0]);
    if (part == 1) { n = 3; if (ioctl(0x7010, &n, 4, &out, 4)) fail("timer test", 0); pass(7000); printf("  timer test done, time-outs %d\n", timers()); }
    if (part == 2) { static DWORD see[8]; if (ioctl(0x7011, 0, 0, see, 32) || see[2] || !see[4]) fail("display check, part", see[2]); for (n = 11; n <= 15; n++) { DWORD rc = ioctl(0x7010, &n, 4, &out, 4); printf("  step %lu: error %lu, result %ld\n", n, rc, (long)out); if (rc || out) fail("step", n); } need("NORMAL", "after the single steps"); }
    if (part == 3) for (int k = 0; k < 2; k++) { if (ioctl(0x7001, 0, 0, &out, 4) || out != 1) fail("start", out); need("FAST", "a program starts"); pass(60000); need("FAST", "a minute later"); ioctl(0x7002, 0, 0, 0, 0); pass(4000); need("FAST", "4 s after its end"); pass(3000); need("NORMAL", "7 s after its end"); }
    if (part == 4) { ioctl(0x7001, 0, 0, &out, 4); pass(9000); ioctl(0x7003, 0, 0, 0, 0); need("NORMAL", "Windows goes to sleep"); ioctl(0x7004, 0, 0, 0, 0); pass(8000); need("FAST", "and is back"); ioctl(0x7002, 0, 0, 0, 0); pass(6000); need("NORMAL", "the program ended"); }
    if (part == 5) { conf_there = 1; conf_boost = 0; if (ioctl(0x7001, 0, 0, &out, 4) || out != 1) fail("start", out); need("NORMAL", "ClockBoost=0: a program starts"); pass(60000); ioctl(0x7002, 0, 0, 0, 0); pass(9000); need("NORMAL", "ClockBoost=0: it ended"); if (started) fail("the memory was touched", started); }
    if (ioctl(0x7005, 0, 0, log, 4096)) fail("log", 0); fputs(log, stdout); if (rules) for (int i = 0; i < rules; i++) printf("PROBLEM: rule: %s\n", rule[i]);
    printf("done: %d problems\n", bad + rules); return bad + rules != 0;
}
