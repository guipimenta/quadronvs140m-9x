# GTA III on the T61 · startup and rendering tests

24 December 2026 · Windows 98 SE · Quadro NVS 140M · local diagnostics

**The 60–100 FPS target remains open.** The combined experimental HAL
failed startup testing. Keep it out of the game directory and the release
package. A passing pixel test or a lower synthetic draw time cannot
establish stability in GTA III.

## Active play

The screen mode was 640×480×16. Frame sync and the game limiter were off.
The [measurements](results.csv) use the same
[scripted movement](../../../../tools/remote/phase2_route.c) across builds.
Each run began with a disposable new game. The player moved, sprinted,
turned, jumped and attempted to enter a vehicle. Traffic and the final
position can vary. No remote commands or captures ran during movement.

| Run | VxD / HAL / Mesa shim | Bridge FPS | Street FPS | Bridge ms | Street ms |
| --- | --- | ---: | ---: | ---: | ---: |
| C, installed | 3126 / 3127 / 3124 | 29.95 | 27.42 | 33.39 | 36.47 |
| D, existing release components | 3126 / 3129 / 3132 | 38.78 | 37.23 | 25.79 | 26.86 |
| E, experimental combined HAL | 3126 / fast / 3132 | — | — | — | — |
| G, installed, quiet startup | 3126 / 3127 / 3124 | 29.73 | 28.42 | 33.64 | 35.19 |
| H, surface reuse, quiet startup | 3126 / surface / 3132 | 40.05 | 37.76 | 24.97 | 26.48 |

**H was the fastest complete run in this series.** Compared with D,
it saved 0.82 ms on the bridge (+3.3% FPS) and 0.37 ms on the street
(+1.4% FPS). H was faster in all [11 route sections](sections.csv).
These adjacent intervals come from one run per build. The launches also
differed in intro input, and street traffic varies. The result needs
independent confirmation. The larger D versus C gain comes from existing
driver components.

H must still save **8.30 ms on the bridge and 9.82 ms on the street**
to reach 60 FPS, or 14.97 and 16.48 ms to reach 100 FPS. The
[prior instrumented trace](../phase10/profile.csv) measured about
10.8–12.4 ms in indexed GL draws and less than 1 ms for the combined
color copy and display blit on a different HAL. The next useful measurement
is time spent preparing and submitting indexed draws on H itself. A faster
framebuffer copy alone is unlikely to close this gap.

The [phase 10](../phase10/README.md) sampler trial measured a different
boundary inside an instrumented build. Its provisional 39.83 / 38.24 FPS
result has not passed a repeatability check.

- [C start](c/bridge_active/start.png), [bridge](c/bridge_active/end.png) and [street](c/street_active/end.png)
- [D start](d/bridge_active/start.png), [bridge](d/bridge_active/end.png) and [street](d/street_active/end.png)

The images cover selected moments. C, D, G and H returned to the desktop
with a normal DLL detach and no logged GPU trap or failed wait. The
read-only clock samples before movement decoded to 275 / 550 / 302.4 MHz
for core, shader and memory. No clocks were changed.

### Timing method

[The counter reader](../../../../tools/remote/phase11_blits.h) takes VxD
display-transfer samples at 4 Hz plus the measurement boundaries. The
[report](../../../../tools/remote/phase11_report.py) checks fast-path counts,
pixel totals and timestamps. Each transfer must account for 307,200 pixels.
The count delta divided by the elapsed QPC midpoint time estimates full
frames transferred per second. It cannot measure monitor refresh, unique
images or individual frame latency. There is no 1% low estimate.

The bridge interval runs from 200 to 18,800 ms. The street interval ends
at 15,300 ms immediately before the F press. Late interior samples remain
in the data, including a 102 ms delay in C. The largest input delay in D was 28 ms,
compared with 32 ms in G. The agent retrieved the data after each route.

## Startup evidence

