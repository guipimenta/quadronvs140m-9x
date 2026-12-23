/*****************************************************************************

Copyright (c) 2026 Jaroslav Hensl <emulator@emulace.cz>

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

*****************************************************************************/

#include "winhack.h"
#include "vmm.h"
#include "vxd.h"

#include "wram.h"
#include "async.h"

#include "vxd_lib.h"
#include "3d_accel.h"

#include "code32.h"

extern FBHDA_t *hda;
extern DWORD ThisVM;

static DWORD uid_seq = 1;

typedef struct _surface_t
{
	DWORD off_start; /* inclusive */
	DWORD off_end; /* exclusive */
	DWORD uid;
	DWORD four_cc;
	DWORD width;
	DWORD height;
	DWORD pitch;
	void *watchman_ctx;
	FBHDA_DD_watch_callback_t watchman_proc;
	FBHDA_DD_surface_attrs_t attrs;
} surface_t;

#define DEFAULT_FIFO 16384
#define DEFAULT_SURFACES 1024

static surface_t *surfaces_tlb = NULL;
static DWORD surfaces_tlb_size = 0;
static DWORD surfaces_tlb_length = 0;

#include "surf_lookup.h"

static BOOL surf_off_valid(void *flat)
{
	DWORD dw_flat = (DWORD)flat;
	DWORD dw_vram_start = (DWORD)hda->vram_pm32;
	DWORD dw_vram_end = dw_vram_start + hda->vram_size_virt;
	
	if(dw_flat >= dw_vram_start && dw_flat < dw_vram_end)
	{
		return TRUE;
	}
	return FALSE;
}

static DWORD surf_off(void *flat)
{
	return ((BYTE*)flat) - ((BYTE*)hda->vram_pm32);
}

static void *surf_flat(surface_t *s)
{
	return (void*)(((BYTE*)hda->vram_pm32) + s->off_start);
}

static DWORD surf_index(surface_t *surf)
{
	return ((BYTE*)surf - (BYTE*)surfaces_tlb)/sizeof(surface_t); // watcom...
}

static void surf_notify(DWORD msg, void *flat, DWORD uid)
{
	DWORD x = (hda->dd_fifo_top + 1) % hda->dd_fifo_length;
	hda->dd_fifo[x].action = msg;
	hda->dd_fifo[x].uid    = uid;
	hda->dd_fifo[x].surface_flat = flat;

	hda->dd_fifo_top = x;
}

static BOOL surf_move(DWORD start_index, DWORD new_cnt, DWORD old_cnt)
{
	DWORD move_cnt = surfaces_tlb_length - start_index - old_cnt;
	DWORD move_src = start_index + old_cnt;
	DWORD move_dst = start_index + new_cnt;
	DWORD resize = new_cnt-old_cnt; /* may carry */

	//dbg_printf("surf_move: %ld %ld %ld\n", start_index, new_cnt, old_cnt); /* 3126: per-surface, see print_surfaces */
	
	if((surfaces_tlb_length+resize) > surfaces_tlb_size)
	{
		DWORD new_size = surfaces_tlb_size+DEFAULT_SURFACES;
		surface_t *new_buffer = (surface_t*)_PageAllocate(RoundToPages(new_size*sizeof(surface_t)), PG_VM, ThisVM, 0, PAGE_ALLOC_MIN, PAGE_ALLOC_MAX, NULL, 0);
		if(new_buffer)
		{
			surface_t *old_buffer = surfaces_tlb;
			memcpy(new_buffer, old_buffer, surfaces_tlb_size*sizeof(surface_t));
			surfaces_tlb = new_buffer;
			surfaces_tlb_size = new_size;
			_PageFree((void*)old_buffer, 0);
		}
		else
		{
			return FALSE;
		}
	}

	if(move_cnt)
	{
		memmove(surfaces_tlb+move_dst, surfaces_tlb+move_src, move_cnt*sizeof(surface_t));
	}

	surfaces_tlb_length += resize;
	return TRUE;
}

