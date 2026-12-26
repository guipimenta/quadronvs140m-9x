/* nvd3d8.dll - picks the Direct3D 8 implementation for a program.
 *
 * Windows 98 looks a DLL name up in HKLM\System\CurrentControlSet\Control\SessionManager\KnownDLLs before it searches any
 * folder, and loads the file named there from the system folder. The driver's INF writes "D3D8"="NVD3D8.DLL", so every
 * program that asks for d3d8.dll gets this file. Microsoft's d3d8.dll stays where it is, untouched: a full path skips that
 * table, which is how it is loaded below.
 *
 *   nine   = nvnine8.dll next to this file: Direct3D 8 -> Mesa Nine -> nv50, no OpenGL in between (the default)
 *   system = Microsoft's d3d8.dll -> vmhal9x/vmhal3d -> OpenGL (used when nvnine8.dll cannot drive the GPU)
 *
 * HKLM\Software\vmdisp9x\apps\<program.exe>\d3d8, or apps\global\d3d8 for all: "path"="nine" | "system"
 * The last choices are in C:\nvd3d8.log. Only kernel32 and advapi32; nothing is loaded in DllMain. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef void *(WINAPI *create_t)(UINT);
typedef HRESULT (WINAPI *vps_t)(const void *, const void *, BOOL, char **);
typedef HRESULT (WINAPI *vvs_t)(const void *, const void *, const void *, BOOL, char **);
typedef HRESULT (WINAPI *swinfo_t)(void *, void *, DWORD, DWORD);
typedef void (WINAPI *mute_t)(void);

static HINSTANCE g_self;
static HMODULE g_nine, g_sys, g_used;      /* g_used: whose object the program got last */
static LONG g_lock;

static void lock(void)   { while(InterlockedExchange(&g_lock, 1)) Sleep(1); }
static void unlock(void) { InterlockedExchange(&g_lock, 0); }

/* the last path component */
static const char *base_of(const char *path)
{
	const char *b = path;
	for(; *path; path++) if(*path == '\\' || *path == '/' || *path == ':') b = path + 1;
	return b;
}

static void note(const char *exe, const char *what)
{
	char line[MAX_PATH + 64];
	DWORD n;
	HANDLE f = CreateFileA("C:\\nvd3d8.log", GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL);
	if(f == INVALID_HANDLE_VALUE) return;
	if(GetFileSize(f, NULL) > 16384) { SetFilePointer(f, 0, NULL, FILE_BEGIN); SetEndOfFile(f); }
	SetFilePointer(f, 0, NULL, FILE_END);
	lstrcpynA(line, exe, MAX_PATH);
	lstrcatA(line, ": "); lstrcatA(line, what); lstrcatA(line, "\r\n");
	WriteFile(f, line, lstrlenA(line), &n, NULL);
	CloseHandle(f);
}

static int reg_path(const char *app, char *out, DWORD size)
{
	char key[MAX_PATH + 64];
	HKEY k;
	DWORD type = 0;
	LONG r;
	if(lstrlenA(app) >= MAX_PATH) return 0;
	lstrcpyA(key, "Software\\vmdisp9x\\apps\\");
	lstrcatA(key, app); lstrcatA(key, "\\d3d8");
	if(RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
	r = RegQueryValueExA(k, "path", NULL, &type, (BYTE *)out, &size);
	RegCloseKey(k);
	return r == ERROR_SUCCESS && type == REG_SZ;
}

static HMODULE load_nine(void)
{
	char p[MAX_PATH + 16];
	DWORD n;
	if(g_nine) return g_nine;
	n = GetModuleFileNameA(g_self, p, MAX_PATH);
	if(!n || n >= MAX_PATH) return NULL;
	lstrcpyA((char *)base_of(p), "nvnine8.dll");
	return g_nine = LoadLibraryA(p);
}

static HMODULE load_system(void)
{
	char p[MAX_PATH + 16];
	UINT n;
	HMODULE m;
	if(g_sys) return g_sys;
	n = GetSystemDirectoryA(p, MAX_PATH);
	if(!n || n >= MAX_PATH) return NULL;
	if(p[n - 1] != '\\') lstrcatA(p, "\\");
	lstrcatA(p, "d3d8.dll");
	m = LoadLibraryA(p);
	if(m == (HMODULE)g_self) { FreeLibrary(m); m = NULL; }   /* never call ourselves */
	return g_sys = m;
}

void *WINAPI Direct3DCreate8(UINT sdk)
{
	char path[MAX_PATH], want[16];
	const char *exe = "?", *how;
	create_t create;
	HMODULE m;
	void *d3d = NULL;
	DWORD n;

	lock();
	n = GetModuleFileNameA(NULL, path, sizeof(path));
	if(n && n < sizeof(path)) exe = base_of(path);
	want[0] = 0;
	if(!reg_path(exe, want, sizeof(want)) && !reg_path("global", want, sizeof(want))) want[0] = 0;
	want[sizeof(want) - 1] = 0;

	if(!lstrcmpiA(want, "system")) how = "system (registry)";
	else
	{
		m = load_nine();
		create = m ? (create_t)GetProcAddress(m, "Direct3DCreate8") : NULL;
		if(create) d3d = create(sdk);
		how = d3d ? "nine" : create ? "system (no GPU for nine)" : "system (nvnine8.dll not loaded)";
		if(d3d) g_used = m;
	}
	if(!d3d)
	{
		m = load_system();
		create = m ? (create_t)GetProcAddress(m, "Direct3DCreate8") : NULL;
		if(create) d3d = create(sdk);
		if(d3d) g_used = m; else how = "no Direct3D 8";
	}
	note(exe, how);
	unlock();
	return d3d;
}

/* The shader checks of whichever library the program uses; before Direct3DCreate8, Microsoft's. */
static FARPROC other(const char *name)
{
	HMODULE m;
	lock();
	m = g_used ? g_used : load_system();
	if(!m) m = load_nine();
	unlock();
	return m ? GetProcAddress(m, name) : NULL;
}
HRESULT WINAPI ValidatePixelShader(const void *code, const void *caps, BOOL errors, char **text)
{
	vps_t f = (vps_t)other("ValidatePixelShader");
	return f ? f(code, caps, errors, text) : E_FAIL;
}
HRESULT WINAPI ValidateVertexShader(const void *code, const void *decl, const void *caps, BOOL errors, char **text)
{
	vvs_t f = (vvs_t)other("ValidateVertexShader");
	return f ? f(code, decl, caps, errors, text) : E_FAIL;
}
HRESULT WINAPI D3D8GetSWInfo(void *a, void *b, DWORD c, DWORD d)
{	/* software rasterizers only; nvnine8.dll exports it without arguments */
	HMODULE m;
	swinfo_t f;
	lock(); m = load_system(); unlock();
	f = m ? (swinfo_t)GetProcAddress(m, "D3D8GetSWInfo") : NULL;
	return f ? f(a, b, c, d) : E_FAIL;
}
void WINAPI DebugSetMute(void)
{
	mute_t f = g_used && g_used == g_sys ? (mute_t)GetProcAddress(g_sys, "DebugSetMute") : NULL;
	if(f) f();
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD why, void *unused)
{
	(void)unused;
	if(why == DLL_PROCESS_ATTACH) { g_self = inst; DisableThreadLibraryCalls(inst); }
	return TRUE;
}