[Timing by launch](startup.csv) records milliseconds from the new session
in nvshim.log. The opening timestamp may wrap to 4,294,967,295 when
nvshim_logn sets the origin to GetTickCount() OR 1 on an even tick.
The [guard](../../../../tools/remote/phase11_gate.py) accepts that opening
stamp, zero and one millisecond (observed in phase 12 A while opening
the log). It checks channel acquisition, validates the first three
submission sizes, checks for faults and requires at least 16 successful
submissions and the GTA III window before a menu capture. It never
collects a screenshot during the initial gap. The guard controls measurement,
not driver stability.

- In A the installed stack resumed at 111.527 s and closed normally without
  a screenshot. In 17 earlier launches selected for the same long-start
  pattern the range was 111.423–111.626 s. This selection cannot estimate
  a failure rate.
- In B the temporary launcher created the game as a child. Remote commands
  lost access to lastrun.log. The recovered trace shows a third submission
  at 2,080.196 s and normal detach at 2,092.840 s. The obsolete launcher
  was removed. B did not measure performance.
- C and D used the standard launcher and two Escape presses. D's first
  observation ended at the same 2 MiB GART buffer as the [phase 10
  freeze](../phase10/README.md). Its third successful submission followed
  at 111.581 s. That allocation alone does not identify a failure.
- E passed the three hardware pixel checks before a black screen and a
  user-confirmed forced restart. The agent timed out checking the size of
  nvshim.log. No screenshot, route or gameplay measurement ran in E.
  The last surviving successful submission was at 120 ms and the last
  buffer record at 133 ms. No explicit GPU trap, failed wait or normal
  DLL detach survived. Buffered log entries can be lost at reset.
  ScanDisk reclaimed one lost cluster and found no directory or FAT error.
  No surface scan ran. The two private DLLs were removed after restart.
- F used the installed drivers. A separate helper held the intro files
  without sharing, then released them 45 s after the GTA III window
  appeared. The screen stayed black but the agent responded. A normal
  window close led to a 104-word submission instead of the 112-word
  menu sequence. GTA3.EXE reported c0000005 at 00581de4 during shutdown.
  The error was dismissed and process exit was verified. This establishes
  a shutdown fault in F. It does not explain E. Both movie tests have
  been retired. The default build no longer produces the movie helper.
- G used the installed drivers and untouched intro files. After launching
  the game, the controller waited 145 seconds without sending any input
  or making a remote request. The third submission occurred at 111.529 s.
  The menu matched the reference exactly. [Start](g/bridge_active/start.png),
  [bridge](g/bridge_active/end.png) and [street](g/street_active/end.png)
  captures show a playable new game. The process exited, the driver detached
  at 319.913 s and the desktop returned to 1024×768×32.
- H used the same 145-second quiet interval with the 3129 HAL plus the
  surface-only patch and private Mesa 3132. It omitted the sampler,
  address and target tracking patches. The third submission occurred at
  111.470 s. The menu matched, both routes ran and the driver detached
  at 309.474 s. [Start](h/bridge_active/start.png), [bridge](h/bridge_active/end.png)
  and [street](h/street_active/end.png) show no obvious rendering defects.

After H, GTA III had exited, the agent responded and the desktop was
1024×768×32. The test DLLs and helpers were removed. The installed
VxD, HAL, Mesa, gta3.set, slot 1 save and original gdrive.txt matched
the baseline sizes and CRC32 values. No release or installation was made.

The [earlier build 3125 notes](../../../../docs/HW3D_PLAN.md) describe
intermittent freezes in the same part of startup. Skipping the intro
inputs is a practical procedure for this T61. There is insufficient
evidence to attribute the hard freeze to a particular driver instruction,
screen capture, file or input event.

## Isolated texture and indexed draw measurements

The [grid workload](../../../../tools/remote/phase11_grid.c) uses two D3D8
devices in succession. Each device renders eight warmup frames followed by
40 measured frames in balanced order. Each frame contains 960 indexed draws
and 61,440 vertex records. Each tile covers 20×16 pixels. The four modes
hold state fixed, rotate 32 texture objects, change filtering and address
modes, or do both. The test checks the center region of every tile after
timing the batch, color copy and lock. Solid colors detect wrong bindings.
The separate filtering tests exercise the sample values.

