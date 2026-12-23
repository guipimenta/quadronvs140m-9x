# GTA III on the T61 · direct RGB565 readback

Build 3130 lets the NV50 blit write the converted 640×480 image directly
to a linear buffer in GPU-accessible system memory (GART). The CPU maps
that image after the normal synchronization. This saves a second 600 KiB
GPU copy per eligible frame. The CPU still copies the result to the
caller. The change leaves the submission threshold and fences alone.

## Active gameplay

These comparisons use alternating paths within the same game, with the
frame limiter and sync off. A screened three paths. B tested the actual
release patch against its original path in a fresh game. Both runs used
private Mesa DLLs on the ThinkPad T61, Quadro NVS 140M and Windows 98 SE
with the installed 3127 HAL and 3126 VxD. The package retains the 3129 HAL.
The numbers measure the effect of the Mesa change on that test machine.
They cannot predict the FPS of a complete driver upgrade.

| Run and route | Original FPS | Reuse FPS | Direct FPS | Original → direct readback (ms) | Original → direct 1% low (FPS) |
| --- | ---: | ---: | ---: | ---: | ---: |
| A bridge | 32.06 | 31.77 | 32.72 | 4.05 → 3.34 | 24.21 → 24.27 |
| A street | 29.22 | 29.21 | 29.91 | 3.55 → 2.48 | 22.07 → 22.26 |
| B bridge | 31.91 | — | 32.44 | 3.99 → 3.24 | 22.56 → 24.65 |
| B street | 29.37 | — | 30.31 | 3.96 → 2.83 | 21.19 → 22.46 |

B improved mean FPS by 1.6% on the bridge and 3.2% on the street.
Its p99 frame times fell from 41.86 to 39.86 ms and 45.97 to 44.28 ms.
Some early [bridge sections](sections.csv) were flat or slightly slower.
The direct path was faster in all ten street sections across the two runs.
The size of the benefit varied with the scene.

Reusing a single staging buffer kept one address through both routes.
It did little for the overall readback time or FPS and produced one bridge
interval over 50 ms. A retained allocation alone did not fix the varying
transfer times seen in [Phase 6](../phase6/README.md). The release omits
that cache. The exact cause of the transfer rate changes remains open.

## Method and evidence

Each fresh game used the same timed keys on the opening bridge and the
street, including running, turning, jumping and attempting to enter a vehicle.
The [primary comparison](results.csv) uses successive color readbacks in
the 200–18,800 ms window. It stops the street comparison at the earlier
of the scheduled and actual F keypress. Traffic and the final interaction
differed between [A](A/street_active/end.png) and [B](B/street_active/end.png).
See also the [full route](full-street.csv) and the bridge endpoints in
[A](A/bridge_active/end.png) and [B](B/bridge_active/end.png).

A cycles through all nine ordered mode pairs. B reverses assignment
halfway through an 18-frame sequence. Each test periodically reads the
same source again through the original tiled staging path, comparing all
480 rows of RGB565 pixels before the CPU copy. All 441 direct comparisons
and 218 reuse comparisons matched across the two recorded game sessions,
including launch, menus and gameplay. The archived route traces retain
the comparison flags and errors in those windows. The main report
excludes intervals ending with an extra read. [Including those checks](with-checks.csv)
also leaves both direct results ahead in B. Timing probes and trace writes
can affect frame time. Draw counts, address counts, wait times and sample
sizes are in the CSVs. Wait and map times are part of readback time.

Build with the existing Mesa9x project tree and a directory containing
Windows 98 SE export DLLs. Each build needs a fresh output directory.
The script applies patches to private copies and verifies the imports.

```sh
tools/remote/build_phase7.sh /tmp/p7-a "$EXPORTS" compare
tools/remote/build_phase7.sh /tmp/p7-b "$EXPORTS" repeat
tools/remote/build_phase7.sh /tmp/p7-release "$EXPORTS" release
d=analysis/t61-remote/gta3/phase7
python3 -B tools/remote/phase7_report.py "$d/A" "$d/B"
python3 -B tools/remote/phase7_report_test.py
```

The instrumented modes write C:\REMOTE\p7frames.bin in blocks of 16.
Clear that file between processes. The release DLL contains no probes.
The NV50 patch limits the selection to an unmultisampled, single-level
640×480 RGB565 2D staging render target. Direct mapping additionally
checks pitch, span, offsets, actual GART placement and read-only access.
VRAM fallback, incompatible maps and other resolutions retain the copy.

## Release DLL verification

The production Mesa DLL passed 8 DX6 and 9 DX8 depth checks, the D3D8
smoke program, 18 texture checks and 34 submission checks. See the
[logs](normal). A third fresh GTA III session used this same uninstrumented
DLL on the [bridge](normal/bridge_active/end.png) and
[street](normal/street_active/end.png). There were no observed hangs,
visible defects in the captured scenes, or new GPU traps or wait failures
in the shim log. These are sampled checks. They do not cover every possible
scene or a reboot into the full driver package. The game settings and
slot 1 save matched their pre-test files after each session.
