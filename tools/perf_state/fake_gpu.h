/* Test stand-in for the GPU: registers from a file, and a busy bit that is on
 * for FAKE_BUSY percent of every 10 ms. Only in the test build. */
static struct { DWORD reg, value; } fake[256];
static unsigned nfake;
static int fake_percent;

static const char *open_gpu(void)
{
    const char *path = getenv("FAKE_REGS"), *percent = getenv("FAKE_BUSY");
    FILE *in = path ? fopen(path, "r") : NULL;
    if (!in) return "FAKE_REGS missing";
    while (nfake < 256 && fscanf(in, "%lx: %lx", &fake[nfake].reg, &fake[nfake].value) == 2) nfake++;
    fclose(in);
    fake_percent = percent ? atoi(percent) : 0;
    return NULL;
}

static int rd32(DWORD reg, DWORD *value)
{
    if (reg == PGRAPH_STATUS) {
        LARGE_INTEGER now, hz;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&hz);
        DWORD us = (DWORD)(now.QuadPart * 1000000 / hz.QuadPart % 10000);
        *value = us < (DWORD)fake_percent * 100 ? 0x01000001 : 0;
        return 1;
    }
    for (unsigned i = 0; i < nfake; i++)
        if (fake[i].reg == reg) { *value = fake[i].value; return 1; }
    printf("read of unexpected register %06lx\n", reg);
    return 0;
}
