# What the XP display driver tells us about NV50

The reference is the local 178.74 XP display driver, nv4_disp.dll.
SHA-256 is `1e84bf3841b2c7c9dffdfeb07e1933b7ca7ffe09a56f18f825bf4010d85becd4`.
Addresses below are PE virtual addresses as displayed by
`objdump -d -Mintel nv4_disp.dll`. Decode the increasing method headers
using bits 18–28 for count, 13–15 for subchannel and 2–12 for the aligned
method offset. The method names are from Mesa's NV50 2D and 3D headers.
These are static observations. They do not identify which paths XP took
in GTA III or establish an XP frame rate.

| XP address | Evidence | Windows 98 experiment |
| --- | --- | --- |
| 0x5ab50, 0x5adbd–0x5adc6 | A flag selects a copy routine with a 256-byte size check, destination alignment, different source alignment cases and streaming stores. | Try aligned streaming writes on large contiguous scratch copies. There is no evidence the XP routine is specific to vertex data. |
| 0x45f66a–0x45f97d | A one-word packet for method 0x15dc starts triangles, followed by unrolled stores of attributes and an end packet for 0x15e0. | Retain the inline vertex path. Test the point where indexed draws should switch to a buffer after removing overlapping uploads. |
| 0x25e4fd, 0x25e732 | Methods 0x220 and 0x250 each take two words for the destination and source GPU addresses. | Identify the GPU allocation backing each DirectDraw page before attempting a direct blit. |
| 0x25f003–0x25f06d | A space check for 0x48 bytes precedes a short blit sequence. The headers at 0x25f02c and 0x25f06d encode eight words from 0x8b0 and four from 0x8d0 on subchannel 3. These match the destination box, scale and source coordinates. | Mesa already emits similar 2D packets in nv50_surface.c. The unresolved cost is getting the rendered pixels into the storage Windows expects. |

## Which work can go away now?

Mesa sees position, color and texture coordinates as separate client arrays.
For an interleaved mesh, each upload spans the bytes between its first and
last vertex, including most of the other fields. Three arrays may consequently
copy the same bytes three times. This is a finding from tracing the Windows
98 implementation. The patch is original and does not assume XP uses this
specific algorithm.

When the ranges overlap, the driver copies their union once and gives each
fetch its original relative address and inclusive limit. A GPU buffer
reference keeps that single allocation alive. No assumption about pointer
identity carries over to the next draw. This also keeps the same shader,
vertex formats, draw order and synchronization. The [measurements](README.md)
compare the change with the two experiments above.

## Why the Direct3D display path needs separate work

On the tested HAL a dirty target at MesaSceneEnd goes through
MesaBufferDownloadColor and glReadPixels to the DirectDraw surface.
On a flip, FBHDA_swap passes the selected page to wram_swap. VESA_draw
copies changes or a full page into scanout, either immediately or on the
timer. The OpenGL front-buffer import in nvshim_set_front takes a known
VRAM allocation. The DirectDraw shadow is CPU storage. A pointer into
that shadow is not a GPU address.

The next experiment should count the operations between rendering and
display for each **surface and flip generation**. Record render completion,
CPU locks, dirty rectangles, 2D writes, page selection and presentation.
Measure how often a full frame reaches display with no intervening reader
or writer. This gives an upper bound on transfers a direct path could skip.

For those frames, prototype a GPU blit into a verified, non-visible VRAM
page with known pitch, format, offset and bounds. Associate its completion
fence with the page. Keep the current path for unsupported layouts. Resolve
the up-to-date pixels before exposing a CPU read or partial write, invalidate
GPU copies on a CPU write, and preserve overlays and the active page across
flips and mode changes. A missed transition can produce a stale frame even
if the game never hangs.

Compare shadow and scanout independently on the same frame, including
lock/read, lock/write, 2D overlay and double-buffer flip tests. A shadow
screenshot alone cannot validate a bypass. These changes span the HAL and
display driver. No unverified scanout addresses or relaxed waits are used
by the upload patch.
