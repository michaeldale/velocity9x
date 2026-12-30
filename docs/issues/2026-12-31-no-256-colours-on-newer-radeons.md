# No 256-colour games on the t630 and the Cezanne: their BIOSes have no 8 bpp mode

Date: 2026-12-31. Status: open; a way round it is shown by hand on two cards, nothing in the
driver yet. M-VEYK4N's owner names 256-colour games (Anno 1602, some Infogrames titles) as the
biggest gap left on their Ryzen.

## Why

The driver offers the sizes and depths the BIOS lists. Of 18 modes the t630's lists, and
32 the Cezanne's, none is 8 bpp
([t630](../probe/amd-256-colours-without-bios-2026-12-31/V9XMODES-t630.INI),
[Cezanne](../probe/cezanne-800x600-2026-12-18/V9XBOOT-b198-base.INI)). So `V9XMODES.INI` hides our
own four, 640x400 to 1024x768, as `scan-contradicted`, and a game that asks for one is refused.
M-XP7053's Carrizo lists none either. The HD 5450's BIOS has 16 such sizes.

## The display engine can do it

`eg8bpp.c` leaves the BIOS's high-colour mode as it is and changes three things of the first
controller: the plane's depth and format (`GRPH_CONTROL`, to 8 bpp indexed), its pitch in
pixels (`GRPH_PITCH`), and the colour table that the
[gamma ramp](2026-12-31-no-gamma-ramp-on-most-cards.md) uses, to the palette.
The same 256 squares are shown as high colour and as bytes:

- **t630**, 1024x768: the controller's sum of the picture is `0D1A2139 0000C3B8` both
  ways, in both runs. Over a corner clear of the pointer and the taskbar; over the
  whole screen Windows had drawn on it, and the sums differed.
- **HD 5450**, on its video output:
  [high colour, 256 colours, the desktop after](../probe/amd-256-colours-without-bios-2026-12-31/hd5450-output-high-colour-256-colours-desktop.jpg).

## What the driver needs

1. The four sizes offered on these rows when the BIOS has a 16 bpp mode of the size, set
   through that mode.
2. After the mode set, the plane and its pitch as above, and again when a DOS box returns.
3. The palette into the card's table (`load_palette`, as on the X1300), and a gamma ramp only
   above 8 bpp, as now.
4. DirectDraw, fills, copies and flips at 8 bpp on these engines: not looked at.

That covers Carrizo and any DCE 4 to 11 Radeon whose BIOS lacks them. **The Cezanne has another
display engine (DCN 2.1):** its plane format and colour table are other registers, not tried.

320x200 and 320x240, which many such games use, are not among the four; what a game gets
when it asks for them here was not looked at.
