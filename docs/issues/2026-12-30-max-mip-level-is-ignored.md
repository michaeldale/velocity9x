# D3DTSS_MAXMIPLEVEL and D3DSAMP_MAXMIPLEVEL are ignored

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 547, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), 640x480 at
16 bits, dispbench 9006a01.

Status: open. Cause by reading at `04ff996f4`. No fix tried.

## Measured

A texture of seven levels, each of its own colours, with the largest level to be
used set to one from 1 to 6. The first is drawn all the same: 33 of 33 cases through
DirectX 7 and through DirectX 9, 4 flat textures and 29 cube maps each. Without the
state the same textures are right at every level.

## Cause

Nothing reads it. The core's stage states (`d3d_core.c`, from
`v9x_d3d_dp2_stage1_state` on) go from MIPMAPLODBIAS (19) to MAXANISOTROPY (21);
MAXMIPLEVEL, 20, has no name in `win9x_ddraw_abi.h`. So it is ignored on every
engine, by reading; only the GMA 950 was measured.

DirectX 9's `SetLOD` on managed textures was not tested.

Programs use it to show a texture whose large levels are still loading, or to save
texture memory; they would show whatever the large level holds. No game is known to
show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16 -Cases cases\C5.DBC
```

Fixed means no `maxlevel=ignored`.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, run `20261230-145557`, the `.JNL`
files.

## More cards, 2026-12-31

dispbench 05e7114, 640x480 at 16 bits, runs of 2026-12-31 under its `docs/results`.

Now measured on more than the GMA 950: the t630, HD 4600 and VMware fail 51 of 51 through
DirectX 9, more than here because they draw DXT cube maps too. Through DirectX 7 it is 33
on the t630 and VMware and 51 on the HD 4600.
