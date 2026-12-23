# The display's own size, when the BIOS has no mode for it

Status: proposed 2026-12-09. Step 0 (the Mobility HD 4200) built and in
1.5.0; the owner confirmed the picture at 1366x768. Step 1 done 2026-12-10
([audit](../decisions/2026-12-10-native-size-audit.md)): route P next on
Intel Gen4, route M first on ATI. Step 2 built 2026-12-10: `Display=` from
`v9x_vbe_display_pick`/`_outcome` (host-tested) in V9XMODES.INI,
V9XHW.INI and the clipboard report. The VBT input is not wired (no
16-bit VBT read yet), so an Intel panel the VBE does not list reads
`unpublished`, not `needs-route-p`. Measured 2026-12-10: the HD 4200 reads
`route-p`, the X600 `unpublished`
([record](../decisions/2026-12-10-display-size-line-checks.md)).
Step 5a built 2026-12-10 as the boot-time repair only: Enable cannot fall
back, because GDIINFO fixes the size first. Measured end to end on the
86Box clone with a simulated failure
([record](../decisions/2026-12-10-16-colour-trap-repair.md)); a real refused
Enable is still owed. Step 6 built 2026-12-10 in V9xSyncModes: once per
instance, fresh installs only, live ChangeDisplaySettings
([record](../decisions/2026-12-10-native-size-first-logon-switch.md)).
Measured on a fresh Have Disk install (86Box clone `Win98SE-B10-S3e`):
1024x768 switched to the EDID's 800x600 at the first logon, and a later
user choice of 1024x768 was kept
([record](../decisions/2026-12-10-native-size-fresh-install-switch.md)). Step 3 done 2026-12-10: `panel_scanout` in
`hw16.h`, called from `enable16.c` on both paths; the HD 4200 reads the
same at 1366x768 and 1024x768
([record](../decisions/2026-12-10-panel-hook-hd4200-checks.md)).
Step 4 deferred 2026-12-10: the Acer of GitHub 46 was fixed by the
blank-slot patch on 2026-12-09 (the audit missed it), and no other panel
below its size has a reachable machine; the GM965 keeps the slot patch
([record](../decisions/2026-12-10-native-size-step-4-deferred.md)).
Step 5 planned 2026-12-10 for ATI in its own document,
[display-native-modes-route-m-ati.md](display-native-modes-route-m-ati.md):
X1300 first, a shadow patch of the AtomBIOS timing table preferred,
Phase 0 read-only on M-5CAPM3.

## The problem, and why it keeps coming back

Every family sets modes through VBE 4F02h, so a machine gets the sizes its
video BIOS lists and no others. Video BIOSes list fixed 4:3 and 5:4 tables.
The result has been reported, one machine at a time, and fixed one chip
at a time:

| Machine | Display | What the BIOS offered | What was done |
|---|---|---|---|
| TOMMOHP, GM965 | 1280x800 panel | 1024x768, scaled | BIOS panel-slot patch, 1280x800 since boot 47 ([decision](../decisions/2026-11-12-gm965-panel-native-1280x800.md)) |
| Acer 4720Z, GM965 (GitHub 46) | 1280x800 panel | 1024x768; panel slots blank | blank-slot patch built, not run ([decision](../decisions/2026-12-08-gm965-blank-panel-slot.md)) |
| M-08VNTK, Mobility HD 4200 | 1366x768 panel | 1024x768, scaled | carrier mode + scanout widened (step 0 below) |
| GM45 reporter | 1920x1080 monitor | no 1920x1080 | nothing ([field report](../decisions/2026-11-05-gm45-gl40-field-report.md)) |
| M-D7TFW4, Trinity | AOC 1920x1080 monitor | 1400x1050 largest | nothing |
| Acer NAV50, Pineview | 1024x600 panel | 800x600; panel slots blank | blank-slot patch built, not run ([decision](../decisions/2026-12-17-pineview-panel-slot-patch.md)) |

