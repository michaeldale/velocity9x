# NV34 register probe on M-28DFMK: chipset 34h, 128 MiB, PGRAPH off under VBE

Date: 2026-12-06
Machine: M-28DFMK (remote help), the XFX GeForce FX 5200 `10DE:0322` rev A1
of [the first look](2026-12-06-m-28dfmk-nv34-fx5200-first-look.md), under the
`vbe` package (build 98d7ac50) at 1280x1024x8.

Tool: `V9XN34MM.EXE /dense` with `N34MM.VXD`, build `f179d768-dirty`
(`scripts/build-nv34-mmio-probe.ps1`, `tools/diag/nv34_mmio_probe*.{asm,c}`).
It maps BAR0 and reads a fixed list of offsets twice; nothing is written.
The VxD refuses anything but `10DE:0322` and reads past PMC_BOOT_0 only if
that names chipset 34h. Run from `C:\V9XN34` over the relay, exit 0,
`Result=COMPLETE`.

Evidence: [`docs/probe/m-28dfmk-nv34-fx5200-2026-12-06/V9XN34MM.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/V9XN34MM.INI).

Register offsets are nouveau's (nvkm `engine/fifo/regsnv04.h`,
`engine/gr/regs.h`, `nouveau_reg.h`, `engine/device/base.c`,
`subdev/instmem/nv04.c`, `engine/fifo/nv17.c`; Linux master, read
2026-12-06) and Linux `riva_hw.c`'s for PCRTC and PRAMDAC. nouveau binds
chipset 34h to `nv10_fb`, `nv17_fifo`, `nv04_instmem`, `nv34_gr`,
`nv04_disp`.

## Measured

| What | Value | Reading |
|---|---|---|
| PMC_BOOT_0 | `034200B1` | chipset `(boot0 & 1FF00000h) >> 20` = **34h**, revision B1 (PCI says A1) |
| PMC_ENABLE | `07110111` | PFIFO (bit 8) **on**, PGRAPH (bit 12) **off** |
| PFB FIFO_DATA (10020Ch) | `08000000` | **128 MiB** (`& FFF00000h`), the VBE's figure, now from the chip |
| PFB_CONFIG_0 | `19D10001` | not decoded |
| PBUS 1218h | `F0000101` | bits 9:8 = 1, DDR under nouveau's NV20 rule; NV34 uses `nv10_fb`, whose rule was not read |
| PEXTDEV straps | `A0C0A09F` | not decoded |
| PCRTC_START | `00000000` | the desktop starts at video memory 0 |
| PFIFO_RAMHT | `00000100` | RAMHT at instance **10000h**, size field 0 (9 bits, 512 entries), search 0 |
| PFIFO_RAMFC | `008A0110` | RAMFC at **11000h**; bits 23:16 = 8Ah |
| PFIFO_RAMRO | `00000114` | RAMRO at **11400h** |
| PFIFO_CACHES, MODE | `0`, `0` | no cache reassign, every channel in PIO mode |
| CACHE1_PUSH1 | `0` | channel 0 |
| CACHE1_DMA_PUSH, FETCH, CTL | `100`, `6078`, `80000000` | not decoded |
| PRAMDAC NVPLL / MPLL / VPLL | `00012502` / `00014A03` / `0002E10E` | not decoded: the crystal is not known |
| PTIMER | numerator 1383h, denominator 271h; TIME_0 moved between reads | the timer runs |

The BIOS's instance tables are not where nouveau puts its own: nouveau
writes RAMHT at 10000h but RAMFC at 18000h and RAMRO at 18800h
(`instmem/nv04.c`); this BIOS left RAMFC at 11000h and RAMRO at 11400h.

## PRAMIN

PRAMIN (BAR0 + 700000h, 1 MiB) word 0 reads `EB78AA55`: a `55 AA` option
ROM signature, consistent with nouveau's note that the VBIOS image occupies
instance memory 0-10000h. The RAMHT at 10000h (dense, 2 KiB) reads as
dense non-zero words with no visible structure; no RAMHT entry format was
checked against it. Whether the BIOS writes a RAMHT at all, or only points
the register at uninitialised memory, is open. `/dense` read nouveau's
RAMFC and RAMRO placements (18000h, 18800h), not the BIOS's (11000h,
11400h); the next run should read those.

## Second run, boot 3: the BIOS's tables are uninitialised memory

`V9XN34MM /dense`, build `61f41fcf-dirty`, under the tier-0 `nvidia`
driver, with `/dense` moved to the BIOS's own placements: RAMHT
10000h-107FFh, RAMFC 11000h-113FFh, RAMRO 11400h-115FFh, and
12000h-123FFh, where xf86-video-nv writes its objects. Evidence:
`build/driver-results/m-28dfmk-nv34-probe2/V9XN34MM.INI` (gitignored).
PMC_BOOT_0, PMC_ENABLE and the PFIFO table registers read as on the
first run.

RAMFC, RAMRO and the object range read almost entirely `FFFFFFFF`, with
single bits dropped at scattered places (`FFDFFF7F`, `BFFFFFFF`,
`FEFF7FFF`); RAMHT reads as denser noise. That is the pattern of video
memory nobody wrote, not of tables: no word in any of them looks like a
RAMHT entry (`8000xxxx` handle, context with the valid bit) or a RAMFC
channel record. The BIOS sets the PFIFO table registers and writes
nothing behind them. A driver therefore writes RAMHT, the objects and
RAMFC itself, as xf86-video-nv does, and there is no BIOS state there to
preserve.

## Tier-0 boot 1: the machine did not come back

After the probe, the `nvidia` package from the same tree (`f179d768-dirty`,
with the `nv34` row) was staged as `C:\V9XN*.BIN` and renamed over the
`vbe` install by `WININIT.INI` (five plain `dest=src` lines: V9XDISP.DRV,
V9XMINI.VXD, V9XHAL.DLL, V9XSETP.DLL, V9XGL.DLL; staged sizes matched the
package). Restart by `reboot`, not `reset`: CF9h is an Intel southbridge
reset and this board is a SiS 630.

The agent last checked in at 02:11:07Z and did not return within the
reboot's 420 s wait or a further 600 s ping. Not distinguished: the new
driver hanging at boot, or Windows hanging on the way down. The `vbe` files
are saved in `build/driver-results/m-28dfmk-vbe-installed/` (gitignored)
for a rollback from Safe Mode.

The owner power-cycled it (chat "Back up", 02:45Z). Boot counter 3, one
boot after the probe's boot 2. The guest's activity log reads "Developer
requested a reboot" at 13:28:16 and the agent's next start at 14:01:39
(guest clock), so no boot in between reached the agent.

Boot 3, evidence in `build/driver-results/m-28dfmk-nv34-boot1/`
(gitignored):

- The five staged `C:\V9XN*.BIN` are gone; V9XDISP.DRV, V9XMINI.VXD and
  V9XHAL.DLL hash-match the package (agent `hash`).
- V9XBOOT.INI `Stage=enable-ok`, `Aperture=m=4 bar=1 pci=1 b=d0000000`,
  `DpmiMap=01000000:ok`, `MtrrWrite=ok` (16 MiB write-combining at
  D0000000h), 1280x1024x8 at pitch 1280: as under `vbe`.
- V9XHW.INI `Adapter=NVIDIA GeForce FX 5200`, `DeviceId=0322`,
  `Acceleration=none`, `ScreenShadow=on`, `Direct3DMode=none`,
  `Direct3DDefault=0`. The software Direct3D the `vbe` package offered is
  gone, as on the GT218's tier-0 row (2026-11-11).
- The agent's screenshot of the desktop is clean. That is a framebuffer
  readback; nobody has reported the monitor.

Which hang it was is still not settled, but the evidence leans one way:
WININIT applies the renames early in the boot after a restart, before the
display driver loads. If the first boot with the new files had hung in the
driver, the power-cycled boot would have loaded the same files; it reached
the desktop. A hang in Windows' own restart path on this SiS 630 board is
the reading that fits, and is untested. Until it is, a restart here needs
the owner at hand.

## What this settles and what it does not

- The card is the NV34 nouveau knows, and its memory is 128 MiB from PFB,
  not only from the VBE.
- PGRAPH is off under VBE, as on the RIVA 128. A 2D engine bring-up has to
  enable it, as nouveau's `nv04_gr`-style init does, and load a context.
- BAR1 is 128 MiB. Read after boot 3 from Windows' own allocation
  (`HKDD\Config Manager\Enum\C29AA280`, saved as
  [`cm-enum-0322.json`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/cm-enum-0322.json)):
  memory D8000000-D8FFFFFF (BAR0, 16 MiB), D0000000-D7FFFFFF (BAR1,
  128 MiB), 2C000000-2C01FFFF (the ROM BAR, 128 KiB), C0000-CEFFF (the
  shadowed VBIOS), and the VGA ranges. No config-space write was needed.
  The tier-0 row still maps 16 MiB; widening it is Phase 3 of
  [the plan](../plans/nvidia-nv34.md).
- Not decoded: the PLLs (core and memory clocks), PFB_CONFIG_0, the straps,
  the tile regions (every region's enable bit 0 is clear; the other bits
  read as noise).

## Clocks, decoded at the desk (2026-12-09)

Added from a review of NVPatch (<https://github.com/wbcbz7/nvpatch-dos>,
`getXtalFreq`; VOGONS thread <https://www.vogons.org/viewtopic.php?t=94492>).
No new measurement: this applies a published rule to the values above.

- Crystal rule (NV04 to NV3x): PEXTDEV straps (101000h) bit 22 set means
  27 MHz; otherwise bit 6 set means 14.318 MHz; otherwise 13.5 MHz.
  `A0C0A09F` has bit 22 set, so **27 MHz**.
- PLL layout taken as nouveau's single-stage NV3x form: M in bits 7:0, N in
  15:8, log2 P in 18:16; f = crystal x N / M / 2^P.

| PLL | Raw | M, N, P | At 27 MHz |
|---|---|---|---|
| NVPLL (core) | `00012502` | 2, 37, 1 | 249.75 MHz, the FX 5200's stock 250 |
| MPLL (memory) | `00014A03` | 3, 74, 1 | 333 MHz |
| VPLL (pixel) | `0002E10E` | 14, 225, 2 | 108.48 MHz, VESA 1280x1024 at 60 Hz is 108.0 |

At 13.5 MHz every figure halves (a 125 MHz core), which fits nothing the
card is sold as, so the 27 MHz reading is the likely one. Status of this
section: inferred. Confirmed when VPLL is read back at two known modes and
moves with their pixel clocks.
