# HD 7570: the alpha test takes an alpha equal to its reference as less

Date: 2026-12-31. Measured on M-P2BQPT (remote help, W9QI69A1), HD 7570 Turks
`1002:675D`, Windows 98 SE, boot 152, driver 1.15 development (`V9XHAL.DLL` CRC32
`2136D135`), 640x480 at 16 bits, dispbench 05e7114.

Status: open. Cause not found. No fix tried.

## Measured

A texture with alphas FF, 88, 44 and 00 and an alpha test against 88h. Where the
two are equal:

| Test | Should | Does |
|---|---|---|
| GREATEREQUAL | draw | does not |
| EQUAL | draw | does not; nothing is drawn |
| NOTEQUAL | not draw | draws |
| LESS | not draw | draws |

The same against 44h, the texture's colours doubled in size or not. It fails through
DirectX 7 and through DirectX 9: 27 wrong of the 414 cases of C2, where the t630,
HD 4600, GMA 950 and VMware have 13 or 14 in the same set. The rest of the 27 are
the ones those cards have too.

So the pixel's alpha comes out a little under the reference, by less than one step
of 255.

## By reading, at `eae1cb0f0`

`v9x_d3d_eg_alpha_ref` (`d3d_eg_map.c`) gives the chip ref / 255 as a float, and
the chip compares it with what the shader wrote. Every HD 5000 to HD 6000 class
card goes through it; only the HD 7570 was measured. Why the shader's value is lower
was not looked into.

A game that tests GREATEREQUAL against the very alpha its texture holds, FFh for
one, would lose those pixels. FFh itself was not tested, and no game is known to
show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId m-p2bqpt-hd7570-v9x-ati -Environment metal -Relay M-P2BQPT -Tools DB3D,DB3D8 -Db3dDepths 16 -Cases cases\C2.DBC
```

Fixed means YMYR80MJ, QR34BH22, ZBYT3J8J and 26GX4Y6D are right.

Evidence: dispbench `docs/results/m-p2bqpt-hd7570-v9x-ati`, run `20261231-151529`, the
`.JNL` files.
