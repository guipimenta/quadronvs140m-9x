# GTA III on the T61 · inside Mesa's draw path · 2026-12-23

**The command scanner was the clearest opportunity.** Skipping redundant
payload inspection saved 2.20 ms of scanning per bridge frame. End-to-end
render time fell about 1.61 ms. The average rate improved 5.7% on the
bridge and 5.0% on the street. Treat these as single-run estimates.

| Route | Baseline FPS | Candidate FPS | 1% low A → B (FPS) | p99 A → B (ms) | Draws A → B |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bridge | 33.67 | 35.61 | 23.44 → 23.85 | 39.80 → 38.87 | 902 → 903 |
| Street | 30.01 | 31.52 | 18.42 → 21.32 | 44.09 → 43.93 | 1,019 → 1,025 |
| Driving, excluded | 28.76 | 38.04 | 17.21 → 22.16 | 54.21 → 41.74 | 980 → 716 |

- Both bridge runs reached the same [lamppost in A](A/bridge_active/end.png)
  and [in B](B/bridge_active/end.png). B was faster in all six sections.
  Its worst frame still took 53.94 ms versus 49.31 ms in A.
- Both street runs reached the same intersection. [A](A/street_active/end.png)
  faced a car and [B](B/street_active/end.png) faced different traffic.
  The candidate recorded zero intervals over 50 ms versus two in A.
- The [Stallion run](A/drive_active/start.png) reached a
  [mission cutscene](A/drive_active/end.png). The [Idaho run](B/drive_active/start.png)
  ended in [mission failure](B/drive_active/end.png) with 27% fewer draws.
  The FPS difference cannot establish a driving improvement. A future
  driving test should use a fixed vehicle and avoid mission triggers.

## Bridge breakdown

| Elapsed ms per interval, inclusive | A | B |
| --- | ---: | ---: |
| HAL inside GL array draws | 14.52 | 12.73 |
| Mesa state tracker | 2.69 | 2.74 |
| NV50 draw function | 8.79 | 6.82 |
| NV50 validation | 4.14 | 3.68 |
| Inline vertex emission | 3.55 | 2.25 |
| Scratch vertex copies | 0.94 | 0.97 |
| Command submission | 4.11 | 2.01 |
| Command range scan | 2.70 | 0.50 |
| GPU sequence waits across frame | 3.63 | 3.81 |
| GPU sequence waits inside NV50 draw | 0.00 | 0.00 |
| Color readback | 4.08 | 4.23 |

About 725 NV50 draws per interval used inline vertex commands. Scratch
copies moved about 2.10 MB per interval in both runs. The scan checks which
buffer ranges need flushing. It used to examine each word of inline vertex
and constant data. The patch skips 3D packets whose entire method range is
outside the tracked registers. Repeated writes to one index method set
the indexed flag once. Packet length checks, cross-batch state,
range marking, buffer lifetimes and fence behavior remain in place.

Validation and inline emission can each trigger a submission. Their
measured reductions include the faster scan. The patch changes neither
vertex copying nor validation rules. The shim spent about one wait per
frame outside the draw function. Wait time rose slightly, so further work
should measure how much of that wait overlaps readback and how much
rendering can run in parallel before changing synchronization.

## How to read the measurements

The [frame report](results.csv) uses the [Phase 3](../phase3/README.md)
input sequences and measurement rules. Both runs use the 3128 VxD and
the same Phase 3 Direct3D HAL with additional timing hooks. Each run starts
a new GTA III 1.1 process on the Windows 98 SE T61 with the Quadro NVS
140M. D3D8 runs at 640×480×16 with Frame Sync, Frame Limiter and Trails
off. The baseline ran first. The game exited between DLLs. There was
one pass per driver.

The test HAL loads a private Mesa DLL from `C:\REMOTE\p4mesa.dll`.
A uses the local Mesa9x build tree with the project's existing Windows 98
changes, including the November 19 shim. B adds the
[range scan patch](../../../../driver/mesa9x-bin/nv50-submit.patch). The
release Mesa file differs from this build tree. Use the matched A and B
results here to estimate the effect of the patch. Comparing against a
different phase would also include other changes and profiling costs.

The helper presses keys locally for 19 seconds per route. The report uses
every interval between color readback completions in the 200 to 18,800 ms
window. It checks key pairs, target schedules, resolution, timer continuity
and the count of validation calls. FPS is the reciprocal of the mean
interval. The 1% low is the reciprocal of the mean of the slowest
ceil(N/100) intervals. Each [bridge section](bridge.csv) spans 3.1 seconds.
The screenshots follow the route and a 5.5-second buffer flush delay.
Traffic, the camera and elapsed game time can diverge.

### Timer scope

These are CPU-side elapsed times per readback interval. They include
preemption and waits. GPU execution and monitor scanout are not measured.
The low 32 bits of RDTSC are differenced modulo 2³² and calibrated against
QueryPerformanceCounter. Rows are written in 64-record batches. **Timings
overlap.** Adding nested times would double count the same work.

