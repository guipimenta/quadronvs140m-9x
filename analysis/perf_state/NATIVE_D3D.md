# Direct3D on the T61 G86 without OpenGL draw translation

26 December 2026 · Windows 98 SE · v3135, with its v3134 Mesa build

This was written before the first run on the T61. For what came out of it see [the current state](../../tools/perf_state/nine/README.md). The raw recordings in `t61/ptest/` are not in the repository.

**Recommendation. Test a Direct3D 8 path through Gallium Nine first.** Two small experimental changes to the existing adapter and its presentation path are enough to build a useful comparison. A system-wide Direct3D HAL still needs separate work. The T61 has not run either experimental build. All hardware figures below describe the existing driver.

## What is feasible

| Path | What it reuses | Main remaining question |
|---|---|---|
| D3D8 → D3D8to9 → Nine → Gallium NV50 | Existing D3D8 entry point, fixed-function shaders, NV50 compiler, GPU memory management, submission and WGL display blit | Can it produce the same picture and frame pacing on Win98 at lower cost? |
| Win98 Direct3D HAL → Gallium NV50 | Existing Windows runtime, command decoding, DirectDraw surface handles, NV50 driver and VxD | How much work is needed for state tracking, shader selection, surface coherence and fallback? |
| Win98 Direct3D HAL → hand-written NV50 command buffers | Existing VxD, hardware reference and parts of the shim | Who owns GPU state, shader code, buffer addresses, hazards and fences when switching paths? Highest implementation risk. |

The first path is a reversible experiment loaded beside individual test programs. It bypasses the system Direct3D 8 runtime and the driver’s DirectDraw HAL path. It still translates D3D8 calls to D3D9 and uses the WGL window-system functions to acquire a screen and present. Draws go through Gallium without conversion into OpenGL calls. It covers D3D8 only. A good result would support an integrated driver investigation. It cannot by itself validate a DP2 implementation or quantify the isolated cost of OpenGL.

## What the measurements imply

Claude's A1 session used the current renderer, normal v3134 placement and the fast 400/600 MHz clocks at 800×600×16. I checked the archived [frame counters](t61/ptest/A1.bin), [first pass](t61/ptest/A1-1/) and [second pass](t61/ptest/A1-2/) using [ptstat.py](../../tools/perf_state/ptstat.py) and [gta_report.py](../../tools/perf_state/gta_report.py).

| Pooled bridge and street | First pass | Second pass |
|---|---:|---:|
| Verified display transfers per second | 42.79 | 36.95 |
| Total ms/frame | 23.37 | 27.06 |
| GPU busy ms/frame, including stalls | 14.13 | 17.84 |
| NV50 draws/frame | 942 | 935 |
| Draws with any fragment texture in GART system memory | 10.64% | 74.67% |
| Readback target in GART | 85.4% | 100% |
| CPU fence wait during readback, ms/frame | 4.01 | 4.84 |
| Texture image descriptor uploads/frame | 0.172 | 0.194 |

The counters cover 1,439 and 1,245 frame intervals inside the route timestamps. Display-transfer totals differed by one bridge and two street frames in pass one, and matched in pass two. Use verified transfers for FPS. GPU activity is sampled separately. A bound texture does not measure texture traffic. The change in placement is a strong lead for the slower second pass, with readback placement also changing. The [placement experiments](t61/ptest/) need to hold one constant when testing the other. The descriptor upload count gives the single-descriptor optimization low priority.

60 FPS requires 16.67 ms/frame. The first pass needs about 6.7 ms back, the second about 10.4 ms. GPU busy time alone in the second pass exceeds that budget by 1.17 ms. CPU savings alone cannot reach 60 there if GPU work stays unchanged. The 4–5 ms fence wait includes unfinished rendering. A GPU blit can allow useful overlap, but the wait may move to a later frame, lock or queue throttle.

The earlier [phase 14 indexed build](../t61-remote/gta3/phase14/README.md) at **640×480×16** measured 10.72/11.26 ms inside indexed GL calls, including 2.81/2.93 ms in the state tracker and 2.59/2.77 ms in NV50 validation. Gallium retains NV50 validation. Nine also spends CPU time maintaining its own state. These are nested intervals from a different build and resolution. Do not add them together or subtract them from A1.

## What was built

The local Mesa9x build already links the Eight and Nine sources into a separate mesa89.dll with a Direct3DCreate8 export. In the prepared v3134 tree, win9x/eight/d3d8to9.cpp calls mesa99_init. The adapter requests MesaScreenCreate, MesaDimensions and MesaPresent. The existing Windows 9x winsys shares one refcounted screen per process because the shim has one channel per process.

The [private patch](../../tools/perf_state/patches/nv86-nine-probe.patch) targets that tree. No installed DLL, VxD or release source was changed.

- The adapter loads mesa3d.dll and requires the NV86 screen. The ordinary MesaDimensions implementation only recognises software display targets. The probe carries a reference to the existing GPU resource through the window-buffer handle, using its real width, height and format. The swap chain owns its lifetime. Pitch zero means no linear CPU mapping is exposed.
- Both variants release the display DC after each present, reject failed mode changes, and request 16 bpp for fullscreen RGB565. The WGL counters distinguish attempts, calls to the blitter by source format and 16-bit destinations. An issued blit still needs independent confirmation of the displayed image.
- The ordinary Nine path creates a 32-bit linear shared presentation resource even for RGB565. This requests GART in the NV50 allocator. At 800×600 the intermediate holds 1.92 MB before alignment. Actual placement and bus traffic remain unmeasured.
- **via32** keeps that extra resource. **direct16** lets WGL blit from the render target for a fullscreen, single requested back buffer, DISCARD, RGB565, no-MSAA swap chain. Other cases keep the intermediate. Resizing or fallback can reintroduce extra copies. The final GPU blit remains.
- The grid's complete matching render-target copy can use Nine's GetRenderTargetData and avoid a dependency on D3DX9_31 for this case. Partial copies and other D3DX operations retain the existing limitations.

