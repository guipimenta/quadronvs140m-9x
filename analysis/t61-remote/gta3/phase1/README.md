# Phase 1 performance on the T61

23 December 2026 · GTA III · Direct3D 8 · 640×480

Build 3128 combines two independent changes. The large-table search saved
1.80 ms at the median standing frame. The texture combiner cache alone
saved 1.46 ms there. Together they reduced that median from 38.11 to
34.89 ms. The moving section was closer to the game's 30 FPS limit.

| Run | Driver change | Standing FPS | Standing 1% low | Walking FPS | Walking 1% low | Walking p99 (ms) |
|---|---|---:|---:|---:|---:|---:|
| A | Installed baseline with counters | 25.57 | 22.37 | 27.65 | 20.32 | 44.19 |
| B | Surface lookup | 26.78 | 23.23 | 28.62 | 21.78 | 42.83 |
| C | Texture combiner cache | 26.56 | 22.14 | 28.50 | 19.84 | 46.23 |
| D | Both | 27.82 | 24.30 | 29.21 | 22.06 | 40.52 |

The combined gain was 8.8% standing and 5.6% walking. Run C improved
average rates but had worse 1% lows. Each 1% low is derived from just four or five
intervals. The data support a faster typical frame on this route. They are
insufficient to establish changes to rare stalls across games.

## What changed

- The VxD maintains disjoint ranges with exclusive ends. Above 128 entries
  it narrows the search to at most eight candidates, then scans to the first
  end above the requested offset. The same index serves insertion and
  replacement. Empty or out-of-bounds registrations fail, and a failed
  table expansion no longer writes to the old allocation.
- The Direct3D HAL caches GL_TEXTURE_ENV per context and texture unit. It
  compares active status, both operations, all six arguments and the texture
  factor. It invalidates on GL environment initialization. Bindings, texture
  uploads, sampler parameters, coordinates, texture matrices and alpha test
  still run. The cache avoids replaying a combiner when only the texture changes.

## Work and correctness

Every standing run averaged 1,095 GL draws and zero image uploads per
interval. Run D omitted 81.1% of standing and 87.8% of walking combiner
updates. Walking draws averaged 972–974, with 38 image uploads across
each measured walk. The mean time inside color readback increased from
3.49 to 4.08 ms standing and 4.35 to 4.71 ms walking. These times include
synchronization and data transfer. GPU-only wait time was unavailable.

The shim log grew from 32,171,267 to 33,020,728 bytes during the tests.
The added portion showed successful Nouveau GPU channel acquisition,
with no slow fence, GPU-dead or trap messages. This checks for logged
failures only. The 50 ms slow-fence threshold cannot detect shorter waits.

All four configurations passed 9 DX8 and 8 DX6 depth cases, 18 texture
cases and the 30-frame d3d8test. Start and end screenshots show the HUD,
road, player and scenery rendering in each run. The lookup test passed
280,000 seeded ranges plus boundary checks on Linux and Windows 98. The
host test also passed with address and undefined-behavior sanitizers.
At 2,000 entries, the T61 measured 1,905.2 ns for the linear reference
and 112.2 ns for the hybrid search. See [lookup.txt](lookup.txt).

[results.csv](results.csv) contains the frame-time percentiles and work
counts. [builds.txt](builds.txt) records SHA-256 hashes. Folders A–D hold
the samples, route events, screenshots and correctness results. Run B was
built with the previous build stamp. Its VxD differs from D only in the
ten updated build-number constants. A and C used the installed 3126 VxD.

## Shipping files

The [probe output](release/nvprobe.txt) confirms that the T61 ran the packaged
3128 VxD with its matching probe. The uninstrumented 3128 DLL and VxD passed
the same depth, texture and D3D8 tests. Those results are in
[release](release/). All GTA III timing runs used the counter builds.
After testing, the original VxD and HAL were restored and verified byte
for byte. GTA3sf1.b and gta3.set also matched their pre-test copies. The
T61 returned to the 1024×768 desktop and the LAN agent responded.

## How the runs were made

Physical ThinkPad T61, Quadro NVS 140M (G86), Windows 98 SE 4.10.2222,
GTA III 1.1, Direct3D 8, 640x480 RGB565. The installed baseline paired the
3126 VxD with the 3127 Direct3D DLL. The 3127 VxD only changed the build
stamp. The same vmhal9x.dll, mesa3d.dll, game settings and save files stayed
in place. Each run started from a fresh boot and a new game. The agent sent
Space to skip the first cutscene. No save was loaded or written.

One run per configuration. After the HUD appeared at the start of Give Me
Liberty, the agent took a screenshot, then ran the installed gdrive.exe with
`wait 15000 down w wait 12000 up w wait 3500`. The last pause lets the
64-record buffers flush. Another screenshot followed. Game time, weather,
traffic and the exact endpoint can vary. Treat small differences as provisional.
The game's frame cap limits the faster portions of the route.

The existing gdrive helper recorded key times but reported zero flip samples
on these builds. Use its input marks only. The test HALs timestamp the end of
each color glReadPixels with QueryPerformanceCounter. This measures rendering
cadence, not scanout. The readback duration includes synchronization and
transfer. It does not isolate GPU fence wait time. Counts refer to GL draws,
texture-level image uploads, ApplyTextureState entries and full unit combiner
updates. Exclude 200 ms at each end of both input phases. Keep every interval
inside each window. Report 1000 divided by the mean interval in ms. For
1% low use the mean of the slowest ceil(N/100) intervals. Percentiles use
nearest rank. Only the records in these windows are retained in frames.bin.

## Reproduce

- Run `python3 tools/remote/phase1_report.py analysis/t61-remote/gta3/phase1/{A,B,C,D}`
  from the project root. The report reads the saved samples offline.
- Run `tools/remote/build_phase1.sh /tmp/phase1-new` with a fresh destination.
  Set VMHAL_SRC to the pinned checkout with config.mk and its submodules.
  The base and tex directories hold uninstrumented HALs. profbase and proftex
  are for measurement only. They append to C:\remote\p1frames.bin. Clear
  that log between runs and collect it together with gdrive.txt as route.txt.
- Build the VxD with the Open Watcom version in ~/watcom, as in the project
  README. The MinGW lookup test uses the same search header, a synthetic
  56-byte table entry and 200,000 queries per size. Its output measures only
  the algorithm. Actual VxD code runs under Watcom.
- For correctness, run zorder.exe, zorder6.exe, d3d8test.exe and the
  texenv_test.c executable on the T61. The latter tests 192 pixels per case
  across two fresh D3D8 devices. The sampler-only case checks the color stays
  correct across an address-mode change on a solid texture. It does not test
  the appearance of wrapped coordinates.
