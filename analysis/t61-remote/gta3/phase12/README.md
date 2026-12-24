# T61 · GTA III draw and command submission tests

24 December 2026 · Windows 98 SE · Quadro NVS 140M · 640×480×16

The [phase 11 H setup](../phase11/README.md) provides the control.
It uses the installed 3126 VxD, the 3129 HAL with scene-local surface
metadata reuse and Mesa 3132. The game ran with frame sync and the frame
limiter off. All changes were private test builds. A and B use different
profilers, so compare modes within each launch.

## A · copying packed indexed vertices

The [local XP driver analysis](../phase9/xp-rendering.md) found inline
vertex emission with unrolled stores. For NV50 on Win98, the
[experimental code](../../../../tools/remote/phase12_inline.h) copies an
already packed record directly into the existing inline packet. It does
not retain vertex data across draws. Eligibility requires 16-bit user
indices, one instance, no index bias, no primitive restart or vertex ID
requirement, and a matching contiguous record of 20–40 bytes. Padded,
reordered or converted layouts use the original translator.

| Active route | Original → packed FPS | Vertex emission ms | GL indexed draw ms | 1% low FPS |
| --- | ---: | ---: | ---: | ---: |
| Bridge | 38.72 → 39.00 | 0.763 → 0.618 | 11.32 → 11.06 | 23.88 → 26.60 |
| Street | 35.84 → 35.73 | 0.822 → 0.684 | 12.23 → 12.27 | 23.54 → 25.18 |

The profiler compared 15,059 packet payloads against Mesa during the
active windows. All matched. [Mode summaries](a/results.csv) exclude
every 61st frame on both paths since those frames ran both translators.
[Unfiltered means](a/all-frames.csv) keep the check frames.
[Complete blocks](a/blocks.csv) omit whole groups of 16 whenever they
contain a check. The candidate won 16 of 32 bridge blocks and 17 of 24
street blocks. This explains how the paired street time can improve while
the all-eligible average regresses. Timing results do not justify selecting
this patch by itself. The largest recorded input delay was 79 ms. No timed
interval was removed for being slow.

The original route averaged 864 / 950 indexed calls per frame on the
bridge / street. NV50 draws took 5.66 / 6.14 ms, of which validation
consumed 2.71 / 3.04 ms. GPU submissions took 2.06 / 2.09 ms across
46 / 49 submissions. These timers overlap. The timings cannot be added
to estimate total frame time.

[Bridge start](a/bridge_active/start.png) · [Bridge end](a/bridge_active/end.png) · [Street end](a/street_active/end.png)

## B · when to submit command batches

The [test shim](../../../../tools/remote/phase12_batches.py) uses the
original 3132 vertex path. It changes the early submission limit when
the next command buffer window opens. An already open window retains
its previous limit. The ring size, physical capacity checks, required
flushes, fences and resource tracking are unchanged. The four modes
each occupy four positions per 16-frame block. The assignment rotates
between blocks to distribute logging costs. For each mode, compare
submission time with the wait on outstanding GPU work and the total
interval. A reduction in submission count alone does not establish a gain.

| Limit in 32-bit words | Bridge FPS | Street FPS | Submissions per frame, bridge / street | Submission time, ms | Wait time, ms |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 4,096 | 38.44 | 34.63 | 90.4 / 98.9 | 3.25 / 3.93 | 2.54 / 1.92 |
| 8,192 (control) | 40.05 | 36.73 | 44.8 / 49.1 | 2.11 / 2.13 | 2.71 / 2.22 |
| 16,384 | 41.29 | 37.33 | 22.8 / 24.9 | 1.18 / 1.20 | 3.02 / 2.56 |
| 32,768 | 40.57 | 37.43 | 12.2 / 13.1 | 1.05 / 1.05 | 3.47 / 2.81 |

The 16,384 setting won [36 of 46 bridge blocks and 21 of 33 street
blocks](b/blocks.csv) against 8,192. Mean gains were 0.66 and 0.39 ms,
with medians of 0.78 and 0.50 ms. Doubling the limit again shifted more
time into the wait and yielded a smaller bridge gain. The street
difference between the two larger limits was only 0.07 ms in the
[frame averages](b/results.csv). With 16,384 the 99th percentile
improved on both routes. No measured interval exceeded 50 ms.

