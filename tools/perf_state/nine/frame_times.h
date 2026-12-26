/* Private T61 probe. Only count blit calls that made it past clipping and
 * the top-window test. Stamp after the existing previous-frame throttle.
 * No disk I/O until detach. All size fields refer to the rectangle blitted. */
#define N9_SLOTS 65536u
struct n9_entry {
   DWORD lo, hi, attempt, rect;
};
static struct n9_entry *n9_data;
static DWORD n9_attempts, n9_count;

static void n9_frame(unsigned width, unsigned height, unsigned src, unsigned dst,
                     int full)
{
   LARGE_INTEGER now;
   if (!n9_data)
      n9_data = VirtualAlloc(NULL, N9_SLOTS * sizeof(*n9_data),
                             MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
   if (!n9_data || !QueryPerformanceCounter(&now))
      return;
   struct n9_entry *r = &n9_data[n9_count++ % N9_SLOTS];
   r->lo = now.LowPart;
   r->hi = now.HighPart;
   r->attempt = n9_attempts;
   r->rect = width | (height << 12) | ((src / 16) << 24) |
             ((dst / 16) << 26) | (full ? 1u << 28 : 0);
}
static void n9_save(void)
{
   if (!n9_data || !n9_count)
      return;
   LARGE_INTEGER f;
   if (!QueryPerformanceFrequency(&f))
      return;
   DWORD n = n9_count > N9_SLOTS ? N9_SLOTS : n9_count;
   DWORD header[8] = {0x394d4954u, 1, f.LowPart, f.HighPart,
                      n9_attempts, n9_count, n, sizeof(*n9_data)};
   HANDLE file = CreateFileA("C:\\REMOTE\\N9TIME.BIN", GENERIC_WRITE, 0,
                              NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
   if (file == INVALID_HANDLE_VALUE)
      return;
   DWORD put;
   WriteFile(file, header, sizeof(header), &put, NULL);
   WriteFile(file, n9_data, n * sizeof(*n9_data), &put, NULL);
   CloseHandle(file);
}