| Variant | Change from 3129 | Repeats | Fixed ms | Bind ms | Mixed ms |
| --- | --- | ---: | ---: | ---: | ---: |
| Installed | 3127 HAL with 3124 Mesa | 1 | 14.21 | 25.78 | 26.03 |
| submit | 3129 with 3132 Mesa | 8 | 6.36 | 15.02 | 15.23 |
| state | Wrap state and LOD bias | 2 | 6.31 | 14.68 | 15.03 |
| stack | State plus sampler | 2 | 6.35 | 14.10 | 14.50 |
| fast | Stack plus surface metadata | 4 | 6.35 | 12.87 | 13.35 |
| unit | Fast plus texture target tracking | 4 | 6.34 | 12.77 | 13.30 |
| surface | Surface metadata alone | 4 | 6.37 | 13.92 | 14.11 |

[Full medians](grid.csv) use successful [device logs](grid/) from the
T61. Each repeat adds 20 samples to each mode. All private tests used
3132 Mesa in the remote working directory. The surface-only comparison
interleaved runs 1–4 with submit 5–8. Their median mixed batch plus copy
times were 14.112 and 15.253 ms. The GPU work, geometry, state changes
and synchronization points in this test differ from GTA III. These
numbers cannot be converted to a predicted game frame rate.

The [surface patch](../../../../tools/remote/phase11_surface.patch) reuses
a copy of DirectDraw surface metadata within a scene. A hit needs a clean
surface and a matching nonzero UID and address. A change in the VxD
notification index invalidates the copies. The texture data, dirty checks,
GL binding and upload logic remain live. The VxD index wraps after
16,384 notifications. A complete lap between observations would be
indistinguishable from no change. This experimental cache has not been
validated against that workload.

The [target tracking patch](../../../../tools/remote/phase11_unit.patch)
saves very little over the combined build. Neither combined build is
recommended for installation. See also the [XP comparison](../phase9/xp-rendering.md)
for the motivation to emit less redundant state. It provides no measured
XP frame rate.

## Reproduction and checks

The [build](../../../../tools/remote/build_phase11.sh) stages private
variants under a new local directory. The export set needs the T61 system
DLLs used by the HAL, Direct3D 8, OLE, shell and multimedia helpers.
Running the build or reports does not launch the game or deploy files.

~~~sh
d=analysis/t61-remote/gta3/phase11
tools/remote/build_phase11.sh /tmp/nv11-new "$EXPORTS"
python3 -B tools/remote/phase11_test.py
python3 -B tools/remote/phase11_report_test.py
python3 -B tools/remote/phase11_grid_report_test.py
python3 -B tools/remote/phase11_grid_report.py "$d"/grid/*.txt
python3 -B tools/remote/phase11_report.py "$d"/?
python3 -B tools/remote/phase11_report.py --sections "$d"/d "$d"/h
~~~

The sanitized simulations cover 200,000 wrap and bias updates, 100,000
sampler draws, 200,000 surface lookups and 200,000 target switches.
The surface simulation reused metadata 35,208 times. The hardware
[draw tests](validation/p3tex.txt), [indexed meshes](validation/p9tex.txt)
and [sampler tests](validation/p10tex.txt) gave identical output on
submit, fast, unit and surface. The two sampler devices both returned
pixel signature ad660000.

For a future installed-driver launch, the
[controller](../../../../tools/remote/phase11_launch.py) reproduces G's
quiet interval. It refuses a running game, a movie helper or a local
driver override. Give it a fresh directory. It never starts a second
instance or sends input when initialization is incomplete. A launch
check leaves the game open and cannot by itself certify successful play.

~~~sh
python3 -B tools/remote/phase11_launch.py /tmp/nv11-launch --capture
~~~
