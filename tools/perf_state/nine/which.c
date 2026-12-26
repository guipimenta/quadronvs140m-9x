/* Verify the DLL files loaded by the running GTA III, using Win98 Toolhelp. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

static const char *basename9x(const char *s) {
    const char *p=strrchr(s,'\\');
    return p ? p+1 : s;
}

int main(void) {
    DWORD pid=0;
    HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32 p={0};
    MODULEENTRY32 m={0};
    if(h==INVALID_HANDLE_VALUE) return 2;
    p.dwSize=sizeof(p);
    if(Process32First(h,&p)) do {
        if(!lstrcmpiA(basename9x(p.szExeFile),"gta3.exe")) {
            if(pid) {CloseHandle(h);return 3;}
            pid=p.th32ProcessID;
        }
    } while(Process32Next(h,&p));
    CloseHandle(h);
    if(!pid) return 4;
    h=CreateToolhelp32Snapshot(TH32CS_SNAPMODULE,pid);
    if(h==INVALID_HANDLE_VALUE) return 5;
    m.dwSize=sizeof(m);
    int seen=0;
    if(Module32First(h,&m)) do {
        const char *n=basename9x(m.szExePath);
        if(!lstrcmpiA(n,"d3d8.dll") || !lstrcmpiA(n,"mesa3d.dll")) {
            printf("loaded %s\n",m.szExePath);
            ++seen;
        }
    } while(Module32Next(h,&m));
    CloseHandle(h);
    return seen==2 ? 0 : 6;
}
