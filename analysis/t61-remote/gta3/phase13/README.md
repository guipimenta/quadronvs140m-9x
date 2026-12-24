# GTA III on the T61 · texture binding and draw preparation

Windows 98 SE · Quadro NVS 140M · 640×480×16 · 24 December 2026

**The corrected HAL reached 42.24 FPS on the bridge and 40.34 FPS on
the street.** The same private DLLs completed two active runs. Keep that
pair for further tests. The separate Mesa experiment showed a smaller,
mixed result in the game. The 60–100 FPS goal remains open.

| Configuration | Bridge FPS | Street FPS |
| --- | ---: | ---: |
| Phase 12, two runs pooled | 40.596 | 38.411 |
| [A · texture state reuse](hal.csv) | 42.376 | 40.141 |
| [B · A plus Mesa changes](mesa.csv) | 42.535 | 39.664 |
| C · A plus default projection fix | 42.157 | 40.287 |
| D · repeat of C | 42.321 | 40.402 |
| [C and D pooled](project.csv) | **42.239** | **40.344** |
| Gain over phase 12 | **4.05%** | **5.03%** |
| Frame time saved | 0.958 ms | 1.248 ms |
| Further saving to reach 60 FPS | 7.008 ms | 8.120 ms |
| Further saving to reach 100 FPS | 13.675 ms | 14.787 ms |

All 11 [pooled sections](sections.csv) improved. Individually 21 of 22
section measurements in C and D exceeded both prior controls. These
are adjacent intervals within two launches. They do not represent 22
independent trials. Compared with [A alone](vs-a.csv), C and D differed
by −0.33% and +0.51%. The projection change addresses correctness.
The evidence for the speedup comes from the texture binding change.

The first three seconds on the bridge averaged 34.84 FPS. The last
street section averaged 35.35 FPS. They still need about 12.04 and
11.62 ms per frame respectively to reach 60 FPS. The fastest pooled
section reached 46.50 FPS. VxD display-copy ticks per frame rose by
0.7% on the bridge and 1.9% on the street. The measured FPS gain
cannot be credited to a cheaper final copy. For the next experiment,
profile the corrected HAL's state preparation and indexed submissions
separately in these slow sections. The [previous draw trace](../phase12/README.md)
measured over 11 ms per frame inside indexed GL calls on another build.
These runs do not isolate how much time remains in that part of C and D.

All four [launches](startup.csv) matched the reference menu and exited
with normal DLL detach. There was no logged GPU trap or failed wait and
no visible corruption in the selected gameplay captures. The previous
startup freezes remain unexplained. The longest sampling delay in C/D
was 108 ms, and the largest input delay was 25 ms. All test DLLs were
removed from the T61. Checksums of the installed HAL, Mesa, VxD, game
settings and save matched the originals.

- C · [start](p13c/bridge_active/start.png), [bridge](p13c/bridge_active/end.png), [street](p13c/street_active/end.png)
- D · [start](p13d/bridge_active/start.png), [bridge](p13d/bridge_active/end.png), [street](p13d/street_active/end.png)

## Builds and comparison

The control uses [phase 12 C and D](../phase12/README.md), the same
3126 VxD, scene-local surface information and a 16,384-word submission
limit. A changes the Direct3D HAL and B also changes Mesa.
C and D use the same corrected HAL with the phase 12 Mesa DLL. No clock writes,
image quality changes or synchronization changes are involved.

### A · HAL

The [texture patch](../../../../tools/remote/phase13_bind.patch) skips
temporary nearest filtering for an active, clean 2D reload that will
immediately receive its final sampler state. Each context keeps
128 slots. A hit compares the GL object name, surface UID, mip levels,
filter choices, anisotropy, addressing and driver settings. A collision
replaces a slot. Scene entry discards the table. Uploads invalidate the
affected slot and keep the original defaults. Uncertain bindings discard
the table when legacy addressing might write an unknown texture.

The cache holds no GL object or vertex pointers. Cube maps, border
addressing and missing UIDs take the original parameter path. LOD bias
belongs to the unit and is applied separately. Texture generation and
matrix identity are tracked per unit. A nonidentity load invalidates the
identity flag. Combiner, alpha-test, texture selection and pixel uploads
continue to run.

### B · HAL with Mesa changes

