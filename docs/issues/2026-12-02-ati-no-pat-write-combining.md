# HD 5770 (V9X-5E7GFS): the ati family never write-combines where the BIOS's MTRRs refuse; no PAT fallback

Date: 2026-12-02. Status: **open; the fix works on the reporter's HD 5770
(i7-860) and on the HD 5450 in the i5-4570; the same build stops a
FirePro W9000 at boot (below), cause not found; its boot record says
the stop came before the fallback runs.**
Field report V9X-5E7GFS (no contact given).

## Seen

"Write combining does not work on ATI HD 5770. 2D performance is very
slow." Radeon HD 5770 Juniper `1002:68B8` (subsystem `1002:2543`),
Windows ME (4.90.3000), 2 GiB RAM, 1.2.0 `edec4f10`, the `ati` package,
1024x768x16, `GdiAcceleration=none`, `ScreenShadow=on`. The CPU is not
named in the report.

    Aperture=m=6 bar=0 pci=1 b=d0000000
    Mtrr=cpu=000f cap=00000d08 def=00000c00 n=8 r=11 s=0 b=00000000 z=00000000
    Mtrr0=00000006 00000800
    Mtrr1=00000006 e0000800 hi
    Mtrr2=20000006 f0000800 hi
    Mtrr3=d0000000 f0000800
    Mtrr4=e0000000 e0000800
    Mtrr5..7 unused
    MtrrWrite=refused

No `PatWrite=` line.

## Why

The BIOS makes everything below 4 GiB WB (pair 0) and carves the PCI hole
out with UC pairs: 256 MiB at D000_0000 (pair 3), exactly the card's BAR0,
and 512 MiB at E000_0000 (pair 4). The MTRR plan for the Evergreen rows'
256 MiB window at D000_0000 therefore refuses with
`V9X_MTRR_ALREADY_COVERED` (11), and a WC pair over a UC one would be UC
anyway. The frame buffer stays uncached, so every screen-shadow copy to
it is a run of single uncached stores.

The other families answer this shape through PAT: a page whose PAT type
is WC is WC inside an MTRR UC range (SDM vol. 3, table 11-7). vbe
([record](../decisions/2026-11-08-vbe-pat-write-combining.md), 66 to
11,357 MB/s FbWrite on the i5-4570), intel-gma (the HD 4600) and nvidia
(the Tesla rows) set `V9X_HW16_DEVICE.write_combine_fallback`. No ati row
did, and the ati manifest did not build `runtime.asm`'s PAT verbs: they
were left out on 2026-11-08 because they took ati's `_TEXT` 115 bytes past
its budget.

Our own Evergreen and GCN machines never showed it: W9QI0DAD and M-BXMFA8
boot with `MtrrWrite=ok` (free pairs, no UC pair over the BAR).

## A correction

[2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md](../decisions/2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md)
says the W7000 and W9000 write-combine "by PAT (`MtrrWrite=refused`,
`PatWrite=ok`), as under `vbe`". That cannot have been the ati driver:
before this change no ati row had a fallback and the ati image had no PAT
verbs. `V9XBOOT.INI` is never cleared, so a key the current driver does
not write keeps its value from an earlier boot; `pages=00001000` is 16 MiB,
the vbe family's clamp to the VRAM the BIOS reports. The `PatWrite=` lines
in `../probe/issue15-si-ati-1.1.0-2026-11-29/` are left over from those
machines' `vbe` boots. Under ati 1.1.0 the W7000 and W9000 frame buffers
were uncached.

## The change

- `src/chipsets/ati/ati_wc16.c` (LEAFCODE): plan with `v9x_pat_plan_wc`
  and cover the mapping through `V9xMiniPatCover`, as `gt218_hw16.c` does.
  It types the whole mapping enable16.c hands in (128 MiB on the Evergreen
  and GCN rows), not the VBE's 16 MiB: every ati row that opts in to
  write-combining has checked its mapping is inside its BAR. It returns
  the `PatWrite=` text, in vbe's spelling (`ok pages=... hi=...`,
  `plan=... hi=...`, `why=... hi=...`).