static BOOL surf_cmp(surface_t *s, void *flat, FBHDA_DD_surface_t *i)
{
	DWORD size = s->off_end - s->off_start;
	void *flat2 = surf_flat(s);
	
	if(flat == flat2)
	{
		if(size == i->size)
		{
			if(s->four_cc == i->four_cc)
			{
				if(s->height == i->height)
				{
					if(s->pitch == i->pitch)
					{
						return TRUE;
					}
				}
			}
		}
	}
	return FALSE;
}

static BOOL surf_find(void *flat, surface_t **first)
{
	DWORD off = surf_off(flat);
	DWORD i = surf_lookup(surfaces_tlb, surfaces_tlb_length, off, 1, NULL);
	if(i == surfaces_tlb_length || surfaces_tlb[i].off_start > off)
		return FALSE;
	*first = surfaces_tlb + i;
	return TRUE;
}

static void surf_watch(surface_t *surf, DWORD action)
{
	if(surf->watchman_proc != NULL)
	{
		void *this_ctx = _GetCurrentContext();
		if(this_ctx != surf->watchman_ctx)
		{
			void *new_ctx = _ContextSwitch(surf->watchman_ctx);
			if(new_ctx == surf->watchman_ctx)
			{
				surf->watchman_proc(surf_flat(surf), action);
			}
			_ContextSwitch(this_ctx);
		}
	}
}

void FBHDA_DD_init()
{
	const DWORD size_fifo = DEFAULT_FIFO * sizeof(FBHDA_DD_fifo_item_t);
	const DWORD size_surfs = DEFAULT_SURFACES * sizeof(surface_t);
	surfaces_tlb = (surface_t*)_PageAllocate(RoundToPages(size_surfs), PG_VM, ThisVM, 0, PAGE_ALLOC_MIN, PAGE_ALLOC_MAX, NULL, 0);
	if(surfaces_tlb != NULL)
	{
		surfaces_tlb_size = DEFAULT_SURFACES;
		surfaces_tlb_length = 0;
		
		hda->dd_fifo = (FBHDA_DD_fifo_item_t*)_PageAllocate(RoundToPages(size_fifo), PG_VM, ThisVM, 0, PAGE_ALLOC_MIN, PAGE_ALLOC_MAX, NULL, PAGEZEROINIT);
		if(hda->dd_fifo != NULL)
		{
			hda->dd_fifo_length = DEFAULT_FIFO;
			hda->dd_fifo_top = DEFAULT_FIFO-1;
			surf_notify(FBHDA_DD_NOP, NULL, 0);
		}
	}
}

BOOL FBHDA_DD_surface_get(void *flat, FBHDA_DD_surface_t *info)
{
	surface_t *s;
	//dbg_printf("FBHDA_DD_surface_get(%lX, %lX) ... ", flat, info);
	
	if(!surf_off_valid(flat))
	{
		//dbg_printf("FALSE\n");
		return FALSE;
	}

	if(surf_find(flat, &s))
	{
		info->uid     = s->uid;
		info->four_cc = s->four_cc;
		info->size    = s->off_end - s->off_start;
		info->width   = s->width;
		info->height  = s->height;
		info->pitch   = s->pitch;
		info->data    = (void*)(((BYTE*)hda->vram_pm32) + s->off_start);
		memcpy(&(info->attrs), &(s->attrs), sizeof(FBHDA_DD_surface_attrs_t));

		//dbg_printf("TRUE\n");
		return TRUE;
	}
	//dbg_printf("FALSE\n");
	return FALSE;
}

/* 3126: the table dump is compiled out. It ran at every surface create/delete: with
 * DBGRING each character also goes to I/O port 0xE9 (a slow bus write on real
 * hardware), so GTA 3's ~2000 texture surfaces cost 0.3-2 s per texture it streamed
 * in (the T61 stalled for seconds while walking), and a 16 KB ring cannot hold the
 * dump anyway. Build with -DDBG_SURFACES to get it back. */
static void print_surfaces()
{
#ifdef DBG_SURFACES
	DWORD i;
	dbg_printf("+-------------------\n");
	for(i = 0; i < surfaces_tlb_length; i++)
	{
		dbg_printf("|%lX:%ld|%lX|%d x %d|\n",
			surfaces_tlb[i].off_start + (DWORD)hda->vram_pm32,
			surfaces_tlb[i].off_end - surfaces_tlb[i].off_start,
			surfaces_tlb[i].four_cc,
			surfaces_tlb[i].width, surfaces_tlb[i].height);
	}
	dbg_printf("+-------------------\n");
#endif
}

