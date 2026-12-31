# HD 4600: colour-keyed texels drawn after any DirectX 8 or 9 program

**Status: fixed, and measured on the Dell Precision M4800 (HD 4600 mobile,
`8086:0416`). Released in 1.13.0, which brought the colour key
(`9a624828c`, GitHub issue 91). Found by sdz while testing a later branch.**

## What was seen

V9XD32 T20's colour-key block passes on a fresh boot and fails on the next
run of anything Direct3D: `T20KeyGone` reads the key's green, `0x0000FF00`,
where the keyed texels should leave the grey behind them, `0x00808080`
(`T20Ok` `0x1FD03` against `T20Expected` `0x1FF03`). On 1.13.0 itself:

| Run before V9XD32, after a reset | T20 |
|---|---|
| nothing | PASS |
| V9XD32 | FAIL |
| V9XD9 | FAIL |
| V9XTNLP | FAIL |

The release checks run V9XD32 first after the install, so they passed.

## Cause

A DirectDraw object's DDI level is latched by the program that makes it,
and the driver object outlives that program. After any DirectX 8 or 9
program, a DirectX 7 or earlier one's textures reach the driver as DDI 8
surfaces, and a DDI 8 texture is drawn from a copy of its halves, made at
CreateSurfaceEx (`V9X_D3D_HELD`, `d3d_core.c`). A program sets its colour key
after that, and nothing put the key in the copy. Haswell's draw reads the key
from the surface it draws (`v9x_d3d_hsw_texture_keyed`), so it found none.
Measured with a temporary probe in `v9x_d3d_hsw_unit_key`: the first run's
texture was DirectDraw's own (`dwFlags` `0x2800`, the key bit set), the
second run's a copy in the process heap (`dwFlags` `0x2000`).

## Fix

The copy remembers the surface it was made from, and SetColorKey's source
key goes into this process's copies of that surface
(`v9x_d3d_held_key`), when the copy still names the same memory.

On the M4800, V9XD32 T20 passes after V9XD32 and after V9XD9 (it failed
after both before). The release checks now run V9XD32 once more after the
other probes.

## 2026-12-29: on the desktop HD 4600

The fault does not show on the i5-4570 (HD 4600, `8086:0412`). On 1.13.0
itself T20 passes there after all the release probes, and also after a reset
followed by V9XD9, V9XD32 and V9XD32 again. Why the M4800 differs was not
looked into, so the fix rests on sdz's measurement there.

With the fix T20 still passes in all five runs, and every verdict of the
release probes is what 1.13.0 gave. The code is shared by every Direct3D
engine; the HD 7570 has run it too, with V9XD32 T20 passing after the other
probes and V9XD9's verdicts unchanged.

Changed on merging (GitHub PR 98): the key goes into the copy before the
driver's table of keys is found full, since Haswell does not read that table.
