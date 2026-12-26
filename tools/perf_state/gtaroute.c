/* gtaroute bridge|street: the step 1 GTA III route with perfstat sampling beside it.
 *
 * One process, so nothing new can take the focus from the full-screen game. The
 * route (tools/remote/step1, unchanged) and perfstat.c (unchanged) keep their own
 * main under another name. Output: the route's files, gpubusy.txt (perfstat) and
 * gputick.txt (GetTickCount just before sampling began, to line the two up).
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

int route_main(int argc, char **argv);
int perfstat_main(int argc, char **argv);

static int sampler_result = -1;

static DWORD WINAPI sampler(void *unused)
{
    char *args[] = { "perfstat", "busy", "0", "21", "gpubusy.txt", NULL };
    (void)unused;
    sampler_result = perfstat_main(5, args);
    return 0;
}

int main(int argc, char **argv)
{
    DWORD id, tick;
    if (argc != 2 || (strcmp(argv[1], "bridge") && strcmp(argv[1], "street"))) return 2;
    tick = GetTickCount();
    HANDLE thread = CreateThread(NULL, 0, sampler, NULL, 0, &id);
    if (!thread) return 20;
    int result = route_main(argc, argv);
    if (WaitForSingleObject(thread, 30000) != WAIT_OBJECT_0) return 21;
    FILE *f = fopen("gputick.txt", "wb");
    if (!f) return 22;
    fprintf(f, "tick %lu\n", tick);
    fclose(f);
    return result ? result : sampler_result ? 30 + sampler_result : 0;
}