At 16,384 the readback timer measured 3.41 / 2.95 ms. The separate wait
counter measured 3.02 / 2.56 ms across the whole frame. Waiting can
occur during readback or earlier. Subtracting these counters cannot
isolate transfer time. See [phase 6](../phase6/README.md) for the
two-fence experiment. The VxD counter tracks later display transfers.

B had a longer pause before the first movement. The lighting and traffic
changed during this pause. Only the active windows were timed. Use B
for the within-run comparison. The largest input delay was 84 ms.

[Initial scene](b/bridge_active/start.png) · [Bridge end](b/bridge_active/end.png) · [Street end](b/street_active/end.png)

## C and D · fixed limit, no profiler

Both games used identical DLLs. The only change from H was the default
early submission limit in the Mesa shim, from 8,192 to 16,384 words.
There were no extra fences, no changes to clocks and no changes to the
GPU command ring. The nominal core, shader and memory frequencies were
275, 550 and 302.4 MHz in H, C and D. These readings cannot establish
clock residency.

The [transfer report](transfers.csv) counts complete 640×480 transfers.
The [route](../../../../tools/remote/phase2_route.c) includes running,
sprinting, turns, jumps and an attempt to enter a vehicle. The timed
bridge window spans 0.2 to 18.8 seconds. The street window ends just
before the attempt, at 15.3 seconds, to avoid mixing different vehicle
outcomes. No commands or screen captures were requested during movement.

The [confirmation report](confirm.csv) divides the total frame count by
the total duration for each route. It checks the nominal clocks, key
sequence and full-frame pixel counts, and rejects duplicate recordings.
The [first run](sections.csv) and [repeat](sections-d.csv) each compare
with a single earlier control. A negative delta means less time per frame.
The sections are adjacent pieces of the route and traffic can vary.
Display counters do not give individual frame times or prove that each
transfer reached the panel. Only the profiling runs can estimate 1% lows.

| Active route | H control | C | D | Pooled C + D | FPS gain | Time saved per frame |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Bridge | 40.05 | 40.65 | 40.54 | 40.60 | 1.36% | 0.335 ms |
| Street | 37.76 | 38.55 | 38.28 | 38.41 | 1.73% | 0.450 ms |

Both confirmation runs improved every bridge section and four of five
street sections. C lost 0.026 ms in street section three. D lost 0.910 ms
in the final street section. This variation limits the precision of the
street estimate. The screenshots show different traffic.

- C · [start](c/bridge_active/start.png) · [bridge](c/bridge_active/end.png) · [street](c/street_active/end.png)
- D · [start](d/bridge_active/start.png) · [bridge](d/bridge_active/end.png) · [street](d/street_active/end.png)

## Remaining work

The fixed build still needs to save **7.97 / 9.37 ms per frame** on
the bridge / street to reach 60 FPS, or **14.63 / 16.03 ms** for 100 FPS.
Larger batches moved some submission work into waits, and faster vertex
copying did little for total frame time. The next architectural question
is how much state preparation the HAL, Mesa and NV50 repeat for the same
draw. Run A measured 2.26 / 2.41 ms in indexed setup and 2.54 / 2.78 ms
in Mesa state tracker validation, in addition to work inside NV50.
A useful follow-up would count which state actually changes on each
draw and time the Direct3D callback boundary with the fixed threshold.
Preserve resource validation, texture changes and synchronization while
isolating redundant work. There is no evidence that another change to
the submission threshold alone could meet the target.

All four launches resumed submissions between 111.458 and 111.561
seconds, reached the exact reference menu, ran both routes and detached
normally. No GPU traps, reported fence failures, hard locks or obvious
defects in the sampled shadow captures were observed. These checks
cannot rule out intermittent scanout defects or explain the previous
black-screen freezes. This was a single laptop, game and resolution.
The earlier phase 10 sampler and phase 11 combined builds stayed out
of the game. No driver was installed or published. After each exit the
private copies were removed and the system VxD, Mesa, HAL, slot 1 save
and game settings matched their original checksums.

## Validation and reproduction

The [startup record](startup.csv) uses the time to the third successful
submission from each new log. The controller allowed the original intro
to run with no remote commands for 145 seconds after launch. It verified
the channel, a fault-free sequence of submissions, the GTA III window and
a byte-identical reference menu before selecting a new game. Run A opened
the log with a 1 ms header followed by the outer call at 0 ms. The
[guard](../../../../tools/remote/phase11_gate.py) now accepts that opening
stamp as well as unsigned −1 and 0. All other checks remain in force.

