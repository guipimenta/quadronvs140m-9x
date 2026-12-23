# GTA III on the T61 · separating rendering and framebuffer readback · 2026-12-23

**Earlier rendering accounted for about half the bridge readback and
two fifths of the street readback.** The rest included a GPU staging
blit, a transfer into CPU-accessible memory and the final CPU-side work.
Treating the entire fence wait as transfer time overstates the cost of
moving pixels.

## Same-frame breakdown

Pass C placed one fence at entry to the state tracker and a second just
before the final NV50 transfer. The table averages the frames that waited
at both boundaries. Times are CPU-observed milliseconds per interval.
These rows divide up one readback, with rounding to three decimals.

| Stage | Bridge, 198 intervals | Street on foot, 149 intervals |
| --- | ---: | ---: |
| Initial setup and first diagnostic submission | 0.066 | 0.063 |
| Waiting for earlier rendering | 2.037 | 1.698 |
| Staging blit including setup and submission | 0.610 | 0.601 |
| Transfer to CPU-accessible memory through map return | 0.841 | 1.359 |
| CPU copy and cleanup after mapping | 0.288 | 0.285 |
| **Total measured readback** | **3.841** | **4.005** |

The three framebuffer stages cost **1.74 ms on the bridge** and
**2.25 ms on the street**. The first fence can include any outstanding
work queued before the readback, including the final drawing commands.
No extra submission or wait belongs in the shipping driver based on this
experiment.

## Cross-checks

| Pass C sample | Bridge | Street on foot |
| --- | ---: | ---: |
| Normal path, FPS | 31.85 | 29.72 |
| Normal path, readback ms | 3.776 | 3.858 |
| Queued marker, readback ms | 3.835 | 3.825 |
| Queued marker, earlier work ms | 2.053 | 1.572 |
| Drained readback minus normal, ms | +0.065 | +0.147 |

The queued estimate of earlier work is within 0.13 ms of the drained
estimate in both scenes. In pass B the corresponding drained estimates
were 2.09 and 1.56 ms. The differences between interleaved samples include
workload variation. They cannot establish a speedup or an exact overhead
for the instrumentation. Normal frames still contain timing probes.

The [main report](results.csv) covers 3,113 intervals. Two queued samples
missed the intermediate marker. They still count toward FPS and overall
readback time. The complete [street and bridge windows](full-street.csv)
contain 3,376 intervals. The largest input timing deviation was 65 ms.
The three bridge runs ended by the same lamppost. The street views show
different traffic in [A](A/street_active/end.png), [B](B/street_active/end.png)
and [C](C/street_active/end.png).

## What to investigate next

**The same 600 KiB transfer had two recurring costs.** In C the second
and third [bridge sections](sections.csv) averaged 0.45 ms each for the
transfer and map. The last two averaged 1.36 ms each. The street median
was 1.35 ms. The staging blit stayed near 0.60 ms. A also showed the
change, but the sustained transition occurred 7.56 seconds into A and
11.62 seconds into C. A single average hides this variation.

The next test should log the staging buffer address, placement, reuse,
pitch and copy command parameters alongside these timings. That would
help distinguish an allocation-dependent effect from a change in the
GPU or memory transfer rate. This test did not establish the cause.

## How the test separates the work

All passes used the ThinkPad T61, Quadro NVS 140M and Windows 98 SE.
The installed HAL and VxD matched the 3127 and 3126 binaries respectively.
The remote agent was running with autostart off. A private Mesa DLL next
to GTA III let the machine keep those drivers, its system ICD and its
startup configuration. The Mesa builds include the 3129 scanner and the
8,192-word submission threshold. The FPS figures describe this combination.
They are unsuitable for comparing releases.

The frame limiter and frame sync remained off. At 640×480×16 each color
readback used one 614,400-byte staging copy. Three fresh games used the
same scripted movement, turns, jumps and vehicle-entry attempt on the
opening bridge and nearby street. The report keeps intervals ending
between consecutive readbacks in the 200–18,800 ms window. The street
comparison ends before F at 15,300 ms to avoid different vehicle outcomes.
[Full windows](full-street.csv) include that interaction. Screen captures
follow the timed windows, after the trace writer has flushed.

