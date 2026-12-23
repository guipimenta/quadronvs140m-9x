# GTA III on Windows 98 SE · shared NV50 vertex uploads

Build 3132 copies interleaved client vertex data once per draw. Relative to
the 3131 upload path it saved **0.83 ms per frame on the bridge and
1.11 ms on the street** in the two confirmation runs. Average FPS rose
in both scenes in all three trials. See [the XP driver analysis](xp-rendering.md)
for the architecture comparison and the constraints on a direct GPU display path.

## Results

These [pooled confirmation runs](repeats.csv) isolate the shared upload
change. They use two fresh games, B and C, with both paths in each game.

| Scene | Original FPS | Shared FPS | Gain | 1% low FPS, original → shared | p99 ms, original → shared |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bridge | 32.68 | 33.59 | +2.8% | 23.40 → 23.54 | 39.86 → 40.46 |
| Street before entry attempt | 30.92 | 32.02 | +3.6% | 22.10 → 22.38 | 44.79 → 42.67 |

Shared uploads won 42 of 55 complete bridge blocks and 38 of 43 street
blocks. Neither path exceeded 50 ms in the primary B and C windows.
Including the [entry attempt](repeats-full.csv), the pooled street timing improved from
29.86 to 31.02 FPS, with four intervals over 50 ms on the original
path and none on the shared path.
The improvement in average FPS was more consistent than the change in
slow frames. The bridge 1% low fell from 25.07 to 23.00 in B and rose
from 22.58 to 24.45 in C. The street 1% low dipped by 0.15 FPS in C.
The pooled bridge p99 was 0.60 ms slower. These short runs offer limited
precision on the slowest frames.

An interval near the same turn occurred in [A](A/bridge_active/frames.bin)
at 11.681 s (51.75 ms, original), [B](B/bridge_active/frames.bin) at
11.766 s (49.57 ms, shared) and [C](C/bridge_active/frames.bin) at
11.792 s (44.55 ms, original). Each recorded 870 draws. The traces do not
identify the cause. All three are retained in [the pooled data](all.csv).

| Per frame in B and C | Bridge original | Bridge shared | Street original | Street shared |
| --- | ---: | ---: | ---: | ---: |
| Draws | 891 | 891 | 941 | 942 |
| Scratch copies | 428 | 143 | 515 | 176 |
| Uploaded bytes | 2,095,737 | 703,300 | 2,141,538 | 733,443 |
| Copy time (ms) | 0.951 | 0.383 | 1.071 | 0.446 |
| NV50 draw time (ms) | 5.953 | 5.271 | 6.441 | 5.501 |
| Readback time (ms) | 3.211 | 3.244 | 2.897 | 2.901 |

## Choosing the change

[Run A](results.csv) compared four modes. Streaming stores increased the
measured copy time versus plain sharing. Their additional FPS gain was
small in a single trial. Lowering the inline threshold helped the bridge
but lost ground to plain sharing on the street. Only the shared upload
change went into the confirmation runs and release.

| Mode | Bridge FPS | Street FPS | Bridge copy ms | Street copy ms |
| --- | ---: | ---: | ---: | ---: |
| Original | 32.46 | 30.37 | 1.007 | 1.130 |
| Shared upload | 33.72 | 31.12 | 0.390 | 0.460 |
| Shared with aligned streaming stores for copies ≥1 KiB | 33.81 | 31.27 | 0.449 | 0.528 |
| Shared with threshold 16 instead of 64 | 34.09 | 30.86 | 0.628 | 0.734 |

The [production patch](../../../../driver/mesa9x-bin/nv50-interleaved.patch)
applies to both first binding and updating existing vertex buffers. It
requires at least two strided client buffers with equal stride, an
address span within one record, at least two vertices and no instancing.
For every participating attribute the original copy length is at least
one stride plus its field size. The ranges therefore overlap and their
union includes no new bytes. Unsupported layouts and allocation failures
return to Mesa's existing per-buffer path. Constant attributes stay on
the existing path. No cross-draw caching, threshold change or fence
removal is involved.

## Method

The ThinkPad T61 used Windows 98 SE, the Quadro NVS 140M, the installed
3127 HAL and 3126 VxD. The test loaded a private Mesa DLL in GTA III 1.1
at 640×480×16 with frame sync and the frame limiter off. Each trial used
a fresh new game and the [same timed route](../../../../tools/remote/phase2_route.c).
The player ran, turned and jumped, then attempted to enter a vehicle.
Traffic and the result of the interaction varied. Screenshots and remote
commands were outside each timed sequence.

