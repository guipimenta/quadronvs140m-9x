# GTA III · Paparazzi Purge loading-screen freeze

24 December 2026 · ThinkPad T61 · Quadro NVS 140M · Windows 98 SE · 511 MiB RAM

**The v3133 gameplay session ran out of graphics allocation space.** The
player reported a freeze during mission 33, between Staunton Island and
Portland. The loading screen appeared during the boat chase. Windows
still responded to Ctrl+Alt+Del. The player reported a good result after the
[system update](../../../../dist/system/INSTALL.txt). The measurements
below come from separate Direct3D 8 tests. We have no post-update
mission trace to confirm the same memory behavior in gameplay.

## Evidence from the interrupted session

The relevant session used VxD 3126, Mesa shim 3132 and the 16,384-dword
submission threshold from the game-local v3133 package. Its timestamps
are elapsed times since the shim opened. A separate shim 3124 session
followed it in the same log.

| Elapsed | Observation |
| --- | --- |
| 04:28.515 | 62.0 MiB in use in the graphics system-memory heap |
| 13:43.351 | 216.4 MiB in use |
| 24:46.249 | 252.25 MiB reserved, with a 255 MiB limit |
| 26:30.239 | 242.84 MiB in use at the last periodic sample |
| 27:06.330 | First denied expansion and failed 64 KiB allocation |
| 27:06.332 | 4,618 live buffers occupied 338 MiB across both heaps |
| 27:10.244 | GPU commands were still being submitted |
| 27:10.273 | Final log entry, with no normal DLL detach recorded in this session |

The largest free VRAM block was 64 KiB, with 156 KiB free in total.
The system-memory heap (GART) needed another slab of at least 4 MiB
and had only 2.75 MiB left under the limit. It logged **4,398 denied
growth attempts over 3.943 seconds**, including retries. The shim samples
its separate heap failure messages. There were 49 of these. The records
do not establish how many distinct images failed.

The first dump contained 4,460 color buffers of 64 KiB (278.75 MiB) and
99 of 256 KiB (24.75 MiB), all storage kind 0x70. Sizes were logged
after rounding. We cannot recover the original dimensions or determine
the exact savings for the mission. The log contains no GPU trap or
timeout. Allocation pressure is the strongest explanation for the
stall. The evidence does not establish a leak or when the issue began.

The player saw a displaced taskbar after ending GTA III. The display
log records a switch away from 640×480×16 and initialization at
1024×768×32. By the first remote check, the shell taskbar spanned
y=740–770 on the 768-line desktop. It also returned there after every
test. The transient displacement was not reproduced. No shell settings
were changed.

## Build 3134

The [Mesa patch](../../../../tools/remote/phase15_gart.patch) keeps the
existing 64 KiB VRAM allocation and cache behavior. When those fail,
small, ordinary color images can use whole **4 KiB** GART pages.
Mesa already includes its row, tile and mip-chain padding in the request.
The VxD programs storage kind per 4 KiB GART page. Each image owns all
of its pages, and the guard page between slabs stays outside the heap.

The path accepts only kind 0x70, VRAM plus NOSNOOP flags, exactly
4 KiB alignment and sizes from 1 through 60 KiB. Larger, depth,
contiguous and more strongly aligned requests retain their old paths.
The smaller size takes effect only after GART succeeds, so a retry in
VRAM retains its original alignment and size. The cap, slab policy,
GPU submission, HAL and VxD are unchanged. Denial messages now include
a running count and are sampled every 256 attempts starting with the first.

## Validation

[Results](results.csv) separate reserved slab bytes from periodically
sampled heap use. The [Direct3D 8 test](../../../../tools/remote/phase15_stream.c)
runs from a temporary folder with its own DLLs. Each device draws indexed
quads, reads back RGB565 and checks four quadrants per texture. Both
devices must return the expected pixels. The tests use generated images,
with no game assets, save loads or mission scripts.

