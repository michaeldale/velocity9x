# The RTX 3080 runs an NVIDIA-signed file under Windows 98

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216`, boots 13
and 14, desktop 1920x1080x32. [Plan](../plans/nvidia-ga102-rtx3080.md), "What 3D
would need".

**The first link of the chain works.** The card checked the signature of
`nvdec/scrubber.bin`, ran it, and the file unlocked the memory range the
BIOS leaves protected. No graphics engine has been started: this file is
only the first that nouveau runs.

## The test

`V9XGAFW.EXE` with `GAFW.VXD` (`tools/diag/ga102_firmware_probe*`). The VxD
puts the file in 64 KiB of contiguous system memory. The video decoder's
small processor (NVDEC0, 848000h) is reset by bit 15 of PMC 600h, reads the
file by its own transfers, and is started with the signature's place, the
engine and the file number in its signature registers. The steps are
nouveau's; the VxD refuses every other register.

Boot 13, exit 0; boot 14 gave the same values:

| | Before | After |
|---|---|---|
| Protection, 1FA80Ch | 38h | 28h: bit 4, "locked", cleared |
| Protected range, 1FA82Ch / 1FA830h | 00100000h / 026FFFF0h | 1FFFFFF0h / 0: empty |
| Processor's mailbox (CAFEBEEFh written) | | 0, the file's word for success |
| Processor's security state, 848240h | 3000h | 3002h, as the GSP's reads |

- The start is what changed it: after the reset and the load, before the
  start, the protection still read 38h.
- The card's fuse for this file reads 3, version 2, the file's own version,
  so the first of its three signatures was used.
- 24 transfers of code and 3 of data; the processor halted after 1,139
  and 1,133 polls.
- The desktop stayed up at 1920x1080x32. The owner watched the second run
  and noticed nothing unusual; the mouse was normal.

The protection comes back with a restart: boot 14 began at 38h with the
range as before. Nothing is written to the card's flash.

## What the read-only pass says about the next step

- SEC2 (840000h), which runs the next file (`acr/ucode_ahesasc`), answers
  BADF5620h for its control register: its RISC-V core is selected (841668h =
  110h). nouveau's `ga102_flcn_select` switches it first.
- The GSP (110000h) is halted and has run a signed file already, the BIOS's
  (110240h = 3002h). The second file (`acr/ucode_asb`) runs there.
- The graphics engine's own processors (409100h, 41A100h) are halted.
- No protected region of the kind those files make exists yet (1FA81Ch
  above 1FA820h, and 1FA824h above 1FA828h).

## The files

From linux-firmware, `nvidia/ga102/`, read under `LICENSES/LICENCE.nvidia`.
2.1.1 lets whoever obtains the files use them, inside their own
"Enterprise"; 2.1.2 allows passing them on only for open-source operating
systems. So they are not in this repository, a package or a build output,
and the driver must not ship them. The owner asked for them on their own
PC, for their own card; one file and the licence were put there. Whether a
driver may be built around files an owner fetches is Michael's decision,
not settled here.

The program changes nothing in the file but the place for the signature, as
nouveau does. None of it was disassembled.

Evidence: [ga102-firmware-2026-12-27](../probe/ga102-firmware-2026-12-27/).
The program's file check took the real file and refused three broken ones
on the build machine; the VxD loaded and refused in a Windows 98 guest
without the card.

## Not known

- Whether SEC2 and the GSP accept their files
  ([they do](2026-12-27-ga102-secure-loader-runs.md)), whether the graphics
  engine's processors then start, and anything about 3D itself.
- What the unlocked range held. Nothing was read there.
- Any other card.
