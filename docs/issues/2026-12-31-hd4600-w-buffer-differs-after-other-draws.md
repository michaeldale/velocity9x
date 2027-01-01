# HD 4600: draws with a W-buffer come out differently after other draws

Date: 2026-12-31. Measured on the i5-4570 (W9QI5A83), HD 4600, Windows 98 SE, boot
725, driver 1.15 development (`V9XHAL.DLL` CRC32 `118CA3AD`), 640x480 at 16 bits,
dispbench 05e7114.

Status: open. Cause not looked into. No fix tried.

## Measured

dispbench's 1,267 combinations of settings (C3). A case that comes out wrong is drawn
again by itself.

| | DirectX 9 | with a W-buffer | DirectX 7 |
|---|---|---|---|
| Wrong among the others, right alone | 69 | 69 | 34 |
| Not the same twice | 18 | 18 | 10 |

Every one of these through DirectX 9 has `D3DZB_USEW`. The largest group, 30, looks
as if the W-buffer's depths were compared as z; 16 more look as if depth writes were
the other way round. The simplest is TVSE5VST: a quad that writes depth, then a second
one, W-buffer on. In all of its samples but the first four the second quad's colour is
there where the first's belongs.

In the 414 single-setting cases (C2) one case does it, also with a W-buffer.

Only this card can be compared: the t630 does not claim a W-buffer, and these cases
are passed over there.

## By reading, at `eae1cb0f0`

The W-buffer dates from 2026-12-20. `v9x_d3d_w_depth` (`d3d_core.c`) makes the depth
from `w_near`, which the runtime sends apart from the vertices, as WINFO. Not checked:
whether a draw can get the `w_near` of the draw before it, or vertices drawn on the
card miss it.

It could also be the test: whether dispbench sends the projection again for each case
was not checked.

No game is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi5a83-hd4600-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16 -Cases cases\C3.DBC
```

Evidence: dispbench `docs/results/w9qi5a83-hd4600-v9x`, runs `20261231-150345` (C3) and
`-150313` (C2), the `.JNL` files.

## 2027-01-01: it is not the test forgetting the projection

Read in dispbench at `d0a299b`: every case of C3 sends its projection again before it draws
(`db_projection`, `tools/db3d/db3d_case.c`). Only the sequences of C4 leave out what has not
changed. Whether the runtime passes the same matrix on to the driver a second time was not
checked.
