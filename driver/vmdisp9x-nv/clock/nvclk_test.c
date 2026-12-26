/* Runs nvclk_core.h against simulated registers: every allowed switch, every refusal. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned long reg[0x700000 / 4], waited; static unsigned long reg[0x700000 / 4], waited; static int writes, busy_after_pause, volt_stuck; static unsigned long log_reg[64], log_val[64];
static unsigned long rd32(unsigned long r) { return reg[r / 4]; }
static void wr32(unsigned long r, unsigned long v) { log_reg[writes] = r; log_val[writes++] = v;
    if (r == 0xe104) {      /* the pins follow the drive; bit 2 of each line is read-only */
        if (!volt_stuck) reg[r / 4] = (v & 0x33333333) | (v & 0x11111111) << 2 | (reg[r / 4] & 0x00044400);
        return;
    }
    reg[r / 4] = v; if (r == 0x2504 && busy_after_pause) reg[0x400700 / 4] = 1; }
static void wait_cycles(unsigned long n) { waited += n; }
static unsigned long tsc_low(void) { static unsigned long t; return t += 100000; }
#include "nvclk_core.h"
static void stock(void)     /* w0-desktop.txt, read on the T61 under Win98 */
{
    memset(reg, 0, sizeof(reg)); writes = 0; waited = 0; busy_after_pause = volt_stuck = 0; reg[0xe104 / 4] = 0x27266600; reg[0xe108 / 4] = 0x22a;
    reg[0] = 0x086900a2; reg[0xc040 / 4] = 0x2ee01b33; reg[0x4700 / 4] = 0x80000121; reg[0x4008 / 4] = 0x80016400; reg[0x400c / 4] = 0x1c05;
    reg[0x4020 / 4] = 0x80010000; reg[0x4024 / 4] = 0xb01; reg[0x4028 / 4] = 0xa0020000; reg[0x402c / 4] = 0x1602;
}
int main(void)
{
    static const unsigned long may[] = { 0x2504, 0xc040, 0x4020, 0x4024, 0x4028, 0x402c, 0xe104 };
    int moves = 0;
    for (unsigned a = 0; a < NVCLK_NPRESET; a++) for (unsigned b = 0; b < NVCLK_NPRESET; b++) {
        stock(); assert(nvclk_set(nvclk_presets[a].mhz) == NVCLK_OK); writes = 0; waited = 0;
        assert(nvclk_set(nvclk_presets[b].mhz) == NVCLK_OK && nvclk_current() == &nvclk_presets[b]);
        for (int i = 0; i < writes; i++) { int ok = 0; for (unsigned k = 0; k < 7; k++) ok |= log_reg[i] == may[k]; assert(ok); }
        /* the voltage is right, and is never low while a PLL runs above 275 MHz */
        assert(reg[0xe104 / 4] == (nvclk_presets[b].mhz == 275 ? 0x27266600 : 0x72266600));
        unsigned long volts = nvclk_presets[a].mhz == 275 ? 2 : 4, coef = nvclk_presets[a].nvpll_coef; int first = -1, last = -1;
        for (int i = 0; i < writes; i++) {
            if (log_reg[i] == 0xe104) { assert(log_val[i] >> 28 == 3 || log_val[i] >> 28 == 7 || log_val[i] >> 28 == 2 || log_val[i] >> 28 == 6); volts = log_val[i] >> 28 & 1 ? 4 : 2; }
            else { if (first < 0) first = i; last = i; }
            if (log_reg[i] == 0x402c) coef = log_val[i];
            assert(volts == 4 || coef == 0x1602);
        }
        if (nvclk_presets[a].nvpll_coef != nvclk_presets[b].nvpll_coef)     /* paused first, bypass before any PLL write, released last */
        {   int by = first + 1 + (log_reg[first + 1] == 0xe104);        /* the voltage may come in between */
            assert(log_reg[first] == 0x2504 && log_val[first] == 1 && log_reg[by] == 0xc040 && (log_val[by] & 0x1000b0) == 0x100080
                   && log_reg[last - 1 - (log_reg[last - 1] == 0xe104)] == 0xc040 && log_reg[last] == 0x2504 && log_val[last] == 0 && waited >= 540000); }
        else assert(first >= 0 && log_reg[first] == 0x2504 && log_val[first] == 1 && last > first && log_reg[last] == 0x2504 && log_val[last] == 0 && !reg[0x2504 / 4]);
        assert(reg[0x4008 / 4] == 0x80016400); moves++;
        /* PLL limits from the video BIOS: VCO 550-1100, input 25-75 MHz */
        unsigned long n = nvclk_presets[b].nvpll_coef >> 8, m = nvclk_presets[b].nvpll_coef & 255, p = nvclk_presets[b].nvpll >> 16 & 7;
        assert(100 / m >= 25 && 100 / m <= 75 && 100 * n / m >= 550 && 100 * n / m <= 1100 && (100 * n / m) >> p == nvclk_presets[b].mhz % 1000);
    }
    stock(); nvclk_set(400);        /* against XP's registers in GTA III, without the memory bits 14-15 */
    assert((reg[0xc040 / 4] & 0xffff3fff) == (0x2ee0dba3 & 0xffff3fff) && reg[0x4020 / 4] == 0x80000000 && reg[0x4024 / 4] == 0xb01
           && reg[0x4028 / 4] == 0xa0090000 && reg[0x402c / 4] == 0x1002 && reg[0xe104 / 4] == 0x72266600);
    nvclk_set(275); assert(reg[0xc040 / 4] == 0x2ee01b33 && reg[0x4020 / 4] == 0x80010000 && reg[0x4028 / 4] == 0xa0020000 && reg[0x402c / 4] == 0x1602);
    stock(); assert(nvclk_set(401) == NVCLK_PRESET && nvclk_set(0) == NVCLK_PRESET && !writes);
    stock(); reg[0] = 0x084700a2; assert(nvclk_set(300) == NVCLK_CHIP && !writes);
    stock(); reg[0x402c / 4] = 0x1702; assert(nvclk_set(300) == NVCLK_STATE && !writes);
    stock(); reg[0xc040 / 4] ^= 0x400000; assert(nvclk_set(300) == NVCLK_STATE && !writes);
    stock(); reg[0x4700 / 4] = 0x80000120; assert(nvclk_set(300) == NVCLK_STATE && !writes);
    stock(); reg[0x400700 / 4] = 1; assert(nvclk_set(300) == NVCLK_BUSY && writes == 2 && log_reg[0] == 0x2504 && log_reg[1] == 0x2504 && !reg[0x2504 / 4]);
    stock(); busy_after_pause = 1; assert(nvclk_set(300) == NVCLK_BUSY && writes == 2 && reg[0x2504 / 4] == 0 && reg[0x402c / 4] == 0x1602 && reg[0xe104 / 4] == 0x27266600);
    /* paused by somebody else: hands off. A voltage that dropped by itself: only the way to 275 is open */
    stock(); reg[0x2504 / 4] = 0x11; assert(nvclk_set(300) == NVCLK_BUSY && !writes);
    stock(); nvclk_set(400); reg[0xe104 / 4] = 0x27266600; assert(nvclk_set(350) == NVCLK_STATE); assert(nvclk_set(275) == NVCLK_OK && reg[0x402c / 4] == 0x1602 && reg[0xc040 / 4] == 0x2ee01b33 && !reg[0x2504 / 4]);
    stock(); volt_stuck = 1; assert(nvclk_set(400) == NVCLK_VOLTAGE && reg[0x402c / 4] == 0x1602 && reg[0xc040 / 4] == 0x2ee01b33);
    stock(); reg[0xe104 / 4] = 0x22266600; assert(nvclk_set(300) == NVCLK_STATE && !writes);
    stock(); reg[0xe108 / 4] = 0x27a; assert(nvclk_set(300) == NVCLK_STATE && !writes);
    /* memory at 600 MHz (nvstage step 8): the voltage never goes down, whatever is asked or fails, and bits 14-15 of 0xc040 stay */
    for (unsigned a = 0; a < NVCLK_NPRESET; a++) for (unsigned b = 0; b < NVCLK_NPRESET; b++) for (int fault = 0; fault < 3; fault++) {
        stock(); assert(nvclk_set(1275) == NVCLK_OK); reg[0x4008 / 4] = 0x8018e400; reg[0x400c / 4] = 0x2707; reg[0xc040 / 4] |= 0xc000;
        if (nvclk_presets[a].mhz != 275) assert(nvclk_set(nvclk_presets[a].mhz) == NVCLK_OK);
        writes = 0; if (fault == 1) busy_after_pause = 1; if (fault == 2) reg[0x400700 / 4] = 1;
        int rc = nvclk_set(nvclk_presets[b].mhz);
        if (!fault) assert(rc == (nvclk_presets[b].mhz == 275 ? NVCLK_VOLTAGE : NVCLK_OK));
        for (int i = 0; i < writes; i++) { assert(log_reg[i] != 0xe104); if (log_reg[i] == 0xc040) assert((log_val[i] & 0xc000) == 0xc000); }
        assert(reg[0xe104 / 4] == 0x72266600 && reg[0x4008 / 4] == 0x8018e400 && reg[0x400c / 4] == 0x2707); moves++;
    }
    /* back at 302 the voltage may go down again */
    stock(); nvclk_set(400); assert(nvclk_set(275) == NVCLK_OK && reg[0xe104 / 4] == 0x27266600);
    printf("%d switches and 12 refusals ok\n", moves); return 0;
}
