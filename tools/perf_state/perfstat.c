/* perfstat: read-only state and load of the T61's G86, on Win98 SE and XP.
 *
 *   perfstat snap FILE                 registers once
 *   perfstat busy DELAY SECONDS FILE   wait, then sample how busy the GPU is
 *
 * It never writes a register. Win98: only the VxD's OP_NV_RD32 (0x5001, reads
 * BAR0). XP: nvread.sys, a driver whose only request reads one listed register.
 * Every address is in perf_regs.h.
 * decode.py turns the files into clocks, voltage ID, timings and load.
 */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "perf_regs.h"

#define OP_NV_RD32    0x5001
#define PERIOD_MS     2
#define MAX_SECONDS   60
#define MAX_SAMPLES   (MAX_SECONDS * 1000 / PERIOD_MS)

/* Clocks, voltage ID and temperature, once a second in "busy", with the memory
 * timings read right after them: the middle level lasts only a few seconds. */
static const DWORD level_regs[] = { 0x4008, 0x400c, 0x4024, 0x402c, 0xe104, 0xe108, 0x20400,
    0x100220, 0x100224, 0x100228, 0x10022c, 0x100230, 0x100234, 0x100238, 0x10023c, 0x100240,
    0x1002c0, 0x1002c4 };
#define NLEVEL (sizeof(level_regs) / sizeof(level_regs[0]))

static DWORD status_at[MAX_SAMPLES], time_at[MAX_SAMPLES];
static struct { DWORD ms, value[NLEVEL]; } levels[MAX_SECONDS + 1];

/* --- register access ----------------------------------------------------- */

#ifdef PERFSTAT_FAKE
#include "fake_gpu.h"
#else
static HANDLE gpu = INVALID_HANDLE_VALUE;
static DWORD read_code;

static int rd32(DWORD reg, DWORD *value)
{
    DWORD request[2] = { reg, 1 }, got = 0;
    return DeviceIoControl(gpu, read_code, request, sizeof(request),
                           value, sizeof(*value), &got, NULL)
           && (!got || got == sizeof(*value));
}

static const char *open_gpu(void)
{
    OSVERSIONINFOA os = { sizeof(os), 0, 0, 0, 0, "" };
    if (!GetVersionExA(&os)) return "cannot tell the Windows version";
    if (os.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS) {
        read_code = OP_NV_RD32;
        gpu = CreateFileA("\\\\.\\nvmini.vxd", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
        return gpu == INVALID_HANDLE_VALUE ? "nvmini.vxd is not loaded" : NULL;
    }
    read_code = NVREAD_RD32;
    gpu = CreateFileA("\\\\.\\nvread", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    return gpu == INVALID_HANDLE_VALUE ? "nvread.sys is not loaded" : NULL;
}
#endif

/* --- commands ------------------------------------------------------------ */

static int snapshot(FILE *out)
{
    for (unsigned i = 0; i < NREGS; i++) {
        DWORD value;
        if (!rd32(regs[i], &value)) return 0;
        fprintf(out, "%08lX: %08lX\n", regs[i], value);
    }
    return 1;
}

static int read_level(unsigned n, DWORD ms)
{
    levels[n].ms = ms;
    for (unsigned i = 0; i < NLEVEL; i++)
        if (!rd32(level_regs[i], &levels[n].value[i])) return 0;
    return 1;
}

/* Results stay in memory until the end: no disk activity while sampling. */
static int busy(FILE *out, DWORD delay, DWORD seconds)
{
    LARGE_INTEGER hz, begin, now;
    unsigned n = 0, nlevel = 0;
    DWORD length = seconds * 1000, ms = 0;
    if (!QueryPerformanceFrequency(&hz)) return 0;
    Sleep(delay * 1000);
    timeBeginPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    QueryPerformanceCounter(&begin);
    int ok = 1;
    while (ok && n < MAX_SAMPLES) {
        QueryPerformanceCounter(&now);
        ms = (DWORD)((now.QuadPart - begin.QuadPart) * 1000 / hz.QuadPart);
        if (ms >= length) break;
        ok = rd32(PGRAPH_STATUS, &status_at[n]);
        time_at[n++] = (DWORD)((now.QuadPart - begin.QuadPart) * 1000000 / hz.QuadPart);
        if (ok && ms >= nlevel * 1000 && nlevel <= MAX_SECONDS) ok = read_level(nlevel++, ms);
        Sleep(PERIOD_MS);
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    timeEndPeriod(1);
    if (!ok) return 0;
    fprintf(out, "samples %u length_ms %lu\n", n, length);
    for (unsigned k = 0; k < nlevel; k++) {
        fprintf(out, "level ms=%lu", levels[k].ms);
        for (unsigned i = 0; i < NLEVEL; i++) fprintf(out, " %05lX=%08lX", level_regs[i], levels[k].value[i]);
        fputc('\n', out);
    }
    for (unsigned k = 0; k < n; k++) fprintf(out, "s %lu %08lX\n", time_at[k], status_at[k]);
    return 1;
}

static int usage(void)
{
    puts("perfstat snap FILE\nperfstat busy DELAY_S SECONDS FILE   (at most 60 s)\n"
         "Reads GPU registers only. Never writes one.");
    return 2;
}

int main(int argc, char **argv)
{
    int snap = argc == 3 && !strcmp(argv[1], "snap");
    int load = argc == 5 && !strcmp(argv[1], "busy");
    if (!snap && !load) return usage();
    int delay = load ? atoi(argv[2]) : 0, seconds = load ? atoi(argv[3]) : 1;
    if (delay < 0 || delay > 600 || seconds < 1 || seconds > MAX_SECONDS) return usage();

    const char *problem = open_gpu();
    if (problem) { printf("perfstat: %s\n", problem); return 3; }
    DWORD boot0;
    if (!rd32(PMC_BOOT_0, &boot0) || (boot0 & 0x1ff00000) != 0x08600000) {
        puts("perfstat: this is not a G86; nothing else was read");
        return 4;
    }
    FILE *out = fopen(argv[argc - 1], "wb");
    if (!out) { puts("perfstat: cannot create the file"); return 5; }
    fprintf(out, "perfstat 1 %s\n", argv[1]);
    int ok = snapshot(out);
    if (ok && load) ok = busy(out, delay, seconds);
    fputs(ok ? "end\n" : "failed\n", out);
    if (fclose(out)) ok = 0;
    puts(ok ? "perfstat: done" : "perfstat: a read failed; the file is incomplete");
    return ok ? 0 : 6;
}
