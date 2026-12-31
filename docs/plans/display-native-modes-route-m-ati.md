# Route M on ATI: an external monitor's own size when the VBE has no mode for it

Status: route A chosen 2026-12-10; the first patch built the same day,
checks 1 and 2 passed on M-5CAPM3: the BIOS now lists 1D3h-1D5h as
1920x1080 and `Display=` reads `listed`
([record](../decisions/2026-12-10-route-m-x1300-patch-checks.md)).
Check 3 passed 2026-12-11: the owner set 1920x1080 and confirmed it sharp
on DVI ([record](../decisions/2026-12-11-route-m-x1300-check3-owner-confirms.md)),
so step 2 is done and the 1.6 release blocker is lifted; the revert helper
was not exercised. Phase 0 done the same day on M-5CAPM3
([record](../decisions/2026-12-10-route-m-x1300-phase0.md)): the BIOS's
4F02h takes its timing from table 3 in shadow RAM, the chipset's PAM
registers can make it writable (entry 34 sits under PAM 92h), and entry
34 (1856x1392, listed, unusable on the monitor) is the slot to try. Step 5
of [the native-modes plan](display-native-modes.md). One decision owed
(below).

## The gap

A monitor whose EDID-preferred size the video BIOS does not list runs below
it, because every family sets modes through VBE 4F02h. Unlike a laptop
panel (route P), nothing drives the monitor at its own timing already: the
pixel clock and the CRTC totals have to change. The
[audit](../decisions/2026-12-10-native-size-audit.md) found most such
monitors on ATI cards, and today's `Display=` and `Recommendation=` lines
say the same:

| Machine | Card | VBIOS | Monitor wants | Reachable |
|---|---|---|---|---|
| M-5CAPM3 (px-one) | X1300, RV515 | AtomBIOS | 1920x1080 (`edid-unpublished`, 1.6.0 tree) | yes, remote help, owner active (issue 43) |
| M-P2BQPT (Roman) | HD 7570, Turks | AtomBIOS | 3840x2160 TV (`edid-unpublished`) | yes, remote help |
| M-NZHWBR (Daniel) | X600, RV380 | legacy COMBIOS | 1920x1200 (`unpublished`) | yes; not AtomBIOS |
| M-BXMFA8 (Daniel) | HD 5770, Juniper | AtomBIOS | 1920x1200 | offline since 2026-11-28 |
| M-D7TFW4 (Daniel) | HD 6450, Caicos | AtomBIOS | 1920x1080 | offline since 2026-11-28 |
| W9QI5A83 | HD 5450, Cedar | AtomBIOS | 1280x720 TV | 2026-12-02 capture only |

The first target is the X1300: a 1920x1080 monitor at 148.5 MHz, inside a
single DVI link, on a machine whose owner reads the chat. The X600 needs a
COMBIOS route of its own and is left out of this plan.

## What the tree has

- `src\common\edid.c` `v9x_edid_parse_timing`: the first detailed timing
  in full (clock, active, blanking, sync, polarity), host-tested.
- `src\common\atombios.c`: a command-table interpreter, host-tested, run
  today only in the 32-bit HAL for engine and memory clocks
  (`eg_clock_apply.c`, `si_clock_apply.c`, `tn_clock_apply.c`). It is
  33 KB of C with 32-bit multiplies and divides, which a 16-bit LEAFCODE
  module cannot call (`leaf16.h`).
- The Intel BIOS slot patch (`src\common\vbios_panel.c`, the mini-VDD's
  `V9xMini_Vbios_Apply`): a host-tested planner, a `SYSTEM.INI` record, and
  a ring-0 write into shadow RAM at Device_Init, only while the ROM holds
  the expected old bytes. Measured on two GM965s
  ([2026-11-12](../decisions/2026-11-12-gm965-panel-native-1280x800.md),
  [2026-12-08](../decisions/2026-12-08-gm965-blank-panel-slot.md)).
- The 16-colour repair (step 5a) and `Display=` (step 2).

## What an AtomBIOS VBE keeps, read offline today