The [Mesa patch](../../../../tools/remote/phase13_mesa.patch) still resolves
the fixed-function fragment shader using its complete key. If it resolves
to the existing program and the only program-selection flag is a texture
object change, Mesa can keep the existing fixed-function vertex program.
Changes to texture-coordinate enablement, texgen and texture matrices can
raise separate program flags that disqualify this shortcut. Constants,
sampler views and driver invalidation still run.

The second change omits identical vertex format and disabled-fetch
commands when the GPU stays in inline mode with only user buffers and
an unchanged format. Each draw still reads its own vertices. Switching
contexts marks the vertex state dirty. Format changes, conversions,
instancing, constant attributes and transitions to buffer fetch keep
the original validation.

### C and D · HAL with corrected default projection

The [new D3D8 check](../../../../tools/remote/phase13_scene.c) draws
asymmetric grids to catch incorrect addressing and coordinate conversion.
Each device draws three grids of 768 indexed quads. Textures have opposite
red and green halves. Sampling at U = 1.25 distinguishes wrapping from
clamping. The test changes the texture, index count and diffuse override
within each scene and rewrites both textures between scenes. In the second
and third scenes some quads have negative Z and must be clipped. Only the
third scene sets a nonidentity projection.

| HAL with phase 12 Mesa | Default | Default with clipping | Explicit with clipping |
| --- | ---: | ---: | ---: |
| [Phase 12](validation/sceneBase.txt) | 410 wrong | 464 wrong | 0 wrong |
| [A](validation/sceneBind.txt) | 410 wrong | 464 wrong | 0 wrong |
| [C](validation/sceneProject.txt) | 0 wrong | 0 wrong | 0 wrong |

Counts are per device. Both gave identical counts. The initial diagnostic
found all 768 centers in exactly the opposite row order. Setting just
the Z scale to 0.75 restored orientation because that caused a projection
upload. The default D3D projection was cached as identity, and OpenGL
also started with identity. The first draw therefore lacked the D3D
framebuffer Y conversion and depth mapping from [0, 1] to [−1, 1].
A subsequent identity assignment could compare equal and do nothing.

The [fix](../../../../tools/remote/phase13_projection.patch) passes the API
version into context creation and applies the existing projection conversion
during initialization for DirectX 7 and newer. Older interfaces retain their
initial behavior. C uses A's binding changes and the phase 12 Mesa DLL.
The pixel test exercises Direct3D 8. It does not establish the cause of
the previous startup freezes or demonstrate that GTA III used an incorrect
projection in the timed sections. B did not run this additional test.

## Independent hardware timings

[Grid times](grid.csv) include the synchronized copy and lock. Each entry
is the median in milliseconds over 60 timed frames from three executions
of the two-device test. Each frame contains 960 indexed draws.
The timing excludes pixel verification. Lower is better.

| Build | Fixed | Change texture | Change sampler | Change both |
| --- | ---: | ---: | ---: | ---: |
| Control | 6.083 | 13.581 | 7.430 | 13.826 |
| A | 6.066 | 12.217 | 7.434 | 12.955 |
| A repeated | 6.071 | 12.239 | 7.444 | 12.969 |
| B | 5.927 | 11.433 | 7.222 | 12.179 |
| C | 6.105 | 12.216 | 7.393 | 13.019 |
| D | 6.076 | 12.215 | 7.413 | 13.033 |

C used 10.1% less time when changing textures and 5.8% less time
when changing both texture and sampler. Fixed and sampler-only changes
were under 1%. B had the best grid times. In GTA III B gained 0.16 FPS
on the bridge and lost 0.48 FPS on the street versus A. The
[final street section](p13b-sections.csv) accounts for most of the loss.
Traffic varies. These runs do not establish a benefit from B in the game.

The earlier [texture](validation/p3tex.txt), [indexed draw](validation/p9tex.txt)
and [sampler](validation/p10tex.txt) test outputs matched the control.
The extended grid uses 18 repetitions per mode per device. A solid-color
grid cannot by itself distinguish the two halves of a texture or detect
a vertical inversion when the expected colors repeat on every row.
The repeated C and D scene checks produced byte-identical output.
The [host test](../../../../tools/remote/phase13_scene_test.py) verifies
the predicted mismatch counts and the first four mismatches per scene
against the saved data.

## How to read the results

