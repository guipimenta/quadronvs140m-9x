# GTA III on the T61 · buffer bookkeeping and vertex uploads

These tests use the NV50 path in build 3130, with a private Mesa DLL,
the installed 3127 HAL and 3126 VxD, on Windows 98 SE. GTA III runs at
640×480×16 with the limiter and frame sync off. Each fresh game follows
the bridge and street key sequences used in [Phase 7](../phase7/README.md).
Run A spent an extended period at the starting point. Its pre-route capture
confirms the starting position. Idle time is excluded. The comparison
uses frames within each run, as traffic and time of day differ across games.

## First run

| Mode | Bridge FPS | Street FPS | Bridge draw time (ms) | Street draw time (ms) |
| --- | ---: | ---: | ---: | ---: |
| Original | 32.41 | 31.71 | 6.49 | 6.70 |
| Skip empty resets and splice pending references | 32.43 | 32.60 | 6.25 | 6.07 |
| Favor uploads at a threshold of 8 | 32.16 | 31.77 | 6.43 | 6.51 |
| Favor inline vertices at a threshold of 256 | 32.64 | 31.91 | 6.99 | 7.16 |

Changing the indexed draw threshold from 64 to 8 increased validation
time and hurt bridge FPS. At 256, fewer validations came with more
inline vertex work. Draw time increased on both routes. That mode was
quicker than control in just 17 of 37 complete blocks on the bridge and
15 of 29 on the street. Keep the original threshold.

The buffer experiment tracks which reference bins contain entries.
It skips about 3,300 empty resets per frame. Pending references form an
ordered suffix, since adds append and resets compact without reordering.
The experimental path moves that suffix onto the current list without
rebuilding both lists. It preserves per-entry flags, per-kick reference
acquisition and fence semantics. Validation and buffer reference counters
fell from 0.90 to 0.51 ms on the bridge and 0.91 to 0.51 ms on the street.
The 1% lows fell on both routes in A. Each estimate used just two frames.

## Release decision

Ship the buffer change only. In both isolated repeats it saved about
0.4 ms of bookkeeping per frame. Mean FPS increased in all four moving
windows. Across B and C the buffer change won 45 of 74 complete bridge
blocks and 40 of 56 street blocks. These are small improvements from a
single T61. They do not measure a complete driver installation.

| Run | Original → candidate FPS | Original → candidate 1% low | Original → candidate p99 ms |
| --- | ---: | ---: | ---: |
| B bridge | 32.58 → 33.00 | 23.80 → 23.89 | 40.73 → 40.80 |
| C bridge | 32.42 → 33.00 | 22.25 → 24.14 | 42.11 → 39.80 |
| B street | 31.58 → 32.02 | 24.26 → 23.85 | 40.57 → 41.66 |
| C street | 29.73 → 30.06 | 20.71 → 21.19 | 47.16 → 46.66 |
| B+C bridge | 32.50 → 33.00 | 22.79 → 23.86 | 41.63 → 40.80 |
| B+C street | 30.65 → 31.04 | 21.07 → 21.44 | 46.12 → 45.79 |

The street 1% low fell in A and B, so C repeated B with the same DLL.
Pooled mean FPS and 1% lows improved both with and without A. Tail
measurements varied. Street p95 in B+C rose 0.10 ms and street p99 across
A+B+C rose 0.15 ms. Across all sessions, the candidate had no intervals
over 50 ms in the measured windows. The original had one. These tests
cannot rule out small frame pacing regressions in other scenes.

The next changes would need stronger evidence. Validation still takes
about 3 ms per frame, but its callbacks also issue GPU commands.
Skipping resource references or reducing map synchronization could
change buffer lifetimes or return stale pixels. Keep those checks intact.
The threshold tests show how a reduction in validation can increase
total draw cost.

## How to reproduce

Use the project Mesa9x tree and Windows 98 SE exports as for Phase 7.
Run the replay on the disposable shim after building. It compiles the
reference and test functions, then compares list membership, links, order,
flags and object identity after each of 120,000 operations.

```sh
tools/remote/build_phase8.sh /tmp/p8-a "$EXPORTS" compare
tools/remote/build_phase8.sh /tmp/p8-b "$EXPORTS" --repeat
tools/remote/build_phase8.sh /tmp/p8-release "$EXPORTS" release
python3 -B tools/remote/phase8_bufctx_test.py /tmp/p8-a/drv/nvshim.c
python3 -B tools/remote/phase8_report_test.py
d=analysis/t61-remote/gta3/phase8
python3 -B tools/remote/phase8_report.py "$d/A" "$d/B" "$d/C"
python3 -B tools/remote/phase8_report.py "$d/A" "$d/B" "$d/C" --blocks
```

The test writes C:\REMOTE\p8frames.bin every 16 color readbacks.
Reset that file between processes. In A, each 16-frame block contains
four frames per mode. In B and C it contains eight frames each of control and
the buffer experiment. Assignments rotate between blocks to share trace
I/O. [Block deltas](blocks.csv) subtract the original mean frame time
from the experimental mean within each complete block. Negative is faster.
The [summary](results.csv) includes partial blocks. It uses the same
200–18,800 ms interval and pre-vehicle street cutoff as Phase 7.
There are also [3.1 second sections](sections.csv) and
[full street windows](full-street.csv). Draw, validation and buffer
reference times overlap. The reference counter spans successive entries
into readback and includes work during the previous readback.

The [pooled report](pooled.csv) combines individual intervals across all
three sessions for the two shared modes. [Two-way repeats](repeats.csv)
exclude the four-way screen. Each row pools a single route. The 1% low
is 1,000 divided by the mean of the slowest 1% of frame intervals in
milliseconds, rounding the sample count up. The comparison excludes
intervals crossing game sessions. Reproduce it by adding `--pool` to the
report command with either all three run directories or just B and C.

## Checks on the packaged DLL

The [release test logs](release) record 8 DX6 and 9 DX8 depth checks,
the D3D8 smoke test, 18 texture checks and 34 submission checks. The
DLL matched the ZIP entry byte for byte. Windows 98 import checks passed,
and the log reported the installed VxD build 3126 and shim build 3131.
The game reached the [opening bridge](release/bridge_active/start.png)
and completed the active [bridge](release/bridge_active/end.png) and
[street](release/street_active/end.png) routes. There were no observed
lockups, visual defects in the sampled images, GPU traps or wait failures.
This was a private Mesa test. The T61 retained its existing system
drivers. No full package reboot or other resolution was tested.