The [draw](validation/p3tex.txt), [indexed mesh](validation/p9tex.txt)
and [sampler](validation/p10tex.txt) outputs matched the controls for A,
B, C, D and a separate HAL compiler test. Both sampler devices returned
ad660000. The [grid](../../../../tools/remote/phase11_grid.c) ran on two
devices. An extended version with REPS set to 18 instead of 10 reached
the periodic inline comparisons. [A](validation/a-extended.txt),
[B](validation/b-extended.txt), [C](validation/c-extended.txt) and [D](validation/d-extended.txt) passed.

With fixed 16,384, targeting Core 2 in the surface HAL with
`-march=core2 -mtune=core2 -mstackrealign` slightly increased median total
time in all four [grid tests](grid.csv). The default flags were
`-march=pentium2 -mtune=core2`. One default run preceded three Core 2
runs and two default runs followed. Each mode contributed 60 measured
frames per build. Only the default HAL ran in the game. These synthetic
timings cannot predict FPS in GTA III.

Run these commands from the project root to verify the saved route data.
The reports run offline. The binary traces in A and B have different
record layouts. They cover the active test windows, with the game menu
and loading screens excluded. The street report stops at the vehicle
entry attempt. A and B use the intervals between completed color
readbacks. For both, the 1% low is the reciprocal of the mean of the
slowest 1% of frame times, with the count rounded up.

~~~sh
d=analysis/t61-remote/gta3/phase12
h=analysis/t61-remote/gta3/phase11/h
for t in phase11_test phase11_report_test phase11_grid_report_test phase12_report_test phase12_batch_report_test phase12_confirm_test
do
    python3 -B "tools/remote/$t.py"
done
python3 -B tools/remote/phase12_report.py "$d/a"
python3 -B tools/remote/phase12_report.py --blocks "$d/a"
python3 -B tools/remote/phase12_batch_report.py "$d/b"
python3 -B tools/remote/phase12_batch_report.py --blocks "$d/b"
python3 -B tools/remote/phase11_grid_report.py "$d"/validation/{default,core}-[123].txt
python3 -B tools/remote/phase11_report.py "$h" "$d"/{a,b,c,d}
python3 -B tools/remote/phase11_report.py --sections "$h" "$d/c"
python3 -B tools/remote/phase11_report.py --sections "$h" "$d/d"
python3 -B tools/remote/phase12_confirm.py "$h" "$d/c" "$d/d"
~~~

[Build script](../../../../tools/remote/build_phase12.sh) modes for
A, B and C/D are `compare`, `batches` and `fixed16384` respectively. Each
requires a fresh output directory, the [phase 11](../phase11/README.md)
Win98 export set and the prebuilt Mesa tree. The build runs a host test
with AddressSanitizer and UndefinedBehaviorSanitizer. It checks 1,574,997
indexed vertices across 12,288 packets and exercises fallback layouts.
It never launches GTA III or installs a driver.

~~~sh
tools/remote/build_phase12.sh /tmp/nv12-fixed-new "$EXPORTS" fixed16384
~~~

The fixed build changes only the fallback value for `NVSHIM_KICKDW`
in the private copy of nvshim.c. A value set by the caller takes
precedence. The C and D shims logged 0x4000. The [surface HAL](../../../../tools/remote/phase11_surface.patch)
remains experimental and has the notification wrap limitation described
in phase 11. The installed VxD and system DLLs were left in place.

The C/D Mesa DLL SHA-256 was
`87a7a35ca05683db217cd42dfb5c9e49822e4c189f7c40811e02a444277f2413`.
The surface HAL SHA-256 was
`7e95314073e5309badd5a9134bc69018e1fb3adab3680193fdbc371a14475542`.
Comparing the private DLL with the 3132 release using MinGW objcopy
showed identical .data and .rdata and six changed bytes in .text.
All six were the high byte of the low word in an immediate constant,
changing 0x2000 to 0x4000. The offsets from the start of .text were
0x3f2df, 0x3f2e6, 0x4137e, 0x41385, 0x413a6 and 0x413ad.
A fresh build can have a different PE timestamp and checksum.
