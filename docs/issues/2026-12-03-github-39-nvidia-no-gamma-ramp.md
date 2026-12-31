# GitHub 39: UT99's brightness does nothing on a 9500 GT; the nvidia family has no gamma ramp

Date: 2026-12-03. Status: **open. A ramp in the VGA DAC does not reach the
monitor (2026-12-31); the hook that wrote one, in 1.14.0, is taken out again.**
[GitHub issue 39](https://github.com/michaeldale/velocity9x/issues/39),
JuandresPUCE: GeForce 9500 GT (G96), Windows 98 SE, Velocity9x 1.2.0,
DirectX 9.0b. The same hardware under Windows 2000 with NVIDIA 258.96
changes brightness.

## Seen

Unreal Tournament (v432), Direct3D renderer, 1024x768x32: the Brightness
slider in Preferences > Video changes nothing on screen.

The report also says the clocks and memory "are not displayed
correctly". Michael places them on the Velocity9x settings page: the
core clock, memory clock and video memory it reads from `V9XHW.INI`
(`settings_status.c`). Which value is wrong, and by how much, the
report does not say. On the G96 the clocks come from the decode and
reclock measured on one board, Avon1's 9500 GT (VBIOS 62.94.2C.00.91,
GDDR3; [2026-11-28-g96-clocks-measured.md](../decisions/2026-11-28-g96-clocks-measured.md)).
The reclock builds only from that board's POST coefficients (400/800)
and VID 0, then sets 550/1400. A 9500 GT on other memory (DDR2) or
another VBIOS may decode differently, or have a different level 3.
Asked for the page, `V9XHW.INI`, and the clocks and memory GPU-Z gives
under Windows 2000.

## Why

UT99's Direct3D renderer sets brightness through DirectDraw's gamma
control, which DirectDraw offers only when the display driver claims
`C1_GAMMA_RAMP` and answers ordinal 32
([2026-10-14-gamma-ramp-ordinal-32.md](../decisions/2026-10-14-gamma-ramp-ordinal-32.md)).
`ddi.c` claims it only for a family with `load_gamma` and `gamma_device`
hooks whose device says its table is the one scanned out. Only the ati
family has them, and only for its Mach64-DAC and AVIVO rows. The nvidia
family has neither, so on every NVIDIA row `SetDeviceGammaRamp` fails and
`DDCAPS2_PRIMARYGAMMA` is clear: the slider has nothing to call. The same
gap as the vbe family's
([2026-11-06-no-gamma-ramp-at-8bpp-or-on-vbe.md](2026-11-06-no-gamma-ramp-at-8bpp-or-on-vbe.md)).

## What a hook needs, not yet known

In the modes the VBE sets, the Tesla head scans out through the VGA
emulation, not an EVO channel (`include/velocity9x/nv50_crtc.h`,
measured on the GT218). Whether the VGA DAC table (3C8h/3C9h, or the
same table through BAR0) is applied to 16 and 32 bpp pixels there, as
the RAMDAC palette is on the pre-NV50 chips when it is not bypassed, is
not measured. The first step is a probe on a Tesla card: under a 32-bpp
desktop, write a dimmed ramp to the DAC and look at the picture, then put
the identity back. If the DAC is bypassed, the next candidates are the
VBIOS's own gamma (VBE 4F09h with a direct-colour flag) and the head's
LUT through EVO, which is much more work.

Machines: Avon1's G96, M-KCC008 (offline 2026-12-03); W9QI0DAD's GT210
is out (HD 5450 since 2026-11-26).

## Done when

A Tesla row claims `C1_GAMMA_RAMP`, `SetDeviceGammaRamp` changes the
picture on a measured card, and UT99's slider works on the reporter's
9500 GT.

## 2026-12-05: the clocks and memory on the settings page

The reporter sent `V9XHW.INI`, GPU-Z and a HWiNFO report from Windows
2000. The settings page screenshot in the original report shows Core
clock and Memory clock "Unavailable" and Video memory "14 MB". The
guess above, that a DDR2 board decodes differently, was wrong. The page
never showed G96 clocks on any board: the 16-bit driver writes
`ClockStatus=unavailable` for every nvidia row, and the HAL keeps the
clocks in `V9XN5CLK.INI`, which the page did not read. The 14 MB is
`VbeVramBytes=14680064`, the VBE's window, used because the family wrote
no `VideoMemoryBytes`. The card has 512 MB of DDR2.

