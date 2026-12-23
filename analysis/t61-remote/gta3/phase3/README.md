# GTA III on the T61 · draw submission and textures · 2026-12-23

**The strongest comparison is the bridge.** The candidate improved from
33.05 to 34.12 FPS (+3.2%) at almost the same draw count. Texture refresh
took 1.10 ms less per frame. Actual GL draw submission time barely changed.
Keep this as a test patch until it has repeated runs and broader coverage.

| Route | 3128 FPS | Candidate FPS | 1% low A → B (FPS) | p99 A → B (ms) | Over 50 ms A → B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bridge | 33.05 | 34.12 | 23.50 → 23.74 | 40.16 → 38.81 | 1 → 1 |
| Street | 28.14 | 29.70 | 17.57 → 20.29 | 52.53 → 45.82 | 17 → 2 |
| Driving input sequence | 31.03 | 30.39 | 22.35 → 19.76 | 44.45 → 49.32 | 0 → 4 |

The target keys and timings matched across runs. Actual key timing varied
by up to 72 ms. See the [full measurements](results.csv).

- **Bridge.** The [baseline](A/bridge_active/end.png) and
  [candidate](B/bridge_active/end.png) reached the same ramp with 905
  and 901 draws per frame. FPS was higher and texture refresh took less
  time in [all six consecutive sections](bridge.csv). Each section covers
  3.1 seconds, with intervals assigned by end timestamp. These are parts of
  a single pass per driver. The slowest frame rose from 50.31 to 53.75 ms.
- **Street.** Both runs reached the intersection. [A](A/street_active/end.png)
  ended outside the burger shop and [B](B/street_active/end.png) was
  still in the road. B had 2.5% fewer draws. Its 5.5% higher average and
  improved slow frames may partly reflect the different scenes.
- **Driving.** A started in a [Rumpo](A/drive_active/start.png) and
  [finished on foot](A/drive_active/end.png). B started in a
  [taxi](B/drive_active/start.png) and [remained in it](B/drive_active/end.png).
  B had 15.7% more draws. Exclude this pair from speedup estimates.

## Where the time went on the bridge

| Per interval | 3128 | Candidate |
| --- | ---: | ---: |
| Texture state updates | 1,508 | 1,049 |
| Surface lookups in ApplyTextureState | 1,024 | 154 |
| GL array pointer calls | 2,606 | 2,575 |
| Texture refresh | 5.83 ms | 4.73 ms |
| Array setup | 1.41 ms | 1.30 ms |
| GL array draw calls | 14.19 ms | 14.17 ms |
| Color readback | 3.81 ms | 4.12 ms |

Texture refresh fell 18.9% on the bridge and 18.3% on the street. The
changes were tested together, so these timings cannot isolate the gain
from each change. Pointer calls fell only 1.2% on the bridge. The driver
still spent about 16.3 microseconds per GL array draw. The next useful
measurement is a breakdown inside Mesa's draw path, including client
vertex and index uploads, state validation, command submission and waits.

## Test setup

The T61 ran Windows 98 SE on a Quadro NVS 140M. GTA III 1.1 used D3D8
at 640×480×16. Frame Sync, Frame Limiter and Trails stayed off. Both
configurations used the 3128 VxD. A used the 3128 HAL, B used the same
source with [the submission patch](../../../../driver/vmhal9x-bin/vmhal3d-submit.patch).
Neither includes the Phase 2 XYZRHW experiment. Both had identical
profiling hooks. A ran first. Each run began with a fresh boot and new game.

The [route helper](../../../../tools/remote/phase2_route.c) runs locally on
the T61. Bridge and street are consecutive 19-second routes with running,
turning, jumping and interaction keys. Drive starts after confirming entry
into a car, then uses acceleration, radio, steering, braking and handbrake
keys. The helper checks for the GTA3 window before pressing keys and logs
actual submission times. The game can react differently to the same
inputs. The endpoint screenshots follow a 5.5-second buffer flush delay.
Acquiring a vehicle, taking screenshots and transferring data were outside
the measurement windows. Each driver had one pass per route.

## What changed

- The D3D8 fixed-function path recalculates stream pointers on a buffer
  change. When the vertex format code is unchanged, it preserves the
  texture units' existing dirty flags instead of marking all units dirty.
- Each GL context tracks the last pointer, stride and component count for
  each array slot, plus the selected client texture unit. Array enables
  remain independent. The driver reads current vertex bytes every draw.
  This relies on the HAL owning the client arrays and using no array VBOs.
