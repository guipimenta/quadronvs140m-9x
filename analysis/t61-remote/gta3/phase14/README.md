# GTA III on Windows 98 SE · Mesa indexed drawing

24 December 2026 · ThinkPad T61 · Quadro NVS 140M · 640×480×16

**The repeated stream build delivered 46.77 FPS on the bridge and
43.28 FPS on the street.** The 60–100 FPS target remains open.
The test builds were private to the game. The installed drivers, game
settings and save were verified after exit.

| Active play | Bridge FPS | Street FPS before entry |
| --- | ---: | ---: |
| [Phase 13 C and D](../phase13/project.csv) | 42.239 | 40.344 |
| [B · indexed Mesa and HAL material reuse](indexed.csv) | 46.025 | 42.255 |
| [C · stream](p14c/bridge_active/end.png) | 46.943 | 43.646 |
| [D · same DLLs, fresh game](p14d/bridge_active/end.png) | 46.592 | 42.922 |
| [C and D pooled by elapsed time](stream.csv) | **46.767** | **43.284** |
| Improvement over phase 13 | **10.72%** | **7.29%** |
| Frame time saved | 2.293 ms | 1.684 ms |
| Additional time to save for 60 FPS | 4.716 ms | 6.436 ms |
| Additional time to save for 100 FPS | 11.383 ms | 13.103 ms |

Including the [vehicle-entry attempt](full-street.csv), the street rose
from 39.40 to 41.91 FPS. All 11 [pooled sections](sections.csv) improved.
Individually, 21 of 22 section measurements exceeded both controls. The
sections share the same two launches and are correlated. The fastest
pooled section averaged 52.46 FPS. The first three seconds on the bridge
averaged 37.98 FPS and the last part of the street averaged 35.68 FPS.
The latter saved only 0.26 ms per frame and still needs 11.36 ms to
reach 60 FPS. Display-copy ticks per frame rose in all 11 sections.

The [measurements](results.csv) use the VxD's complete 307,200-pixel
transfers divided by QPC elapsed time. Frame sync and frame limiting
were off. Each fresh game used the same timed inputs to run, sprint,
turn, jump and try to enter a vehicle. The bridge window runs from
200 to 18,800 ms. The street window stops at 15,300 ms before F.
The extra street result continues to 18,800 ms. Screenshots and remote
commands were outside the timed segments. No slow samples were removed.
For C and D, the largest input delay was 71 ms and the longest sampling
delay was 116 ms. These counters measure throughput and cannot resolve
individual frame times.

Traffic and the character's path varied. B started moving later in the
game's day and had an input 102 ms late. C and D reached the end of
the bridge at the same in-game time, then ended at different positions
on the street. The results support the combined improvement over phase
13. The small difference between B and C/D needs a more tightly
controlled comparison to isolate the extra Mesa changes.

- B · [start](p14b/bridge_active/start.png), [bridge](p14b/bridge_active/end.png), [street](p14b/street_active/end.png)
- C · [start](p14c/bridge_active/start.png), [bridge](p14c/bridge_active/end.png), [street](p14c/street_active/end.png)
- D · [start](p14d/bridge_active/start.png), [bridge](p14d/bridge_active/end.png), [street](p14d/street_active/end.png)

## Release v3133

