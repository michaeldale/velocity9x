# HD 4600: the desktop "appears to have only 16 or 256 colours" (GitHub issue 99)

Date: 2026-12-29
Status: closed by the reporter the same day (01:09 UTC): "It takes the second
start to work properly." Cause not established; no settings or files came.

The whole report: B85 board, i5-4590 with HD 4600, "win98se 32k", "It appears
to have only 16 or 256 colors to the naked eye". No version, no size, no depth
setting, no picture. It is the reporter of issues 53 and 81, whose monitor was
a 2560x1440 one on DVI on 2026-12-23. What "32k" means is not known.

## Not the scanout, on our HD 4600

i5-4570, HD 4600 `8086:0412` (the reporter's chip on 2026-12-14), VGA, no EDID,
build `2ca07b8f2-dirty`, 1024x768. V9XHSWMM now reads pipe A's colour table,
one entry in four, and `GAMMA_MODE`; V9XMSW set the depths, with 256 colours
between them. Register names and bits are the i915 driver's.

| Desktop | `PRI_CTL_A` (70180h) | Format | Colour table used (bit 30) |
|---|---|---|---|
| 16 bpp | `94000000` | 5:6:5 | no |
| 8 bpp | `C8000000` | indexed | yes |
| 16 bpp, after 8 | `94000000` | 5:6:5 | no |
| 32 bpp, after 8 | `98000000` | 8:8:8 | no |
| 16 bpp, after 32 | `94000000` | 5:6:5 | no |

- `PIPE_MISC_A` 0 (no dithering), `GAMMA_MODE_A` 0, and
  `TRANS_DDI_FUNC_CTL_A` `C4034000` (8 bits a channel) in all five.
- The BIOS does **not** put the colour table back: all 64 entries read are the
  256-colour palette's in every row. A high-colour desktop is right only
  because its plane does not go through the table. The driver has no code for
  this (no `load_gamma` in the `intel-gma` family), so a BIOS that left bit 30
  set would show wrong colours, not merely few.

Not covered: a DVI output, and the reporter's BIOS. Evidence:
[`hd4600-colour-table-2026-12-29/`](../probe/hd4600-colour-table-2026-12-29/).

## What fits the report best: a desktop that is at 256 colours

Not confirmed. A first install over Windows' own VGA driver starts at 640x480
in 256 colours (`docs/INSTALL.md`). At the first logon the driver switches to
the monitor's own size and **keeps the depth** when that size has it
(`v9x_native_size_depth`). So such an install ends at full size in 256 colours,
and nothing tells the user. The recorded fresh-install test began at 16 bpp
(`docs/decisions/2026-12-10-native-size-fresh-install-switch.md`), so it did not
show this.

Whether the switch should go to 16 bpp from an 8 bpp first install is a change
of behaviour and is not decided.

The reporter's answer fits a first start that is short of something the second
has, but does not say what they saw at the first: 256 colours, or 16 under
Windows' own VGA driver. Our questions went up after the issue was closed.

## Asked of the reporter, not answered

1. The Colors setting in Display Properties > Settings.
2. The Velocity9x version, and whether it was a new install.
3. `C:\V9XDIAG\V9XMODES.INI`: its `Active=` line gives the real size and depth.
4. A photograph of the screen, not a screenshot: a screenshot does not show
   what the display hardware does to the colours.