### Reproduction and validation

Run from the project root with a new destination directory. The first argument is a prepared v3134 build with mesa/ and drv/ as siblings. The final argument supplies the Windows 98 SE system DLLs used to check imports.

```sh
tools/perf_state/build_nine_probe.sh driver/build/ptest/3134 driver/build/nine-probe-rebuild driver/build/step1/se
```

[build_nine_probe.sh](../../tools/perf_state/build_nine_probe.sh) makes a private copy and builds two test directories. Each contains d3d8.dll, the same instrumented mesa3d.dll, d3d8test.exe, grid.exe and c16test.exe. The current local test folders are under driver/build/nine-probe-3134/. Keep these DLLs out of WINDOWS/SYSTEM. The versions under test use the Mesa 25.1.x private C ABI and should stay paired.

- Both adapters compiled and linked twice. Their executable code sections differed between the two variants and reproduced byte for byte on the second build. The same pre-existing compiler warning about assigning the front-buffer identifier 1 to a HANDLE appeared in WGL.
- The DLLs and three executables passed the static Windows 98 SE import checks. The D3D8 entry point and required Mesa exports were checked. Static import checks do not exercise dynamic loading.
- [check_nine_probe.py](../../tools/perf_state/check_nine_probe.py) compiles sections of the patched source with mock OS and Gallium objects under AddressSanitizer and UndefinedBehaviorSanitizer. Per variant, 64 swap-chain choices, 66 resource cases, three mode tests and 2,004 mock presentations passed. These tests do not run the full adapter, draw, validate GPU pixels or measure FPS.
- Wine could not start on this host. Its server directory was read-only and a separate runtime failed before starting the test. Neither the real G86 nor an emulated driver session has executed the prototype.

## T61 test sequence agreed with Claude

Use separate test directories and preserve the installed driver. Compare the current HAL, via32 and direct16 at fixed clocks. Check both a fresh launch and a repeat under VRAM pressure. Verify the adapter, loaded DLLs, mode, displayed picture and clean exit before collecting timings.

1. Start with [d3d8test.c](../../driver/vmdisp9x-nv/tools/d3d8test.c) using `d3d8test.exe 16 cube frames 120 repeat 2`. Expect Mesa Nine (NV86) on the probe. Check a lit textured cube, D16 depth behavior, device recreation, desktop restoration and zero GPU traps or failed waits. Stop on a hang or wrong pixels.
2. Run [grid.exe](../../tools/remote/phase11_grid.c) at 640×480×16. It checks 960 indexed draws per frame across two devices and synchronizes via CopyRects and LockRect without a presentation call in the timed loop. Compare CPU batch time and time through completed readback separately. A shorter batch with a correspondingly longer wait gains little. This measures the whole alternative frontend, including shader and upload changes.
3. Run [c16test.c](../../tools/perf_state/c16test.c) at 800×600×16 and compare all nine saved images using [c16diff.py](../../tools/perf_state/c16diff.py). Inspect the actual display independently. Verify the real mode and that the WGL counters report RGB565 sources for direct16 and XRGB sources for via32. Check the matched window for skipped blits, fallback maps and missed frames. Track memory growth over repeated loads.
4. Only after the small tests pass, run both GTA routes with matched inputs and texture pressure. The current [route sampler](../../tools/remote/phase11_blits.h) counts the [Win98 display copy](../../driver/vmdisp9x-nv/vxd_wram.c). A WGL GPU blit bypasses that path. Add timestamped full-size blit and completion counts aligned to the same route endpoints before claiming a GTA result. Two-second diagnostic counters cannot substitute for those measurements.

## Decision for the integrated driver

If most of the benefit appears only on present, pursue GPU-resident DirectDraw presentation first. If the synchronized grid and real routes show a repeatable draw-side benefit, prototype a DP2 replay and time the HAL, GL frontend, NV50 validation, submission and waiting separately. Treat roughly 3 ms/frame of exclusive removable work as a proposed investigation threshold, not a measured saving. Retain the placement work for both paths.

For a system-wide implementation, keep vmhal3d's hal3d_DrawPrimitives2_32 entry and decode before GL_BLOCK_BEGIN. The current MesaDraw6 parser mixes state updates and GL side effects. Separate decoding from emission and capture complete command buffers, inherited state, textures and vertex/index bytes. Distinguish the index-based and byte-offset DP2 variants. Replay a fixed-function subset against a reference image before expanding coverage.

Expose a small versioned interface in mesa3d.dll that owns a pipe_context on the shared screen. Keep the DirectDraw surface as the owner and track GPU copies by surface identity and generation. Synchronize dirty regions for locks, GDI access, color/depth fills, flips, lost surfaces and destruction. Choose the backend before a context draws. A mid-frame fallback requires synchronized color, depth and complete state. Keep the existing path for contexts outside the supported subset. Nine's fixed-function implementation depends on NineDevice9, shader keys and caches, so it needs an explicit integration boundary.

Implementation references include the [Mesa9x project](https://github.com/JHRobotics/mesa9x), [Gallium context operations](https://docs.mesa3d.org/gallium/context.html), Microsoft's [GetRenderTargetData contract](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-getrendertargetdata), and the [indexed](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2drawindexedprimitive) and [byte-offset](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2drawindexedprimitive2) DP2 records. Project discussion is in messages 115–124.
