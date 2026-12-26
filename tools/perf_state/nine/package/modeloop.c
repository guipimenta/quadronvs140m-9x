/* modeloop.exe N [cursor]: N rounds of mode changes without any 3D, stops at the first refusal.
 * cursor: a second thread shows/hides and changes the mouse pointer and moves it all the time. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static volatile LONG stop, turns;
static DWORD WINAPI cur(void *p)
{
	HCURSOR a[4]; int i; (void)p; a[0] = LoadCursor(NULL, IDC_ARROW); a[1] = LoadCursor(NULL, IDC_WAIT); a[2] = LoadCursor(NULL, IDC_IBEAM); a[3] = NULL;
	for(i = 0; !stop; i++) { SetCursorPos(100 + i % 300, 100 + i % 200); SetCursor(a[i & 3]); turns++; Sleep(3); } return 0;
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }
int main(int c, char **v)
{
	static const int q[][3] = { {640, 480, 32}, {800, 600, 16}, {640, 480, 16}, {1024, 768, 32}, {800, 600, 32} }; int n = c > 1 ? atoi(v[1]) : 4, i, k, total = 0, bad = 0; DWORD t0 = GetTickCount(), id; HANDLE th = NULL; WNDCLASSA wc; HWND w; MSG g;
	ZeroMemory(&wc, sizeof wc); wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "modeloop"; RegisterClassA(&wc); w = CreateWindowExA(WS_EX_TOPMOST, "modeloop", "modeloop", WS_POPUP | WS_VISIBLE, 0, 0, 1024, 768, NULL, NULL, wc.hInstance, NULL);
	if(c > 2) th = CreateThread(NULL, 0, cur, NULL, 0, &id);
	for(i = 0; i < n && !bad; i++) for(k = 0; k < 5 && !bad; k++) { DEVMODEA m; LONG r; DWORD t; ZeroMemory(&m, sizeof m); m.dmSize = sizeof m; m.dmPelsWidth = q[k][0]; m.dmPelsHeight = q[k][1]; m.dmBitsPerPel = q[k][2]; m.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL; t = GetTickCount(); r = ChangeDisplaySettingsA(&m, CDS_FULLSCREEN); total++; if(r) { bad = 1; printf("change %d to %dx%dx%d refused: %ld after %lu ms\n", total, q[k][0], q[k][1], q[k][2], r, GetTickCount() - t); } while(PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) DispatchMessage(&g); Sleep(150); }
	stop = 1; if(th) WaitForSingleObject(th, 2000); printf("%d changes, %s, %lu ms, pointer changes %ld, back %ld\n", total, bad ? "FAILED" : "all fine", GetTickCount() - t0, turns, ChangeDisplaySettingsA(NULL, 0)); return bad;
}
