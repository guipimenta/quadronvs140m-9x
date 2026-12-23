# Phase 5 · GTA III color readback on the T61 · 2026-12-23

**Keep the 8,192-word submission threshold in 3129.** On the bridge,
doubling it saved 0.63 ms of submission time per frame, while waiting
for the GPU took an extra 0.54 ms. Average frame rate barely changed.
The slowest 1% of frames got slower on both routes.

| Measured section | FPS, 8K → 16K | 1% low FPS, 8K → 16K | Draws per frame, 8K → 16K |
| --- | ---: | ---: | ---: |
| Bridge | 36.281 → 36.287 | 25.12 → 24.24 | 901 → 903 |
| Street before vehicle interaction | 32.78 → 33.36 | 23.90 → 21.83 | 993 → 984 |
| Full street, different outcomes | 31.30 → 32.03 | 20.69 → 19.46 | 1,040 → 1,024 |

Both bridge runs started at the same spot and ended by the same lamppost
([8K](A/bridge_active/end.png), [16K](B/bridge_active/end.png)). Each
had 674 measured intervals. The street input sequence pressed F at 15.3 s.
[A ended on foot](A/street_active/end.png) and [B in a taxi](B/street_active/end.png).
The [on-foot comparison](on-foot.csv) cuts both street runs before that
key press. Traffic, input timing and draw counts still differed. Each
configuration ran once. The street results are inconclusive.

## Where the CPU waited

| Per bridge interval | 8,192 words | 16,384 words |
| --- | ---: | ---: |
| GPU submissions | 45.90 | 22.94 |
| Submission time | 1.96 ms | 1.33 ms |
| Color readback | 4.01 ms | 4.60 ms |
| Sequence wait inside readback | 3.61 ms | 4.15 ms |
| Sequence wait inside NV50 draw | 0 ms | 0 ms |

Across all 2,523 intervals the shim recorded 2,516 blocking sequence waits.
Every one came from a buffer map or wait during color readback. On the
bridge those waits took roughly 90% of readback time in both builds.
The next useful measurement is how much of that wait precedes the
framebuffer copy. A diagnostic fence before the copy could distinguish
outstanding rendering work from the transfer itself. Keep the CPU wait
before accessing the result.

## How the measurements work

The T61 ran GTA III in Direct3D 8 at 640×480×16 with the same uncapped
settings and the same 3129 VxD and profiling HAL for both passes. The HAL
loaded a private Mesa DLL. A used the 3129 default of 8,192 words per
early submission. B doubled it to 16,384. No fence or buffer ownership
rules changed. The two generated shim sources differed only on that line.

The route helper runs, turns and jumps on the bridge, then continues into
the street. Each route lasts 19 seconds. The [report](results.csv) uses
all consecutive color readbacks from 200 ms through just before 18,800 ms.
Each [bridge segment](bridge.csv) covers 3.1 seconds. The report checks
the input schedule, resolution, timing and counters before comparing runs.
The 1% low uses the average duration of the slowest 1% of intervals.
Screenshots follow the timed window. The game clock, camera and traffic
can vary even with matching input schedules.

The profiler marks entry immediately before the HAL times glReadPixels.
The existing frame recorder reads and clears the counters on return.
A wait counts only if the fence remained busy after the initial poll.
The buffer subset covers nouveau_bo_map and nouveau_bo_wait. The clock
measures CPU elapsed time, including preemption. Time waiting for a fence
can include earlier draws still in flight and the final GPU copy. These
measurements cannot separate those two costs. The wait time is already
included in readback time and must not be added to it.

## Reproduce

Use the same prebuilt Mesa9x tree and Win98 SE export directory as
[Phase 4](../phase4/README.md). Run the following from the project root.

```sh
for mode in readback8 readback16; do
    tools/remote/build_phase4.sh "/tmp/t61-phase5-$mode" "$WIN98_EXPORTS" "$mode"
done
python3 -B tools/remote/phase5_report.py analysis/t61-remote/gta3/phase5/{A,B}
python3 -B tools/remote/phase5_report.py --bridge-splits analysis/t61-remote/gta3/phase5/{A,B}
python3 -B tools/remote/phase5_report.py --before-vehicle analysis/t61-remote/gta3/phase5/{A,B}
```

These are test builds. The profiling HAL expects the corresponding
mesa/mesa3d.w98me.dll at `C:\REMOTE\p4mesa.dll`. Both variants use the
same test filename. [builds.txt](builds.txt) identifies the binaries.

## Verification

Both [A](A/submit.txt) and [B](B/submit.txt) passed all 34 texture and
array checks. Both builds passed the Windows 98 SE import check
([A](A/imports.txt), [B](B/imports.txt)). The shim log confirmed both
thresholds. Its 490,226 new bytes contained no traps, dead GPU markers,
slow fence waits, wait failures or submission warnings.

The T61 returned to the desktop with its original HAL and VxD verified
byte for byte. The system Mesa DLL retained its original size and CRC32.
After each run the game settings and slot 1 save matched the backups.
Temporary driver and benchmark files were removed from the T61.