The [GTA III update](https://github.com/guipimenta/quadronvs140m-9x/releases/tag/v3133)
contains the exact uninstrumented DLLs from C and D. After the benchmark
cleanup, that pair was installed beside `gta3.exe` and verified on the T61.
The system HAL, Mesa and VxD stayed unchanged. The shim still identifies
itself as 3132. See [installation and rollback](../../../../dist/gta3/INSTALL.txt).

## Where time went

The [instrumented run](p14a/results.csv) used the corrected phase 13 HAL.
It alternated between the phase 12 renderer at 16,384 words per submission
window and the [indexed path](../../../../tools/remote/phase14_index.py).
Each 16-frame group contained eight frames of each mode. The order
reversed in the next group. These are CPU intervals including nested
calls and stalls. Adding them would double-count work.

| Per frame | Bridge control | Bridge indexed | Street control | Street indexed |
| --- | ---: | ---: | ---: | ---: |
| Indexed calls | 867 | 868 | 929 | 928 |
| GL indexed draws, ms | 10.960 | 10.722 | 11.514 | 11.257 |
| Draw preparation, ms | 2.302 | 2.265 | 2.337 | 2.371 |
| State tracker, ms | 2.811 | 2.806 | 2.964 | 2.933 |
| NV50 validation, ms | 2.546 | 2.585 | 2.912 | 2.766 |
| Inline vertex emission, ms | 0.742 | 0.605 | 0.755 | 0.626 |
| Color readback including waits, ms | 3.840 | 3.814 | 3.522 | 3.497 |
| Profiled FPS | 40.24 | 40.56 | 37.99 | 38.34 |

Every 61st frame retained the original translator to check the emitted
bytes. All 14,843 checked packets matched. The primary means exclude
these frames in both modes. [All frames](p14a/all-frames.csv) keep them.
The [paired report](p14a/blocks.csv) drops whole groups containing a check.
Emission was faster in 33 of 34 bridge groups and 25 of 26 street groups.
For total frame time that fell to 18 of 34 and 13 of 26. The average
savings per paired group were 0.174 and −0.008 ms per frame. This
experiment alone gives weak evidence of a gameplay gain.

### Which work changed

1. The indexed build includes the [phase 13 Mesa patch](../../../../tools/remote/phase13_mesa.patch).
   It retains full fragment program selection and checks the resolved program.
   The [packed gather](../../../../tools/remote/phase12_inline.h) reads the
   current draw's vertex bytes for eligible 16-bit packets. Only all-user
   layouts eligible for that path can skip setting up the generic translator.
   When only constant buffers, textures, samplers, vertices or arrays are
   dirty, NV50 starts at the relevant end of its existing validation table.
   The same callbacks still run in order.
2. The first profile still recorded roughly 880 program checks and over
   1,050 constant updates per frame. Mesa marks lighting constants and
   fixed-function vertex programs dirty on color material changes. The
   [HAL change](../../../../tools/remote/phase14_material.patch) keeps the
   mode active across compatible D3D8 array draws in one command buffer.
   It ends the run before material writes, immediate draws, mode changes,
   constant color and scene or command boundaries. It also avoids setting
   the same default normal repeatedly.
3. The [stream build](../../../../tools/remote/phase14_stream.py) adds a
   [16-bit SSE2 bounds scan](../../../../tools/remote/phase14_index16.h)
   for 32 or more indices without primitive restart. A single complete 2D
   texture on unit zero with explicit combiners can reuse derived state.
   The binding reference, dirty flags, shader key and texture views still
   update. NV50 can keep the same validated and locked fragment sampler
   on the current context with no pending sampler changes. Other cases use
   the original paths.

All builds preserve the installed VxD, GPU clocks, synchronization,
submission limit, resolution and image quality settings. No vertex
addresses or index bounds are cached between draws.

### Isolated rendering checks

The [lighting test](../../../../tools/remote/phase14_light.c) changes vertex
colors every draw. It covers normal arrays, default normals, transformed
vertices, material writes and lighting transitions. Each test creates
two devices in turn. Each device draws 768 indexed tiles per frame, checks
each RGB565 center and discards two warmup frames from timing. The
[comparison](light.csv) uses the same indexed Mesa DLL on both sides
and three launches per HAL, in old/new/new/old/old/new order.

| Lighting test | Old HAL median | New HAL median | Time saved |
| --- | ---: | ---: | ---: |
| Stable mode | 10.498 ms | 5.964 ms | 43.19% |
| Changing modes | 13.521 ms | 10.031 ms | 25.81% |

The [unlit grid](grid.csv) measures 960 indexed draws per frame. The
indexonly rows isolate the new Mesa path using the older corrected HAL.
The p14a rows include detailed timing overhead. The [validation logs](validation)
also cover texture and device changes, the extended grid and the 4,608
tile scene. The scene output matched the phase 13 reference byte for byte.

## Where further tuning stalled

The last [lookup experiment](../../../../tools/remote/phase14_lookup.py)
tested the currently bound vertex layout and fragment sampler before
hashing either key. It passed 1,056 host key mutations and the hardware
pixel checks. It was slightly slower on every test below. The results
give no reason to adopt it or to risk another game launch. These
medians are from [grid](grid.csv) and [lighting](light-variants.csv)
tests. Differences this small can reflect run-to-run variation.

| Median ms, lower is faster | C | D | E with lookup |
| --- | ---: | ---: | ---: |
| Fixed | 5.334 | 5.335 | 5.346 |
| Texture changes | 10.338 | 10.357 | 10.459 |
| State changes | 6.556 | 6.566 | 6.569 |
| Both | 11.046 | 10.992 | 11.132 |
| Stable light mode | 6.016 | 6.022 | 6.072 |
| Changing light modes | 10.124 | 10.178 | 10.236 |

The [profile by section](p14a/sections.csv) shows two different costs.
On A's indexed path, readback including outstanding work took 6.53 ms
at the bridge start and 2.37 ms in its fastest section. The last street
section averaged 1,194 indexed calls and 14.09 ms in indexed GL draws,
up from 838 calls and 10.19 ms at street entry. Readback was close to
3 ms in both street sections. Timed samples are grouped by readback
end. These figures belong to the diagnostic build, before the HAL
and stream changes.

A larger gain will likely require reducing the number of individual
draw submissions and measuring how much GPU work can overlap with the
next frame. The [XP observations](../phase9/xp-rendering.md) motivate
testing this. A useful next trace would count consecutive compatible
draws in the busiest street section with the stream build. Combining
draws requires preserving draw order, texture and material changes,
user-buffer lifetimes and synchronization with DirectDraw. The
current data do not establish how many draws can be combined safely.

## Stability

All four [game launches](startup.csv) matched the reference menu
pixel for pixel and exited normally. The logs showed no GPU trap,
failed wait or missing detach. I saw no obvious corruption in the
selected start and end captures. These short runs cannot rule out
transient artifacts or explain the earlier freezes. The test DLLs
were removed after each run. The final [desktop check](validation/desktop.txt)
confirmed that the agent was reachable and the staging area was clear.

## Reproducing the comparison

From the repository root, use the same Mesa 25.1.x build tree and
Windows 98 SE export set as [phase 12](../phase12/README.md). Each
output directory must be new. The HAL target includes the corrected
phase 13 projection code. The Mesa targets are compare, candidate,
stream and lookup. The [build manifest](builds.csv) identifies the exact
DLLs used during gameplay. The independent builds had matching code,
read-only data and initialized data sections. Whole DLL hashes may
differ across links.

```bash
tools/remote/build_phase14.sh "$out/hal" "$exports" hal
tools/remote/build_phase14.sh "$out/stream" "$exports" stream
p=analysis/t61-remote/gta3/phase14
python3 -B tools/remote/phase14_report_test.py
python3 -B tools/remote/phase14_report.py "$p/p14a"
python3 -B tools/remote/phase14_report.py --blocks "$p/p14a"
python3 -B tools/remote/phase14_report.py --sections "$p/p14a"
python3 -B tools/remote/phase14_light_report.py "$p/validation" p14c p14d p14e
python3 -B tools/remote/phase14_light_report.py "$p/validation"
python3 -B tools/remote/phase11_report.py "$p"/../phase13/p13{c,d} "$p"/p14?
python3 -B tools/remote/phase14_confirm.py "$p" p14c p14d
python3 -B tools/remote/phase14_confirm.py --sections "$p" p14c p14d
python3 -B tools/remote/phase14_confirm.py --full-street "$p" p14c p14d
```

The [report](../../../../tools/remote/phase14_confirm.py) rejects duplicate
runs, profiled builds, mixed DLL pairs, different nominal clocks and
changed input schedules. It also verifies the full-screen pixel counts
and timing endpoints. Startup and post-exit checks use the
[phase 11 procedure](../phase11/README.md), with a 145-second quiet
period after launch. The controller made no requests to the
machine during that period. The game intro files were untouched.

Host checks exercised all 16,777,215 nonzero 24-bit NV50 state masks
with both scissor configurations, 32,768 shader selection cases, 16,896
vertex states, 12,288 packed packets and 32,784 unsigned index ranges.
The [texture and sampler tests](../../../../tools/remote/phase14_stream_test.py)
compile the actual guards against mock GL and driver structures. Hardware
checks complement those unit tests, particularly for resource lifetimes,
context changes and pixels.