`docs\probe\w9qi54f0-hd2600xt-audit-2026-11-13\VIDEOROM.BIN` (RV630):
data table 3, `StandardVESA_Timing`, rev 1.1, 1,220 bytes at A500h, 38
32-byte `ATOM_MODE_TIMING` entries from 320x200 to 1920x1440, each with
totals and a pixel clock (1600x1200: 2160x1250 at 162.0 to 229.5 MHz; the
1920x1440 pair at 234.0 and 297.0 MHz). Data table 13,
`VESA_ToInternalModeLUT`, rev 1.1, 208 bytes at AB4Ah: VBE mode numbers
paired with internal mode words. The RS880's ROM
(`rs880-hd4200-2026-12-09\clocks\V9XROM.BIN`) has table 3 at rev 1.2,
which is a different layout and was not decoded. Desk reading only; which
fields 4F02h and 4F01h use is not known.

## Three ways to set a timing the BIOS does not list

**A. Patch the BIOS's own timing table in shadow RAM** (the Intel pattern).
Replace one `StandardVESA_Timing` entry the monitor cannot use with the
EDID's detailed timing, so the BIOS's own 4F02h sets it and nothing in the
driver's mode set changes. Cheapest if it works. Unknowns: whether 4F01h
then reports the new size (it may take the size from the LUT's internal
mode word, not the entry); whether the shadow is writable on the board's
chipset (the Intel patch uses the 945/965 PAM registers; M-5CAPM3's host
bridge has not been read); whether the BIOS checks the table.

**B. Run the BIOS's command tables after a carrier mode set**, as Linux
does: SetPixelClock and SetCRTC_UsingDTDTiming (or SetCRTC_Timing), then
the scanout size and pitch, like route P's hook. Uses the BIOS's own PLL
knowledge. The interpreter does not fit the 16-bit driver as it is, and
the HAL loads too late (DirectDraw, after the desktop), so this needs the
interpreter in ring 0 (the mini-VDD, which is assembly today) or a 16-bit
port.

**C. Program the CRTC and PLL registers directly**, from Linux radeon's
AVIVO code, per generation. The most code and no BIOS help; a wrong PLL
divider is a blank monitor.

A comes first because it has the least new code and the best-tested shape
in the tree; Phase 0 decides whether it can work.

## Safety

A wrong timing is a blank monitor with the driver reporting `enable-ok`,
which the 16-colour repair cannot see. So:

- A new size is never set at boot first. It is reached live, from a
  running desktop, by `ChangeDisplaySettings`, and a helper reverts it
  unless the change is confirmed within 15 seconds, as Windows' own
  "keep these settings?" does. Only a confirmed size is saved.
- The patch (route A) lives in shadow RAM and is re-applied by the mini-VDD
  at each boot from a `SYSTEM.INI` record; a cold boot with the record
  removed (Safe Mode, or the agent) is the way back.
- First runs only with the owner watching and saying what the monitor
  shows, as the issue 43 runs were done.

## Phases

0. **Read, change nothing.** On M-5CAPM3: the VBIOS image (`V9XRVMM.EXE
   /rom`, already on the machine), the host bridge's id and its shadow
   control registers, and the D1 CRTC timing and PLL registers at the
   largest listed mode. Offline: tables 3 and 13 of the X1300's ROM, and
   whether its entries match what D1 reads after 4F02h of the same mode.
   Done when the record says which entry and LUT word go with which VBE
   mode, and whether the shadow can be written.
1. **Decide A or B** (decision owed 1), in a decision record with Phase 0's
   evidence.
2. **One machine, one size.** Route A: a host-tested planner like
   `vbios_panel.c` against the X1300's ROM image; the mini-VDD applies the
   record; a confirmed live switch to 1920x1080 with the owner watching.
   Done when `Display=` reads `listed` at 1920x1080 and the owner confirms
   the picture.