- `ati_hw16.c`: `v9x_ati_write_combine`, the near stub the rows name.
  It writes the record itself, because the boot-record writer it is
  handed is a near pointer into `_TEXT` and cannot be called from
  LEAFCODE. A family-internal external symbol, as
  `v9x_cedar_measure_video_memory` is.
- Every row that sets `write_combine` names it: the six write-combined
  Evergreen rows (Cedar, Caicos, Juniper, Redwood, Turks, Trinity), the
  RV280 rows, the RV515, the Oland, its 6611 and the three FirePro rows,
  Carrizo, Mullins and the Rage 128. The R6xx rows stay at Stage A.
- `runtime.asm`: `V9X_PAT_ROUTE_LEAF` puts the two PAT verbs in LEAFCODE.
  There they cannot call `V9xMiniApiInitialize` (NEAR, in `_TEXT`), so
  they test `V9xMiniApiState` for 1 instead. enable16.c calls the
  fallback only after `V9xMiniMtrrInfo` succeeded, and that call ran the
  probe. `pat.c` is compiled in LEAFCODE beside `ati_wc16.c`.
- `_TEXT` had 23 bytes left (57,321 of 57,344) and the stub and the Rage
  128 row's extra pointer took it 11 past. `src\common\mode.c` is no
  longer linked into the ati image: nothing there calls
  `v9x_mode_calculate` (the backends that do are host-built), and its
  32-bit multiply and divide call clibc's `_TEXT` helpers, so it could
  not move to LEAFCODE as `resources.c` did.

Not covered: the CP's ring window at BAR0 + 240 MiB is a separate mapping.
Under the MTRR route `V9X_HW16_WC_BAR256` covers it; under PAT it stays
uncached. The report is about 2D, which goes through the frame buffer
mapping.

## Verified so far

`check-tree.ps1`, `build-host.ps1` and `run-checks.ps1` pass. In the ati
link map `_TEXT` is 56,977 bytes (was 57,321), and `V9XMINIPATINFO`,
`V9XMINIPATCOVER` and `v9x_ati_write_combine_leaf_` sit in LEAFCODE
(segment 3). Nothing has run on hardware: the same day W9QI0DAD (HD 5450,
the MTRR-route check below) did not answer at 10.0.1.172.

## Test build (4f3141c7, 2026-12-02)

