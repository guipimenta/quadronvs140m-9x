# GTA III · Windows 98 SE · local sampler experiment

**Failed stability testing.** The T61 froze during the second launch with
the comparison build and required a forced restart. The private DLLs
have been removed. Keep both sampler builds out of the release package.

The target is 60–100 FPS during active play, or 16.67–10.00 ms per frame.
The first paired test reached **39.83 FPS on the bridge** and **38.24 FPS
on the street**. These figures are provisional. The repeat produced no
gameplay samples.

## Test B · paired sampler comparison

Both paths use the release 3132 Mesa DLL, a private HAL built from the
3129 sources and the installed 3126 VxD. The same HAL binary alternates
paths within one game. The control executes the usual texture defaults,
filter writes, unit selection and coordinate enables. It shares the
candidate's filter calculation order and test counters. A candidate frame
may inherit valid filter state from a preceding control frame. Separate
process starts are still needed to test the standalone candidate.

| Active route | Control → candidate FPS | 1% low FPS | p99 ms | Faster blocks | Still needed for 60 / 100 FPS |
| --- | ---: | ---: | ---: | ---: | ---: |
| Bridge | 38.80 → 39.83 | 26.59 → 27.12 | 36.62 → 35.94 | 34 of 45 | 8.44 / 15.11 ms |
| Street | 37.27 → 38.24 | 26.39 → 28.99 | 35.73 → 34.23 | 26 of 35 | 9.49 / 16.15 ms |

[Primary measurements](compare.csv) cover the same timed movement,
turning and jumping sequences as [phase 9](../phase9/README.md) at
640×480×16 with both frame controls off. [Bridge](B/bridge_active/end.png)
and [street](B/street_active/end.png) captures were taken after input.
The street measurement ends at the earlier of the actual and scheduled
vehicle-entry attempt. [Including that interaction](full-street.csv),
street FPS rose from 36.36 to 37.10, while p99 went from 32.76 to 34.06 ms.
Traffic varies. No idle or loading frames enter the table.

Each interval ends at the HAL's color readback. FPS is 1000 divided by
the mean interval in ms. The 1% low uses the slowest 1%, rounded up.
Each complete 16-frame block includes eight frames per path. Assignments
invert on alternate blocks. The paired mean advantage was 0.70 ms on the
bridge and 0.66 ms on the street. Partial blocks contribute only to
per-path summaries. Game timing, test logging and scheduling can affect
the measurements. Readback completion does not measure panel refresh.

## What changed

The [XP analysis](../phase9/xp-rendering.md) identified conditional state
emission. A closer look at the local 178.74 display driver shows a branch
at VA 0x439c7b that can skip four sample-mask writes (method 0xfbc)
before a triangle begins at 0x439ca3. This illustrates where a driver can
avoid redundant state. It provides no evidence about XP's GTA III frame
rate or the precise behavior of its texture sampler.

The Windows 98 HAL used to set temporary nearest filtering on every bind,
then set the requested filter immediately afterward. The local
[sampler patch](../../../../driver/vmhal9x-bin/vmhal3d-sampler.patch)
omits that intermediate step on eligible clean 2D binds. It remembers the
base level, maximum level and minification and magnification filters on
the texture object. The coordinate-generation enable count belongs to the
individual GL context and texture unit. Uploads invalidate the object
cache. The LOD bias, border, addressing, anisotropy, planes, hardware
synchronization and texture data continue through the existing paths.

On the bridge a typical optimized frame skipped 853 temporary default
sets, 1,006 matching final filter sets and 1,001 coordinate enable
sequences. The street averages were 837, 1,012 and 982. Each set or
sequence otherwise comprised four API calls. The improvement is smaller
than the change in call count because the GPU, game and translation
layers still do most of their work.

## Test A · display architecture

This independent diagnostic used the installed **3127** HAL with a private
instrumented 3132 Mesa. Timing every OpenGL entry adds significant
overhead. Comparing A's FPS directly with B's would confound the HAL
upgrade and profiler cost with the sampler change.

| Per frame | Bridge | Street |
| --- | ---: | ---: |
| GL calls | 75,594 | 88,183 |
| GL indexed draws | 868 | 980 |
| Time inside indexed draws | 10.77 ms | 12.36 ms |
| Color readback including rendering wait | 2.82 ms | 2.64 ms |
| GPU sequence waits across frame | 2.45 ms | 2.25 ms |
| CPU copy inside readback | 0.28 ms | 0.29 ms |
| Display blit from previous page | 0.54 ms | 0.51 ms |

