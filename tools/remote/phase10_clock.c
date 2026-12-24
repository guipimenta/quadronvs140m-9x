/* Read the T61's existing clock selectors and dividers. No register writes.
 * i686-w64-mingw32-gcc -O2 -Wall -Werror -s phase10_clock.c -o p10clk.exe */
#include <windows.h>
#include <stdio.h>
#define OP_NV_RD32 0x5001
int main(void)
{
    static const DWORD offsets[] = {
        0x101000, 0xe81c, 0xc040, 0x4008, 0x400c, 0x4020, 0x4024, 0x4028, 0x402c
    };
    HANDLE vxd = CreateFileA("\\\\.\\nvmini.vxd",0,0,NULL,OPEN_EXISTING,0,NULL);
    if (vxd == INVALID_HANDLE_VALUE) return 1;
    for (unsigned i = 0; i < sizeof(offsets)/sizeof(*offsets); ++i) {
        DWORD req[2] = {offsets[i],1}, out=0, len=0;
        if (!DeviceIoControl(vxd,OP_NV_RD32,req,sizeof(req),&out,sizeof(out),&len,NULL)
                || (len && len != sizeof(out)) || !out) {
            CloseHandle(vxd);
            return 2;
        }
        printf("%08lX: %08lX\n",offsets[i],out);
    }
    CloseHandle(vxd);
    return 0;
}
