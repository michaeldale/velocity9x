# Radeon: choose how a smaller mode fills the screen

Date: 2026-12-24. Status: **proposed; no size option is built.** The two border
registers and the arithmetic are in use since 2026-12-31 for one case, a BIOS patched
for a 4K monitor, and read and written on an HD 7570: the scale ratio follows them
([record](../decisions/2026-12-31-route-m-hd7570-4k-run.md)).

GitHub issue 82 asks for this on Radeon cards whose BIOS always sends the
monitor 1920x1080: a 1:1 picture, a full-height picture with the right
shape, and a full-height picture with a chosen shape. On some cards the BIOS
also leaves a black border round every mode.

The reporter attached a DOS tool, `hd5kuf` 1.5.2, with its C source. We read
the source and did not run the program. It carries no licence, so no code is
taken from it; the register facts below are checked against AMD's headers
and Linux.

## How the hardware does it

The display controller scales the picture (the viewport) into the active
area less a border. The border is two registers:

| Register | Offset, first controller | Fields |
|---|---|---|
| `EXT_OVERSCAN_LEFT_RIGHT` | 6D78h | left 27:16, right 11:0 |
| `EXT_OVERSCAN_TOP_BOTTOM` | 6D7Ch | top 27:16, bottom 11:0 |

| Evidence | Covers |
|---|---|
| The tool writes only these two, on ids 68F9, 68B8, 9901 and 6778; the reporter says it works | HD 5450, HD 5770, HD 7660D, HD 7470 |
| `dce_6_0_d.h`, `dce_8_0_d.h`, `dce_11_0_d.h`: the same names at 1B5Eh and 1B5Fh (dwords) | GCN: Oland to Carrizo |
| `dce_6_0_sh_mask.h`: the 12-bit fields | Oland and its kin |
| Linux `atombios_overscan_setup` (`atombios_crtc.c`): the same border arithmetic, through the AtomBIOS table `SetCRTC_OverScan` | the method |

The tool leaves the scale ratio alone, so the chip must work it out from the
viewport and the border. That rests on the reporter's four cards and is not
measured here on any.

The BIOS border the tool restores as "original" is 00400040h and 00240024h:
64 pixels at each side, 36 at top and bottom of 1920x1080.

## When there is nothing to scale

Not every BIOS keeps the monitor at one timing. A Carrizo read at 1024x768
on 2026-12-13 had `CRTC_H_TOTAL` 053Fh and `CRTC_V_BLANK_START_END`
00230323h: 1344 pixels in all and 768 active lines, which is a 1024x768
timing. The monitor does the scaling there, and only the monitor's own menu
can change it
([capture](../probe/carrizo-memory-pstate-2026-12-13/V9XCZMM-1-now.INI)).

So the back end compares the active area with the viewport at each mode:

- Active area larger: every size option applies.
- Equal, with a border set: only "Fill" applies, and it removes the border.
- Equal, no border: nothing to offer. The page says the monitor is scaling.

Active size is blank start less blank end, from
`CRTC_H_BLANK_START_END` (6E04h) and `CRTC_V_BLANK_START_END` (6E34h). The
tool assumes 1920x1080; reading it makes any monitor work.

## Which cards

| Group | Rows | Registers | Order |
|---|---|---|---|
| A. DCE 4, 5 | Cedar, Redwood, Juniper, Caicos, Turks, Trinity | BAR2 | first |
| B. DCE 6, 8, 11 | Oland and the other GCN 1 rows, Mullins, Carrizo | BAR2 on GCN 1, BAR5 on the others | with A, same offsets |
| C. AVIVO | X1300, HD 2400 to HD 4670, HD 4200 | `D1MODE_EXT_OVERSCAN` 6588h and 658Ch (`radeon_reg.h`) | after, own probe |
| D. DCN 2.1 | Cezanne | a different scaler | not in this plan |

Radeon 9250, X600 and Rage cards have an older scaler and are not in this
plan either. The Mobility HD 4200's own panel already runs 1:1
(`rs880_panel16.c`); group C must leave that row's path alone.

## What the driver has

- The profile, the DCI command, release before a mode set and reapply after:
  `panel16.c`, `ddi.c`, `enable16.c`, all chip-neutral
  ([panel controls](panel-controls.md)).
- The "Velocity9x Panel" page with "Centered 1:1", "Preserve aspect",
  "Fill panel", "Force 4:3 (DOS sizes)" and two integer sizes.
- Register access from the 16-bit driver: `V9xMiniEgMap` or `V9xMiniViMap`,
  then `V9xEgAudioSelector` and `V9xEgAudioRmw`, as HDMI audio uses.

What is missing:

- The `ati` family does not define `V9X_HW16_PANEL_CONTROLS` and has no
  back end.
- The page appears only with `V9X_PANEL_CAP_LCD`, "an internal panel is
  live", and enables Size by the same bit. All eight capability bits are
  used.
- "Force 4:3" acts only on DOS sizes, and no option forces another shape.

## Design

### Arithmetic, in common code

`src/common/image_fit.c`, pure and host-tested: active size, source size and
option in; left, right, top and bottom out. An odd remainder goes to the
right and bottom. A picture larger than the active area, a zero size, or a
border past 12 bits is refused, and the border stays as the BIOS set it.

