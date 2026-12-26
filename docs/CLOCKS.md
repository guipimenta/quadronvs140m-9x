# Automatic GPU clocks (build 3135)

The T61's BIOS starts the G86 at a low performance level: core 275 MHz, shader 550 MHz, memory 302 MHz, 1.15 V. On Windows 98
nothing ever raised it. NVIDIA's Windows XP driver runs games at 400 / 800 / 600 MHz and 1.20 V. Since build 3135 our VxD does
the same while a 3D program runs, and goes back afterwards. No program and no setting has to change.

## What it does

- The VxD already knows which process owns the GPU channel (`NV_gpu_acquire`, `NV_gpu_release` in `nv50_gpu.c`).
- **Up**, when a process takes the GPU and before it draws: voltage 1.20 V, memory 600 MHz, core 400 MHz. About 0.4 s, once.
- **Down**, 5 s after the last process let go or was killed, and before Windows ends or sleeps: memory 302 MHz, then core and voltage.
- 95 degrees C twice in a row: normal clocks for the rest of that program.
- Off switch: `clock-off.reg` (`HKLM\Software\vmdisp9x\vesa`, `ClockBoost` = 0), then restart Windows. `clock-on.reg` undoes it.
- 3D screen savers count as 3D programs.

## Safety rules

- Only this chip (PMC_BOOT_0 = 0x086900a2) with this memory setup; every register the switch relies on is compared first.
  Anything else: the clocks are left alone.
- The voltage goes up first and down last. It is never lowered while the memory runs at 600 MHz.
- The memory controller is off only inside the vertical blank. The GPU's own sequencer runs that part, because a CPU read of the GPU
  waits until the controller is on again. The sequencer program is loaded, read back and rehearsed without touching the clock first.
- A sample of the video memory is compared before and after each change. If it differs, or the controller does not answer, the PC beeps and
  stops: video memory that can't be trusted must not be used. A power cycle brings the BIOS clocks back. Nothing is written to flash.
- A refusal because of a mode change or a busy GPU is tried again every 2 s, ten times. Any other unexpected result: normal clocks until restart.

## Files (`driver/vmdisp9x-nv/`)

| File | What |
| --- | --- |
| `nv50_clock.c` | the Windows side: registers, timer, registry |
| `clock/nv50_boost.h` | the rules above |
| `clock/nvstage_core.h`, `nvmem_seq.h`, `nvmem_fb.h` | the memory switch and its sequencer programs |
| `clock/nvclk_core.h` | core clock and voltage |
| `clock/*_test.c`, `nvmem_sim.h` | the same code against a simulated GPU, with hardware faults: `make -C clock -j8 test` |
| `clock/vxdrun.c` | runs a compiled test VxD under Wine with simulated VMM calls: `make -C clock vxdrun DIR=...` |

Comments in these files name measurement logs as `t61/...`. Those logs are not in this repository.

## Findings on the T61

- The sequencer's delays are 2.77 times as long as written. The whole memory switch fits into the blank (786 us).
- The frame signal, register 0x1578 bit 1, turns at line 802 in 1024x768 and at line 800 in 800x600 and 640x480, where the scaler is on.
- `Get_System_Time()` in `vxd_lib.c` was not `naked` and returned to a random address. Nothing in the driver called it. Fixed.
- Stopping the display with 0x611200 around the switch, as Nouveau does, left the panel without data. XP doesn't do it with one head either.

## Tests on the T61

With the files of this release installed (`nvmini.vxd` 3135, `mesa3d.dll` and `vmhal3d.dll` 3134), 26 December 2026. A small tool read the
clock registers every 100 ms.

| Case | Result |
| --- | --- |
| Direct3D program starts and ends | fast after 0.65 s, normal 5 s after the end, nine test pictures identical to those at normal clocks |
| OpenGL and Direct3D checks, a few seconds apart | all pass, fast all the time |
| Program killed while it draws | normal after 5 s |
| Windows restart with a program drawing | normal before Windows went down, restart as usual |
| GTA III, 800x600x16, two fixed routes | see below, picture clean, quits normally |

`clock-off.reg` and `clock-on.reg` were tested with the same clock code on top of the 3126 VxD.

| GTA III, average of both routes, first pass | FPS | GPU ms per frame |
| --- | ---: | ---: |
| Normal clocks, 3126 VxD | 35.44 | 23.7 |
| Fast clocks, 3126 VxD plus this change | 41.58 | 14.3 |
| Fast clocks, this release | **43.22** | 14.1 |

One session per row. A second pass in the same session is slower at both clocks (33.4 and 36.6 FPS with the 3126 VxD); the cause is open.
Highest sensor value 74 degrees C.

**Not tested:** real standby and wake of the laptop, the 95 degree limit (simulated only), other games at the fast clocks, other G86 laptops.
