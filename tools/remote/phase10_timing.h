/* Inserted only by phase10_profile.py. One render thread, one color read
 * per frame. Never store addresses or frame contents in the trace. */
#pragma pack(push,1)
struct p10_row {
   LARGE_INTEGER qpc, frequency;
   unsigned tick, width, height, frame, mode, tsc, wait_cycles, copy_cycles;
   unsigned blits, fast, pixels, blit_cycles, front, dest, checked, changed;
   unsigned eng2d, eng3d, first_cycles, first_draw, last_draw, output_cycles, errors;
   unsigned calls[@NAPI@], cycles[@NAPI@];
};
#pragma pack(pop)
typedef char p10_row_size_check[(sizeof(struct p10_row) == @RECORD@) ? 1 : -1];
static struct p10_row p10_rows[16];
static unsigned p10_n, p10_frame, p10_epoch;
#define P10 p10_rows[p10_n]
#define PAGE10 (640u * 480u * 2u)
static unsigned char p10_prev[PAGE10];
static unsigned p10_pending;
struct p10_hda {
   DWORD cb, flags, version, width, height, bpp, pitch, surface, stride, onflip;
   BYTE *shadow;
};
static volatile struct p10_hda *p10_hda;

void p10_engine(unsigned three)
{
   if (three) P10.eng3d++; else P10.eng2d++;
}
void p10_call(unsigned id, unsigned start, unsigned end)
{
   if (!P10.first_cycles) P10.first_cycles = start - p10_epoch;
   if (id >= @DRAW@) {
      if (!P10.first_draw) P10.first_draw = start - p10_epoch;
      P10.last_draw = end - p10_epoch;
   }
   P10.calls[id]++;
   P10.cycles[id] += end - start;
}
static int p10_layout(void)
{
   return p10_hda && p10_hda->shadow && p10_hda->width == 640 &&
          p10_hda->height == 480 && p10_hda->bpp == 16 && p10_hda->pitch == 1280 &&
          p10_hda->stride == PAGE10;
}
void p10_output(void *dest, const void *map, unsigned size, unsigned dt)
{
   P10.copy_cycles += dt;
   if (size != PAGE10 || !p10_layout()) return;
   uintptr_t page = (uintptr_t)dest - (uintptr_t)p10_hda->shadow;
   if (page != 0 && page != PAGE10) return;
   P10.dest = 1 + page / PAGE10;
   /* Only compare shared framebuffer pages. Never retain caller pointers. */
   if (p10_pending) {
      unsigned old = p10_pending - 1;
      if (P10.dest != p10_pending && p10_hda->surface == old * PAGE10) {
         P10.checked = 1;
         P10.changed = memcmp(p10_prev, p10_hda->shadow + old * PAGE10, PAGE10) != 0;
      }
      p10_pending = 0;
   }
   if (p10_frame % 47 == 0) {
      if (memcmp(dest, map, PAGE10)) P10.errors++;
      memcpy(p10_prev, dest, PAGE10);
      p10_pending = P10.dest;
   }
}
void p10_finish(unsigned width, unsigned height)
{
   static DWORD prev[4];
   DWORD out[64], ret;
   P10.tsc = (unsigned)shim_tsc();
   QueryPerformanceCounter(&P10.qpc);
   QueryPerformanceFrequency(&P10.frequency);
   P10.tick = GetTickCount();
   P10.width = width; P10.height = height; P10.frame = p10_frame;
   P10.wait_cycles = p10_wait; p10_wait = 0;
   if (p10_frame == 0) {
      struct p10_hda *h = NULL;
      HDC dc = GetDC(NULL);
      if (dc && ExtEscape(dc, 0x110B, 0, NULL, sizeof(h), (LPSTR)&h) > 0 && h &&
          !IsBadReadPtr(h, sizeof(*h))) p10_hda = h;
      if (dc) ReleaseDC(NULL, dc);
   }
   if (p10_layout() && (p10_hda->surface == 0 || p10_hda->surface == PAGE10))
      P10.front = 1 + p10_hda->surface / PAGE10;
   /* Read the same cumulative display blit counters as nvprobe mtrr.
    * These cover the preceding presentation, not the pending one. */
   if (shim_ioctl(0x500C, NULL, 0, out, sizeof(out), &ret) && ret == sizeof(out)) {
      P10.blits = out[40] - prev[0]; P10.fast = out[41] - prev[1];
      P10.pixels = out[42] - prev[2]; P10.blit_cycles = out[44] - prev[3];
      prev[0] = out[40]; prev[1] = out[41]; prev[2] = out[42]; prev[3] = out[44];
   }
   p10_epoch = P10.tsc;
   p10_frame++;
   if (++p10_n == 16) {
      HANDLE f = CreateFileA("C:\\REMOTE\\p10frames.bin", GENERIC_WRITE,
                             FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
      if (f != INVALID_HANDLE_VALUE) {
         DWORD written;
         SetFilePointer(f, 0, NULL, FILE_END);
         WriteFile(f, p10_rows, sizeof(p10_rows), &written, NULL);
         CloseHandle(f);
      }
      p10_n = 0;
      memset(p10_rows, 0, sizeof(p10_rows));
   }
   P10.output_cycles = (unsigned)shim_tsc() - p10_epoch;
}