Expected results on 1920x1080, which the tool's constants confirm:

| Picture | Left and right | Top and bottom |
|---|---|---|
| Fill | 0 | 0 |
| 4:3 | 240 | 0 |
| 5:4 | 285 | 0 |
| 1024x768 at 1:1 | 448 | 156 |

Haswell keeps its own copy of this arithmetic. Moving it over is a separate
change and not needed here.

### Back end

`src/chipsets/ati/evergreen/dce_fit.c` decides from register values;
`dce_fit16.c` reads and writes them.

- **Only the two border registers are written.**
- **Which controllers:** those that are on (`CRTC_CONTROL` bit 0), have
  their graphics plane on, and scan the desktop's surface, so cloned
  monitors each get a border for their own timing. The second to fourth sit
  0C00h, 9800h and A400h past the first on Evergreen (`evergreen_reg.h`),
  DCE 6 and DCE 8, and 0800h, 1000h and 9800h past it on DCE 11
  (`mmSCL1_EXT_OVERSCAN_LEFT_RIGHT` and on, in the three headers).
- **What the tool checks and we do not:** it wants `CRTC_CONTROL` to equal
  10410311h. The Carrizo reads 80410311h, so an exact match would refuse a
  good card. We test the enable bit.
- **Refusals:** an interlaced timing, a viewport that does not start at 0,
  a viewport that is not the current mode's size, or an active size of 0.
- **Release** writes back the values saved before the first apply, only if
  the registers still hold ours.

### Page and profile

- The options are for any monitor here, so the tab must not depend on an
  internal panel. The reply's unused `reserved` byte becomes a mask of the
  sizes the back end offers. A back end that sets it gets the tab and the
  Size row; Haswell and GM45 leave it 0 and behave as now.
- Two sizes are added after index 6: "Force 4:3" and "Force 5:4", for every
  mode. Old profiles still parse, because the field count stays at nine.
  Intel back ends must refuse the new indices, with a host test: Haswell
  today treats an unknown size as Fill.
- The page's text says "Fill panel" and "Velocity9x Panel". On a Radeon it
  should say screen, not panel.
- A free width-to-height entry is left out. It would need a new profile
  field and an edit box, for shapes nobody has named yet. The issue asks for
  "custom", so ask the reporter which shape before building it.

### Default

With nothing saved the driver writes nothing, as on Intel, so the BIOS
border stays until the owner picks a size. Removing the border by default
would suit monitors, and would cut the edges off on a TV that overscans.

## Steps

1. **Read-only probe.** `V9XFIT.EXE`: for each controller, the enable bits,
   surface, viewport, timing, border and scaler registers (6D00h to 6D8Ch),
   at the current mode, to an INI. Run at three modes on each card we can
   reach. Answers: which cards scale at all, and what border the BIOS sets.
   *Gate:* the active size and viewport make sense on one group A and one
   group B card.
2. **Arithmetic and decisions**, with failing host tests first: the table
   above, 1280x800 and 1920x1200 monitors, every refusal, release.
3. **Page and profile**: the size mask, the two new sizes, the Intel
   refusals. *Gate:* host tests, and the page unchanged on the 4570 or the
   netbook.
4. **Back end for group A and B**, wired into the family's hook table.
   *Gate:* on a card, each size reads back the expected border and the owner
   or a camera confirms the picture. A screenshot cannot show it: it reads
   the surface, not the output.
5. **What a card has to show**, once per group:
   - the setting survives a mode change, a full-screen DirectDraw and
     Direct3D game, and a full-screen DOS box and back;
   - the picture returns to the BIOS's own border after "use firmware";
   - no flicker or underflow while a game flips, at 1:1 and at 4:3.
6. **Group C**, from its own probe.

Steps 2 and 3 need no Radeon.

## Machines

| Card | Where | State |
|---|---|---|
| R7E (Carrizo) | t630, on the LAN | here; whether its BIOS scales is not known |
| HD 7570 (Turks) | remote help, 3840x2160 TV | owner's consent through remote help |
| HD 5770, HD 7660D | the reporter's own machines | last recorded offline since 2026-11-28 |

The t630 is the first stop for step 1. If its BIOS sends each mode at its
own timing, as the other Carrizo did, it can test the refusal and nothing
else, and group A needs the reporter.

## Risks and open points

- **The size of the 16-bit driver.** The new code goes in LEAFCODE. Its
  free space in the `ati` build has not been measured for this plan.
- **Does the chip rescale at once?** The tool writes both registers one
  after the other with no lock. If a frame tears or blanks, use the scaler's
  update lock (`SCL_UPDATE`, 6D44h, bit 16), which the tool does not touch.
  AMD's headers name it for DCE 6; Linux's Evergreen header does not list it.
- **The mouse pointer** should follow: this family draws it into the
  surface, not through a hardware cursor. Not checked on a scaled output.
- **Video overlay** exists only on the Cezanne, which is outside the plan.
- **Full-screen DOS** sets its mode through the BIOS, which may put its own
  border back. Keeping a size there is not promised.

## Not in this plan

- New resolutions or timings
  ([route M](display-native-modes-route-m-ati.md)).
- Filter, sharpness and colour controls on Radeon.
- NVIDIA and older cards.
