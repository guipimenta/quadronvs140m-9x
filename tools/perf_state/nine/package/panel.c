/* panel.exe [SECONDS]: switches the screen off the way Windows does to save power, waits, switches it on again,
 * then tries mode changes. Says what is set for the automatic switch-off. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef SPI_GETPOWEROFFTIMEOUT
#define SPI_GETPOWEROFFTIMEOUT 80
#endif
static LONG set(int w, int h, int b) { DEVMODEA m; ZeroMemory(&m, sizeof m); m.dmSize = sizeof m; m.dmPelsWidth = w; m.dmPelsHeight = h; m.dmBitsPerPel = b; m.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL; return ChangeDisplaySettingsA(&m, CDS_FULLSCREEN); }
int main(int c, char **v)
{
	int s = c > 1 ? atoi(v[1]) : 5, t = -1, a = -1, l = -1, la = -1; HWND w = CreateWindowExA(0, "STATIC", "panel", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
	SystemParametersInfoA(SPI_GETPOWEROFFTIMEOUT, 0, &t, 0); SystemParametersInfoA(84, 0, &a, 0); SystemParametersInfoA(79, 0, &l, 0); SystemParametersInfoA(83, 0, &la, 0);
	printf("off after %d s (active %d), low power after %d s (active %d)\n", t, a, l, la); fflush(stdout); if(s <= 0) return 0;
	DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, 2); Sleep(s * 1000); DefWindowProcA(w, WM_SYSCOMMAND, SC_MONITORPOWER, -1); mouse_event(MOUSEEVENTF_MOVE, 5, 5, 0, 0); Sleep(4000);
	printf("640x480x32: %ld\n", set(640, 480, 32)); fflush(stdout); Sleep(500); printf("800x600x16: %ld\n", set(800, 600, 16)); fflush(stdout); Sleep(500); printf("back: %ld\n", ChangeDisplaySettingsA(NULL, 0)); return 0;
}
