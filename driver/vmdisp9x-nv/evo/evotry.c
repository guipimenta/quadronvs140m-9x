/* evotry.vxd: runs a short list of register steps on the display core channel in one go, for tests on the T61 without touching
 * the installed driver. evotryctl.c holds the lists. Only the display control area and channel 0's PUT can be written.
 * While a step waits, the supervisor stages are acknowledged as nv50_evo.c does it, and every change is recorded. */
#include "winhack.h"
#include "vmm.h"
#include "vxd_lib.h"
#include "evotry.h"

void EVOTRY_control();
DDB EVOTRY_DDB = {
	NULL, DDK_VERSION, UNDEFINED_DEVICE_ID, 1, 0, NULL,
	{'E','V','O','T','R','Y',' ',' '},
	Undefined_Init_Order, (DWORD)EVOTRY_control,
	0, 0, 0, 0, 0, 0, 0, 0,
	'Prev', sizeof(DDB), 'Rsv1', 'Rsv2', 'Rsv3',
};

DWORD ThisVM = 0;
static volatile unsigned long *regs = 0;
static evotry_seen_t *seen;
static unsigned long seen_max, seen_n, start_ns;

extern unsigned long pci_get(unsigned long address);
#pragma aux pci_get = "pushfd" "cli" "mov dx, 0cf8h" "out dx, eax" "mov dx, 0cfch" "in eax, dx" "popfd" parm [eax] value [eax] modify [edx];

static int map(void)
{
	unsigned long bar;
	if(regs) return 1;
	bar = pci_get(0x80010010ul);
	if(pci_get(0x80010000ul) != 0x042910deul || (bar & 0xf) || !bar) return 0;
	bar = _MapPhysToLinear(bar, 0x701000, 0);
	if(!bar || bar == 0xffffffffUL) return 0;
	regs = (volatile unsigned long *)bar;
	return 1;
}
static unsigned long rd(unsigned long r) { return regs[r / 4]; }
static void wr(unsigned long r, unsigned long v) { regs[r / 4] = v; }
static unsigned long us(void) { return (rd(0x9400) - start_ns) / 1000; }        /* PTIMER, good for 4 s */

static void look(unsigned long step)
{
	evotry_seen_t s, *l;
	s.step = step;
	s.stat = rd(0x610200); s.intr = rd(0x610024); s.sv = rd(0x610030); s.vga = rd(0x6194e8); s.get = rd(0x640004);
	l = seen_n ? &seen[seen_n - 1] : 0;
	if(l && l->step == step && l->stat == s.stat && ((l->intr ^ s.intr) & ~0xcul) == 0 && l->sv == s.sv && l->vga == s.vga && l->get == s.get) return;
	if(seen_n >= seen_max) return;
	s.us = us();
	seen[seen_n++] = s;
}
static void service(void)       /* = evo_service_sv in nv50_evo.c */
{
	unsigned long sv = rd(0x610024);
	if(sv & 0x10) { wr(0x619494, rd(0x619494) & ~8ul); wr(0x610024, 0x10); wr(0x610030, 0x80000000ul); }
	else if(sv & 0x20) { wr(0x610024, 0x20); wr(0x610030, 0x80000000ul); }
	else if(sv & 0x40) { wr(0x610024, 0x40); wr(0x610030, 0x80000000ul); wr(0x619494, rd(0x619494) | 8ul); }
}
static int allowed(unsigned long r)
{
	return !(r & 3) && ((r >= 0x610000 && r <= 0x610300) || (r >= 0x61a000 && r < 0x61b800 && ((r & 0x7ff) == 4 || (r & 0x7ff) == 0x10)) || r == 0x6194e8 || r == 0x619494 || r == 0x640000);
}

DWORD __stdcall EVOTRY_ioctl(DWORD vm, struct DIOCParams *p)
{
	evotry_step_t *s = (evotry_step_t *)p->lpInBuffer;
	evotry_out_t *out = (evotry_out_t *)p->lpOutBuffer;
	unsigned long n, i, t;
	(void)vm;
	if(p->dwIoControlCode == DIOC_OPEN || p->dwIoControlCode == DIOC_CLOSEHANDLE) return 0;
	if(p->dwIoControlCode != EVOTRY_RUN) return 50;
	if(!s || !out || p->cbOutBuffer < sizeof(evotry_out_t)) return 87;
	n = p->cbInBuffer / sizeof(evotry_step_t);
	if(!n || n > 64 || !map()) return 31;
	for(i = 0; i < n; i++)
		if((s[i].op == EVOTRY_WR || s[i].op == EVOTRY_MASK || s[i].op == EVOTRY_COPY) && !allowed(s[i].reg)) return 5;
		else if(s[i].op == EVOTRY_COPY && (s[i].mask < 0x614000 || s[i].mask >= 0x620000 || (s[i].mask & 3))) return 5;
	seen = out->seen; seen_max = EVOTRY_SEEN; seen_n = 0;
	out->failed = 0;
	start_ns = rd(0x9400);
	for(i = 0; i < n; i++)
	{
		look(i + 1);
		switch(s[i].op)
		{
		case EVOTRY_WR:   wr(s[i].reg, s[i].val); break;
		case EVOTRY_MASK: wr(s[i].reg, (rd(s[i].reg) & ~s[i].mask) | s[i].val); break;
		case EVOTRY_COPY: wr(s[i].reg, rd(s[i].mask)); break;
		case EVOTRY_WAIT:       /* up to s.ms, never more than 2 s and a fixed number of turns, should the timer stand still */
		case EVOTRY_WAITSV:
			{
				unsigned long from = us(), turns, ms = s[i].ms > 2000 ? 2000 : s[i].ms;
				for(turns = 0; turns < 2000000ul; turns++)
				{
					if(s[i].op == EVOTRY_WAITSV) service();
					look(i + 1);
					if(s[i].mask && (rd(s[i].reg) & s[i].mask) == s[i].val) break;
					t = us() - from;
					if(t >= ms * 1000) { if(s[i].mask) out->failed |= 1ul << (i & 31); break; }
				}
			}
			break;
		}
	}
	look(n + 1);
	out->n = seen_n;
	return 0;
}

void __declspec(naked) EVOTRY_control()
{
	_asm {
		cmp eax, W32_DEVICEIOCONTROL
		jnz ok
		push esi
		push ebx
		call EVOTRY_ioctl
		clc
		ret
	ok:
		xor eax, eax
		clc
		ret
	}
}
