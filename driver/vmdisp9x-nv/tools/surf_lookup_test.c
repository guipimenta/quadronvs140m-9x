/* Build with cc -O2 or i686-w64-mingw32-gcc -O2 -s for the T61. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
static double seconds(void) {
    LARGE_INTEGER now, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / freq.QuadPart;
}
#else
#include <time.h>
typedef uint32_t DWORD;
static double seconds(void) { return (double)clock() / CLOCKS_PER_SEC; }
#endif

typedef struct { DWORD off_start, off_end, unused[12]; } surface_t;
#include "../surf_lookup.h"

static surface_t table[4096];
static DWORD seed = 3127;
static DWORD next_rand(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 4;
}

static DWORD linear(DWORD n, DWORD start, DWORD size, DWORD *count) {
    DWORD i = 0, matches = 0;
    while(i < n && table[i].off_end <= start) ++i;
    while(i + matches < n && table[i + matches].off_start < start + size) ++matches;
    *count = matches;
    return i;
}

static void check(DWORD n, DWORD start, DWORD size) {
    DWORD a, b;
    DWORD i = linear(n, start, size, &a);
    DWORD j = surf_lookup(table, n, start, size, &b);
    DWORD k = surf_lookup(table, n, start, 1, NULL);
    if(i != j || a != b || k != i ||
       (k < n && table[k].off_start <= start) != (a && table[i].off_start <= start)) {
        printf("Mismatch n=%u off=%u size=%u\n", (unsigned)n, (unsigned)start, (unsigned)size);
        exit(1);
    }
}

static volatile DWORD checksum;
static double bench(DWORD n, int hybrid) {
    DWORD i, j, sum = 0, count;
    double t;
    seed = 3127;
    t = seconds();
    for(i=0; i<200000; ++i) {
        DWORD off = next_rand() % (table[n-1].off_end + 1);
        if(hybrid) {
            j = surf_lookup(table, n, off, 1, NULL);
            count = j < n && table[j].off_start <= off;
        } else {
            j = linear(n, off, 1, &count);
        }
        sum += count ? j+1 : 0;
    }
    checksum = sum;
    return (seconds()-t) * 5000.;
}

int main(void) {
    static const DWORD sizes[] = {0,1,2,8,32,100,127,128,129,256,511,1024,2000,4096};
    DWORD s, i, top = 0;
    for(i=0; i<4096; ++i) {
        table[i].off_start = top + next_rand()%8;
        top = table[i].off_end = table[i].off_start + 1 + next_rand()%256;
    }
    for(s=0; s<sizeof(sizes)/sizeof(*sizes); ++s) {
        DWORD n = sizes[s];
        top = n ? table[n-1].off_end : 0;
        for(i=0; i<n; ++i) {
            check(n, table[i].off_start, 1);
            check(n, table[i].off_end-1, 1);
            check(n, table[i].off_end, 1);
            check(n, 0, table[i].off_end);
        }
        for(i=0; i<20000; ++i)
            check(n, next_rand()%(top+5), 1+next_rand()%(top+1));
        if(n>=32) {
            double a = bench(n, 0);
            DWORD ref = checksum;
            double b = bench(n, 1);
            if(ref!=checksum) return 2;
            printf("%4u surfaces linear %.1f hybrid %.1f ns/point\n", (unsigned)n, a, b);
        }
    }
    puts("PASS: 280000 seeded ranges plus boundaries and point checks");
    return 0;
}
