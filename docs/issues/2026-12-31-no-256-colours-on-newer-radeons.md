# No 256-colour games on the t630 and the Cezanne: their BIOSes have no 8 bpp mode

Date: 2026-12-31. Status: open. 640x480, 800x600 and 1024x768 work on the t630 since `2cbb25d02`;
640x400, 320x240 and 320x200 do since `268a114a3`. The Cezanne has all six too, measured; no game has been reported on it yet. M-VEYK4N's owner names 256-colour games (Anno 1602, some Infogrames titles) as the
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

## In the driver, `2cbb25d02`

Where a BIOS lists no 8 bpp mode at all, the `ati` family adds an 8 bpp row over each
16 bpp one. Such a row sets the 16 bpp mode; the first palette GDI loads after it turns the
plane to 8 bpp indexed, at the same pixels a line, and goes into the controller's table.

On the t630, `dd256.c` through DirectDraw. Before, all six sizes were refused
(`88760078`; that report was overwritten by the
[one after](../probe/amd-256-colours-without-bios-2026-12-31/dd256-t630-2cbb25d02.txt)):

- **640x480, 800x600, 1024x768:** palette, `Lock`, 256 fills and a copy, no wrong byte.
  60 flips take 965 to 986 ms. Turning the palette round changes the picture's sum, and turning
  it back restores it at 640x480 and 800x600. At 1024x768 there is no first sum to compare: the
  sums soon after the change to 800x600 and 1024x768 read 0, the same three in both runs. The
  later ones do not. Why was not established.
