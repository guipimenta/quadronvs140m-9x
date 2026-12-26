/* nvbst.exe on | off | sleep | back | log | run PROGRAM...    for nvbst.vxd in the same folder (boosttest.c)
 * "run" does what the driver will do by itself: fast clocks, the program, 5 s after its end normal clocks. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    static char path[MAX_PATH + 16] = "\\\\.\\", log[4096]; char *slash; DWORD got, regs[9], out = 0, code = 0;
    const char *what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "run") || !strcmp(what, "toggle") || !strcmp(what, "watch") ? argc < 3 : !strcmp(what, "step") ? argc != 3 : argc != 2) { puts("nvbst step N | on | off | sleep | back | log | run PROGRAM... | toggle PROGRAM..."); return 20; }
    GetModuleFileNameA(NULL, path + 4, MAX_PATH);
    if (!(slash = strrchr(path, '\\'))) return 22;
    strcpy(slash + 1, "nvbst.vxd"); GetShortPathNameA(path + 4, path + 4, MAX_PATH);
    HANDLE h = CreateFileA(path, 0, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("cannot load %s (error %lu)\n", path, GetLastError()); return 23; }
    DWORD t = GetTickCount();
    if (!strcmp(what, "on") || !strcmp(what, "run")) {
        if (!DeviceIoControl(h, 0x7001, NULL, 0, &out, 4, &got, NULL)) { printf("error %lu\n", GetLastError()); return 24; }
        printf("start: %s, %lu ms\n", out ? "yes" : "NO 3D", GetTickCount() - t);
    }
    if (!strcmp(what, "run")) {
        STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; char line[600] = "", dir[MAX_PATH], *d;
        for (int i = 2; i < argc; i++) { strcat(line, i > 2 ? " " : ""); strcat(line, argv[i]); }
        strcpy(dir, argv[2]); d = strrchr(dir, '\\'); if (d) *d = 0;
        if (CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, d ? dir : NULL, &si, &pi)) { WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &code); printf("program ended with %lu\n", code); }
        else printf("cannot start it (error %lu)\n", GetLastError());
    }
    if (!strcmp(what, "toggle") || !strcmp(what, "watch")) {        /* while the program draws: switch every 1.5 s | read the display check */
        STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; char line[600] = "", dir[MAX_PATH], *d; int k = 0, up = 0, down = 0, see = *what == 'w'; DWORD v[8];
        for (int i = 2; i < argc; i++) { strcat(line, i > 2 ? " " : ""); strcat(line, argv[i]); }
        strcpy(dir, argv[2]); d = strrchr(dir, '\\'); if (d) *d = 0;
        strcpy(slash + 1, "watch.txt"); FILE *o = fopen(path + 4, "w"); if (!o) { puts("cannot write watch.txt"); return 27; }
        if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, d ? dir : NULL, &si, &pi)) { printf("cannot start it (error %lu)\n", GetLastError()); return 26; }
        for (; WaitForSingleObject(pi.hProcess, see ? 250 : 1500) == WAIT_TIMEOUT && k < 100; k++) {
            if (see) { DeviceIoControl(h, 0x7011, NULL, 0, v, sizeof v, &got, NULL); fprintf(o, "%lu gpu=%08lx 616308=%08lx part=%lu saw=%lx frame=%lu put=%lx get=%lx 616308=%08lx\n", GetTickCount() - t, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]); continue; }
            if (k & 1) DeviceIoControl(h, 0x7003, NULL, 0, NULL, 0, &got, NULL); else DeviceIoControl(h, 0x7001, NULL, 0, &out, 4, &got, NULL);
            DeviceIoControl(h, 0x7006, NULL, 0, regs, sizeof regs, &got, NULL); fprintf(o, "%lu %s gpu=%08lx 400c=%lx 402c=%lx\n", GetTickCount() - t, k & 1 ? "down" : "up", regs[8], regs[1], regs[5]);
            if (!(k & 1) && regs[1] == 0x2707 && regs[5] == 0x1002) up++;
            if ((k & 1) && regs[1] == 0x1c05 && regs[5] == 0x1602) down++;
        }
        WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &code);
        fprintf(o, "%s: %d times, %d up, %d down, program ended with %lu\n", what, k, up, down, code); fclose(o);
        if (!see) DeviceIoControl(h, 0x7002, NULL, 0, NULL, 0, &got, NULL);
    }
    if (!strcmp(what, "off") || !strcmp(what, "run")) DeviceIoControl(h, 0x7002, NULL, 0, NULL, 0, &got, NULL);
    if (!strcmp(what, "step")) {            /* one piece; what begins is on the disk before it does */
        char note[80]; DWORD n = atoi(argv[2]), len = sprintf(note, "step %lu begins\r\n", n), w; strcpy(slash + 1, "step.txt");
        HANDLE f = CreateFileA(path + 4, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_FLAG_WRITE_THROUGH, NULL);
        SetFilePointer(f, 0, NULL, FILE_END); int saved = WriteFile(f, note, len, &w, NULL) && w == len && FlushFileBuffers(f); CloseHandle(f);
        if (!saved) { puts("cannot save the note, nothing done"); return 25; }
        t = GetTickCount(); DeviceIoControl(h, 0x7010, &n, 4, &out, 4, &got, NULL); printf("step %lu: result %ld, %lu ms\n", n, (long)out, GetTickCount() - t);
    }
    if (!strcmp(what, "sleep")) DeviceIoControl(h, 0x7003, NULL, 0, NULL, 0, &got, NULL);
    if (!strcmp(what, "back")) DeviceIoControl(h, 0x7004, NULL, 0, NULL, 0, &got, NULL);
    if (DeviceIoControl(h, 0x7006, NULL, 0, regs, sizeof regs, &got, NULL))
        printf("4008=%08lx 400c=%08lx c040=%08lx 1002c4=%08lx e104=%08lx 402c=%08lx temp=%lu 2504=%08lx 400700=%08lx: %s\n", regs[0], regs[1], regs[2], regs[3], regs[4], regs[5], regs[6], regs[7], regs[8],
            regs[1] == 0x2707 && regs[5] == 0x1002 ? "FAST" : regs[1] == 0x1c05 && regs[5] == 0x1602 && regs[4] >> 20 == 0x272 ? "NORMAL" : "OTHER");
    if (DeviceIoControl(h, 0x7005, NULL, 0, log, sizeof log, &got, NULL)) printf("now %lu\n%s", GetTickCount(), log);
    CloseHandle(h);
    return 0;
}