| Pass | First fence location | What the drained intervals isolate |
| --- | --- | --- |
| [A](A/bridge_active/end.png) | Immediately before the NV50 copy | Remaining work including the staging blit, then copy and map |
| [B](B/bridge_active/end.png) | Entry to Mesa's state tracker for ReadPixels | Earlier rendering, then staging, copy and map together |
| [C](C/bridge_active/end.png) | Entry and immediately before the copy | Earlier rendering, staging blit, copy and map separately |

The profiler rotates through nine frames in the order 0, 0, 1, 1, 2, 2,
0, 2, 1. Each ordered pair occurs once per cycle including the wrap.

- **0, normal.** Records CPU timings without extra submissions.
- **1, queued.** Submits a marker and lets the CPU queue the transfer
  immediately. The existing fence polling code timestamps the first
  observation of the marker. If polling sees a later sequence first, the
  interval contributes to total time but has no trustworthy split.
- **2, drained.** Submits and waits for the marker before proceeding.
  C also waits after the staging blit. This removes overlap and can
  inflate the cost, so compare with the other two modes. The original
  buffer map and its synchronization remain in every mode.

These are CPU-observed elapsed times. A fence measures how long work
already in flight takes to finish. It cannot recover the time the GPU
spent rendering concurrently with earlier CPU work. Likewise, map time
includes queuing, transfer, synchronization and making the buffer accessible.
The tail includes the CPU pixel copy and cleanup up to return from Mesa.
Polling, scheduling and CPU preemption affect the results. No direct GPU
clock or monitor scanout time was recorded.

## Reproduce

Use the same prebuilt Mesa9x tree and Windows 98 SE export directory as
[Phase 4](../phase4/README.md). Build in new directories from the repo root.
The script leaves the source tree and installed drivers alone.

```sh
for mode in copy entry both; do
    tools/remote/build_phase6.sh "/tmp/t61-phase6-$mode" "$WIN98_EXPORTS" "$mode"
done
python3 -B tools/remote/phase6_report_test.py
runs=analysis/t61-remote/gta3/phase6
python3 -B tools/remote/phase6_report.py "$runs"/{A,B,C}
python3 -B tools/remote/phase6_report.py --full-street "$runs"/{A,B,C}
python3 -B tools/remote/phase6_report.py --sections "$runs"/{A,B,C}
```

Each test-only mesa3d.dll appends blocks of 16 records to
`C:\REMOTE\p6frames.bin`. Reset that file between processes.
Keep the original game directory contents intact and use a private
copy only when there is no existing local DLL. The test assumes a single
render thread. The archived frames.bin files contain just the timed rows.
The report checks the input schedule, resolution, frame continuity,
cycle counter against QueryPerformanceCounter, transfer sizes and fences.
FPS uses the reciprocal of the mean frame interval, grouped by the mode
of the ending readback. These are interleaved samples from one run per
configuration. The 1% low averages the slowest ceil(N/100) intervals before
taking the reciprocal.

In [results.csv](results.csv), read_ms sums preparation, the first extra
submission, the first drain, transfer and tail. wait_ms overlaps those
stages. mean_prior_ms and mean_after_ms use the first fence location in
the table. The three blit fields and map_ms subdivide transfer_ms in
drained C. The blit fields cover setup, extra submission and wait.
The map field runs from that wait's completion through the staging map.

## Verification and cleanup

All three DLLs passed the Windows 98 SE import check and the 34 texture
and vertex-array cases on the T61. See [A](A/submit.txt), [B](B/submit.txt),
[C](C/submit.txt) and [binary hashes](builds.txt). Fresh A and B builds
using the final scripts reproduced the tested code and data sections.
The archived records reproduced the three CSV reports byte for byte.
The 662,326 new bytes of shim log contained no reported traps, dead GPU,
slow fence waits, failed waits or submission warnings.

The temporary DLLs and route tools were removed. The system driver
checksums, GTA III settings and first save slot matched their pre-test
values. The test left the remote startup configuration unchanged.
