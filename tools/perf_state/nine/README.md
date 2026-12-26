# Direct3D 8 straight on the GPU (build 3137)

Direct3D 8 games normally go through Microsoft's `d3d8.dll`, our DirectDraw HAL and OpenGL. Here they go through d3d8to9 and Mesa's Gallium
Nine to the nv50 driver, without OpenGL in between.

**GTA III on the T61, 800x600x16, first pass of the test routes: 61.6 FPS instead of 42.8 with release 3135.**

## State on 26 December 2026

- Build 3137 = release v3136 + this path. `nvmini.vxd`, `nvmini.drv`, `vmhal9x.dll` and `vmhal3d.dll` are unchanged. Built with `package/rel.py`, installed on the T61,
  released as v3137.
- The first package, `3136-test1`, was built on 3135 and only tested with its files beside each game. The number 3136 went to the panel switch-off fix.
- Same GPU commands as `3136-test1` in the simulation (`d8feat`, `wgltest stress`: byte for byte). `mesa3d.dll` has no frame recorder any more.
- Installed on the T61: `d8feat` (38 pictures) asks for `d3d8.dll` and gets the new path, also under KernelEx; same pictures as the package. Both fallbacks work.
  GTA III with nothing in its folder: two passes, about 61 FPS in each (from the 2 s frame counts in the driver log), no faults, normal exit.

| Step | GTA III pass 1 | Pass 2 | GPU busy per frame |
| --- | ---: | ---: | ---: |
| Release 3135 | 42.8 | 37.0 | 14.1 ms |
| Nine, first build (32-bit copy) | 49.8 | 49.3 | 19.5 ms |
| + direct copy, FLIP accepted (`flip.py`) | 54.4 | 54.5 | 17.7 ms |
| + only changed constants are sent | 60.5 | 60.7 | 16.4 ms |
| + unchanged shaders not bound again, buffer list fixed | 61.4 | 61.7 | 16.2 ms |
| Package files | 61.6 | not measured | 16.1 ms |

FPS over both routes, one session per row (3135 pass 2: two). Details up to the third step: [RESULTS.md](../../../analysis/perf_state/t61/nine/RESULTS.md).
Why this way was chosen: [NATIVE_D3D.md](../../../analysis/perf_state/NATIVE_D3D.md).

## How a game gets it

Windows 98 looks a DLL name up in `HKLM\System\CurrentControlSet\Control\SessionManager\KnownDLLs` before it searches any folder. The installer writes
`D3D8` = `NVD3D8.DLL` there. Microsoft's `d3d8.dll` stays untouched, because a full path skips that table.

- `nvd3d8.dll` (`package/nvd3d8.c`): the switch. Loads `nvnine8.dll`, or Microsoft's file if the GPU is taken or the registry says so:
  `HKLM\Software\vmdisp9x\apps\GAME.EXE\d3d8`, `path` = `nine` or `system` (`global` instead of the program name: for all). Log: `C:\nvd3d8.log`.
- `nvnine8.dll`: d3d8to9 and Nine (Mesa9x's `mesa89.dll`). `mesa3d.dll`: shared by all paths.
- `package/d3d8-on.reg`, `d3d8-off.reg`: switch the redirect on and off. `package/vmdisp9x-d3d8.patch`: the change to the installer file.

## Build

Needs the prepared Mesa9x tree of release 3134 (`tools/remote/build_phase15.sh`, folders `mesa/` and `drv/`) and a folder with Windows 98 SE's system DLLs for
the import check. The patches are in `tools/perf_state/patches/`, in this order:

| Order | Patch or script | Where | What |
| ---: | --- | --- | --- |
| 1 | `nvshim-long-packet.patch`, `nvshim-cut-indexed-draw.patch` | `drv/` with -p3, top with -p1 | indexed draws split by a full command buffer |
| 2 | `nv86-nine-probe.patch` | `mesa/`, -p1 (files with CRLF: remove the CR first) | Nine on Win98 and this GPU |
| 3 | `nine/build.py` | | frame recorder for the tests (7 removes it) |
| 4 | `nv50-user-constants.patch`, `nv50-same-program.patch`, `nv50-bufctx-refill.patch` | `mesa/`, -p1 | the speed-up in the nv50 driver, and a crash in GTA III's intro film |
| 5 | `nvshim-bufctx-full-warning.patch` | top, -p1 | log line |
| 6 | `nine-package.patch` | top, -p1 | FLIP, spotlight and shader fixes, fallback, DLL names |
| 7 | `build-3137.patch` | top, -p1 | build number, frame recorder out again |

`../build_nine_probe.sh TREE OUT WIN98_DLLS` does steps 1 and 2, `build.py` step 3. After step 7, with `NVDRV` in `mesa/mesa-25.1.x.mk` pointing to `drv/`
and `package/direct.mk` in the top folder:

```sh
cd mesa
make -j4 mesa3d.w98me.dll                 # mesa3d.dll
make -f ../direct.mk -j4 mesa89.dll       # nvnine8.dll
```

The switch, from `package/`:

```sh
i686-w64-mingw32-windres nvd3d8.rc nvd3d8.res.o
i686-w64-mingw32-gcc -O2 -s -Wall -Wextra -march=pentium3 -nostdlib -shared -Wl,-e,_DllMain@12 -Wl,--image-base,0x1D800000 \
  -Wl,--major-os-version,4,--minor-os-version,0,--major-subsystem-version,4,--minor-subsystem-version,0 \
  -o nvd3d8.dll nvd3d8.c nvd3d8.res.o nvd3d8.def -lkernel32 -ladvapi32 -lgcc
```

Checked when this was committed: steps 1 to 6 on the prepared 3134 tree give exactly the source files of the test package, and the switch differs from the packaged one
only in its time stamps and checksum. `mesa3d.dll` and `nvnine8.dll` were not built again.

The package is release v3136 with these three DLLs, the two registry files, the installer change and new texts:

```sh
python3 package/rel.py nvmini-3136.zip FOLDER_WITH_THE_DLLS OUT       # OUT/nvmini-3137.zip
```

## Tests

- On the PC: `test_game.py`, `test_report.py`, `../check_nine_probe.py MESA_TREE`, `../ptcb_test.c`, `../state_replay.py`, `../cb_replay.py`, `../still_frames.c`
  (build lines are in the files).
- `package/d8feat.cpp`: 38 pictures, presents, mode changes and multisampling, compared with Wine's Direct3D 8 (`cmp.py`). All pass on the T61.
- GTA III on the T61: `run.py`, `game.py`, `cb.py`, `pkg.py`, `package/pkggta.sh`; the route program is built by `../build_gtaroute.sh`. One start of the game per boot.
- The other scripts in `package/` test the fallbacks, Half-Life, Soldier of Fortune and Direct3D 6 with the package's `mesa3d.dll`. All of these passed.

## Open

- Half-Life and Soldier of Fortune with build 3137. They passed with the files of `3136-test1`.
- A new installation through Windows' driver setup (`vmdisp9x.inf`). On the T61 the files and the registry entry were put in place directly.
- The T61 blocked once in a session with the package's `mesa3d.dll` (17:20). The cause is not proven and it could not be repeated.
- Shaders need `d3dx9_31.dll` from DirectX 9.0c. The other Direct3D 8 games are untested.

Not in the repository: the built DLLs, the package ZIP, and the raw recordings of the T61 sessions (about 240 MB).
