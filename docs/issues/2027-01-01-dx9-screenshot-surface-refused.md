# DirectX 9: the surface a screenshot needs is refused on every card

Date: 2027-01-01. Found by dispbench (`d0a299b`), Windows 98 SE.

Status: fixed on the VMware guest on 2027-01-01 (branch `dx9-front-copy`). No card has run it.

## Measured

`CreateOffscreenPlainSurface(640, 480, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM)` on a full-screen
DirectX 9 HAL device answers 8876086Ch (`D3DERR_INVALIDCALL`). `GetFrontBufferData` takes an
A8R8G8B8 surface in system memory, so the usual way to copy the screen fails at its first step.

| Where | Runs | |
|---|---|---|
| HD 7570, RTX 3080, HD 5450, t630, GMA 950, HD 4600, VMware | 18 of 18, at 16 and 32 bits, 1.10.0 to 1.15 development | refused |
| The same through DirectX 8 (`CreateImageSurface`): VMware, GMA 950, HD 4600, Rage 128 | 14 of 14 | works |
| Rage 128 on ATI's own driver, DirectX 9 | 1 of 1 | works |

On the HD 4600, twice on 2027-01-01 (1.15 development), the same call with `D3DPOOL_SCRATCH`
worked, `GetFrontBufferData` into it too, and the picture was right. So only the making of the
surface is refused.

## By reading, at `815e59590`

`v9x_d3d_caps8_formats` (`d3d_caps8.c`) gives A8R8G8B8 the operations for a texture and, on some
engines, for a target. No format gets `D3DFORMAT_OP_OFFSCREENPLAIN`, and the source does not
define it. The [DDI 9 handshake record](../decisions/2026-12-06-ddi9-step1-handshake.md) lists it
as a candidate for what a DDI 9 driver must set. That the runtime asks for it here is a guess:
it fits the scratch pool, which does not go by the driver's formats, and it fits ATI's driver,
which is older than DDI 9.

## Confirmed and fixed

The guess was right. V9XD9's new row `Plain9` makes plain surfaces of five RGB formats in system
and in video memory. On the unfixed driver (boot 117) all ten and the screenshot's were refused
with 8876086Ch.

1. **The operation alone** (4000h on the RGB formats, boot 118): all were made, and
   `GetFrontBufferData` gave the right colour. But `ColorFill` and `UpdateSurface` on the ones in video
   memory changed nothing, and the next row, `Kill9`, came out black where it had passed. Both reach
   the driver as DDI 9 records (COLORFILL, SURFACEBLT), which it handed back to the runtime. Handing
   back StretchRect's had already been seen to cost the device.
2. **With both records carried out** (boot 119): every format fills and copies right, and V9XD9
   and V9XD32 pass whole.

UpdateSurface's record is laid out as StretchRect's and goes the same way. The fill is by the CPU, on
any RGB surface; one of any other format, such as a float target, is still handed back. Render targets and
textures could be given those two calls before this, so a game that used them may have lost its
device; none is known.

dispbench's `DB3D8` on boot 119: `FrontCopyCreateHr=0x00000000` and `FrontCopyHr=0x00000000` through
DirectX 9 and DirectX 8, no test wrong.

## What it may break

Screenshots and effects that read the screen in DirectX 9 games. No game is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi5a83-hd4600-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Db3dDepths 16
```

Fixed means `FrontCopyCreateHr=0x00000000` under `[Test.Flip.Vsync]`.

Evidence: dispbench `docs/results`, the `DB3D8.INI` of each run through `dx9`. The two
scratch pool runs are not kept there.
