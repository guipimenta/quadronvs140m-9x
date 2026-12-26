/* nvbst.vxd: nv50_clock.c alone, for tests on the T61 without touching the installed driver. boostctl.c says when a
 * program starts and ends; the rest (timer, registry, switch) is the driver's own code. */
#include "winhack.h"
#include "vmm.h"
#include "vxd_lib.h"
#include "vxd_nv.h"
#include "nv50_gpu.h"

void NVBST_control();
DDB NVBST_DDB = {
	NULL, DDK_VERSION, UNDEFINED_DEVICE_ID, 1, 0, NULL,
	{'N','V','B','S','T',' ',' ',' '},
	Undefined_Init_Order, (DWORD)NVBST_control,
	0, 0, 0, 0, 0, 0, 0, 0,
	'Prev', sizeof(DDB), 'Rsv1', 'Rsv2', 'Rsv3',
};

nv_hwinfo_t nv_hwinfo = {0};
DWORD ThisVM = 0;
static volatile unsigned long *regs = 0;
static char text[4096];
static unsigned long used = 0;

extern unsigned long pci_get(unsigned long address);
#pragma aux pci_get = "pushfd" "cli" "mov dx, 0cf8h" "out dx, eax" "mov dx, 0cfch" "in eax, dx" "popfd" parm [eax] value [eax] modify [edx];

unsigned long NV_rd32(unsigned long reg)
{
	unsigned long bar;
	if(!regs)
	{
		bar = pci_get(0x80010010ul);
		if(pci_get(0x80010000ul) != 0x042910deul || (bar & 0xf) || !bar) return 0xffffffffUL;
		nv_hwinfo.bar0_phys = bar;
		bar = _MapPhysToLinear(bar, 0x701000, 0);
		if(!bar || bar == 0xffffffffUL) return 0xffffffffUL;
		regs = (volatile unsigned long *)bar;
	}
	return regs[reg / 4];
}

/* %s and %lu are all that nv50_clock.c uses */
static void put(char c) { if(used < sizeof(text) - 1) text[used++] = c; }
static void put_number(unsigned long v) { if(v >= 10) put_number(v / 10); put((char)('0' + v % 10)); }
void dbg_printf(const char *s, ...)
{
	unsigned long *arg = (unsigned long *)&s;
	const char *p;
	put_number(Get_System_Time()); put(' ');
	for(; *s; s++)
	{
		if(*s != '%') { put(*s); continue; }
		s++;
		arg++;
		if(*s == 's') for(p = (const char *)*arg; *p; p++) put(*p);
		else { put_number(*arg); s++; }
	}
}

/* Without a GPU, for the virtual machine: the calls into Windows alone. */
extern unsigned long tsc_lo(void);
#pragma aux tsc_lo = 0x0f 0x31 value [eax] modify [edx];
extern unsigned long ints_off(void);
#pragma aux ints_off = "pushfd" "pop eax" "cli" value [eax];
extern void ints_back(unsigned long f);
#pragma aux ints_back = "push eax" "popfd" parm [eax];
static void away(unsigned long cycles)          /* as long as a switch takes */
{
	unsigned long f = ints_off(), t = tsc_lo();
	while(tsc_lo() - t < cycles) ;
	ints_back(f);
}
static unsigned long ticks = 0;
static void __cdecl try_tick(void);
static void __declspec(naked) try_time_out(void)
{
	_asm {
		pushfd
		pushad
		cld
		call try_tick
		popad
		popfd
		ret
	}
}
static void __cdecl try_tick(void)
{
	dbg_printf("tick %lu\n", ++ticks);
	away(700000000UL);
	if(ticks < 5) Set_Global_Time_Out(1000, 0, try_time_out);
}
int NV_clock_step(int n);
void NV_clock_see(unsigned long *out);

DWORD __stdcall NVBST_ioctl(DWORD vm, struct DIOCParams *p)
{
	static const unsigned long shown[] = { 0x4008, 0x400c, 0xc040, 0x1002c4, 0xe104, 0x402c, 0x20400, 0x2504, 0x400700 };
	unsigned long i, *out = (unsigned long *)p->lpOutBuffer;
	(void)vm;
	switch(p->dwIoControlCode)
	{
	case DIOC_OPEN:
	case DIOC_CLOSEHANDLE:
		return 0;
	case 0x7001:
		if(!out || p->cbOutBuffer < 4) return 87;
		out[0] = NV_clock_start();
		return 0;
	case 0x7002: NV_clock_stop(); return 0;
	case 0x7003: NV_clock_leave(1); return 0;
	case 0x7004: NV_clock_leave(0); return 0;
	case 0x7005:                    /* the log so far */
		if(!out || p->cbOutBuffer < sizeof(text)) return 87;
		for(i = 0; i < used; i++) ((char *)out)[i] = text[i];
		((char *)out)[used] = 0;
		return 0;
	case 0x7006:
		if(!out || p->cbOutBuffer < sizeof(shown)) return 87;
		for(i = 0; i < sizeof(shown) / 4; i++) out[i] = NV_rd32(shown[i]);
		return 0;
	case 0x7011:
		if(!out || p->cbOutBuffer < 32) return 87;
		for(i = 0; i < 8; i++) out[i] = 0;
		NV_clock_see(out);
		return 0;
	case 0x7010:                    /* what NV_clock_start does, without the GPU, one thing at a time */
		if(!out || p->cbOutBuffer < 4 || !p->lpInBuffer || p->cbInBuffer < 4) return 87;
		i = *(unsigned long *)p->lpInBuffer;
		out[0] = 1;
		if(i == 2) away(700000000UL);
		if(i == 3) Set_Global_Time_Out(1000, 0, try_time_out);
		if(i > 10) out[0] = NV_clock_step(i - 10);      /* 11 voltage, 12 memory up, 13 core up, 14 memory down, 15 core and voltage down */
		return 0;
	}
	return 50;
}

void __declspec(naked) NVBST_control()
{
	_asm {
		cmp eax, Sys_Dynamic_Device_Init
		jz ok
		cmp eax, Sys_Dynamic_Device_Exit
		jz stay
		cmp eax, W32_DEVICEIOCONTROL
		jnz ok
		push esi
		push ebx
		call NVBST_ioctl
		clc
		ret
	stay:                           /* a timer may be running: never unloaded */
		xor eax, eax
		stc
		ret
	ok:
		xor eax, eax
		clc
		ret
	}
}