3. **The other AtomBIOS rev 1.1 parts** (R6xx, Evergreen), by the
   one-fix-per-design rule, each measured on one machine; rev 1.2 (the
   RS880's) decoded first.
4. **Step 6 for monitors**: the first-logon switch, with the same
   confirmation, once a monitor size has been set on that machine before.

## The first patch, on the X1300 (Phase 2 under route A)

Decided 2026-12-10: route A
([record](../decisions/2026-12-10-route-m-choose-timing-table-patch.md)).

**What is written.** Bytes 0-19 of one 32-byte `ATOM_MODE_TIMING` entry:
H and V total, display, sync start and width, the pixel clock in 10 kHz,
and the mode-misc word that carries the sync polarities (Linux atombios.h
`ATOM_HSYNC_POLARITY` 2, `ATOM_VSYNC_POLARITY` 4). Overscan, the
internal number (byte 30) and the refresh byte (31) stay. On M-5CAPM3:
entry 34 (1856x1392 at 60 Hz, internal EEh), ROM offset AE1Eh, shadow
address CAE1Eh, PAM 92h low half (`03h`).

**Which entry.** The 60 Hz entry of the largest internal mode the VBE
lists whose width or height exceeds the monitor's, so the patch takes a
mode the monitor cannot show and leaves every mode it can. None: no plan.
The whole 20 bytes in one PAM half, as the Intel planner requires.

**Pieces.**

1. `src\common\atom_vesa.c`, pure and host-tested: find tables 3 and 13
   (rev 1.1 only; refuse 1.2 until decoded), pick the entry, build the 20
   bytes from `v9x_edid_parse_timing`, and format the record. Tests
   against `docs\probe\route-m-x1300-phase0-2026-12-10\V9XROM.BIN` and the
   HD 2600 XT's ROM, with synthetic EDIDs, and a refusal for every rule.
2. The mini-VDD: a third record, `VbiosTimingPatch`, 20 bytes, through
   `V9xMini_Vbios_Apply` (its length check generalised); applied after the
   panel records, with the same old-bytes check, read-back and PAM restore.
3. The ati driver: at Enable on the X1300 (`7146`), run the planner over
   the shadow (`V9xRomSelector`) and the EDID the mini-VDD collected, and
   store the record; report it in `V9XHW.INI` as `VbiosTiming=`.
4. The 1856x1392 rows disappear from the published table only once 4F01h
   reports the new size; until then nothing in the driver offers the
   patched mode.

**Checks, in order, each before the next.**

1. Host tests and the gate.
2. One boot with the record: the mini-VDD's serial line and `VbiosTiming=`
   say applied; `V9XBOOT.INI`'s VBE list shows what 4F01h now reports for
   1D3h-1D6h. Nothing sets the mode. If it still says 1856x1392, 4F01h
   does not follow the table and route A needs the LUT or more: stop.
3. With the owner watching: `V9XMSW` sets 1920x1080 live through the
   driver, a helper reverts after 15 seconds unless the owner confirms in
   chat. Read D1 and PLL1 at the new mode with `V9XRVMM` against the
   planned timing.
4. Then the 16-colour repair, `Display=` and the first-logon switch apply
   as they do for any listed size.

## Evergreen on a 4K monitor, from the HD 7570 (Phase 3)

**M-P2BQPT cannot test this as built: its board is an NVIDIA nForce with an AMD
processor, not an Intel one, and the plan answers `no-bridge` there** (found
2026-12-30 from the release checks; the record below has the mistake).

**Since 2026-12-31 the shadow is written on AMD processors too**, families 0Fh to
16h, through the fixed-range MTRRs. Measured on W9QI0DAD's FX-6300 with the
HD 5450, whose BIOS took both writes and set 1920x1080
([record](../decisions/2026-12-31-amd-shadow-write.md)).

**M-P2BQPT ran it the same day**: 1600x1200 is right on its 4K monitor, 1920x1080
has the BIOS's border, and smaller 4:3 sizes, sent as 1920x1080 now, are stretched
inside it ([record](../decisions/2026-12-31-route-m-hd7570-4k-run.md)). The border was
read and is set by the driver since the same day (`dce_fit16.c`), and its owner finds
all three sizes right. Owed: a full-screen DOS box, a game, and the start-up screens.

Built 2026-12-30, not run on any PC. Phase 0 is done on M-P2BQPT
([record](../decisions/2026-12-30-route-m-hd7570-phase0.md)): the BIOS has
1400x1050 and 1600x1200 but refuses them, because it skips every timing of
1600 or wider that the monitor declares, and it has no 1920x1080.

**Two writes into shadow RAM**, both through `V9xMini_Vbios_Apply` with its
old-bytes check, read-back and PAM restore:

| | Where, in this image | From | To | Gives |
|---|---|---|---|---|
| 1. The limit | `22C4`, 2 bytes, PAM1 low half | `40 06` (1600) | `81 07` (1921) | 1400x1050, 1600x1200 |
| 2. The timing | `AA2E`, 26 bytes, PAM2 low half | 1920x1440, 234 MHz | 1920x1080, 148.5 MHz | 1920x1080 |

Write 2 does nothing without write 1. By `vbe_rule.py`, with both the PC gets
1920x1080, 1600x1200 and 1400x1050 at 8, 16 and 32 bpp, and 1920x1440 goes,
which this monitor could not be sent.

**Every other size changes too.** All sizes are sent as 1280x1024 now; after
the writes they are sent as 1920x1080 (1600x1200 with write 1 alone). That is
better on this monitor, but it also applies to the desktop at the first start
with the records, so the "never at boot first" rule under Safety cannot be kept
by leaving the new size unset. The planner must therefore use only timings that
the monitor's EDID declares. Safe Mode does not load the mini-VDD, so the BIOS is
unpatched there, and that is the way back.

**As built.**

1. `atom_vesa.c`, `v9x_atom_vesa_plan_wide`. It plans only when the monitor's
   preferred timing is past 165 MHz and an unpatched BIOS offers nothing 1600 or
   wider, so other monitors, and a dual link, keep what they have.
2. The limit becomes one more than the widest standard timing that the monitor
   declares, that table 3 has, and that is within 165 MHz. The rule at `0EDA`
   never checks the clock, so the limit stops before the first declared size
   that is past it. The rule must be in the image exactly once, by nine bytes.
3. 1920x1080 at 60 Hz goes in only if the monitor declares it as a standard
   timing, which is also what the BIOS looks for. It takes the largest entry
   that is past 165 MHz and not declared, so no size that could be shown is lost.
4. PAM1 by host bridge: 81h on Ivy Bridge and Haswell, 91h on the GM965 and the
   G33 family. Any other board is `no-bridge` and gets no record.
5. Two records, `VbiosTimingDtd` (26 bytes) and `VbiosTimingLimit` (2 bytes),
   applied by the mini-VDD with the old-bytes check, read-back and PAM restore
   the others have. Either alone does no harm. `V9XHW.INI` reports both, as
   `VbiosTiming=` and `VbiosTimingLimit=`.
6. The plan is remade at every start, so another monitor takes the records away.
   A limit that no longer fits the monitor is `stale` and goes too.
7. It runs on the Evergreen and Northern Islands cards and the GCN 1 rows (the
   FirePro W4100 among them). Only the HD 7570's BIOS has been read; one without
   these bytes is refused. Refused too, by test over their images: the X1300,
   HD 2600 XT and RS880.

Run on a PC over the HD 7570's image and the Dell's EDID, the planner changes 14
bytes, and `vbe_rule.py` over its output gives the table above.

**Checks, in order, on M-P2BQPT with the owner watching, once its board can be
written.**

1. Host tests and the full gate.
2. Ask first what the monitor's own menu says it receives today: 1280x1024 is
   expected.
3. Install. The first start plans, the second applies. `V9XHW.INI` should say
   `already` twice and `V9XBOOT.INI` list 1920x1080 and 1600x1200 as allowed.
   The desktop comes back in the size it had, sent as 1920x1080.
4. 1600x1200 and then 1920x1080 set live, reverting after 15 seconds unless
   confirmed.
5. The four Radeon scaling choices (GitHub 82), whose borders were measured with
   other timings.

**Limits.** Intel host bridges only: on an AMD board, such as W9QI0DAD with the
HD 5450, the mini-VDD has no way to write the shadow. 1920x1200, which the owner has on
Windows XP, also fits (154 MHz with reduced blanking, and the monitor declares
it) and could take the 1856x1392 entry; it is left until 1920x1080 works.

## Decisions owed

1. ~~Route A or B, after Phase 0.~~ Route A, 2026-12-10.
2. A TV whose preferred mode the card cannot drive (M-P2BQPT's
   3840x2160): offer the largest EDID timing the VBE's clock limit allows
   (1920x1080 from the CEA block), or nothing. Needs the CEA extension
   parsed, which `edid.c` does not do (`ext=1` is counted, never read).
   Proposed 2026-12-30: the largest *standard* timing within 165 MHz, which
   needs no extension: this monitor declares 1920x1080 in its base block.
