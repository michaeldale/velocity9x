# Cezanne: DCN 2.1 scans 256-byte rows; 800x600x16 and 1600x1200x16 fixed by rounding the pitch

Date: 2026-12-18. Machine: M-VEYK4N (Ryzen 9 5900HX, Cezanne `1002:1638`,
ReBIOS updated by the owner on 2026-12-13, Windows 98 SE, DP into an AORUS
FO48U). Issue: [2026-12-14 800x600x16 shredded](../issues/2026-12-14-cezanne-800x600x16-shredded.md),
GitHub 27. Captures: [`../probe/cezanne-800x600-2026-12-18/`](../probe/cezanne-800x600-2026-12-18/).

## Before the fix (boot 198)

Installed: the boot-161 ati set (HAL of 20035ba6's code, built in a
session scratchpad and not kept; backed up from the machine to
`build\veyk4n-backup-b198`, hashes in the deploy log below). Live switches
with `V9XMSW /set:`, read with V9XRNAU (build 0469896b-dirty, as on the
machine) and V9XBOOT.INI; the owner watched the monitor and reported by chat.

| Mode | BIOS pitch | Driver Surface | HUBP0 DCSURF_SURFACE_PITCH | pitch mod 256 | Monitor (owner) |
|---|---|---|---|---|---|
| 1024x768x16 | 2048 | 2048 | 400h (1024 px) | 0 | fine |
| 800x600x16 (0114h) | 1664 | 1664 | 340h (832 px) | 128 | "glitched like in the picture" |
| 1600x1200x16 | 3200 | 3200 | 640h (1600 px) | 128 | "glitched" |
| 800x600x32 | 3328 | 3328 | 340h (832 px) | 0 | "Now It's ok" |

At 800x600x16, V9XFBCMP compared GDI's shadow with a DirectDraw lock of the
frame buffer: `Differ=0`, `Pitch=1664`. So memory held the right picture at
the pitch the driver used, and HUBP0 was programmed with that same pitch.

## Hypotheses the evidence killed

- **Enable's 4F06h rewrite programs a different pitch from the one GDI
  draws with** (the issue's hypothesis, the P650 pattern): no; driver and
  HUBP0 agree at 1664 in the broken mode.
- **The screen shadow copies out at the wrong stride**: no; V9XFBCMP
  `Differ=0`.
- **ReBIOS's scaler**: not by itself; 800x600x32 goes through the same
  scaler to the same OTG timing and is fine.
- The display-pipe registers V9XRNAU reads (HUBP0/1 surface config, tiling,
  viewport, pitch, address) at 800x600x16 are identical to boot 58's
  capture, when the owner first reported the glitch, so nothing the ati set
  has gained since moved them.

## What fits

Every one of ReBIOS's 32 modes (V9XBOOT.INI `VbeMode00`-`1f`) has a pitch
that is a multiple of 256 bytes except 800x600x16 (1664) and 1600x1200x16
(3200). Those two shear; the 256-byte multiples, including 800x600x32 at
the same 832-pixel pitch, do not. Linux's amdgpu is believed to refuse
linear scan-out framebuffers whose pitch is not a multiple of 256 bytes;
that is recalled, not checked against its source. Prediction made before trying
1600x1200x16: it would shear, which the owner confirmed.

Why the `vbe` package's 800x600 looked right to the owner earlier is not
settled: that was before the ReBIOS update, and nothing from it was
captured at 800x600.

## The fix

The Cezanne's device row sets `packed_pitch = V9X_HW16_PITCH_ROUND_256`:
modes16 rounds each mode's pitch up to a multiple of 256 bytes
(`v9x_mode_pitch_round_256`, host-tested), and Enable's existing rule sets
it through 4F06h, since it differs from the BIOS's. The decision lives in
LEAFCODE (`v9x_mode_rows_pitch_by_rule`): a loop in modes16 took intel-gma's
`_TEXT` 49 bytes over its budget on the first try.

## After the fix (boot 199)

Built from branch `cezanne-outstanding` (main aebeeba8 plus this change),
`run-checks.ps1` green; the six ati files staged and renamed by WININIT,
agent `reboot`, all six hash-matched after.

| Mode | Driver Surface | HUBP0 pitch | Monitor (owner) |
|---|---|---|---|
| 800x600x16 | 1792 | 380h (896 px) | "No glitches anymore" |
| 1600x1200x16 | 3328 | 680h (1664 px) | "Also working" |
| 1024x768x16 | 2048 | 400h | as before |

ReBIOS's 4F06h set reprograms HUBP0's pitch itself; the driver did not
need to write DCN registers. The same boot's first DirectDraw start
(V9XDDP `Result=COMPLETE`): PSP load `LOADED`, CP `CP-RAN` and left
running, `DRAW-OK`, `GOURAUD-OK`.

Not checked: 8 bpp modes (ReBIOS lists none), the other 16 bpp modes after
the change (all already 256-byte multiples, so unchanged by construction).
