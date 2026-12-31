# The video BIOS's shadow can be written on an AMD processor: 1920x1080 from an HD 5450 on an FX-6300

Date: 2026-12-31. Machine: W9QI0DAD, AMD FX-6300 (family 15h), HD 5450 Cedar
`1002:68F9`, boots 232 and 233, branch `ati-amd-shadow`. Evidence:
[`../probe/amd-shadow-write-2026-12-31/`](../probe/amd-shadow-write-2026-12-31/).

## Why

The 4K-monitor sizes of
[route M on ATI](../plans/display-native-modes-route-m-ati.md) are written into
the video BIOS's copy at C0000h. The mini-VDD could open that memory through an
Intel host bridge only, so M-P2BQPT, the HD 7570 the fix was made for, answered
`no-bridge`: it is an Athlon II X2 245 (family 10h) on an NVIDIA nForce board
([record](2026-12-30-route-m-hd7570-phase0.md)).

## How

On AMD the processor holds the lock, not the chipset, so the board's maker does
not matter. Fixed-range MTRRs 268h (C0000h-C7FFFh) and 269h (C8000h-CFFFFh) have
a byte for each 4 KiB page. Its bit 4, RdMem, sends reads to memory, and bit 3,
WrMem, writes. They can be seen and changed only while `SYSCFG` (C0010010h) bit
19, MtrrFixDramModEn, is set. Sources: coreboot's `src/include/cpu/amd/mtrr.h`
and Linux's `K8_MTRR_RDMEM_WRMEM_MASK` and `k8_check_syscfg_dram_mod_en`. AMD's
own manual was not read.

- The plan (`v9x_atom_vesa_lock`, host-tested) takes AMD families 0Fh to 16h.
  Zen has the same bits but is not claimed, as none was run.
- The SYSTEM.INI record keeps its shape: `68` or `69` stands where the PAM
  register was, and `18`, the two bits, where its half was.
- The mini-VDD (`V9xMini_Vbios_Amd_Write`) turns the caches off, sets the one
  page's WrMem, writes, reads back from memory, and restores both MSRs and CR0.
  It refuses a page whose reads do not already come from memory.
- `check-tree.ps1` holds where the mini-VDD may write an MSR. This is the third
  such place, added there by name.

## Measured

This PC's monitor is a 1080p capture device, for which the driver plans nothing.
So the two records were put into `SYSTEM.INI` by hand, at this BIOS's own
offsets, for one start:

| Record | Where | From | To |
|---|---|---|---|
| `VbiosTimingLimit` | `253E`, MSR 268h | 1600 | 1921 |
| `VbiosTimingDtd` | `AAAE`, MSR 269h | 1920x1440 | 1920x1080, 148.5 MHz |

| Check | Before (boot 231) | Boot 232 |
|---|---|---|
| BIOS image read from memory | stock | 14 bytes differ, all inside the two records and as written |
| VBE modes 1E3h, 1E5h, 1E6h | 1920x1440 | 1920x1080 |
| `Display=` | `1920x1080 ... unpublished` | `1920x1080 ... listed` |
| `VbiosTimingLimit=` | `no-bridge` | `not-needed`, so the 16-bit side took the processor |

`V9XMSW /set:1920x1080x16` passed, and the capture device received a whole, sharp
desktop at 1920x1080 (`obs-1080.png`).

The driver removed both records at that start, as it should for this monitor.
At boot 233, with no records, the image read from memory was the stock one byte for
byte and the modes were 1920x1440 again: nothing outlasts a restart.

## Not shown

- The plan itself on a 4K monitor, on any PC. The writes are the ones it would
  ask for; that it asks for them is host-tested only.
- Family 10h, which is M-P2BQPT's.
- 1080p is a few pixels off to the right on the capture device, with a black
  strip at the left edge. The strip is there at 1024x768 too, before this change,
  so it is not from the new timing. Not looked into.
