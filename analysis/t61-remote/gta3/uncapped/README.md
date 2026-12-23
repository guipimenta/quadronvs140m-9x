# GTA III with Frame Sync and Frame Limiter disabled

ThinkPad T61 · 23 December 2026

Build 3128 cleared 30 FPS on average during the walk with both controls
disabled. It gained about 1.4 FPS (4.7%) over its earlier walk. Its standing
result barely changed. The baseline stayed below 30 FPS in both scenes.

| Driver | Scene | Both on (FPS) | Both off (FPS) | Both off 1% low (FPS) |
|---|---|---:|---:|---:|
| A · baseline | Standing | 25.57 | 25.62 | 22.46 |
| A · baseline | Walking | 27.65 | 27.86 | 20.23 |
| D · 3128 | Standing | 27.82 | 27.83 | 23.58 |
| D · 3128 | Walking | 29.21 | 30.60 | 22.95 |

With both controls off, 3128 averaged 8.6% more FPS than the baseline
standing and 9.8% more walking. Both standing runs averaged 1,095 draws
per interval. Both walks averaged about 973 and included 38 image uploads.
The [earlier results](../phase1/results.csv) used both controls on.

During the 3128 walk, 69.2% of sliding 30-interval windows exceeded 30 FPS
with the controls off, compared with 0.3% previously. The fastest such
windows averaged 33.165 and 30.037 FPS respectively. For each sample index
i with a valid i+30, divide 30 times the counter frequency by the difference
between the two QPC timestamps. Windows overlap. This is a description of
the run, and the windows are not independent trials.

## Test setup

The T61 ran Windows 98 SE and GTA III 1.1 in Direct3D 8 at 640×480×16.
[A/before.png](A/before.png) and [A/after.png](A/after.png) show the
Display Setup menu. Frame Sync and Frame Limiter went from ON to OFF
together. Trails stayed off and the draw distance stayed at maximum.
This comparison cannot separate the effects of the two controls.

Each run used a fresh boot and a new game. The baseline used the installed
3126 VxD with the 3127 HAL plus counters. D used the 3128 VxD and HAL
with counters. Their hashes match the corresponding [Phase 1 builds](../phase1/builds.txt).
See the [earlier report](../phase1/README.md) for the route and instrumentation.

The input script waited 15 seconds, held W for 12 seconds and waited
3.5 seconds for buffered output. Screenshots bracketed the timed route.
The script recorded input events only. FPS comes from the intervals
between completed color readbacks in the HAL. Physical screen refresh
was outside the measurement. The report omits 200 ms at either end
of each phase and keeps all intervals inside the remaining window.

There was one run per configuration. The time of day, traffic and exact
endpoint can vary. Treat small differences and 1% lows as provisional.
The retained samples cover the two measurement windows only.

To reproduce [results.csv](results.csv) from the project root, run

```sh
python3 tools/remote/phase1_report.py analysis/t61-remote/gta3/uncapped/{A,D}
```

## Checks

GTA III rewrote an extra byte at offset 0x563 when saving the menu changes.
I restored that byte from the backup before the second launch. Only offsets
0x56E and 0x56F changed from 1 to 0 relative to the original settings.
[The reloaded menu](D/reloaded.png) confirmed both controls were off.
The file still matched that two-byte change after the 3128 run.

The new section of the shim log (bytes 33,056,481 through 33,439,519,
zero-based) recorded two successful channel acquisitions. No GPU trap,
GPU-dead or slow fence messages appeared in that section.

After the last reboot, the installed VxD, HAL and GTA3sf1.b matched their
original backups byte for byte. Both frame controls remain off. The T61
returned to the 1024×768 desktop and the LAN agent responded.
