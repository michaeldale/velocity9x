# HD 5450: the BIOS leaves the engine and memory at the VBIOS's default 700/800 MHz, unlike the Oland

Date: 2026-12-03. Machine: the i5-4570 (W9QI5A83), HD 5450 (Cedar
1002:68F9), boot 318, the whole ati set from `e7eaab0e` (branch
`eg-clock-read`, on main 24204b2d) installed by WININIT rename, each file
hash-checked. Evidence:
[../probe/2026-12-03-hd5450-clock-read-w9qi5a83/](../probe/2026-12-03-hd5450-clock-read-w9qi5a83/).

## Why

Issue 36's HD 7570 (Turks) scored 2316 in 3DMark 2000 against 8174 on
the same owner's HD 5450, and no Evergreen or Northern Islands clock had
ever been read (`ClockStatus=unavailable` on every one). The Oland,
Trinity, the 9500 GT and the HD 4600 all ran below their own tables
until the driver raised them, so the BIOS leaving clocks low was the
first candidate.

## How

`src/display32/engines/eg_clock_read.c` (this branch): at engine
validation of a non-Trinity Evergreen row, the HAL runs the card's own
GetEngineClock and GetMemoryClock through the AtomBIOS interpreter and
reads FirmwareInfo's default clocks, then writes `[EvergreenClocks]` to
`C:\V9XDIAG\V9XCLK.TXT`. It sets nothing; a write by a Get table would be
dropped and counted. Triggered here by `V9XDDP.EXE`.

## Result

    Result=read
    Device=26873            (68F9h)
    DefaultSclk10kHz=70000  700 MHz
    DefaultMclk10kHz=80000  800 MHz
    Sclk10kHz=69999         699.99 MHz
    Mclk10kHz=79987         799.87 MHz
    TableWrote=0  BadOffset=0  FaultOpcode=0

The engine and memory run at the VBIOS's default clocks. Neither Get
table wrote a register or read outside the 128 KiB window.

## What this says

- On this Cedar the BIOS does not leave the clocks low: nothing to
  raise from the defaults. Whether a PowerPlay level above the default
  exists on it was not read.
- It does not say where the HD 7570's BIOS leaves its clocks. Desktop
  Evergreen BIOSes are expected to boot at their defaults as this one
  does, so clocks are now a weaker explanation for issue 36's gap; the
  reporter's `V9XCLK.TXT` from this code would settle it.

## Incidental

`V9XHW.INI` at boot 318 says `DisplayAudio=ddc-no-matching-line`, where
boot 316 had `on dig3 ... ddc3 pll`. That outcome means no DDC line the
VBIOS lists answered with an EDID (`eg_audio16.c`,
`v9x_eg_ddc_block1`). The card's only HDMI sink is the MS2109 capture,
which takes its power from the OBS machine's USB, and that machine was
off on 2026-12-03. A sink with no power gives no EDID, which fits; it is
an inference, not checked. The hook runs at every mode set, so the next
boot with the OBS machine on settles it from `V9XHW.INI` alone.
