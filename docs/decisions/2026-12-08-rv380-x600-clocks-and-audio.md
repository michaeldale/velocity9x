# Radeon X600 (RV380): engine 398 MHz, memory 250 MHz, and no audio function

Date: 2026-12-08

Machine: M-NZHWBR, Radeon X600 (`1002:5B62`), boot 90. Michael asked
whether HDMI audio is possible on this card and what its clocks are.

Evidence: [`../probe/rv380-x600-clocks-2026-12-08/V9XR2MM.INI`](../probe/rv380-x600-clocks-2026-12-08/V9XR2MM.INI).
The ROM dump (`V9XROM.BIN`) stays outside the repository: it is ATI's
firmware.

## The probe

`V9XR2MM.EXE /rom /pll` (`tools/diag/rv280_mmio_probe*`), two new
switches:

- `/pll` reads PLL registers through `CLOCK_CNTL_INDEX` /
  `CLOCK_CNTL_DATA` as xf86-video-ati 6.14.6's `RADEONINPLL` does: the
  index byte with `PLL_WR_EN` clear, then the data port; the index byte
  found is written back. Nothing is written to the data port. The RV380
  has none of the chips' PLL errata xf86 works around.
- `/rom` copies the video BIOS shadow at C0000h (64 KiB) and reads its
  legacy PLL block as `RADEONGetClockInfoFromBIOS` does
  (`radeon_bios.c:983-1021`).

Every report now also lists the card's PCI functions 1-7.

## Clocks

| | PLL now | BIOS default |
|---|---|---|
| Reference | 27.00 MHz (BIOS) | |
| `M_SPLL_REF_FB_DIV` (0Ah) | `033B2504`: ref div 4, memory fb div 37, engine fb div 59 | |
| Engine (`SCLK_CNTL` 0Dh `00007FFA`, post div 2) | 2 x 59 x 27 / 4 / 2 = **398.25 MHz** | 400.00 MHz |
| Memory (`MCLK_CNTL` 12h `001F1212`, post div 2) | 2 x 37 x 27 / 4 / 2 = **249.75 MHz** | 250.00 MHz |

The formula is `calc_eng_mem_clock`'s inverted (`radeon_pm.c:43-76`).
The memory figure is the memory clock; if the memory is DDR, its data
rate is twice it. The memory type was not read. The PLLs run at the
BIOS's defaults to within the divider step.

The BIOS is this card's (PCI data structure 1002:5B62, 52 KiB, legacy
COMBIOS, PLL block revision 10). Its strings read "X300XT BIOS P/N
113-A33437-102", dated 2005/06/22, build `V380PCIEDGD1UN`: an X300
part-number string on a 5B62 board, recorded as found.

## HDMI audio: not on this card

- The X600 has no audio function. Function 1 is 1002:5B72, class 0380,
  the second display head; functions 2-7 are absent.
- On ATI's discrete cards, HDMI audio came with the Radeon HD 2000
  (R6xx) generation, whose GPUs carry their own audio controller as a
  PCI function; the ati family drives display audio on later chips
  (Evergreen `eg_audio.c`, Cezanne `dcn21_audio.c`). An X600 board with
  a DVI connector carries no audio over it. This rests on the PCI
  functions read above and on ATI's product history, not on an X600
  document; the sources used here name no audio block for the R300
  class.

## Not checked

- Whether the clocks can be raised: not tried, and no clock control is
  planned for this chip.
- Memory type and bus width.
