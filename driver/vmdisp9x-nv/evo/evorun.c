/* evorun.exe EVOTRY.VXD EVOTRY.MAP: runs the compiled test VxD in a normal Windows process (Wine) against a few simulated
 * registers, to find a wrong call, a stack that does not fit or a register that is not kept before it runs on the T61.
 * Fault handling as in ../clock/vxdrun.c. */
#include "evoload.h"
#include "evotry.h"
static unsigned char *win;
static DWORD reg[0x701000 / 4], ns, step_reg = 0xffffffff, step_write, pci_address, writes[64], nwrites, busy;
static DWORD sim_rd(DWORD r) { if(r == 0x9400) return ns += 1000; if(r == 0x610200 && busy && !--busy) reg[r / 4] &= ~0x1e0000; return reg[r / 4]; }
static void sim_wr(DWORD r, DWORD v) { if(nwrites < 64) writes[nwrites++] = r; if(r == 0x610024) { reg[r / 4] &= ~v; return; } if(r == 0x610030) return; if(r == 0x610200 && !(v & 3)) busy = 50; reg[r / 4] = v; }
static LONG CALLBACK handler(EXCEPTION_POINTERS *e)
{
	CONTEXT *c = e->ContextRecord; unsigned char *ip = (unsigned char *)c->Eip; DWORD code = e->ExceptionRecord->ExceptionCode, old;
	if(code == EXCEPTION_SINGLE_STEP && step_reg != 0xffffffff)
	{
		DWORD page = step_reg & ~0xfffu; if(step_write) sim_wr(step_reg, *(DWORD *)(win + step_reg));
		VirtualProtect(win + page, 4096, PAGE_NOACCESS, &old); step_reg = 0xffffffff; c->EFlags &= ~0x100; return EXCEPTION_CONTINUE_EXECUTION;
	}
	if(code == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2 && ip[0] != 0xcd)
	{
		DWORD at = e->ExceptionRecord->ExceptionInformation[1] - (DWORD)win;
		if(at < 0x701000 && !(at & 3))
		{
			VirtualProtect(win + (at & ~0xfffu), 4096, PAGE_READWRITE, &old);
			step_reg = at; step_write = e->ExceptionRecord->ExceptionInformation[0] == 1; if(!step_write) *(DWORD *)(win + at) = sim_rd(at);
			c->EFlags |= 0x100; return EXCEPTION_CONTINUE_EXECUTION;
		}
	}
	if(ip >= obj[0] && ip < obj[0] + osize[0])
	{
		if(ip[0] == 0xcd && ip[1] == 0x20)
		{
			DWORD id = *(DWORD *)(ip + 2), *sp = (DWORD *)c->Esp;
			if(id != (0x10000 | 0x8000 | 108)) { fail("unknown service", id); ExitProcess(1); }
			if(sp[0] < (DWORD)obj[0] || sp[0] >= (DWORD)obj[0] + osize[0]) { fail("returns to nowhere", sp[0]); ExitProcess(1); }
			if(sp[1] != 0xd0000000 || sp[2] != 0x701000) fail("map of another address", sp[1]);
			c->Eax = (DWORD)win; c->Eip = sp[0]; c->Esp += 4; return EXCEPTION_CONTINUE_EXECUTION;
		}
		if(ip[0] == 0xfa || ip[0] == 0xfb) { c->Eip++; return EXCEPTION_CONTINUE_EXECUTION; }
		if(ip[0] == 0xef && (c->Edx & 0xffff) == 0xcf8) { pci_address = c->Eax; c->Eip++; return EXCEPTION_CONTINUE_EXECUTION; }
		if(ip[0] == 0xed && (c->Edx & 0xffff) == 0xcfc) { c->Eax = pci_address == 0x80010000 ? 0x042910de : pci_address == 0x80010010 ? 0xd0000000 : 0; c->Eip++; return EXCEPTION_CONTINUE_EXECUTION; }
	}
	printf("PROBLEM: exception %08lx at %08lx (code offset %lx)\n", code, c->Eip, c->Eip - (DWORD)obj[0]); fflush(stdout); ExitProcess(2); return 0;
}
int main(int argc, char **argv)
{
	static evotry_out_t o; evotry_step_t s[3] = { { EVOTRY_MASK, 0x610200, 0x10, 0, 0 }, { EVOTRY_MASK, 0x610200, 3, 0, 0 }, { EVOTRY_WAITSV, 0x610200, 0x1e0000, 0, 100 } };
	if(argc < 3 || !load(argv[1], argv[2], "EVOTRY_control")) { puts("PROBLEM: not loaded"); return 1; }
	win = VirtualAlloc(NULL, 0x701000, MEM_COMMIT, PAGE_NOACCESS); AddVectoredExceptionHandler(1, handler);
	if(guarded(0x1b, 0, 0)) fail("dynamic init", 0);
	if(ioctl(0, 0, 0, 0, 0)) fail("open", 0);
	reg[0x610200 / 4] = 0x0d0e001b; reg[0x610024 / 4] = 0x24;
	if(ioctl(EVOTRY_RUN, s, sizeof s, &o, sizeof o)) fail("run", 0);
	if(o.failed || reg[0x610200 / 4] != 0x0d000008 || reg[0x610024 / 4] != 4) fail("fini, stat", reg[0x610200 / 4]);
	if(o.n < 4 || o.seen[0].stat != 0x0d0e001b || o.seen[o.n - 1].stat != 0x0d000008) fail("record, lines", o.n);
	busy = 0; reg[0x610200 / 4] = 0x0d0e001b; s[1].op = EVOTRY_WAIT; s[1].mask = 0x80000; s[1].val = 0; s[1].ms = 5;
	if(ioctl(EVOTRY_RUN, s, 2 * sizeof s[0], &o, sizeof o) || o.failed != 2) fail("a wait that runs out, mask", o.failed);
	nwrites = 0; s[2].op = EVOTRY_WR; s[2].reg = 0x611200;
	if(ioctl(EVOTRY_RUN, s, sizeof s, &o, sizeof o) != 5 || nwrites) fail("a register outside the list, writes", nwrites);
	if(ioctl(EVOTRY_RUN, s, sizeof s, &o, 8) != 87 || ioctl(0x1234, 0, 0, 0, 0) != 50) fail("wrong calls", 0);
	if(ioctl(0xffffffff, 0, 0, 0, 0)) fail("close", 0);
	printf("done: %d problems\n", bad); return bad != 0;
}
