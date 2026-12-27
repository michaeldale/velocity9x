# NVIDIA GeForce RTX 3080 (GA102, 10DE:2216): 2D without firmware, and why 3D stops

Date: 2026-12-27

Status: **Phases 1 to 3 done, and Phase 4's flips: in hardware in the
desktop's own mode, by copying in the others. Native modes not started.** DirectDraw's fills and
copies run on the copy engine under the `nvidia` package. Before that the
card ran the generic `vbe` package at up to 1920x1080x32, unaccelerated
([record](../decisions/2026-12-27-rtx3080-gt630-tier0-vbe.md)). Register
facts below are read from nouveau and NVIDIA's class headers, not from
the running chip.

## Recommendation

Do the 2D part, after the GT 630's channel work, and do not start 3D.

- **2D looks possible with no NVIDIA files**: the copy engine can fill
  and copy, and nouveau's code for it loads no firmware. To be proven on
  the card.
- **3D needs firmware that NVIDIA signs, and its licence does not let us
  ship it for Windows 98.** The chip checks the signature, so writing our
  own is not an option. That is a decision about distribution before it
  is a programming task.

## The card

M-Y594FB, remote help (GitHub 89), Xeon W3680 on X58, 2 GB, DirectX 9.0c.

- `10DE:2216` rev A1, subsystem `3842:4885`, bus 3. BIOS 94.02.71.40.B4,
  62,464 bytes.
- BAR0 `F7000000`, BAR1 `D0000000` 64-bit prefetchable, BAR3 `EE000000`,
  I/O `BF00`.
- VBE 3.0, 16 MiB, linear framebuffer `D0000000` = BAR1 itself (the
  GT 630 and the Tesla cards use BAR3 + 16 MiB).
- Ten modes, **8 and 32 bpp only**: 640x480 to 1280x1024 at both, and
  1360x768 and 1920x1080 at 32. No 16 bpp mode at all. No EDID.
- The owner changes slots and cards, and offers to restore the partition.

## What 3D would need

nouveau's GA102 graphics code, without NVIDIA's large GSP firmware, loads
these files, sizes from linux-firmware:

| Files | Bytes | For |
|---|---:|---|
| `gr/NET_img`, `fecs_bl`, `fecs_sig`, `gpccs_bl`, `gpccs_sig` | 151,160 | the graphics falcons and context tables |
| `acr/ucode_ahesasc`, `ucode_asb`, `ucode_unload` | 103,680 | the loader that checks signatures |
| `sec2/image`, `desc` (two small signature files not sized) | 100,244 | the security processor that runs it |
| `nvdec/scrubber` | 8,704 | unlocking protected memory, if locked |

About 364 KB, so size is not the obstacle. Two things are:

1. **Licence.** `LICENCE.nvidia` 2.1.2 allows redistribution "solely for
   use on operating systems distributed under the terms of an OSI-approved
   open source license". Windows 98 is not one. 2.1.1 covers a customer's
   own use. Whether an owner fetching the files themselves is acceptable
   is not something this plan can settle.
   The chain's first file, `nvdec/scrubber`, ran on the card on
   2026-12-27 ([record](../decisions/2026-12-27-ga102-runs-signed-firmware.md)).
2. **Work.** After the files load, everything above them is new: a secure
   boot sequence, Ampere's 3D class (C797h) and its shader encoding. The
   Mesa copy here stops at Turing for this driver; current Mesa has both
   ([3D plan](nvidia-ga102-3d.md)).

Without the files nouveau creates no graphics engine (`gm200_gr_nofw`),
and the 2D class 902Dh belongs to that engine, so it goes too. Glide,
OpenGL and Direct3D would stay on the software renderer.

## What needs no firmware, by the source

- **Copy engine**, class C7B5h: pitch copies with separate source and
  destination pitch, and a constant-fill path (`SET_REMAP_CONST_A`,
  `LAUNCH_DMA_REMAP_ENABLE`). It has no raster operations and no colour
  keys, and no overlap handling that the headers mention, so overlapping
  copies go in bands or through scratch memory.
