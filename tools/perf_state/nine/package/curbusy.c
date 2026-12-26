/* curbusy.exe SECONDS: changes the mouse pointer all the time over its own small window. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static HCURSOR a[3]; static int k; static long n;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { if(m == WM_SETCURSOR) { SetCursor(a[k]); return TRUE; } return DefWindowProcA(h, m, w, l); }
int main(int c, char **v)
{
	DWORD end = GetTickCount() + 1000 * (c > 1 ? atoi(v[1]) : 20); WNDCLASSA wc; HWND w; MSG g; a[0] = LoadCursor(NULL, IDC_ARROW); a[1] = LoadCursor(NULL, IDC_WAIT); a[2] = LoadCursor(NULL, IDC_CROSS);
	ZeroMemory(&wc, sizeof wc); wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandle(NULL); wc.lpszClassName = "curbusy"; RegisterClassA(&wc); w = CreateWindowExA(WS_EX_TOPMOST, "curbusy", "curbusy", WS_POPUP | WS_VISIBLE, 600, 400, 200, 200, NULL, NULL, wc.hInstance, NULL); SetForegroundWindow(w); SetCursorPos(700, 500);
	while(GetTickCount() < end) { while(PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) DispatchMessage(&g); k = (k + 1) % 3; SetCursor(a[k]); n++; if(n % 16 == 0) { SetCursorPos(690 + n / 16 % 20, 500); } Sleep(1); }
	printf("%ld pointer changes\n", n); return 0;
}
