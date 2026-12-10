# Native size step 4 deferred: no panel left waiting that route P could reach

Date: 2026-12-10

Step 4 of [the native-modes plan](../plans/display-native-modes.md) was to
bring route P (a panel's own size over a smaller VBE carrier mode, scaler
off) to the next chip design, Intel Gen4 first, chosen by
[the audit](2026-12-10-native-size-audit.md) for the Acer Aspire 4720Z of
GitHub issue 46 and the NAV50.

## The audit was wrong about the Acer

The audit listed the Acer as "blank-slot patch built, not run; waiting".
It was not waiting. Its owner reported on GitHub 46, 2026-12-09, that
1280x800 works with the blank-slot BIOS patch
([2026-12-08-gm965-blank-panel-slot.md](2026-12-08-gm965-blank-panel-slot.md)),
on a clean Windows 98 install, with `VbiosPanel=planned-blank` after the
first boot and `already` after the second, as predicted; three 1280x800
screenshots are on the issue. The 1.5.0 changelog already says so. The
audit read the records and the probe folders, not the issue thread.

## Where that leaves step 4

| Panel | State |
|---|---|
| TOMMOHP, GM965 | slot patch, 1280x800 since 2026-11-12 |
| Acer 4720Z, GM965 | blank-slot patch, 1280x800 since 2026-12-09 |
| Acer NAV50, Pineview | 1024x600 not listed (2026-08-28 record); no machine or owner reachable |
| Netbook W9QI2BE2, 945GSE | VBE lists its 1024x576 (`V9XMODES.INI`, boot 411, `edid-preferred`) |
| M-08VNTK, HD 4200 | route P since step 0 |

No panel known to be below its size has a machine to measure on. Route P
on Gen3/Gen4 would also not be the HD 4200's cheap register change: Linux
i915's `i9xx_pfit_enable` says the panel fitter is to be adjusted only
while the pipe is off, so the scanout hook would have to turn pipe B off
and on under a panel it has never been measured on. A wrong guess there is
a blank panel on someone else's laptop.

Decision owed 3 of the plan (keep the BIOS slot patch where route P could
work) is answered for the GM965 by two machines: keep it. It needs a
writable shadow, but where the shadow is writable it gives the BIOS's own
1:1 timing with nothing in the driver's mode set.

Step 4 waits for a panel below its size on a reachable machine. The
`Display=` line (step 2) now reports one as `unpublished` or
`needs-route-p` in every diagnostic report, which is how the next one will
show up.