- **Channel**: the same instance-block idea as Fermi's, but submitted per
  runlist through a doorbell, with the runlist's registers found from the
  chip's device table.
- **Page tables**: the five-level Pascal layout; BAR1's table at B80F40h,
  flushed through B830A0h/B830B0h.
- **Memory size**: 1183A4h, in MiB.
- **Display**: nouveau drives it through a core channel and window
  channels, with no firmware in its table.

nouveau reading this way is not proof that the BIOS leaves those
registers open to us. Phase 1 has to show it.

## Phases

### Phase 1: read the chip, change nothing

A read-only probe: PMC_BOOT_0 (chipset 172h), boot-complete bits (118128h,
118234h), memory size, whether protected memory is locked (1FA80Ch bit 4),
BAR1 table state, the device table (runlists and copy engines), display
ownership. Registers that refuse the CPU read back as `BADFxxxx`; record
which do.

Gate: runlist and copy-engine registers read as real values. **If they
are refused, the plan ends here** and the card stays on `vbe`, with
Phase 2 still worth doing.

**Run 2026-12-27, gate passed for reads**
([record](../decisions/2026-12-27-ga102-register-probe.md)): 8 runlists
and 5 copy engines give real values, 10,240 MiB, protected memory locked.
Whether they accept writes is Phase 3's first question.

The tool is `V9XNVG.EXE`, shared with the
GT 630 and described in [its plan](nvidia-gf108-gt630.md). The runlist
registers are found from the chip's own device table, by the VxD, which
refuses any other address in that range.

### Phase 2: 16 bpp full-screen modes

Many Windows 98 games ask for 640x480x16, and this BIOS has none, so they
fail before any 3D question. It needs no engine:

- offer 16 bpp modes on a card with no 16 bpp VBE mode, keep the 565
  surface in system memory, and convert to the 32 bpp screen on flip or
  after a change;
- put it in shared code, since any later card's BIOS may drop 16 bpp too,
  and gate it on the mode scan, not on this device ID.

The cost is one read, convert and write per frame, 1.2 MB at 640x480.
Measure it; do not assume it is cheap at 1024x768.

This is the phase that helps the owner most, and it suits software 3D.

Gate: a 16 bpp full-screen DirectDraw program runs and its colours are
checked by someone at the screen.

**Run 2026-12-27**
([record](../decisions/2026-12-27-vbe-converted-16bpp-modes.md)): in the
`vbe` package; the test pictures are right on the card at four sizes, a
flip taking 0.83 ms at 640x480 and 2.12 ms at 1024x768. Road Rash, the
one game run (`nvidia` package): its 16 bpp screens look right to the
owner; its race flickered and was very slow, in another mode, until
flips were copied (Phase 4)
([record](../decisions/2026-12-27-ga102-driver-copy-engine.md)).

### Phase 3: copy engine

After the GT 630's Phase 3, whose channel code is the nearest relative.
Page directory, channel, runlist, doorbell, then fill and copy.

Gate: byte-exact fills and copies at 8 and 32 bpp, overlap included,
10,000 submissions, clean restart.

**Engine proven 2026-12-27**
([record](../decisions/2026-12-27-ga102-copy-engine.md)), ahead of the
GT 630's: byte-exact, 10,000 submissions at 8 us each, six runs, one of
them after a Windows restart. A 512x512 copy inside video memory takes
0.08 ms, against 352 ms by the CPU.

**Driver's part written 2026-12-27**
([record](../decisions/2026-12-27-ga102-driver-copy-engine.md)): the
`nvidia` row, DirectDraw fills and copies at 8 and 32 bpp, CPU drawing
if any start-up step fails. GDI stays on the CPU, in the screen shadow.
On the card the same day: 458 operations byte-exact, one channel start
through seven mode sets, right again after a restart. **Phase 3 passes.**
Owed: a Have Disk install of the package.

### Phase 4: flips and native modes

