# Phase 2 on the T61 · GTA III · 2026-12-23

**Keep build 3128 as the GTA III baseline.** The experimental driver gave
no consistent improvement on foot. Driving produced more long frames with
the candidate, but the cars and scenes differed too much to isolate a
driver effect. The Phase 2 patch is separate from the release package.

| GTA III route | 3128 FPS | Phase 2 FPS | 1% low A → B (FPS) | p99 A → B (ms) | Over 50 ms A → B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bridge on foot | 32.88 | 33.28 | 22.80 → 23.95 | 40.34 → 39.71 | 0 → 0 |
| Street on foot | 30.03 | 29.62 | 20.76 → 21.08 | 44.49 → 45.28 | 1 → 1 |
| Driving, different cars | 32.27 | 36.25 | 20.32 → 17.87 | 45.67 → 50.23 | 3 → 7 |

All three input sequences matched across builds, including the target times
and key releases. The greatest delay was 113 ms on B's bridge attack key.
Both runs reached the same [ramp in A](A/bridge_active/end.png) and
[ramp in B](B/bridge_active/end.png) with about 901 draws per interval.
The [street in A](A/street_active/end.png) and [street in B](B/street_active/end.png)
had different traffic at the same intersection. The bridge gained 1.2% and
the street lost 1.4%. One pass each cannot resolve changes this small.

The [Manana](A/drive_active/start.png) and [Idaho](B/drive_active/start.png)
both headed back toward the wreckage. The [A endpoint](A/drive_active/end.png)
shows a close-up with the HUD gone. [B](B/drive_active/end.png) still shows
the chase camera and HUD. B averaged 696 draws against A's 818, about 15%
less work by draw count. Exclude this pair from speedup estimates.

## Why the change had limited reach

Only 23 of 900 draws on the bridge and 31 of 1,010 on the street used the
new path per interval. In all three routes, only one such draw used indices,
saving just two position conversions per interval on average. The largest
opportunity for further investigation is the rest of the frame. Measure the
CPU time for existing draw submission and texture state changes before
optimizing either. There were about 1,470–1,590 texture state updates per
interval on foot in B. Color readback averaged 3.8 ms. Counts alone cannot
establish which operation limits FPS.

## GTA III test procedure

Physical ThinkPad T61 with Quadro NVS 140M, Windows 98 SE, GTA III 1.1
in Direct3D 8 at 640×480×16. Frame Sync, Frame Limiter and Trails were off.
Draw distance was unchanged. A is the 3128 profiler and B adds the XYZRHW
patch plus the vertex counters. Both used the same 3128 VxD. B ran first
for GTA III. Each pass began with a new game after rebooting.

The helper runs locally on the T61. It sends key presses through t61input.vxd
at fixed deadlines using the Windows millisecond clock. It writes the actual
input times after each 19-second section. Neither screenshots nor LAN polling
occur during a timed section. Each section has a 5.5-second pause to allow
the batched profiler log to flush. Screenshots in the scene folders show the
result after that pause. Delays between sections include LAN transfers.

- **Bridge** starts on foot on the opening bridge. Run, sprint, steer, jump,
  look back and use the attack control.
- **Street** continues down the ramp. Change direction, jump, look back and
  use the enter-vehicle control near the intersection.
- **Drive** starts only after confirming the player is in a car. Accelerate,
  change radio, steer, brake and use the handbrake. Vehicle acquisition occurs
  outside this window. Steering inputs are repeatable. Traffic, the vehicle
  and its starting position can change the result substantially.

A route records the intended keys and the times the helper submitted them.
Game simulation and the camera can diverge even with identical inputs.
Check the endpoint pictures, draw counts, uploads and maximum input error
before comparing runs. These are single passes. The comparison is most
useful where both the view and rendering work are similar.

## Measurement

Each interval ends at the completion of a GL color readback. This measures
rendering cadence. It cannot measure panel scanout, and readback time
includes both synchronization and transfer. The installed Mesa DLL does
not expose an independent per-frame GPU fence timer to the HAL.
No outliers are discarded within the measurement window. Exclude 200 ms
at both ends of each GTA III run. FPS is the reciprocal of the mean
interval. The 1% low uses the mean of the slowest ceil(N/100) intervals.
Other percentiles use nearest rank.