- **Quake 2 demo, software renderer:** 640x480 and 800x600 run and quit cleanly.
  [The shown page with the card's own colours](../probe/amd-256-colours-without-bios-2026-12-31/t630-quake2-640x480-256-colours.png)
  (`shot8.c`: read from memory, not from a monitor).
- **The desktop** at 800x600 in 256 colours: `V9XGDI` passes
  ([screen](../probe/amd-256-colours-without-bios-2026-12-31/t630-desktop-800x600-256-colours.png)).
  Back at 1024x768x32 the colour table is the straight one again.
- The release tests pass, but for the `V9XD32 /bpp16` failure known from before.
- **HD 5450**, whose BIOS has 8 bpp modes and gets no added rows: with this driver `dd256.c`
  gives the [same report](../probe/amd-256-colours-without-bios-2026-12-31/dd256-hd5450-b1abd614c.txt)
  as before it, and no release test verdict changed from 1.14.0.

Not run: a DOS box in and out of a 256-colour mode, and any other Radeon without 8 bpp modes.
Nobody has looked at the t630's monitor.

## The Cezanne: a way by the headers, shown by hand

DCN 2.1 has no indexed plane format (`navi10_enum.h`), so the t630's way is closed. What
Linux v6.12's headers and code offer instead, written down in
[dcn21_palette.h](../../include/velocity9x/dcn21_palette.h):

- **An 8-bit grey plane** (`MONO_8`). The byte should arrive in red, green and blue alike. Linux
  never uses it, so whether the chip shows it is the first question.
- **The degamma table as a palette.** It has a table a channel, and its regions can be laid
  out as 256 entries, one a value, with nothing interpolated.
- **The scaler must repeat pixels.** On M-VEYK4N the video BIOS stretches every mode to
  2560x1440 (measured, boot 239), before that table: mixed values would come out as other
  colours. Its two taps can be given the weights 1 and 0. The picture will have hard,
  uneven pixels where it is soft today.

The arithmetic is host tested against that reading. Nothing calls it yet.
[`dcnpal.c`](../probe/cezanne-256-colours-2026-12-31/dcnpal.c) tries the links one by one by hand
and compares the controller's own picture sums: repeated pixels, the colour block, the table with
true colour, then bytes. On the t630 it refuses, as it should.

### Run by hand on M-VEYK4N, 2026-12-31: it works

1024x768 on the 2560x1440 panel, driver `fcac8199a`, no restart; the owner knew. Reports:
[run 1](../probe/cezanne-256-colours-2026-12-31/dcnpal-veyk4n-run1.txt),
[run 2](../probe/cezanne-256-colours-2026-12-31/dcnpal-veyk4n-run2.txt),
[run 3](../probe/cezanne-256-colours-2026-12-31/dcnpal-veyk4n-run3.txt).

- **Run 3:** 256 squares as bytes with the palette in the table, and the same squares in true
  colour through a straight table: `FF500543 A7F0` both. So the grey plane reaches all three
  channels and each value finds its own entry. The plane and the converter both need 78h, and
  the converter must fill with zeroes (`FORMAT_CONTROL` bit 0 set). The other three ways differ.
- **Value 0 came out black in run 1.** It landed exactly on the table's start, which the chip takes
  as below the table. Red agreed there, as the test's red for 0 is 0; green and blue did
  not. The start is now one power of two lower, and the host test has the rule.
- **Put back:** the first picture's sum is `CE949116 951D` at the start and at the end. Of 45
  registers one differs: `SCL_MODE` (106B0h) points at the other store of weights, which
  the built-in weights leave unused.
- **Run 2 does not count:** its first and last pictures differ from each other and from the other
  runs. Most likely the owner's chat window was drawn over the squares. Run 3 covers the
  screen and found no pixel changed.

**Not shown:** that the colours are exactly those of the true-colour desktop. The straight table and
no table differ in the sum (`FF500543 A7F0` and `03B8D0B1 5ADC`), also with the output
rounded to eight bits. By reading, that is the last bit of some levels, 1/255 against repeated bits; it was
not measured. Nobody has compared them by eye either: the picture held for the owner was one of
the wrong variants.

### In the driver, `7f21fc9b5`: not run on the Cezanne

The card gets the t630's added rows. `cezanne_palette16.c` does the rest:

- GDI's first palette after the mode set changes the plane, the converter, the scaler's weights and
  the table together, under the timing generator's lock. Later palettes go into the
  other of the two degamma stores and are then switched to, so a fade does not write the one
  shown. DCNPAL used only the first store; the second is by Linux's code.
- **Leaving is ours to do.** The BIOS's 16 bpp mode has the converter at the 32 bpp format, so it seems
  not to write it. The path is put back after every mode set, and before a DOS
  box or the end of Windows takes the screen (`leave_mode`, until now the `vm` family's).
- If a register is not as it was measured, nothing is written, and the colours would be wrong.

Tested here: the register writes against a model on the host. The t630 and the
HD 5450 have this build; no release test verdict changed and `dd256.c` reports as before on both.
`_TEXT` of the `ati` package has 16 bytes left.

To run on M-VEYK4N: [`dd256cz.c`](../probe/cezanne-256-colours-2026-12-31/dd256cz.c), then a DOS box out of a
256-colour desktop and back, then a game. Not looked at: Direct3D at 8 bpp there.

## Still open: the small sizes

- **640x400** is refused: the BIOS has no 16 bpp mode of that size.
- **320x200 and 320x240** are set, by DirectDraw's own VGA path, not by a row of ours.
  `dd256.c` gets no flip chain there (`8876017C`); at 320x200 the HD 5450 gives none either.
  Quake 2 at 320x240 falls back to Mode X and
  [reports no error](../probe/amd-256-colours-without-bios-2026-12-31/t630-quake2-320x240-qconsole.txt).
  The controller is then on the VGA's picture, but
  [its sum stays 0](../probe/amd-256-colours-without-bios-2026-12-31/vgascan-t630.txt), where
  640x480 gives a new one each time. Either the screen is black or the sum does not
  cover the VGA path; which was not established.
- **A route for them:** the controller can enlarge. With `VIEWPORT_SIZE` halved and nothing
  else changed, the HD 5450's video output shows a quarter of the desktop over the
  whole screen, and the t630's picture sum changes and returns (`scltry.c`). It does not repeat pixels
  exactly: on the t630 the sums differ from the same picture doubled by hand, in width, in height
  and in both (`sclsum.c`), so expect a softer picture.

## The small sizes in the driver, `268a114a3`

A card with the added rows also gets 640x400, 320x240 and 320x200, each over the BIOS's 640x480
mode. The first palette gives the plane its own line and corner, and `VIEWPORT_SIZE` tells the scaler
how much of it to stretch. The colour table comes before the scaler here, so what it mixes are colours.

On the t630:

- `dd256.c` finds a flip chain at all six sizes, no wrong byte in fills and copies, and 60 flips in
  965 to 980 ms ([report](../probe/amd-256-colours-without-bios-2026-12-31/dd256-t630-268a114a3.txt)).
- **The stretched picture is right:** the same squares in true colour, stretched by the same registers
  (`smallref.c`), give the same sum at 640x480, 640x400, 320x240 and 320x200
  ([report](../probe/amd-256-colours-without-bios-2026-12-31/smallref-t630.txt)).
- **Quake 2 at 320x240** sets a linear mode instead of falling back to Mode X, and its picture sum
  changes where it stood at 0
  ([its page](../probe/amd-256-colours-without-bios-2026-12-31/t630-quake2-320x240-256-colours.png)).
- No release test verdict changed. The HD 5450 gets no added rows and reports as before.

Not covered: the HD 5450 still has no flip chain at 320x200, as its BIOS lists 256-colour modes
but not that one.
A 4:3 picture fills the screen as 640x480 does; 320x200 and 640x400 are stretched to the same height,
as a VGA monitor showed them. Nobody has looked at the t630's monitor.

## The small sizes on the Cezanne, `7e15d93a0`: not run

The same three rows. With the first palette `cezanne_palette16.c` also writes the plane's line and
the part of it the scaler stretches (`DCSURF_PRI_VIEWPORT_DIMENSION`), and puts both back on
leaving. The scaler works its ratio out by itself in every mode of the BIOS seen so far
(`DSCL_AUTOCAL` 1, ratios 0); that it does so for a part smaller than the mode is by reading.

**Line length.** This engine shears lines that are not a multiple of 256 bytes
([measured](../decisions/2026-12-18-cezanne-scanout-pitch-256.md)). The driver's rule for that runs
over the added rows too, so 640 becomes 768, 800 becomes 1024 and 320 becomes 512, and the
carrier's line follows through 4F06h. DCNPAL ran only at 1024x768, where nothing is rounded.

[`refcz.c`](../probe/cezanne-256-colours-2026-12-31/refcz.c) shows `dd256cz.c`'s squares in true colour
through the same table and scaler at all six sizes. Equal sums on M-VEYK4N would show the lines, the
part and the palette right; a sheared picture gives another sum.

The t630 and the HD 5450 have this build: `dd256.c` reports as before on both, and no release test
verdict changed.

## On M-VEYK4N with the driver, `9c6a3187a`, boot 387: all six sizes

Installed with one restart, 9 of 9 files; the release tests pass but for the known `V9XD32 /bpp16`.

- **The picture is right.** `dd256cz.c`'s sums ([report](../probe/cezanne-256-colours-2026-12-31/dd256cz-veyk4n.txt)) and
  the same squares in true colour ([`refcz.c`](../probe/cezanne-256-colours-2026-12-31/refcz-veyk4n.txt)) are equal at each size:
  640x480, 1024x768, 640x400 and 320x240 `15AFC858 7BCC`, 800x600 `EB75C858 7BCC`, 320x200
  `B252C858 7BCC`. So the lines, the part the scaler stretches and the palette are as meant.
- No wrong byte in fills and copies; 60 flips in 969 to 975 ms at every size.
- **Both degamma stores work:** the palette turned round and back restores the first sum.
- **The way out works:** a read-only look afterwards finds the colour path as before, and the
  desktop is whole.
- `DCHUBP_CNTL` reads `300F0002` after the tests, where it read `100F0002` in the morning's look. By
  Linux's header bits 28 to 30 are the underflow status, which stays set until it is cleared. When it
  was set, and whether by these modes, was not established; no sum showed a disturbed picture.

The two pictures go through the same table, so this does not compare the shades with the plain desktop's.
Owed: a game (Anno 1602 asked of the owner), a DOS box out of a 256-colour desktop, the owner's eye.
