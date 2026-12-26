# T61 Direct3D 8 comparison

The T61 ran Windows 98 with release 3135 installed. The GPU stayed at 400/600 MHz in the timed windows. The test DLLs were loaded only by the test executables and GTA III. All Nine builds used the same timed 3134-based Mesa DLL with the long index packet and split draw fixes.

## GTA III at 800 × 600, 16-bit

Each pass includes the Bridge and Street routes. Combined FPS divides total frames by total seconds. Pass 2 starts another new game in the same process. Each new driver session starts on a fresh boot.

| Build | Bridge 1 | Street 1 | Combined 1 | Bridge 2 | Street 2 | Combined 2 |
|---|---:|---:|---:|---:|---:|---:|
| Release 3135 A1 | 45.06 | 40.01 | 42.79 | 37.86 | 35.83 | 36.95 |
| Release 3135 A2 | — | — | — | 37.81 | 34.92 | 36.52 |
| Direct readback B1 | 48.07 | 42.46 | 45.56 | 43.61 | 42.52 | 43.12 |
| Readback and packing E1 | 48.28 | 42.19 | 45.55 | 47.91 | 42.72 | 45.58 |
| Readback and packing E2 | — | — | — | 47.42 | 42.59 | 45.26 |
| Nine via32 | 50.76 | 48.54 | 49.77 | 50.33 | 48.09 | 49.32 |
| Nine direct16 | 50.38 | 48.42 | 49.50 | 50.82 | 48.47 | 49.77 |
| **Nine flip16** | **55.33** | **53.26** | **54.40** | **55.12** | **53.79** | **54.52** |

**flip16 gained 27.1% on the first pass and 48.4% on the repeat** against release 3135. The repeat baseline combines the two valid runs by duration. Compared with both original Nine prototypes pooled, the gain was 9.8%. Against the three valid E passes the gain was 19.8%.

The control runs come from Claude’s existing A1/A2, B1 and E1/E2 measurements on this T61. A1 is the complete release baseline. A2’s first bridge endpoint was late. A car pushed the player off course in E2’s first pass. Both incomplete pairs are excluded. E1/E2 are development builds with direct readback and 64 KiB page packing. B1 uses direct readback alone.

The two original prototypes both presented through a 32-bit intermediate in GTA III. The original direct16 shortcut requires DISCARD. GTA III uses FLIP in fullscreen. The additional flip16 experiment allows the existing FLIP rotation with a single requested back buffer and no multisampling. It uses a separate presentation buffer when a software cursor or Gallium HUD requires it.

The two original Nine builds used 32-bit sources for all 6,679 measured frames. The FLIP experiment used 16-bit sources for all 3,670 measured frames. The sampling estimate of GPU busy time fell from 19.4–19.6 ms per frame to 17.6–17.7 ms. The 95th percentile of consecutive driver timestamps improved from 25.43 to 23.54 ms on Bridge and from 26.42 to 24.09 ms on Street. Intervals longer than 33.33 ms occurred 56 times in 6,671 intervals on the original pair and 31 times in 3,666 intervals on flip16.

The second flip16 Street capture ends at the curb near the burger shop. The timing ends before the scripted attempt to enter a vehicle. Bridge alone also shows the speedup on both passes.

These rates measure display transfers in the driver. They do not measure the panel refresh rate. The stock route counter observes full-screen WRAM copies. Nine bypasses that counter, so its modified Mesa records a performance-counter timestamp after a full GPU blit and the existing frame throttle. The comparison uses the same route-clock endpoints, 200–18,800 ms on Bridge and 200–15,300 ms on Street. Every retained interval was checked for its dimensions, format, clocks, missing attempts and time coverage. The captures show the same routes with some traffic and lane variation. Each Nine build has a single launch with two passes. Small differences should be treated as run variation.

## Controlled scenes

Median application time in milliseconds per Present across three runs in rotated order. Lower is better. Each timed workload ran for four seconds after warmup.

| Scene at 800 × 600 × 16 | Release 3135 | via32 | direct16 |
|---|---:|---:|---:|
| Textured with depth testing | 4.720 | 4.394 | 2.556 |
| 20 blended layers | 10.410 | 9.534 | 7.873 |

Both Nine paths made a full GPU blit for each timed Present. Release 3135 made 750 full display copies for 2,544 texture Presents and 747 for 1,154 blend Presents. These figures compare application throughput only.

The two original prototypes produced identical back buffers for all nine scenes. Actual VRAM output matched the corresponding render buffer for the solid, texture and blend checks on all three paths. Release 3135 differed from Nine in several scenes including textured edges, gradients and blending. No matching XP captures were available to rank visual accuracy.

## Indexed grid at 640 × 480 × 16

Each run creates two devices. Each timed batch performs 960 indexed draws and ends with a synchronized copy and lock. The test checks 960 pixel locations per frame. The table gives median total milliseconds over 60 frames per mode per variant. Lower is better.

| Geometry and state | Release 3135 | via32 | direct16 |
|---|---:|---:|---:|
| Per-draw data, fixed | 5.072 | 12.079 | 12.059 |
| Per-draw data, varying textures and samplers | 10.764 | 13.257 | 13.244 |
| Preloaded buffers, fixed | 4.302 | 8.486 | 8.721 |
| Preloaded buffers, varying textures and samplers | 8.858 | 10.077 | 10.248 |

Reusing buffers reduced the Nine penalty. The grid still favors 3135. For the original per-draw mixed case the median time through EndScene was 9.533 / 12.481 / 12.465 ms and the subsequent copy and lock took 1.263 / 0.774 / 0.776 ms. For preloaded buffers 3135 defers substantial work to the copy, so compare totals. The separately developed constant upload optimization was excluded throughout.

## Result and next test

Use flip16 as the next private performance baseline. Retest the proposed constant upload change independently, keeping swap behavior, texture placement and clocks fixed. The driver still spends around 96% of the timed interval busy on the GPU. The controlled scenes and routes only establish behavior on these workloads. Broader compatibility and visual accuracy need separate tests before release.

The project chat received the original comparison in message 177 and the full comparison in message 179. The T61 was returned at 1024 × 768 × 32 with no game-local test DLLs or test directories. Checksums of the installed driver files, game settings and saved game matched the original values.

## Evidence

The CSV files beside this note contain the route rates, frame intervals, grid timings and scene totals. Each GTA session folder contains its loaded DLL paths, driver log, timing ring, clock samples and route captures. The launch and measurement code lives in the project under tools/perf_state/nine. The simulator used a separate host-only display mode bypass. All laptop measurements used real mode changes.