[results.csv](results.csv) includes draw counts, texture image uploads,
texture state updates, frame times and the input timing error in milliseconds.
The four extra counters in B give staged draws, indexed staged draws, vertex
references and distinct positions transformed, all per interval. The four
zeros in A mark the absence of the new path. These fields exclude work
submitted through pre-existing arrays or immediate mode.

## Implementation

The [HAL patch](../../../driver/vmhal9x-bin/vmhal3d-tlarrays.patch) applies
after the 3128 texture combiner patch. Each context owns a reusable array
of clip-space positions and per-position draw stamps. Indexed draws reuse
positions within the draw. A new draw always re-reads the original data.
The color and texture arrays still point into the caller's memory. The
existing XYZRHW conversion and the 3127 depth mapping are unchanged.
Consecutive eligible DP2 draws share the identity matrix stack. The driver
restores it before other commands and on return from the parser, including
errors. Unsupported layouts, varying flat colors, excessive index spans and
failed allocations retain the previous fallback.

## Reproduce

From the repository root, with the same MinGW and pinned vmhal9x checkout
used for [Phase 1](../gta3/phase1/README.md), use a fresh output directory.

```sh
tools/remote/build_phase2.sh /tmp/nv-phase2-new
python3 tools/remote/phase2_stage_test.py /tmp/nv-phase2-new/tl
python3 tools/remote/phase2_report.py analysis/t61-remote/phase2/{A,B}
```

The build script produces the original profiling HAL in proftex and the
candidate in proftl. The tl folder has the uninstrumented candidate.
Keep profiling DLLs out of installation packages. For a hardware comparison,
clear `C:\remote\p1frames.bin` before each game launch. Run p2route.exe with
bridge, street or drive while in the corresponding game state. Collect
p2route.txt as route.txt and p1frames.bin as frames.bin after each section.
The copies retained here contain only the records in the measurement windows.

## Other measurements and checks

The replay uses only geometry from the saved Half-Life c1a0 capture. It
submits 237 batches with 4,904 triangles, producing 239 GL draws per
interval. The last 192 complete logged readbacks give 191 intervals.
Throughput rose from 112.70 to 161.25 FPS (+43.1%) while p95 increased
from 9.40 to 9.94 ms. B converted 7,342 positions from 13,702 references.
The first and last RGB565 checksums matched across builds (3813697b).
This controlled test exercises substantially more indexed work than GTA III.

Earlier stationary samples are included for context. Half-Life c1a0 went
from 66.60 to 71.70 FPS with different NPC activity. Dungeon Keeper II
menu animation varied from 622 to 416 draws per interval. The level has
only a baseline run. These samples cannot establish gameplay gains.

[builds.txt](builds.txt) records SHA-256 hashes of the tested binaries and
geometry. The clean rebuild reproduced both candidate HAL object files and
the replay data. The host staging test passed 1.1 million references,
allocation failure, stamp wrap and bounds cases.

Both the [profiled](B/p2test.txt) and [uninstrumented](uninstrumented/p2test.txt)
candidate passed 8 DX6 depth cases plus 7 additional checks covering
sparse indices, strip and fan drawing, changed vertex data, both culling
directions and flat shading. Both also passed [9 D3D8 depth cases](uninstrumented/zorder.txt),
[18 texture checks](uninstrumented/texture.txt) and a
[30-frame D3D8 smoke test](uninstrumented/d3d8test.txt). The replay
rendered 260 frames per build. The checksums cover the first and last
images only.

The new portion of the shim log contained 17 successful channel acquisitions
and no trap, slow fence wait, dead GPU, wait failure or kick warning markers.
GTA III settings and the slot 1 save matched their pre-test backups byte for
byte. The T61 returned to the desktop with its original 3126 VxD and 3127
Direct3D DLL, both read back and compared with the backups. The original
virtual disc was mounted again. Temporary remote test files were removed.
