# HD 5770 (V9X-5E7GFS): the ati family never write-combines where the BIOS's MTRRs refuse; no PAT fallback

Date: 2026-12-02. Status: **open; fix implemented, untested on hardware.**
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

## Done when

- The reporter's HD 5770 boots with `PatWrite=ok pages=00008000` and an
  intact desktop, and says whether 2D is still slow.
- A machine whose MTRR route works (W9QI0DAD) boots unchanged: `MtrrWrite=ok`
  and no new `PatWrite=` key.

## Not known

- PAT on an AMD CPU: still not measured on any machine. Issue 21 names
  the reporter's CPU: a Phenom II X6 1090T.
- Whether the W7000 and W9000 now boot with `PatWrite=ok` under ati.