| T61 workload, two devices per run | Peak GART reserved | Pixel checks per run | Wrong |
| --- | ---: | ---: | ---: |
| v3133, 1,920 textures, 6 scenes per device | 164 MiB | 84,480 | 0 |
| Candidate, same workload | 24 MiB | 84,480 | 0 |
| Candidate, 26 scenes per device | 24 MiB | 391,680 | 0 |
| Candidate, 4,559 then 4,800 concurrent textures | 32 MiB | 74,872 | 0 |

Both short configurations and the extended candidate workload were run
twice. The repeat runs reproduced the same peak reservations and zero
wrong pixels. All seven processes detached cleanly, with no recorded
trap, timeout, heap failure or cap denial.

The identical short workload used 140 MiB less reserved GART space
(85.4%). The extended run replaced half the texture set 24 times on
each device. The last workload held 4,460 small RGB565 and 99 larger
ARGB8888 textures, then loaded another 241 without releasing the first
set. It approximates the two dominant populations in the dump. It
does not model all other game allocations, streaming, or timing. We
avoided running that largest workload with the failing allocator on
the laptop. These tests do not measure gameplay FPS.

The [Linux allocator test](../../../../tools/remote/phase15_gart_test.py)
compiles the placement, heap, slab and free routines from both shims
with ASan and UBSan. It supplies a mock VxD and 1,500 VRAM slots. With
a 3 MiB staging allocation and mixed synthetic image sizes, the control
stopped at 5,421 of 5,960 images with 252 MiB reserved. The candidate
held all 5,960 in 72 MiB of reserved GART plus VRAM. It survived 24
rounds of replacement, checks for overlaps, slab boundaries, full
reclamation and a forced VRAM retry.

## Reproduction and further testing

Use the [phase 14](../phase14/README.md) build environment and fresh
output directories. The export set for the test programs must include
D3D8.DLL. The scripts build locally and leave the laptop untouched.

```sh
tools/remote/build_phase14.sh HAL_DIRECTORY WIN98_EXPORTS hal
tools/remote/build_phase15.sh MESA_DIRECTORY WIN98_EXPORTS
python3 -B tools/remote/phase15_report.py nvshim.log --shim 3134
```

Combine HAL_DIRECTORY/vmhal3d.dll with MESA_DIRECTORY/mesa3d.dll.
The Mesa binary tested on the T61 has SHA-256
`abe9f5eb1edd41d5f2626d2af8fc17b644c564a9747456295169fb9b1e033fa3`.
The unchanged HAL has SHA-256
`aa1670feca844a5af124a21d295a7f7bb842573295b4149fccf32aeff990220a`.
A clean rebuild passed the Windows 98 import checks and had an identical
Mesa code section.

The [log reader](../../../../tools/remote/phase15_report.py) emits a row
per session. Identify the game by its launch window and elapsed time,
since the test programs also load this shim. Sampled counters provide
lower bounds. A blank peak-use field means the session ended before the
first periodic heap sample.

To repeat the gameplay test, try Paparazzi Purge and the Staunton–Portland
loading screen after sustained gameplay comparable to the original
27-minute session. Repeat the crossing, check water, boats, HUD and
textures, and exit normally. Confirm a usable desktop, the taskbar at
the bottom, normal detach, no cap hits or allocation failures, and no
traps or timeouts. If the heap continues to grow over repeated trips,
trace texture lifetime and deletion before changing the memory budget.

## T61 system installation · 24 December 2026

The tested Mesa 3134 and phase 14 HAL are now in C:\WINDOWS\SYSTEM.
The VxD remains 3126. The two v3133 game-local DLLs were removed
from the GTA III directory. Save slot 1 and game settings retained
their previous lengths and CRC32 values. No reboot was needed.

A separate Direct3D 8 check with no local DLLs confirmed both module
paths pointed to the Windows system folder on two device creations.
The log identified shim 3134, 24 MiB reserved, no allocation failures,
and a normal detach. All 84,480 samples matched.