[All calls](calls.csv) and [display measurements](profile.csv) show that
Mesa already used one NV50 2D conversion per frame. The VxD reported one
full 307,200-pixel fast blit per interval. For all 880 primary intervals,
the current front was the previous readback's destination. All 19
sampled front shadows matched the previous copied pixels. The test
checks the CPU shadow, not physical scanout. Matching bytes do not rule
out intervening reads or writes. Both copies together took about 0.8 ms.
A direct blit could also change overlap with rendering. Simply dropping
these copies could not close the gap to 60 FPS.

The next measurement should separate the CPU cost inside indexed draws
from the game and Direct3D runtime on the combined stack. Measure the
amount of concurrent GPU work before changing any wait. High-call-count
instrumentation is useful for attribution but unsuitable for ranking
small speed differences.

## Checks

The comparison build passed the [draw suite](B/submit.txt), [indexed
meshes](B/indexed.txt) and [point/linear filtering](B/sampler.txt).
The latter exercised changing bindings, texture edits and two device
lifetimes across 128 draws with 192 sampled pixels each. The offline
test compiled the actual candidate branches with a simulated GL backend
and compared 100,000 randomized draws with an always-update model under
ASan and UBSan. The [HAL](hal-imports.txt) and [Mesa](mesa-imports.txt)
import checks passed.

The [archived clock sample](archived-clock.txt) is from the existing
nvclk.txt capture, not a measurement of the active test. The G86
selectors yield 275 MHz core, 550 MHz shader and 302.4 MHz memory.
The decoder follows the Linux Nouveau [clock source](https://codebrowser.dev/linux/linux/drivers/gpu/drm/nouveau/nvkm/subdev/clk/nv50.c.html)
and [crystal selection](https://codebrowser.dev/linux/linux/drivers/gpu/drm/nouveau/nvkm/engine/device/base.c.html).
PLL settings alone cannot establish utilization or a clock bottleneck.
No clock, voltage or firmware settings were changed.

## Reproduce locally

Use the original prepared Mesa9x and vmhal9x-src trees and a directory
of Windows 98 SE exports. Each build command uses a fresh destination.
The first command builds only the diagnostic Mesa. The second creates
both the comparison and normal HALs. For test B, pair the comparison
HAL with unmodified 3132 Mesa. The scripts perform no deployment.

```sh
tools/remote/build_phase10.sh /tmp/p10-mesa "$EXPORTS"
tools/remote/build_phase10_hal.sh /tmp/p10-hal "$EXPORTS"
python3 -B tools/remote/phase10_sampler_test.py /tmp/p10-hal/normal
python3 -B tools/remote/phase10_report_test.py
i686-w64-mingw32-gcc -O2 -Wall -Werror -s driver/vmdisp9x-nv/tools/sampler_test.c -ld3d8 -o /tmp/p10tex.exe
d=analysis/t61-remote/gta3/phase10
python3 -B tools/remote/phase10_report.py "$d/A" --detail
python3 -B tools/remote/phase10_report.py "$d/A"
python3 -B tools/remote/phase10_hal_report.py "$d/B"
python3 -B tools/remote/phase10_hal_report.py "$d/B" --full-street
python3 -B tools/remote/phase10_clock.py "$d/archived-clock.txt"
```

The Mesa probe appends 16 records at a time to p10frames.bin. The HAL
comparison uses p10hal.bin in groups of 64. The two probes are separate.
The archived frames.bin files contain only the matching route windows.

## Test C · system freeze and recovery

On 24 December 2026 the operator confirmed that Windows 98 froze and
required a forced restart. C used the same comparison HAL and private
3132 Mesa DLL as B. The last successful capture showed the intro. The
controller then sent Escape and timed out requesting a menu screenshot.
Neither the timed route nor the live clock read started. The separate
uninstrumented sampler HAL has only been built and import checked.

The recovered `p10hal.bin` was empty. The surviving shim log records a
successful 39-word command submission at `[130]` and ends with a 2 MiB
GART buffer entry at `[144]`. It contains no explicit GPU trap, failed
wait or normal shutdown for the game session. Buffered writes may have
been lost at reset. The last recorded operation and the screenshot
timeout do not establish what froze the machine.

After restart, ScanDisk reported one lost cluster reclaimed on C, no
directory or file allocation table errors and no surface scan. The
remote agent responded again. With GTA III closed, both private DLLs
were removed from the game and remote staging directories, the test
helpers were removed and the original `gdrive.txt` was restored. File
sizes and CRC32 values for the installed `nvmini.vxd`, `vmhal3d.dll`,
`mesa3d.dll`, game settings and slot 1 save matched the pre-test values.
The system drivers, distribution, version and release history are unchanged.

Keep the comparison build off the T61 pending isolation. For any future
startup investigation, establish a baseline with the installed drivers
and capture disabled. Record startup milestones outside the buffered
frame log and vary only one component at a time. Require repeatable
clean launches before resuming active-route measurements.
