/* Which display mode changes does Windows accept right now? Goes back to the desktop mode at the end. */
#include <windows.h>
#include <stdio.h>
static void now(const char *t) { DEVMODEA m; ZeroMemory(&m, sizeof m); m.dmSize = sizeof m; EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &m); printf("  %s: settings %lux%lux%lu, metrics %dx%d\n", t, m.dmPelsWidth, m.dmPelsHeight, m.dmBitsPerPel, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)); fflush(stdout); }
int main(void)
{
	static const int q[][3] = { {640, 480, 32}, {800, 600, 16}, {640, 480, 16}, {800, 600, 32} }; int i; DEVMODEA m; now("start");
	for(i = 0; i < 4; i++) { LONG t, r; ZeroMemory(&m, sizeof m); m.dmSize = sizeof m; m.dmPelsWidth = q[i][0]; m.dmPelsHeight = q[i][1]; m.dmBitsPerPel = q[i][2]; m.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
		t = ChangeDisplaySettingsA(&m, CDS_TEST); r = ChangeDisplaySettingsA(&m, CDS_FULLSCREEN); printf("%dx%dx%d test %ld change %ld\n", q[i][0], q[i][1], q[i][2], t, r); now("after"); Sleep(700); }
	printf("back %ld\n", ChangeDisplaySettingsA(NULL, 0)); now("end"); return 0;
}