| Column | Scope |
| --- | --- |
| submit_ms | GL array draw calls inside the HAL |
| tracker_ms | Mesa state tracking in st_prepare_draw |
| nv_draw_ms | Entire nv50_draw_vbo, including validation, inline vertices and any submissions inside it |
| validate_ms | NV50 3D state validation from the draw path |
| nv_tex_ms, nv_arrays_ms, nv_const_ms | Individual texture/sampler, vertex array and constant buffer validation callbacks |
| refs_ms | Buffer reference validation through PUSH_VAL |
| fifo_ms | nv50_push_vbo, including conversion, writing commands and any submissions |
| scratch_ms, scratch_bytes | Time and bytes for the Nouveau scratch copy, excluding allocation |
| generic_ms, generic_bytes | Gallium u_vbuf user-buffer uploads |
| kick_ms, scan_ms, flush_ms | Command submission and its nested range walk and buffer flush |
| seqwait_ms, draw_wait_ms | Shim sequence waits that remained busy after polling, and the subset inside NV50 draws |
| fence_ms | Time in Nouveau's explicit fence wait wrapper |
| readback_ms | Color readback including synchronization and transfer |

The internal timers cover the whole readback interval, including immediate
draws and helper operations. The HAL's submit timer covers array draws only.
The count of FIFO vertices includes the first draw of each FIFO call. The
profiling hooks assume the single-threaded renderer used in this test.

## Reproduce

Use the existing build tree described in
[PROVENANCE.txt](../../../../driver/mesa9x-bin/PROVENANCE.txt), including
its built libraries, local patches, toolchain and LLVM installation.
Set MESA9X_TREE if it is outside the default sibling directory. Use the
same vmhal9x tree as Phase 3. WIN98_EXPORTS must point to a directory
containing the Win98 SE export DLLs, including WS2_32.DLL. The helper
builds in a new directory. It never installs anything.

```sh
python3 -B tools/remote/phase4_scan_test.py
for mode in baseline candidate normal; do
    tools/remote/build_phase4.sh "/tmp/t61-phase4-$mode" "$WIN98_EXPORTS" "$mode"
done
python3 -B tools/remote/phase4_report.py analysis/t61-remote/gta3/phase4/{A,B}
python3 -B tools/remote/phase4_report.py --bridge-splits analysis/t61-remote/gta3/phase4/{A,B}
```

The test builds pair hal/vmhal3d.dll with mesa/mesa3d.w98me.dll, copied
as p4mesa.dll in the remote test directory. Use a separate game process
per build. Clear p1frames.bin before launch. Use the Phase 3 route helper
and collect the key log for each section. The 212-byte frame records here
contain just the timed windows. The normal build omits the profiling hooks
and loads the standard Mesa filename. Keep profiling files out of releases.

## Verification

The [scanner comparison](scantest.txt) built both range walks from the C
source under AddressSanitizer and UndefinedBehaviorSanitizer. It checked
46,789 batches in both mark and verify modes, including packets spanning
method boundaries, truncated data and state across kicks. The scanner
state and all 20,230 range calls matched.

The [baseline](A/submit.txt), [candidate](B/submit.txt) and
[unprofiled Mesa candidate](normal/submit.txt) passed the 34 texture and
array checks on the T61. The last configuration also passed the original
[18 texture cases](normal/texture.txt), [8 DX6](normal/zorder6.txt)
and [9 DX8](normal/zorder.txt) depth checks and a [30-frame D3D8 smoke
test](normal/d3d8test.txt). The 18 original cases overlap the 34 extended
checks. The ordinary Mesa DLL was tested through the same diagnostic HAL
to load it by its private filename. Performance numbers use instrumented
builds only. [builds.txt](builds.txt) lists the tested binary hashes.

A clean baseline rebuild matched the original test DLL's code and data
sections. The HAL object files matched between the profiling builds.
[Baseline](A/imports.txt), [candidate](B/imports.txt) and
[normal](normal/imports.txt) imports checked against Windows 98 SE exports.

The new 551,455 bytes in the shim log contained nine successful channel
acquisitions and no traps, slow fence wait messages, dead GPU, wait
failures or KICK WARN markers. Both game exits preserved the settings
and slot 1 save byte for byte. The original HAL and VxD were restored
and compared with the backups. The installed Mesa DLL retained its original
size and CRC32. Temporary test files were removed from the T61.

## Build 3129 release check

The T61 booted with the packaged VxD and HAL. The [34-case test](release/path.txt)
checked the loaded Mesa path with GetModuleFileNameA in both device contexts.
The packaged DLL was in the test program directory so the system ICD could
stay in place. The [DX6](release/zorder6.txt), [DX8](release/zorder.txt)
and [D3D8 smoke](release/d3d8test.txt) checks all passed with this setup.
See the [release hashes](release/sha256.txt).
