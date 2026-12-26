/* hold.exe SECONDS [dll]: keeps a Direct3D 8 object open (it owns the GPU), as a game launcher would. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
int main(int c, char **v) { HMODULE m = LoadLibraryA(c > 2 ? v[2] : "nvd3d8.dll"); void *(WINAPI *f)(UINT) = m ? (void *(WINAPI *)(UINT))GetProcAddress(m, "Direct3DCreate8") : NULL; void *d = f ? f(220) : NULL; printf("holding %p\n", d); fflush(stdout); Sleep(1000 * (c > 1 ? atoi(v[1]) : 10)); return d == NULL; }