The [Intel issue](../issues/2026-11-06-intel-vbios-mode-table-lacks-panel-modes.md)
records the same gap for the whole intel-gma family. The driver already
knows when it happens: `V9XMODES.INI` says
`Recommendation=WxH reason=edid-unpublished`. Nothing reads that line
until an owner complains, and a panel with no EDID (the HD 4200's) does
not even get it.

## Two kinds of display, two routes

**A built-in panel.** A laptop BIOS drives the panel at its own timing
whatever mode is set, and scales the smaller VBE picture up to it. This
was measured on two chips. On the GM965 the pipe kept the panel's timing
with the panel fitter on. On the HD 4200 the D1 CRTC kept 1366x768 active
with the D1 scaler on. So the panel's own size needs no new timing:

1. Set the widest VBE mode at the panel's height (the carrier).
2. Point the scanout at a surface of the panel's size, with the pitch
   the chip requires.
3. Turn the scaler or fitter off.

This is cheap per chip family and cannot produce a timing the panel
rejects. Call it **route P**.

**An external monitor** whose EDID-preferred mode the VBE does not list.
Here the timing itself must change: a pixel clock and CRTC totals the BIOS
never set. There are two ways to do it:

- **BIOS table patch.** Write the EDID's timing into the BIOS's mode table
  in shadow RAM, as `915resolution` does. This is built for the GM965's
  panel slots and is Intel-only.
- **AtomBIOS command tables.** Run SetPixelClock and SetCRTC_UsingDTDTiming
  with the EDID's detailed timing, as Linux radeon does. The interpreter
  exists (`src\common\atombios.c`) but runs only in the 32-bit HAL.

Call this **route M**. It is larger and riskier: a wrong clock means a
blank monitor.

## The 16-colour trap

A refused mode set does not just cost that boot. When Enable fails,
Windows stores `BitsPerPixel=4` and `Resolution=640,480` in
`HKLM\Config\0001\Display\Settings`. The INF's `MODES\4\640,480` row
hands that depth to `vga.drv`. From then on every boot is 16-colour VGA,
even after the driver is fixed, until someone changes the depth by hand.
Seen so far:

- M-08VNTK, 2026-12-09: boot 11 refused 1366x768 (`stride-disagrees`).
  Boot 12 came up at 640x480x4 on the fixed driver, and the agent had to
  rewrite the registry.
- The Eee PC report ([issue](../issues/2026-11-07-first-install-stays-at-16-colours.md)):
  the issue's own analysis is that the driver failed a first boot, after
  which the machine stayed at 16 colours.
- GitHub 44's G210 ([issue](../issues/2026-12-05-github-44-gt218-0a60-not-claimed.md)).
- Card swaps on A8U4I5, where `BitsPerPixel=4` is checked after every
  swap (machine notes).

Route P and an automatic switch to the display's size (decision 1) make
this more likely, because both ask for modes no BIOS listed. So the fix
comes before them:

- **The driver falls back instead of refusing.** When the mode set for
  the selected row fails, Enable tries the last mode that came up on this
  machine. If that fails too, it tries the first published row. It
  refuses only when all of them fail. The last good mode is recorded
  after each `enable-ok`, in `SYSTEM.INI [Velocity9x]`, and the failed
  row and its stage are recorded beside it. Windows never sees a failure
  unless the hardware cannot run at all. GDI's view stays consistent
  because the published geometry is the one actually set.
- **Repair at the next boot.** If `V9xSyncModes` (already run every boot)
  finds `BitsPerPixel=4` on a display instance whose devnode uses our
  driver, it puts the last good mode back and records that it did. The
  desktop is right from the following boot. No dialog, as with all
  boot-time work.

Both are checked on a B10 86Box clone first: force a refusal with a
test-only row, then confirm the boot stays in colour and the next boot is
repaired. Then they are checked on a remote machine.

## Steps

0. **HD 4200, route P, one chip.** Built 2026-12-09:
   - the `panel_rows` hook (`hw16.h`);
   - `v9x_vbe_panel_rows` (pure, host-tested);
   - `v9x_atom_panel_size` (the AtomBIOS LCD_Info read, host-tested);
   - `rs880_panel16.c`, which widens D1 and refuses at stage 8 when the
     live timing is not the panel's.

   Owed: measure on M-08VNTK. That means 1366x768 set, the scaler read back
   off, probes at the new size, and 1024x768 coming back scaled.
1. **Audit, desk only.** Build a table of every machine in the records:
   - display kind and size;
   - the source of that size (EDID, LCD_Info, VBT, none);
   - whether the VBE lists the size;
   - which route would apply.

   Sources are the `V9XMODES.INI` `Edid=` and `Recommendation=` lines
   under `docs\probe\` and the machine memories. This also decides which
   families get route P next, by how many owners it reaches.
2. **One record, visible without asking.** Pure C decides the display's
   own size, its source and the route, from three inputs: EDID preferred,
   then AtomBIOS LCD_Info, then Intel's VBT panel entry. Write it as one
   `Display=` line in `V9XMODES.INI` with the outcome (`listed`,
   `route-p`, `route-m`, `unsupported reason=...`). Carry the line into
   the settings page's clipboard report and the update check's report,
   so a machine stuck below its display's size shows up in reports
   without an owner having to ask.
3. **Make route P a family backend, not a row thunk.** Step 0 hangs the
   scanout on the HD 4200 row's `enable_aperture`, because that was the
   cheapest place in a full `_TEXT`. Replace it with one far ops hook
   that `enable16.c` calls after every mode set (Enable and the DOS-box
   reset), given the selected geometry. The hook returns a refusal the
   way post-mode-set does. The rows (step 0's `panel_rows`) and the
   scanout then share one shape that every family can implement in
   LEAFCODE. Behaviour stays the same; the gate and the HD 4200 confirm it.
4. **Route P on the next chips, by the audit's order.** Each design is
   measured on one machine, then reaches every chip of that design
   (one fix per design). Likely candidates, none measured yet:
   - ATI AVIVO and DCE mobile parts (D1 scaler, the same registers as
     step 0);
   - Intel Gen3/Gen4 (`PIPEBSRC` and `PFIT_CONTROL`, which the GM965's
     boot 47 read showed are the only things that change). This could
     replace the slot patch, which needs a writable BIOS table and fails
     on blank slots;
   - Intel Gen5+ (`PIPE_SRCSZ` and `PF_CTL`; the Haswell VGA issue
     already measured these).
5. **Route M: a decision first, then one family.** Start where an owner
   is waiting (the GM45's and Trinity's 1920x1080 monitors). This needs a
   ring-0 or 16-bit way to run AtomBIOS tables, or Intel's mode-table
   patch generalised. Plan it as its own document once step 1 says how
   many machines it reaches. 2026-12-23: the mode-table patch now covers
   Ivy Bridge and Haswell monitors past the BIOS's 165 MHz limit
   ([record](../decisions/2026-12-23-hd4600-vbios-modes.md)).
5a. **The 16-colour trap** (section above): Enable's fallback and the
   boot-time repair. This must ship before step 6.
6. **The default.** Today the new size only appears in Display
   Properties. Decided 2026-12-09 (decision 1): a fresh install switches
   to the display's own size by itself, with no dialog (no modal UI
   during boot). Only a size that route P or the VBE has already set on
   the machine qualifies. A refused mode set falls back to the previous
   size and records why. The user's own later choice in Display
   Properties is never overridden.

## Tests

- Host tests per route, against BIOS images and EDID blocks kept under
  `docs\probe\`: the Acer's ROM, TOMMOHP's, and any HD 4200 or later
  dump. One fixture per machine that reported the gap.
- Route P's refusal (live timing not the panel's) is tested in pure C. The
  register writes are measured on a machine, with the registers read back.
- Before a release, every machine on route P runs the release probes at
  its panel size and at 1024x768.

## Decisions owed

1. ~~Should a first boot that finds a new display size switch the desktop
   to it, or only offer it?~~ Decided 2026-12-09 by Michael: switch
   automatically (step 6).
2. Route M: is it wanted, and for which family first? For NVIDIA, NVPatch
   (<https://github.com/wbcbz7/nvpatch-dos>, VOGONS t=94492 p1167917,
   p1460844) suggests one NV04-style mode-set path (CR1F unlock,
   single-stage pixel PLL, crystal from the straps) covers TNT to GeForce
   FX, but not GeForce 6/7, whose PLL layout changed; Tesla is different
   again. It is also the only route to 400x300 or 512x384 on NVIDIA, which
   its BIOSes do not list. Not measured by us.
3. Is the BIOS slot patch kept where route P works on the same Intel chip,
   or retired?