The main street window ends before the earlier of the scheduled and
actual F press. [Full street results](full-street.csv) include the
subsequent interaction. The bridge window covers 200–18,800 ms.
[Sections](sections.csv) split these windows into 3.1 s segments.
No menu, idle or loading intervals enter the route numbers.

Each sample measures elapsed time between consecutive completed color
readbacks using QueryPerformanceCounter. These are frame intervals at the
driver boundary, not scanout timings. Cycle counters estimate time spent
in individual operations and may include descheduling. Draw time includes
validation and copies, so the columns are not additive. FPS is the
reciprocal mean interval. The 1% low uses the slowest 1% of intervals,
rounded up.

Each group of 16 frames contains a balanced sequence of modes. Assignments
rotate across groups to distribute trace writes. Every 61st frame checks
the transferred bytes against each original attribute range on the shared
paths. The main report excludes that frame for every mode. See the
[unfiltered timing](keep-checks.csv) and the [complete balanced blocks](blocks.csv).
A block interrupted by a check or a route boundary is excluded only from
the block comparison. Pooled results combine individual intervals within
each route without joining the end of one process to the next.

## Reproduction

Use the prepared Mesa9x tree from [Phase 8](../phase8/README.md) and the
Windows 98 export DLLs. The build uses a new output directory for each
variant. The release has no timing hooks or mode switching.

```sh
tools/remote/build_phase9.sh /tmp/p9-a "$EXPORTS" compare
tools/remote/build_phase9.sh /tmp/p9-b "$EXPORTS" repeat
tools/remote/build_phase9.sh /tmp/p9-release "$EXPORTS" release
python3 -B tools/remote/phase9_upload_test.py /tmp/p9-release/mesa/mesa-25.1.x/src/gallium/drivers/nouveau/nv50/nv50_vbo.c
python3 -B tools/remote/phase8_bufctx_test.py /tmp/p9-release/drv/nvshim.c
python3 -B tools/remote/phase9_report_test.py
d=analysis/t61-remote/gta3/phase9
python3 -B tools/remote/phase9_report.py "$d"/{A,B,C}
python3 -B tools/remote/phase9_report.py "$d"/{A,B,C} --blocks
python3 -B tools/remote/phase9_report.py "$d"/{B,C} --pool
i686-w64-mingw32-gcc -O2 -Wall -Werror -s driver/vmdisp9x-nv/tools/interleaved_test.c -ld3d8 -o /tmp/p9tex.exe
```

The diagnostic builds append binary records in groups of 16 to
`C:\REMOTE\p9frames.bin`. Start each process with an empty trace.
The archived frames.bin files contain only the route windows and can be
replayed with the report commands above. The four-way trial used a shim
reporting 3131. The repeats and the final build report 3132 and explicitly
check the 32-bit scratch offset limit on wider development hosts as well.

## Verification and scope

The three full diagnostic traces contain 93,563 sampled attribute
comparisons, with zero mismatches. The published windows contain 21,248
of those checks. The complete traces include loading and idle frames,
which do not enter the FPS results. The checks compare scratch contents
with client bytes before GPU fetch. They cannot detect every rendering
error, so a separate test checks rendered pixels.

The host replay used the actual production helper with a simulated
scratch allocator. AddressSanitizer and UndefinedBehaviorSanitizer
passed 50,000 valid layouts and 50,000 fallback cases. The earlier buffer
reference test also passed 120,000 operations.

The release DLL passed the [Win98 import check](imports.txt). Its SHA-256
is `a884323cb4c82a0e3be9e854a3926acb5226cebf8f7f07496907528bb8db1656`.
The versioned ZIP contains this exact DLL. A fresh rebuild differed only
in the PE timestamps and checksum.

On the T61 the release passed [34 draw and texture checks](release/submit.txt),
[18 texture checks](release/texture.txt), [depth ordering](release/zorder.txt),
[depth bias](release/zorder6.txt) and the [D3D8 smoke test](release/d3d8test.txt).
The [indexed test](release/indexed.txt) also ran 64 draws on each of two
devices with 24- and 36-byte strides, changing colors and a nonzero
starting vertex. It checked 192 pixels after each draw.

The same uninstrumented DLL ran a new game from the
[opening bridge](release/bridge_active/start.png) through the active
[bridge](release/bridge_active/end.png) and [street](release/street_active/end.png)
sequences. No hangs, GPU traps, wait failures or visible defects in the
sampled captures were observed. The game exited normally. The new DLL was
private to the tests. The system drivers, GTA III settings and slot 1 save
matched their original checksums afterward. No full-package reboot, other
game, resolution or XP runtime comparison was part of this trial.