All launches used 640×480 RGB565 with the limiter and frame sync off.
The active test uses the [phase 11 display counter](../../../../tools/remote/phase11_blits.h).
Each counted transfer must cover all 307,200 pixels on the fast path.
The counter measures throughput to the display surface. It cannot establish
panel refresh, unique visible frames or 1% lows. The timing uses QPC
midpoints. [Section results](sections.csv) sum counts and elapsed time
across the reference and trial groups independently. The last two columns
show VxD display-copy TSC ticks per frame, from the low 32 bits of the
counter. Adjacent deltas account for wrap and assume fewer than 2³² ticks
per sample. They exclude earlier GPU work and color readback.

The bridge interval covers 200–18,800 ms. The street interval covers
200–15,300 ms, ending before the vehicle-entry attempt. Each game uses
the same key schedule including movement, sprinting, jumps and turns.
NPCs, position, camera heading and traffic can differ. Late interior
samples stay in the calculation. The [run table](results.csv) records
the maximum sample and input delays. Those delays are separate from frame
times. The [clock readings](p13c/clocks.txt) correspond to 275, 550
and 302.4 MHz for core, shader and memory in every run. They are snapshots.

An initial transfer interruption preceded A. The agent recovered and
the DLL checksum matched before use. The startup procedure left the
movies alone and sent no remote commands for 145 seconds. The
[startup guard](../../../../tools/remote/phase11_gate.py) checked a new
channel and sustained submissions before the first capture. The menu
had to match the reference before the new game input. The route helper
ran locally on the T61. Files were retrieved between and after routes.
The screenshots sample the GDI shadow. They cannot verify every frame
at scanout. The earlier [surface metadata limitation](../phase11/README.md)
also applies to these experiments.

## Reproduce locally

[Build script](../../../../tools/remote/build_phase13.sh) uses the same
prebuilt Mesa source and Win98 export set as [phase 12](../phase12/README.md).
Use a fresh output directory. The script never installs or uploads a driver.
Mode `hal` builds the two HALs and the pixel checker. Mode `mesa` builds
the phase 12 reference and experimental Mesa. The default builds both.

~~~sh
tools/remote/build_phase13.sh /tmp/nv13-new "$EXPORTS" all
~~~

| DLL in the output tree | Tested SHA-256 |
| --- | --- |
| bind/vmhal3d.dll | `8b924aa82c70ab6c74a6c7e905d55c41567db0c69bc6cdcd3bc76578961a60bf` |
| project/vmhal3d.dll | `95cdeafb1266e93771cfdde22ef642a2c1d0815bd213977756bc78470291fb7f` |
| fixed16384/mesa3d.dll | `87a7a35ca05683db217cd42dfb5c9e49822e4c189f7c40811e02a444277f2413` |
| state/mesa3d.dll | `7d61baeccf602d544cbe2b6b9866b31b1eada0a0cb0f65178d805d92ef1175a0` |

A fresh HAL build reproduced .text, .data and .rdata for both versions.
PE timestamps and checksums may differ. B used an incremental Mesa rebuild.
Both patched source files matched the patch applied to the corresponding
control sources. Host sanitizer checks exercised 200,000 surface lookups,
200,000 sampler transitions, 32,768 shader cases and 16,896 vertex state
cases. These checks do not cover every driver state or GPU interleaving.

Recompute the archived figures without contacting Windows.

~~~sh
x=analysis/t61-remote/gta3/phase12
y=analysis/t61-remote/gta3/phase13
for t in phase11_test phase11_report_test phase11_grid_report_test phase12_report_test phase12_batch_report_test phase12_confirm_test phase13_report_test phase13_scene_test
do
    python3 -B "tools/remote/$t.py"
done
python3 -B tools/remote/phase11_grid_report.py "$y"/validation/*-[123].txt
python3 -B tools/remote/phase11_report.py "$x"/{c,d} "$y"/p13?
python3 -B tools/remote/phase13_report.py "$x" "$y/p13a"
python3 -B tools/remote/phase13_report.py "$x" "$y/p13b"
python3 -B tools/remote/phase13_report.py "$x" "$y"/{p13c,p13d}
python3 -B tools/remote/phase13_report.py --sections "$x" "$y"/{p13c,p13d}
python3 -B tools/remote/phase12_confirm.py "$y"/{p13a,p13c,p13d}
~~~
