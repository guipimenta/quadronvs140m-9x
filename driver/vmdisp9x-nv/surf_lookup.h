/* The table contains disjoint nonempty [start,end) ranges in address order.
 * The first end strictly above off is also the insertion slot on a miss.
 * Keep the short sequential scan for small tables. For larger ones, narrow
 * to a few adjacent entries before scanning (one surface is 56 bytes). */
static DWORD surf_lookup(const surface_t *table, DWORD n, DWORD off, DWORD size, DWORD *count)
{
	DWORD lo = 0, hi = n;
	if(n > 128)
	{
		while(hi - lo > 8)
		{
			DWORD mid = lo + (hi - lo) / 2;
			if(table[mid].off_end <= off)
				lo = mid + 1;
			else
				hi = mid;
		}
	}
	while(lo < hi && table[lo].off_end <= off)
		lo++;

	if(count)
	{
		DWORD i = lo;
		while(i < n && table[i].off_start < off + size)
			i++;
		*count = i - lo;
	}
	return lo;
}