BOOL FBHDA_DD_surface_set(void *flat, FBHDA_DD_surface_t *info)
{
	DWORD cnt, index, off;
	surface_t *first;

	if(!surf_off_valid(flat))
	{
		return FALSE;
	}

	//dbg_printf("FBHDA_DD_surface_set(%lX:%ld)\n", flat, info->size); /* 3126: per-surface, see print_surfaces */

	off = surf_off(flat);
	/* A wrapped or empty range would violate the search invariant. */
	if(!info->size || info->size > hda->vram_size_virt - off)
		return FALSE;
	index = surf_lookup(surfaces_tlb, surfaces_tlb_length, off, info->size, &cnt);
	if(cnt)
	{
		DWORD i;
		first = surfaces_tlb + index;
		if(cnt == 1)
		{
			if(surf_cmp(first, flat, info))
			{
				surf_notify(FBHDA_DD_MODIFY, flat, first->uid);
				surf_watch(first, FBHDA_DD_MODIFY);
				info->uid = first->uid;
				return TRUE;
			}
		}

		for(i = 0; i < cnt; i++)
		{
			surf_notify(FBHDA_DD_DELETE, surf_flat(first+i), first[i].uid);
			surf_watch(first+i, FBHDA_DD_DELETE);
		}
	}

	/* Insertion can relocate the table or fail to grow it. */
	if(!surf_move(index, 1, cnt))
		return FALSE;
	first = surfaces_tlb + index;
	first->off_start = off;
	first->off_end   = off + info->size;
	first->uid       = uid_seq++;
	info->uid        = first->uid;
	first->four_cc   = info->four_cc;
	first->width     = info->width;
	first->height    = info->height;
	first->pitch     = info->pitch;
	first->watchman_proc = NULL;
	first->watchman_ctx  = NULL;
	memcpy(&(first->attrs), &(info->attrs), sizeof(FBHDA_DD_surface_attrs_t));
	print_surfaces();

	//surf_notify(FBHDA_DD_CREATE, (DWORD)flat);
	return TRUE;
}

void FBHDA_DD_surface_delete(void *flat)
{
	surface_t *s;
	//dbg_printf("FBHDA_DD_surface_delete(%lX)\n", flat); /* 3126: per-surface, see print_surfaces */

	if(surf_off_valid(flat))
	{
		if(surf_find(flat, &s))
		{
			DWORD index = surf_index(s);
			surf_notify(FBHDA_DD_DELETE, flat, s->uid);
			surf_watch(s, FBHDA_DD_DELETE);
			surf_move(index, 0, 1);
		}
	}
	
	print_surfaces();
}

BOOL FBHDA_DD_surface_modify(void *flat)
{
	surface_t *s;
	//dbg_printf("FBHDA_DD_surface_modify(%lX)\n", flat); /* 3049: per-blit spam flooded the 16 KB ring */

	if(surf_off_valid(flat))
	{
		if(surf_find(flat, &s))
		{
			surf_notify(FBHDA_DD_MODIFY, flat, s->uid);
			surf_watch(s, FBHDA_DD_MODIFY);
			return TRUE;
		}
	}
	return FALSE;
}

void FBHDA_DD_surface_notify(void *flat)
{
	surface_t *s;
	//dbg_printf("FBHDA_DD_surface_notify(%lX)\n", flat); /* 3049: see above */
	
	if(surf_off_valid(flat))
	{
		if(surf_find(flat, &s))
		{
			surf_notify(FBHDA_DD_NOTIFY, flat, s->uid);
			surf_watch(s, FBHDA_DD_NOTIFY);
		}
	}
}

BOOL FBHDA_DD_surface_watch(void *flat, FBHDA_DD_watch_callback_t callback)
{
	surface_t *s;
	if(surf_off_valid(flat))
	{
		if(surf_find(flat, &s))
		{
			s->watchman_proc = callback;
			if(callback)
			{
				s->watchman_ctx = _GetCurrentContext();
			}
			else
			{
				s->watchman_ctx = NULL;
			}
			return TRUE;
		}
	}
	return FALSE;
}
