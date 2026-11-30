# HD 4000 on M-P2BQPT: 1.1.0 and main pass, one T24 refusal at DDI 6

Date: 2026-11-30

Status: measured; the T24 refusal fixed in 2664cb32 and measured here
and on the netbook. A new remote-help tester, M-P2BQPT (computer
W9QI69A1, owner Roman), offered in chat on 2026-11-29. Desktop Ivy Bridge
HD 4000 `8086:0162`, Windows 98 SE, agent hot-updated 0.19.0 -> 0.20.1 by
the runner. The owner had already installed released 1.1.0 `intel-gma`;
the desktop was 1024x768x16.

Evidence: `docs/probe/2026-11-30-hd4000-m-p2bqpt/`, one folder per run,
each with the runner's generated record. The 3DMark grab BMPs stay out
of the tree; two of the 1.1.0 frames are kept as PNG.

## Runs

Both by `scripts/run-release-checks.ps1` with the probes built from
`0d07738c` (main, clean tree, `run-checks.ps1` green first). The machine
list entry is `hd4000p2`.

| Check | 1.1.0 as found (boot 8) | main `0d07738c` (boot 9) |
|---|---|---|
| V9XD32 default | PASS | PASS |
| V9XD32 /ddi6 | PASS | FAIL: T24 NO-DEVICE7 |
| V9XD32 /ddi5 | PASS | PASS |
| V9XGLP | PASS | PASS |
| V9XGLIDP | PASS, 0 failures | PASS, 0 failures |
| V9XR3DP | FAIL-NEGOTIATE | COMPLETE |
| V9XFBCMP | PASS | PASS |
| V9XWPRS (DD / GL ms) | 0.09 / 0.09 | 0.09 / 0.10 |
| 3DMark 2000 | 3 min, stopped by the limit | finished in 5.5 min, 3569 |

The 1.1.0 V9XR3DP verdict is the probe, not the driver: the probes are
main's, on render ABI 9, and 1.1.0's HAL answers ABI 8.

3DMark on main, 1024x768x16, 16-bit Z, triple buffer: draws +818552,
into presented 0, refused batches 0, engine stalls 0, FilterMagSeen 0x6.
The 1.1.0 frames (V9XGRAB3, V9XGRAB7, Game 1) show fog, alpha-tested
trees and the HUD drawn as expected. Main's frames were not looked at.
No earlier score on this machine; the number is recorded, not compared.

All eight files were installed by WININIT rename and their hashes
matched (8 of 8). The machine came back from `reset` without help.

## T24 at DDI 6: a stencil Z surface the HAL then refuses

V9XD32's T24 (stencil, added with the Gen3 stencil work, ca89b1db) makes
a D24S8 Z surface, attaches it to an off-screen target and asks for a
DirectX 7 HAL device. On this chip, which has no stencil:

| Run | Z create | CreateDevice | T24 |
|---|---|---|---|
| default, 1.1.0 and main | 0x80004001 | - | SKIPPED-NO-D24S8 |
| /ddi5, 1.1.0 and main | 0x80004001 | - | SKIPPED-NO-D24S8 |
| /ddi6, 1.1.0 | 0 | 0, StencilCaps 0 | SKIPPED-NO-STENCIL-CAPS |
| /ddi6, main | 0 | 0x80004005 | NO-DEVICE7 (counted a failure) |

So with the DDI forced to 6, DirectDraw lets the D24S8 surface be made
where the default and DDI 5 runs refuse it. Main's HAL then refuses the
context: `v9x_d3d_depth_cell_bytes` (`d3d_core.c`) returns 0 for a
DDPF_STENCILBUFFER format on an engine with `stencil_bits` 0, by design
("refuses it rather than drawing the depth and dropping every stencil
state"). 1.1.0 made the device and drew depth only.

Not established: why DirectDraw accepts the surface only under the
forced DDI 6 (the HAL serves GUID_ZPixelFormats whenever its DDI 6 flag
is set, and that list has no stencil format here). It was not traced.

Every engine without stencil (everything but Gen3) should show the same
T24 failure under `/ddi6` on main; only the netbook ran T24 before this.
Two ways out: have T24 skip when the device's Z formats
(EnumZBufferFormats) list no stencil format, or have the HAL refuse the
stencil Z surface at creation, as the default path already does, rather
than at device creation. The second was taken: an application looks for
the refusal where the surface is made.

## Fix: CanCreateSurface refuses it (2664cb32)

CanCreateSurface now returns DDERR_INVALIDPIXELFORMAT for a video-memory
Z surface whose format has DDPF_STENCILBUFFER when the engine's depth
rule gives it no cell. Plain depth formats are not judged. The rule
moved, unchanged, from `d3d_core.c` to `v9x_texfmt_depth_cell`
(`src/common/texfmt.c`), with host tests for Gen3, Ivy Bridge and the
ViRGE seen failing against a stub first. `d3d_core.c` gained one
external, `v9x_d3d_depth_format_bytes`.

Run by the release runner on 2664cb32 (clean, probes rebuilt), both
machines installed 8 of 8 and came back from `reset`; evidence in
`fix-2664cb32/`:

| Machine | T24 /ddi6 | V9XD32 runs | Other probes |
|---|---|---|---|
| HD 4000, boot 10 | Z create 0x88760091, SKIPPED-NO-D24S8 | default, /ddi6, /ddi5 PASS | all PASS, R3DP COMPLETE |
| GMA 950 netbook, boot 384 | PASS, all four regions | /ddi6, /ddi5 PASS | all PASS, R3DP COMPLETE |

The netbook's default V9XGLP run chose a format without stencil
(`Stencil SKIPPED-NO-STENCIL`, the runner's "new" line); `/format:3`,
which makes the ICD's D24S8 surface through the changed CanCreateSurface,
gives `StencilResult=PASS` with 8 stencil bits
(`fix-2664cb32/gma950/glp-format3-V9XGLP.INI`).

Not run: the other families' engines without stencil. They share the
rule and the CanCreateSurface path; no hardware of theirs was booted.