- After a clean texture load, the immediately following state update can
  reuse the surface and binding. Uploads and missing surfaces take the
  normal lookup path. The temporary surface pointer expires before the
  next unit. Sampler parameters, matrices, alpha test and the 3128
  combiner cache still run. Draw order and batching are unchanged.

## Interpreting the data

The report retains all color readback completion timestamps between 200
and 18,800 ms after each route starts. FPS is the reciprocal of the mean
interval, including slow frames. The 1% low uses the mean of the slowest
ceil(N/100) intervals. Percentiles use nearest rank. This measures render
cadence. Display scanout and GPU-only time are unavailable.

The profiler uses the low 32 bits of RDTSC with unsigned differences
between adjacent readbacks and scales the aggregate by elapsed performance
counter time. The T61 timestamp rate is recorded in MHz. The regions are
approximate elapsed CPU-side times, including driver waits, preemption and
timer overhead. No serialization or explicit GPU synchronization was added.
The timings below are per completed interval.

- `refresh_ms` covers MesaDrawRefreshState including texture loads, lookups
  and any uploads. `lookups` counts only surface lookups in ApplyTextureState.
  `updates` counts calls to that function and `reloads` counts dirty bindings.
- `arrays_ms` covers MesaFastArrays including eligibility checks. `pointers`
  counts GL client pointer calls. `arrays` counts draws using client arrays.
- `submit_ms` includes glDrawArrays and glDrawElements on that path. It
  excludes immediate mode, setup, cleanup and other driver work.
- `readback_ms` includes waiting for rendering and transferring pixels.
  These measurements don't separate GPU work from CPU submission cost.
- `skip_pct` is the fraction of texture updates that skipped combiner
  setup in the existing 3128 cache. Its denominator changes across runs.

## Reproduction

Use a fresh output folder and the [Phase 1](../phase1/README.md) toolchain.

```sh
tools/remote/build_phase3.sh /tmp/nv-phase3-new
python3 -B tools/remote/phase3_report.py analysis/t61-remote/gta3/phase3/{A,B}
python3 -B tools/remote/phase3_report.py --bridge-splits analysis/t61-remote/gta3/phase3/{A,B}
```

The build produces time-tex and time-submit for profiling, and submit for
ordinary testing. Keep the profiling DLLs out of installation packages.
[builds.txt](builds.txt) contains hashes of the tested files. A clean rebuild
matched the HAL object files and the code and data sections of the binaries.

For a hardware run, clear `C:\remote\p1frames.bin` before launching GTA III.
Run p2route.exe with bridge, street or drive in the corresponding game
state and collect p2route.txt as route.txt after each section. The complete
p1frames.bin can be collected after game exit. The report accepts it as
frames.bin in each scene folder. The copies here retain just the samples
in each window. The Phase 3 records are 84 bytes each and differ from earlier
profilers. Compare key schedules, actual event times and screenshots before
drawing conclusions from the CSV.

## Hardware validation

The [3128 profiler](A/submit.txt), [candidate profiler](B/submit.txt) and
[ordinary candidate](uninstrumented/submit.txt) all passed the same 34
pixel checks across two D3D8 devices. The extended texture test uses an
XYZ array and a two-color texture to check wrap versus clamp, changed
pointers and strides, changed contents, rebinding, and the diffuse array.
The ordinary candidate also passed the original [18 texture checks](uninstrumented/texture.txt),
[8 DX6](uninstrumented/zorder6.txt) and [9 DX8](uninstrumented/zorder.txt)
depth checks, and the [30-frame smoke test](uninstrumented/d3d8test.txt).
The 18 original cases overlap the 34 extended cases.

The offline report rejected a truncated capture, an unbalanced key sequence
and a timestamp counter discontinuity on each baseline route. The two
profiled builds had an aggregate timestamp rate of 1,795.5 MHz. The report
checks individual intervals against the performance counter with 10% tolerance.

The 547,096 new bytes in the T61 shim log contained nine successful GPU
channel acquisitions and no trap, slow fence wait, GPU dead, wait failure
or kick warning markers. The GTA III settings and slot 1 save matched their
backups after each game exit. The original 3126 VxD and 3127 Direct3D DLL
were restored and compared byte for byte with their backups. The remote
test files were removed. The 3128 distribution remains unchanged.