The BIOS holds the CR0C/0D/35/34 start-address writer the other NVIDIA
cards use (C000:86AB), but a search of the image finds **no direct call to
it**, so what 4F07 does here is unknown. Try the CRTC write on the card
with the owner watching. If the picture does not move, flips need a window
channel, which is also what other display sizes and a true 16 bpp scanout
would need: a project of its own, to be planned then.

**Done without display registers 2026-12-27**
([record](../decisions/2026-12-27-copied-modes-for-cards-without-flips.md)):
outside the desktop's own mode the surfaces are in system memory and the
driver copies the frame to the screen at the flip, on `vbe` too. The
engine then has nothing to do in such games.

**Hardware flips work, 2026-12-27**
([record](../decisions/2026-12-27-ga102-hardware-flips.md)): 4F07 is not
implemented in this BIOS, but the CRTC write moves the picture. The driver
uses it in the desktop's own mode, 60 flips a second. The copied modes keep
their copies, because the CPU reads video memory too slowly; they are not
paced to the refresh. Other display sizes and a true 16 bpp scanout still
need a window channel.

**Stop here for the driver.** 3D is reopened only by a decision on the
firmware. Michael asked for the start-up to be tested (2026-12-27); that
goes on in a probe, not the driver:

1. `nvdec/scrubber`: unlock the memory. **Ran, 2026-12-27.**
2. `acr/ucode_ahesasc` on SEC2, then `acr/ucode_asb` on the GSP: a
   protected region holding the files below, checked by the card. **Ran,
   2026-12-27** ([record](../decisions/2026-12-27-ga102-secure-loader-runs.md)).
3. `sec2/image`, which then starts the graphics processors with
   `gr/fecs_*`, `gr/gpccs_*` and `gr/NET_img`. Done looks like both
   reporting ready; it draws nothing. **Ran, 2026-12-27**
   ([record](../decisions/2026-12-27-ga102-graphics-processors-run.md), with what
   is left before a triangle).

The steps from there and the choices for the files are in
[nvidia-ga102-3d.md](nvidia-ga102-3d.md).

## Package

A `nvidia` row for GA102 must fall back to the plain VBE path when a
probe or start-up step fails, because this owner swaps cards. Until Phase
3 passes, `vbe` stays the package to give them: it matches by class and
survives a card change.

## Risks

- An owner's PC over a relay: a hang needs someone there.
- 1920x1080x32 uses 8.3 MB of the 16 MiB window, so two pages do not fit
  until BAR1 is mapped further.
- Fan and power on this card are managed by firmware we do not talk to.
  Phase 1 should read the temperature before anything runs for long.

## Decisions for Michael

1. Phase 2 on its own, now? **Yes** (2026-12-27).
2. Firmware: open. The options are set out in
   [nvidia-ga102-3d.md](nvidia-ga102-3d.md).

## Not planned

GSP-RM (NVIDIA's full driver firmware), ray tracing, video decoding,
other Ampere or Turing cards until this one passes Phase 3.

## Sources

- nouveau (Linux master, read 2026-12-27): `engine/gr/ga102.c`,
  `engine/ce/ga100.c`, `ga102.c`, `engine/fifo/ga100.c`, `ga102.c`,
  `engine/disp/ga102.c`, `subdev/acr/ga102.c`, `subdev/gsp/ga102.c`,
  `subdev/fb/ga102.c`, `subdev/bar/tu102.c`, `subdev/mmu/vmmtu102.c`,
  `vmmgp100.c`, `subdev/devinit/tu102.c`, `ga100.c`.
- NVIDIA open-gpu-doc `classes/dma-copy/clc7b5.h`.
- linux-firmware `nvidia/ga102/` (listed and sized, not downloaded) and
  `LICENSES/LICENCE.nvidia`.
- The BIOS image in
  [the survey](../probe/rtx3080-gt630-vbe-2026-12-27/rtx3080/V9XSURV.INI),
  disassembled with capstone.
- [GT 630 plan](nvidia-gf108-gt630.md).
