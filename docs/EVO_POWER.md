# Display channel after a panel switch-off (build 3136)

## The bug (3052 to 3135)

Windows switches the panel off to save power, somebody moves the mouse, the desktop comes back. The next mode change (a game starts, a
game ends) then failed, and every one after it, until Windows was restarted. `ChangeDisplaySettings` returned -1 after 10 to 30 s.

## What happens, measured on the T61 (26 December 2026)

Registers: channel state = `0x610200` bits 16-20, `0x610024` = INTR_1, `0x6194e8` = who has the display.

| Moment | 0x610200 | INTR_1 | 0x6194e8 | GET / PUT |
| --- | --- | --- | --- | --- |
| normal desktop | 2D0B001B | 004 | 0 | equal |
| panel off | **0D07001B** | **104** | **803** | equal |
| desktop back, 3135 | 8F0E001B | 024 | 15000000 | 168 / 1A0 |
| after the next mode change, 3135 | 0D0E001B, trap 90021000 | 004 | 0 | 0 / 14C, stays so |

1. **Panel off: the VBIOS takes the display back.** The VDD goes through VGA. State 7 is also what the VBIOS leaves at boot (49070009). Our
   objects and DMA_ENABLED stay readable, so `NV_hw_lost` saw nothing. The channel still fetches commands but executes none.
2. **3135 appended to it.** That stalled, and it ran the full init instead.
3. **The init woke the old channel.** Taking the display back (nouveau: "steal display away from vbios") brings state 7 to 2. The two recovery
   writes bring 2 to 3 and then, because the DMA channel is still allocated, straight to B: running, GET where it was. The init
   then set PUT to 0. GET stood at 0x608, so the engine ran through stale memory into a trap.
4. **It was reported as OK**, because the stalled update finally posted its notifier.

From the trapped state nothing brings the channel back: nouveau's fini runs out (2 s), acknowledging the trap does nothing, the
recovery writes do nothing. Only a restart helps. So the shutdown has to come before the damage.

## The fix (`nv50_evo.c`)

nouveau never starts a channel it has not shut down. `evo_core_release` now does this before a full init, if our DMA channel is still there:

1. take the display from the VBIOS, the two recovery writes (state B);
2. cursor channels off (`nv50_disp_pioc_fini`);
3. `nv50_disp_core_fini`: clear 0x10, then 0x3 in 0x610200, wait up to 2 s until 0x001e0000 is clear.

The order matters: while the VBIOS has the display (state 7), and in state 2, the fini has no effect. The shutdown raises
supervisor stage 1. nouveau handles it in its interrupt, our code has to do it while it waits. At boot nothing changes: the VBIOS uses no
DMA channel, so the release returns at once.

Also:

- state 7 counts as lost, so nothing is appended to a dead channel (mode changes and mouse pointer);
- a commit counts only if GET reached PUT too;
- a stall where the ring starts over gives up the claim as well, so the next mode set starts anew;
- a channel that is broken for good fails in about 3 s instead of 10 s per attempt.

## First failure kept

`nvprobe lastset` shows the latest attempt and, below it, how the last trouble began: the first failed attempt after a good one, with the
registers before and after, and the number of failures since Windows started. The retry no longer overwrites it.

## Tools

| File | What |
| --- | --- |
| `driver/vmdisp9x-nv/tools/evopanel.c` | panel off/on, then mode changes, registers and driver log at every stage: `evopanel ROUNDS OFFSECS CHANGES`, `evopanel regs` |
| `driver/vmdisp9x-nv/evo/evotry.c`, `evotryctl.c` | temporary VxD: runs register steps on the core channel and records every change |
| `driver/vmdisp9x-nv/evo/evodrv.c`, `evodrvctl.c` | temporary VxD with the driver's own `nv50_evo.c`, sets modes without installing anything |
| `driver/vmdisp9x-nv/evo/evosim.c` | the compiled `nv50_evo.c` under Wine against a simulated engine with the rules above |
| `driver/vmdisp9x-nv/evo/build_try.sh DIR` | builds all of them, and 3135's code for comparison |

The simulation knows only what was recorded on the T61. 3135's code breaks in it the same way (0D0E001B, GET 0).

## Results

Host: 223 simulated mode sets with 25 panel switch-offs and channels that stop reading, no problem; 3135's code fails at the first switch-off. 3135 rebuilt from its sources is identical to
the released file, so toolchain and options are the same.

T61, the driver's code in the temporary VxD (panel off, installed driver not involved):

| Case | Shutdown | Result |
| --- | --- | --- |
| panel off, three runs | 7 to 10 ms | 37 to 46 ms for the whole init, 2D0B001B, following mode changes fine |
| healthy channel, panel on | 475 ms | 2.1 s for the whole init, following mode changes fine |

The handling of a stall where the ring starts over was added after these runs. It has only run in the simulation: on the T61 the ring started
over many times, but the channel never stalled there.

T61, VxD 3136 installed (26 December 2026, sha256 f2ee8a3b...0e6e), all values with the panel on 2D0B001B, 0x610030 = 0, GET = PUT:

| Test | Result |
| --- | --- |
| Windows start, twice | healthy, the shutdown step did nothing at boot |
| panel off 5 s, on, 20 mode changes: six rounds in a row, one more after a game | 140 of 140 changes accepted |
| a separate small test program (panel off 5 s, on, three mode changes), twice | all changes returned 0 |
| 60 mode changes without a panel switch-off | 60 of 60, no full init needed |
| panel off/on, then GTA III as the first mode change | menu, cutscene and city drawn, clean quit, no fault in the shim log |
| normal restart after all that | desktop back after about 70 s |

`lastset` after these tests: 444 mode sets, 444 good, 0 failures. With the panel on, the shutdown takes 0.47 s and the first commit 0.29 s, about
0.8 s together. With 3135 the first mode change after a panel switch-off took 6.6 s and every one after it was refused.

The owner of the T61 then tried the installed driver and confirmed that it works.

**Not tested:** real standby of the laptop, full-screen DOS box, Half-Life and other OpenGL games.