Fixed in source (branch g96-clocks-vram-page), not run on a card:

- The nvidia family writes `VideoMemoryBytes` for the Tesla rows from
  PFB 10020Ch, through the BAR0 window the engine hook maps. Decode
  host-tested against the GT218's and G96's measured words.
- On a 10DE:0640 the settings page takes core and memory from
  `V9XN5CLK.INI` (`CoreKHz`, the new `MemoryKHz`).

The same evidence showed the card at its POST clocks under 1.2.0 and the
reclock aiming at another board's level 3:
[2026-12-05-g96-reclock-another-boards-level3.md](2026-12-05-g96-reclock-another-boards-level3.md).

## 2026-12-30: the DAC read on the reporter's card, and a hook written

M-AM8SGR, the reporter's PC on 1.13.1, 1280x1024x32. A test program read the
VGA DAC's 256 entries through 3C7h and 3C9h: a ramp from 0 to 255, equal in red,
green and blue, eight bits wide, the same on two reads. Halved and written back,
it read as written, and after five seconds the first table went back in whole
([before](../probe/github-39-9500gt-gamma-2026-12-30/dac-before.txt),
[the dimmed run](../probe/github-39-9500gt-gamma-2026-12-30/dac-dim.txt)).

That the ramp is there says the BIOS loads it for these modes. On the HP t630,
whose desktop looked right, the same program found an old 256-colour palette in
it, so there the pixels do not go through this table. **Whether the monitor went dark is for the owner to
say; they were asked and have not answered yet.** A screenshot cannot show it.

Written on branch g96-gamma: `nvidia_gamma16.c` loads a ramp through the DAC's
ports, and the 9500 GT's row alone claims `C1_GAMMA_RAMP`. The width, six or
eight bits, is read back from the last entry each time. Host-tested against a DAC
of either width. Not run on a card. If the screen did not go dark, this hook is
wrong and goes.

## 2026-12-30, later: SetDeviceGammaRamp reaches the DAC

`d9eb2c715` on the same PC. `V9XGAMMA /keep`: `DDCAPS2_PRIMARYGAMMA` is set, the
ramp reads as the identity, `SetDeviceGammaRamp` answers 1, and reads back 1.5 times
brighter. A read of the DAC while it held shows that ramp, entry 60 at 90, 120 at
180, 180 at 255; `/identity` put the straight one back. GDI's
`CM_GAMMA_RAMP` still reads 0, though the call works.

Open: that the monitor follows, and Unreal Tournament's slider. Both are the
reporter's to see; asked, no answer yet.

## 2026-12-31: the game calls, the DAC takes it, the monitor does not follow

M-AM8SGR on `845c6ab74`, its owner at the monitor.

- **Unreal Tournament calls the driver.** `V9XESC.INI` counts sixteen ramps set and sixteen
  written ([file](../probe/github-39-9500gt-gamma-2026-12-31/V9XESC.INI); the count stops there).
  The last one logged has 8Ah at 64 and BCh at 128, a gamma of 2.25. None of our own test
  programs sets such a curve.
- **The DAC takes them.** `ddhalf.c` sets one through DirectDraw and reads it back there
  ([report](../probe/github-39-9500gt-gamma-2026-12-31/ddhalf.txt)).
- **The monitor does not follow.** That program shows 606060 on the left half and C0C0C0 on the
  right, then a ramp that takes all above 60h down to 60h. On the HD 5450 both halves become one
  grey, 100 102 101 on its video output. Here the owner saw "two halves" throughout.

An earlier run was no use: the test began with a short dark grey of its own, and the
owner's "one time, grey to dark fastest" may be that.

So in high colour the pixels go round the DAC, and a straight ramp in it proves
nothing. The hook is out, with its claim of `C1_GAMMA_RAMP`. The claim did harm, by reading:
Quake III doubles its picture in the ramp when it is told there is one, as seen on
the [HD 5450 and HD 4600](2026-12-31-no-gamma-ramp-on-most-cards.md), so on 1.14.0 it would be
too dark full screen on this card. Not seen on the card.

**Next:** the head's own colour table. Linux gives an NV50 head one in video memory through the
core channel (`head507d_olut_set`), which this driver does not run, as
[the pointer's plan](../plans/pointer-over-flipped-games.md) says. Whether the VGA emulation can put a
high-colour picture through its table was not looked at.
