# Evergreen and Northern Islands discrete cards: measure the clocks the BIOS leaves, then set them from the VBIOS

Date: 2026-11-29. Status: **two cards read (2026-12-03): the HD 5450 runs
at its VBIOS defaults (700/800 MHz); the Turks HD 7570 runs at its
VBIOS boot state, 100/150 MHz, so it is left low. Step 4 waits for its
VBIOS.** Prompted by the
HD 7570 (Turks) first run on issue 36: 3DMark 99 Max 4165, which the
owner called low, with `ClockStatus=unavailable`
([record](../decisions/2026-11-28-turks-hd7570-from-a-survey.md)).

## Why it is worth a measurement

The driver has no Evergreen clock path (`cedar_hw16.c` names every
discrete row's detector `ati-evergreen-unavailable-v1`). Three other
designs ran below their own tables until the driver raised them:

- Oland: the BIOS left 300/300 MHz; the VBIOS allows 400/1000 at boot
  voltage; 3DMark 2001 SE 4234 to 4797
  ([record](../decisions/2026-11-18-oland-clocks-left-by-the-bios.md),
  [plan](ati-si-clocks-from-the-vbios.md)).
- GeForce 9500 GT: 400/800 left, 550/1400 in its table
  ([record](../decisions/2026-11-28-g96-clocks-measured.md)).
- HD 4600: the BIOS's 400 MHz against 1150 MHz RP0.

Whether an Evergreen or NI board's VBIOS leaves it low is not known for
any card. Nothing here says the Turks is slow for this reason.

## What carries over from the Oland work

- **The registers are at the same offsets.** Linux's `evergreend.h` and
  `nid.h` place `CG_SPLL_FUNC_CNTL` 600h, `_2` 604h, `_3` 608h,
  `MPLL_AD_FUNC_CNTL` 624h, `MPLL_DQ_FUNC_CNTL` 62Ch, `GENERAL_PWRMGT`
  63Ch, `MCLK_PWRMGT_CNTL` 648h and (nid.h) `TARGET_AND_CURRENT_PROFILE_INDEX`
  66Ch, with the field layouts SI's decode used (`SPLL_REF_DIV` 9:4,
  `SPLL_PDIV_A` 26:20, `SPLL_FB_DIV` 25:0, `CLKF`/`CLKR`/`CLKFRAC`). The
  Oland record's engine decode, `ref x FB_DIV / 16384 / (REF_DIV + 1) /
  PDIV_A`, is SI's; that it holds on Evergreen is to be checked against
  the FirmwareInfo default clock, as it was on the Oland.
- **The VBIOS's own command tables.** `src/common/atombios.c` runs
  SetEngineClock and SetMemoryClock live; nothing in it is SI's.
- **FirmwareInfo v2.x** (default clocks, boot VDDC) is common to ATOM
  BIOSes of this age.

What may not carry over: **the PowerPlay table.** `si_clocks.c` accepts
format revision 6 only and reads `ATOM_PPLIB_STATE_V2` arrays with SI's
clock-info entries. Evergreen and NI boards of 2010-2012 may carry an
older PPLIB revision with per-state clock indices and Evergreen's
clock-info layout. The local `atombios.h` copy has no PPLIB clock-info
structures, so this is to be read from a real ROM, not assumed.

## Progress (2026-12-03)

Steps 1-3 were short-cut for reading: the driver itself now asks the
card's VBIOS (GetEngineClock, GetMemoryClock, FirmwareInfo's defaults)
at engine validation of every discrete Evergreen row and writes
`V9XCLK.TXT` (`src/display32/engines/eg_clock_read.c`). On the i5-4570's
HD 5450 (Cedar): 699.99 / 799.87 MHz against defaults of 700 / 800
([record](../decisions/2026-12-03-hd5450-clocks-at-vbios-default.md)).
That card is not left low. The registers and the PowerPlay table were
not read, so whether a level above the default exists is open.

**The Turks is left low (2026-12-03).** Issue 36's HD 7570 (`1002:675D`,
`Device=26461`) ran the clock read in test build ebc0cbdd (1.2.0 +
packed pixels + this read): `Sclk10kHz=9999 Mclk10kHz=15000`, defaults
`10000`/`15000`, no table writes or bad offsets. 100 MHz engine and
150 MHz memory, the VBIOS's boot state, where the card normally runs
near 650 MHz; its 3DMark 99 4153 and 3DMark 2000 2313 were taken so.
Asked of the owner: `V9XTRACE -vbios` (`V9XVBIOS.BIN`, not for the
tree) for step 4, the PowerPlay table.

**Step 4 done (2026-12-04), and it hits this plan's scope line.** The
reporter's VBIOS: PowerPlay 5.1 with fixed-size states and Evergreen clock
entries; the performance state's levels are 100/150 MHz at 900 mV (the
boot level), 400/800 and 650/800 at 1000 mV. No level above the boot
clocks exists at the boot VDDC, so the rule below raises nothing. VDDC is
GPIO-switched (850-1000 mV, two pins) by the VBIOS's own SetVoltage, and
SetMemoryClock needs indirect I/O, which the interpreter now runs. A
driver path that raises VDDC to the performance level's 1000 mV first is
written and host-tested on that VBIOS, not run on any card
([record](../decisions/2026-12-04-turks-clocks-from-the-vbios.md)).
Whether to take the voltage step, and whether a probe replay comes
first, is Michael's call.

## Steps

1. **V9XEGMM reads the clock block on discrete rows.** Today its VxD
   window at 600h-608h is Trinity's (`TN_SCLK_DID`, `TN_SCLK_READY`,
   with different meanings) and `GENERAL_PWRMGT` is read at Trinity's
   670h. Add a discrete-only list: 600h-630h, 63Ch, 648h, 66Ch, the
   thermal status, and `MC_SEQ_MISC0` (already read). Read-only, plain
   MMIO on these parts as on SI; no index/data pairs.
2. **`/rom`** as V9XSIMM has it: copy the shadowed VBIOS from C0000h to
   `V9XROM.BIN` (AMD's; not into the tree).
3. **Run it in house first**: W9QI0DAD's HD 5450 (Cedar, Evergreen) and
   M-D7TFW4's HD 7470 (Caicos, NI, the same BTC generation as Turks), at
   the desktop with nothing running. Record registers, the decode, and
   FirmwareInfo's defaults side by side, as the Oland record did.
4. **Parse the PowerPlay table** from both ROMs with a host script, and
   decide whether `si_clocks.c` can read it or needs an Evergreen arm.
5. Only if a card runs below a state its table allows at boot voltage:
   replay SetEngineClock/SetMemoryClock from a probe first, measure, then
   move it into the driver as the Oland plan did, as a policy with a
   profile argument.
6. Then ask issue 36's owner to run the probe on the Turks.

## Not in scope

Voltage changes, DPM, and any clock above what the table pairs with
the boot voltage.
