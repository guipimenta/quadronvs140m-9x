/* evodrv.vxd: the driver's own nv50_evo.c in a test VxD. On the T61 it sets modes without the installed driver being touched;
 * under Wine (evosim.c) the same compiled code runs against a simulated display engine. */
#include "winhack.h"
#include "vmm.h"
#include "vxd_lib.h"
#include "vxd_nv.h"
#include "nv50_evo.h"
#include "evodrv.h"

void EVODRV_control();
DDB EVODRV_DDB = {
	NULL, DDK_VERSION, UNDEFINED_DEVICE_ID, 1, 0, NULL,
	{'E','V','O','D','R','V',' ',' '},
	Undefined_Init_Order, (DWORD)EVODRV_control,
	0, 0, 0, 0, 0, 0, 0, 0,
	'Prev', sizeof(DDB), 'Rsv1', 'Rsv2', 'Rsv3',
};

nv_hwinfo_t nv_hwinfo = {0};
DWORD ThisVM = 0;
unsigned long nv_probe_skip_mmio = 0;
unsigned long nv_boot_pattern = 0;
static volatile unsigned long *regs = 0;
static unsigned char *vram = 0;
static evosim_t *sim = 0;               /* only under Wine */
static char text[EVODRV_LOG];
static unsigned long used = 0;

extern unsigned long pci_get(unsigned long address);
#pragma aux pci_get = "pushfd" "cli" "mov dx, 0cf8h" "out dx, eax" "mov dx, 0cfch" "in eax, dx" "popfd" parm [eax] value [eax] modify [edx];

static int map(void)
{
	unsigned long bar, fb;
	if(regs || sim) return 1;
	bar = pci_get(0x80010010ul);
	fb  = pci_get(0x80010014ul);            /* 64-bit prefetchable BAR1 */
	if(pci_get(0x80010000ul) != 0x042910deul || (bar & 0xf) || !bar || (fb & 0xf) != 0xc || pci_get(0x80010018ul)) return 0;
	bar = _MapPhysToLinear(bar, 0x701000, 0);
	fb  = _MapPhysToLinear(fb & ~0xful, 0x2100000, 0);      /* scanout and EVO structures */
	if(!bar || bar == 0xffffffffUL || !fb || fb == 0xffffffffUL) return 0;
	regs = (volatile unsigned long *)bar;
	vram = (unsigned char *)fb;
	return 1;
}
unsigned long NV_rd32(unsigned long r) { return sim ? sim->rd(r) : regs[r / 4]; }
int NV_wr32(unsigned long r, unsigned long v) { if(sim) sim->wr(r, v); else regs[r / 4] = v; return 1; }
unsigned long NV_vram_rd32(unsigned long o) { return o < 0x2100000 ? *(volatile unsigned long *)(vram + o) : 0; }
int NV_vram_wr32(unsigned long o, unsigned long v) { if(o >= 0x2100000) return 0; *(volatile unsigned long *)(vram + o) = v; return 1; }
unsigned long NV_vram_fill(unsigned long o, unsigned long n, unsigned long v) { unsigned long i; for(i = 0; i < n; i++) if(!NV_vram_wr32(o + i * 4, v)) break; return i; }
int NV_vram_check(void) { return 1; }

static void put(char c) { if(used < sizeof(text) - 1) text[used++] = c; }
static void number(unsigned long v, unsigned long base) { if(v >= base) number(v / base, base); put("0123456789ABCDEF"[v % base]); }
void dbg_printf(const char *s, ...)     /* %s %lu %lX %ld %d, all nv50_evo.c uses */
{
	unsigned long *arg = (unsigned long *)&s;
	const char *p;
	for(; *s; s++)
	{
		if(*s != '%') { put(*s); continue; }
		s++; arg++;
		if(*s == 'l') s++;
		if(*s == 's') for(p = (const char *)*arg; *p; p++) put(*p);
		else if(*s == 'X') number(*arg, 16);
		else number(*arg, 10);
	}
}

DWORD __stdcall EVODRV_ioctl(DWORD vm, struct DIOCParams *p)
{
	unsigned long i, *in = (unsigned long *)p->lpInBuffer;
	evodrv_out_t *out = (evodrv_out_t *)p->lpOutBuffer;
	(void)vm;
	switch(p->dwIoControlCode)
	{
	case DIOC_OPEN:
	case DIOC_CLOSEHANDLE:
		return 0;
	case EVODRV_SIM:
		if(!in || p->cbInBuffer < sizeof(evosim_t)) return 87;
		sim  = (evosim_t *)in;
		vram = sim->vram;
		nv_hwinfo.found = nv_hwinfo.mmio_ok = 1;
		return 0;
	case EVODRV_MODE:
		if(!in || p->cbInBuffer < 12 || !out || p->cbOutBuffer < sizeof(evodrv_out_t)) return 87;
		if(!map()) return 31;
		used = 0;
		out->result = NV_native_modeset(in[0], in[1], in[2]);
		out->stat = NV_rd32(0x610200); out->sv = NV_rd32(0x610030); out->put = NV_rd32(0x640000); out->get = NV_rd32(0x640004);
#ifndef EVODRV_OLD
		NV_native_firstfail(&out->first);
#endif
		for(i = 0; i < used; i++) out->log[i] = text[i];
		out->log[used] = 0;
		return 0;
	}
	return 50;
}

void __declspec(naked) EVODRV_control()
{
	_asm {
		cmp eax, W32_DEVICEIOCONTROL
		jnz ok
		push esi
		push ebx
		call EVODRV_ioctl
		clc
		ret
	ok:
		xor eax, eax
		clc
		ret
	}
}
