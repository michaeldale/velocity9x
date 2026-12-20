# The boundary specification describes ReEnable and monitor power as they were, not as they are

Filed 2026-12-19 from a read-only code review (Claude, for Michael).
`CLAUDE.md` sends every cross-module change through
`docs/specifications/win9x-driver-boundaries.md`, so it misleads whoever reads
it first.

## Where it disagrees with the code

| Spec | Code |
|---|---|
| `:4` Target: S3 ViRGE/DX only | Every family in `packaging/families/` |
| `:47-50` ReEnable rebuilds the PDEVICE between `DIB_BeginAccess`/`DIB_EndAccess` with cursor exclusion | `ddi.c:2091-2103`: deliberately not wrapped, and says why |
| `:51-53` colour-depth changes are refused and need a reboot | `ddi.c:2105-2108`: depth changes are rebuilt live (`v9x_depth_changed`) |
| `:71-72` the mini-VDD advertises D0 only | `loader.asm:2210-2240`: S3 and ATI advertise D0-D3 (2026-11-24 86Box fix); other families D0 |

## Fix

Rewrite those paragraphs from the code, and date the status line.
