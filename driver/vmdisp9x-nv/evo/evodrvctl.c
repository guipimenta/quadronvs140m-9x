/* evodrv.exe STEP...: the driver's nv50_evo.c (evodrv.vxd in the same folder) on the T61, without the installed driver.
 *   mode:WxHxB   sets a mode     off / on   the panel, through Windows     sleep N   ms
 * The installed driver does not know what happened: restart Windows afterwards. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../nv50_evo.h"
#include "evodrv.h"
int main(int argc, char **argv)
{
	static char path[MAX_PATH + 16] = "\\\\.\\"; static evodrv_out_t o; char *slash; DWORD got, m[3], t; int i, bad = 0; HWND w; HANDLE h;
	GetModuleFileNameA(NULL, path + 4, MAX_PATH);
	if(!(slash = strrchr(path, '\\'))) return 22;
	strcpy(slash + 1, "evodrv.vxd"); GetShortPathNameA(path + 4, path + 4, MAX_PATH);
	h = CreateFileA(path, 0, 0, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if(h == INVALID_HANDLE_VALUE) { printf("cannot load %s (error %lu)\n", path, GetLastError()); return 23; }
	w = CreateWindowExA(0, "STATIC", "evodrv", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
	for(i = 1; i < argc; i++)
	{
		if(!strcmp(argv[i], "off")) { puts("off"); DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, 2); continue; }
		if(!strcmp(argv[i], "on")) { puts("on"); DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, -1); mouse_event(MOUSEEVENTF_MOVE, 5, 5, 0, 0); continue; }
		if(!strcmp(argv[i], "sleep") && i + 1 < argc) { Sleep(atoi(argv[++i])); continue; }
		if(sscanf(argv[i], "mode:%lux%lux%lu", &m[0], &m[1], &m[2]) != 3) { puts("unknown step"); return 20; }
		t = GetTickCount();
		if(!DeviceIoControl(h, EVODRV_MODE, m, sizeof m, &o, sizeof o, &got, NULL)) { printf("error %lu\n", GetLastError()); return 24; }
		t = GetTickCount() - t;
		if(!o.result || (o.stat & 0x801f0013) != 0x000b0013 || o.get != o.put) bad++;
		printf("%s: %s, %lu ms, stat=%08lX sv=%08lX put=%lX get=%lX failures=%lu\n%s", argv[i], o.result ? "ok" : "FAILED", t, o.stat, o.sv, o.put, o.get, o.first.count, o.log); fflush(stdout);
	}
	CloseHandle(h);
	return bad;
}
