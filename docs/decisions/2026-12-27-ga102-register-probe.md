# GA102 register probe on M-Y594FB: the runlist and copy-engine registers answer the CPU

Date: 2026-12-27
Machine: M-Y594FB (remote help), the GeForce RTX 3080 `10DE:2216` rev A1 of
[the first look](2026-12-27-rtx3080-gt630-tier0-vbe.md), under the signed
1.12.0 `vbe` package at 1024x768x32, boot 3.

Tool: `V9XNVG.EXE`, no switches, with `NVGMM.VXD`, build `93e82ded`. It
reads a fixed list of registers twice through BAR0 and writes nothing to
the card. Exit 0 in 136 ms, `Result=COMPLETE`; the agent answered
afterwards. The PC was not restarted.

Evidence:
[`docs/probe/m-y594fb-ga102-2026-12-27/V9XNVG.INI`](../probe/m-y594fb-ga102-2026-12-27/V9XNVG.INI).

Offsets and field meanings are nouveau's (Linux master, read 2026-12-27).

## Measured

| What | Value | Reading |
|---|---|---|
| PMC_BOOT_0 | `B72000A1` | chipset **172h**, revision A1 |
| 118128, 118234 | `8B8F`, `3FF` | the card's boot firmware has finished |
| 1183A4 | `2800` | **10,240 MiB** |
| 1FA80C | `38` | protected memory is **locked** (bit 4) |
| B80F40, B80F48 | `0`, `40000000` | neither BAR1 nor BAR3 uses a page table |
| 6254E8 | `803` | the display is still the BIOS's (bit 1) |
| 610060 | `F0F` | four heads, four outputs |
| 020460 | `40004148` | 65 degrees in the field, but the valid bit (29) is clear |
| Device table | 39 entries | 8 runlists, 5 copy engines |

Each runlist gave real values: its channel table and PBDMA addresses, a
distinct interrupt vector, no runlist submitted, nothing pending. Copy
engines 0 and 1 share the graphics runlist (C00000h); 2, 3 and 4 have one
each (C00400h, C00800h, C00C00h). All five gave interrupt vectors.

## Refused registers

210 offsets read back as `BADF5040`, **all in the display's channel state**
(680204h-690ADCh), most of them in the unused tail of a block the tool read
whole. No runlist, copy-engine, memory, BAR or display ownership register
was refused.

## The monitor is driven at 1920x1080

Head 0's armed state: pixel clock 148,500,000 Hz, total 2200 x 1125,
output 1920 x 1080, source 1024 x 768. That is 60.00 Hz with the BIOS
scaling our desktop up.

## What this settles and what it does not

- Phase 1's gate passes: the runlist and copy-engine registers read as real
  values, so the plan does not end here.
- **Reading is not writing.** Nothing shows yet that these registers accept
  a write from the CPU, or that a copy engine runs without firmware. That
  is Phase 3's first question.
- Window 0's state (690200h, 690A00h) reads as noise, so nothing about the
  window channel is taken from it.
- BAR1 beyond the VBE's 16 MiB was not read (`/bar1` not run here).
- The temperature is not usable until the valid bit is understood.
