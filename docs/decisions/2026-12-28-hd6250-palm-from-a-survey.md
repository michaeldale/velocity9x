# The Radeon HD 6250 (Wrestler, CHIP_PALM), built from a survey and Linux

Date: 2026-12-28. GitHub issue 95. Nothing here has run on the chip: this
records what is known, what Linux says, and what is assumed.

## What is known

The reporter's text on issue 95 (a DOS survey is quoted; its file was not
attached) of a Lenovo G475 with an AMD C-50:

| Item | Value |
|---|---|
| GPU | `1002:9804` rev 00 at 00:01.0, subsystem `17AA:397C` |
| BAR0 | E0000000, prefetchable; the VBE linear frame buffer |
| BAR1, BAR2 | I/O 3000; F0200000 |
| Video BIOS | AtomBIOS BR37928.013, 05/25/11, "Lenovo Gx75 Ontario" |
| VBE | 3.0, 16 MiB reported, 53 modes, none above 1024x768 marked supported |
| Panel | 1366x768, 70.00 MHz |
| Memory | 6 GiB; the BIOS memory map reserves 384 MiB at 1_87000000, taken here to be the GPU's carve-out |

## What Linux says

Linux's radeon driver calls `9804` CHIP_PALM, its first Fusion chip. Every
branch of `evergreen.c`, `r600.c` and `radeon_asic.c` that tests the family was
compared with CHIP_CEDAR's.

The same as Cedar, value for value: `evergreen_gpu_init`'s configuration, the
shader resource split, no vertex cache, the DMA engine's bring-up, the command
processor's bring-up, and page flips. So Palm takes Cedar's configuration
table and streams, and has none of its own.

Different:

1. **Microcode.** `PALM_pfp.bin` and `PALM_me.bin` are Palm's own. Both were
   taken from linux-firmware, whose `CEDAR_pfp.bin` and `TURKS_pfp.bin` have
   the hashes this tree already records. Generated into
   `eg_cp_microcode.c` by `scripts/gen-evergreen-microcode.ps1`.
2. **`CONFIG_MEMSIZE` counts bytes**, not MiB (`evergreen_mc_init`). The
   mini-VDD already accepts bytes from 256 MiB to 1 GiB, for the HD 2600 XT.
   The HAL accepted MiB only and would have refused the engine.
3. **The memory's start has four more bits**, 23:20, in
   `MC_FUS_VM_FB_OFFSET` (2898h) (`evergreen_mc_program`).
   `v9x_eg_fusion_fb_start` adds them.
4. **Clocks** go through the APU's own power management (`sumo_dpm.c`), not
   the discrete cards' tables. The driver leaves them as the BIOS set them.
5. **Tuning registers.** Linux writes `wrestler_golden_registers`. No
   Evergreen row of ours writes its chip's list, and this one does not either.

2 and 3 have host tests (`test_eg_dma.c`), which failed before the change.

## What is assumed

- That the BIOS leaves `MC_FUS_VM_FB_OFFSET` holding the start's low bits in
  Linux's layout. Linux moves the memory to its own address and writes
  those bits; it never reads what the BIOS left in them. If this is wrong, the engine
  works at the wrong address in video memory. The start-up fence would
  normally not arrive, the driver would then leave the engine alone, and
  `V9XEGDMA.TXT` would show it.
- That `CONFIG_MEMSIZE` reads 384 MiB. Below 256 MiB, for example with
  another BIOS setting, the mini-VDD refuses the engine and the desktop is
  drawn by the processor.
- That BAR0 is 256 MiB. The survey gives its address, not its size.
- That the first display controller drives the panel, as page flips need.

A refused start now writes `V9XEGDMA.TXT` once, on every Evergreen card, when
debug output is on. It has the three memory registers above and the address
the display is scanning, which `HeapGpu` should equal.

## Not done

- **1366x768.** The BIOS offers up to 1024x768, stretched or centred. Setting
  the panel's own size needs work of the kind done for the Mobility HD 4200.
- **HDMI audio.** Palm's display block is DCE 4.1; `eg_audio16.c` lists only
  chips it has been checked for.
- **The other chips Linux calls PALM**, `9802` to `980A`: not claimed. No
  survey of one has been seen.

## Owed

A run on the chip: the desktop, `V9XHW.INI`'s `EvergreenEngine`, the
DirectDraw and Direct3D probes, and a game. A register read would settle the
first two assumptions.