`velocity9x-1.3.0-4f3141c7-ati-pat-test.zip`: the whole ati package at
4f3141c7 (branch `ati-pat-write-combining`; DRV, VXD and HAL carry that
build id) plus a TESTBUILD.TXT asking for `V9XBOOT.INI` and whether 2D is
faster. SHA-256 `88e7a0ae29c15348c148696f75423d1a1de4c2672f5724c21bb3fb78e9dc26fe`.
For the reporter on
[GitHub issue 21](https://github.com/michaeldale/velocity9x/issues/21),
which names the CPU: a Phenom II X6 1090T, so a result would be the first
PAT measurement on an AMD CPU. Not run anywhere yet. Attached to
[the issue](https://github.com/michaeldale/velocity9x/issues/21#issuecomment-7343616244)
the same day (issue left closed).

## The test build on a FirePro W9000 (2026-12-02)

[Issue 15](https://github.com/michaeldale/velocity9x/issues/15#issuecomment-7349751500),
lss4: the same zip on the W9000 (Tahiti `1002:6780`) stops at boot with
"Exception `0D` at `1677:00000785`". 1.2.0 boots on that machine; lss4 ran
3DMark 2001 on it after going back. This is the first machine the PAT
route has run on under ati: in its 1.1.0 record
(`../probe/issue15-si-ati-1.1.0-2026-11-29/V9XBOOT-W9000.INI`) the BIOS
types the 256 MiB BAR at E0000000 write-through (pair 4), the MTRR plan
refuses (reason 7), and so this build calls the fallback. That machine's
vbe boots wrote `PatWrite=ok pages=00001000`, so PAT itself works on its
CPU with 16 MiB; the ati row asks for 128 MiB.

Checked, by rebuilding 4f3141c7 in a worktree (its V9XDISP.DRV matches
the zip's byte for byte apart from the build path in the non-resident
name table):

- `0785` is not in V9XDISP.DRV. In `_TEXT` it falls inside an instruction
  of `v9x_vbe_build_mode_table_ex_`, in LEAFCODE inside one in
  `vbe_parse.c`; SSWCODE is 21Fh bytes. No other 16-bit module of ours
  runs at boot (V9X16LD.EXE is a test tool). The faulting code is
  probably Windows' own (GDI, DIBENG, USER), reached through something
  the driver did or handed it.
- `ati_wc16.c` and the stub, disassembled: the far-pointer arguments
  carry SS, PASCAL argument order and `retf`/`ret` counts match, the
  returned record is DS-based, and the stub's prototype matches
  `hw16.h`'s.
- The mini-VDD's cover checks every page of the range before editing
  any, so 128 MiB against 16 MiB changes only the count.

The other changes since 1.2.0 that reach the SI rows (screen-shadow
flipped-page cursor, the 20 KiB shared block, vbe16.c in LEAFCODE) also
reach the HD 5450, which runs them (boot 316), so the PAT route is the
W9000's one difference from a machine where the build works. That
is an inference, not a measurement. Asked of lss4: `V9XBOOT.INI` from
the failing boot, the message's full text, and whether an empty
`C:\V9XDIAG\NOWC.TXT` (which skips the fallback, `PatWrite=off-marker`)
lets the same build boot.

## The fix on two machines (2026-12-03)

- **The reporter's HD 5770**, report V9X-H57WX0 (alectrona6400, issue
  21): the 4f3141c7 test build on an i7-860 under Windows ME. The BIOS
  shape is V9X-5E7GFS's (pair 3 UC at D0000000, 256 MiB), so
  `MtrrWrite=refused` with r=11 again, then `PatWrite=ok pages=00008000
  hi=00070101` and `EvergreenEngine=claimed`. In the reporter's words,
  "2D acceleration works now". The Phenom II X6 was not tried: the
  reporter's boards for it do not run 9x well, so PAT on an AMD CPU is
  still unmeasured.
- **The HD 5450 in the i5-4570**, boot 318 (main's ati set, e7eaab0e):
  this BIOS also covers the card's BAR at E0000000 with a UC pair (pair
  6), `MtrrWrite=refused` r=11, `PatWrite=ok pages=00008000`, and
  Windows boots and runs normally (boots 316-318 carried the fallback).

Both are Intel CPUs with a UC MTRR over the BAR. The W9000's BIOS types
its BAR write-through (pair 4 type 4), not UC; whether that, its CPU, or
something else is the difference is not known.

### What the W9000 does differently (records only, 2026-12-03)

lss4's three 1.1.0 records side by side:

| | W4100 | W7000 | W9000 |
|---|---|---|---|
| MTRR default type | UC | UC | **WB** (def 0C06h) |
| Over the BAR | nothing | UC pairs (5, 6) | pair 0 UC 2-4 GiB **and** pair 4 WT at E0000000, 256 MiB |
| MTRR plan | ok, s=6 | refused, r=11 | refused, **r=7** (default not UC) |
| vbe 1.1.0 PAT | - | ok, 16 MiB | ok, 16 MiB |

`v9x_pat_plan_wc` accepts r=7 as it does 11, and under vbe the W9000
already ran the same route, the same cover verb and the same IA32_PAT
result (`hi=00070101`), on 16 MiB, and booted. Overlapping UC and WT
pairs are UC, and a PAT WC page is WC over either (SDM vol. 3 table
11-7), so the memory types do not explain it on paper. What is new on
that machine under ati is the size, 128 MiB (32,768 pages, 32 page
tables), and everything else 1.3.0 changed. Of 1.3.0's other changes,
the only code that runs on the SI rows and not on the HD 5450 is this
fallback: the HDMI-audio hook returns at its row check, the vbe16 far
entries are called only from `enable16.c`, which sees the same
declarations, and the SI ring and register windows are separate
mappings (`V9xMiniViMap`), not inside the typed 128 MiB.

lss4's `NOWC.TXT` run separates the fallback from the rest. If it
boots, the next question is 16 MiB against 128 MiB on that machine; a
build typing only the first 16 MiB answers it.

### lss4's boot record: the fallback never ran (2026-12-03)

[Issue 15](https://github.com/michaeldale/velocity9x/issues/15), lss4,
the `V9XBOOT.INI` from the failing boot (mode lines left out):
`Stage=libmain`, then `DriverInitCall=1`, `DriverInitResult=ok`, and
`PatWrite=ok pages=00001000 hi=00070101`. The message's full text is
"Exception 0D at 1677:00000785", no module named; then a blank screen.
NOWC.TXT was not tried.

`PatWrite=` there is **not** from that boot:

- `Stage=libmain` is written at the end of `v9x_display_boot_log`
  (DriverInit's first call) and flushed; the next stage is
  `query-start`, the first thing GDI's first Enable does
  (`v9x_fill_gdi_info`). The MTRR and PAT steps run inside Enable
  (`V9xHardwareEnable`, "reached only through Enable"), after it. A boot
  whose last stage is `libmain` never reached them.
- Every other line is byte for byte the W9000's 1.1.0 record
  (`../probe/issue15-si-ati-1.1.0-2026-11-29/V9XBOOT-W9000.INI`), which
  already carried the same `PatWrite=ok pages=00001000`: 4,096 pages is
  16 MiB, the vbe family's cover, left by an earlier vbe boot. This
  file is never cleared.

So the boot stopped after DriverInit and before GDI's first query, and
the 128 MiB PAT cover is unlikely to be the cause. Nothing between those
two points is new since 1.2.0 on the SI rows: `v9x_display16_start` only
sets fields, and the atom guard ahead of `query-start` dates from 0.53.0.
`0785` is not a plausible instruction start in any of V9XDISP.DRV's
three code segments (`_TEXT` DE74h, LEAFCODE 51C0h, SSWCODE 220h; seg 2
is data), and `1677` is a ring-3 LDT selector, so the fault is in a
16-bit Windows module. What the test build changes ahead of that point
is the mini-VDD (V9XMINI.VXD, with the PAT verbs) and V9XDISP.DRV's
layout. Not known: whether the stop repeats.

Asked of lss4: `C:\V9XDIAG\V9XTRAIL.TXT` (the ati build appends every
stage with a time, committed to disk) and one more boot of the test
build to see whether it repeats.

### The trail: two stops at libmain; a PAT-only build (2026-12-03)

lss4's `V9XTRAIL.TXT` for the failed boots is two lines, `22:52:30.50
libmain` and `22:55:59.99 libmain`: two attempts, both stopping after
DriverInit's first stage and before GDI's first query. The stop repeats,
and it comes before the fallback could run.

The 4f3141c7 test build carried the rest of 1.3.0's development too
(HDMI audio's hook, vbe16.c in LEAFCODE, the flipped-page cursor, the
shared block's growth). To separate the fallback from those, branch
`ati-pat-1.2` is 1.2.0 plus only 4f3141c7's fallback (cherry-picked as
e2b0252b, its HDMI-audio parts dropped), and a test-only trail
(`V9X_ENTRY_TRAIL`, ati package only): `driverinit-ret` when DriverInit
returns, and the first call of Enable (query and enable), ValidateMode,
Control, UserRepaintDisable, ReEnable and Disable, each committed to
V9XTRAIL.TXT. Build fa7986c4, gated by run-checks; on the R7 250 in the
i5-4570 (BIOS on the PAT route, r=11) it boots (335) with the trail
libmain, driverinit-ret, enable-query-in, query-start ... enable-ok,
control-in and `PatWrite=ok pages=00008000`, V9XD32 passing. Posted on
issue 15 as `velocity9x-1.2.0-fa7986c4-ati-pat-trail-test.zip`
(SHA-256 FB0AD199...). If it boots on the W9000, the fallback is not
the cause; if it stops, the trail's last line says where.

## Done when

- The reporter's HD 5770 boots with `PatWrite=ok pages=00008000` and an
  intact desktop, and says whether 2D is still slow. **Met** (V9X-H57WX0).
- A machine whose MTRR route works (W9QI0DAD) boots unchanged: `MtrrWrite=ok`
  and no new `PatWrite=` key.

## Not known

- PAT on an AMD CPU: still not measured on any machine. Issue 21 names
  the reporter's CPU: a Phenom II X6 1090T.
- Whether the W7000 and W9000 now boot with `PatWrite=ok` under ati.
