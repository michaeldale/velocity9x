# dispbench's Direct3D checks on five remote-help machines

Date: 2026-12-23. dispbench 2450419 (DB3D and DB3D8), `/quick`, 640x480
full screen, on each machine's own installed driver. Nothing was installed
or restarted.

| Folder | Machine | Chip | Driver | Passed | Failed |
|---|---|---|---|---|---|
| `gma900` | M-NGMX0T | GMA 900 (915GM) `8086:2592` | 1.11.0, unreleased | 573 | 120 |
| `hd7570` | M-P2BQPT | Radeon HD 7570 (Turks) `1002:675D` | 1.10.0 | 311 | 46 |
| `hd2500` | M-KCC008 | HD 2500 (Ivy Bridge) `8086:0152` | 1.9.0 | 576 | 116 |
| `voodoo5` | M-AC698P | VSA-100 `121A:0009` | 1.10.0 | 158 | 25 |
| `riva128zx` | M-7V636C | RIVA 128ZX `12D2:0018` | 1.10.0 | 168 | 15 |

The driver versions are the ones Direct3D reported
(`Adapter.DriverVersionHigh`). The counts cover Draw, Cull and Cube through
DirectX 5, 7, 8 and 9 at 16 and 32 bpp where a device could be made, and
the Fill checks through DirectX 7 and 9 at one depth. Kept here are only
the DirectX 8 Draw reports and the Voodoo5's FillFog ones.
The Voodoo5 ran FillFog twice more; those repeats are not in the counts.

Of the 322 failures:

| Check | Failures | Where | Filed |
|---|---|---|---|
| Flat shading | 299 | all five | [fixed in be5bdc4a](../../issues/2026-12-23-flat-shading-lost-on-drawprimitives2.md) |
| `NearCut` | 12 | all five, DirectX 8 | [fixed in be5bdc4a](../../issues/2026-12-23-dx8-pretransformed-depth-not-cut.md) |
| `GuardBand` | 6 | GMA 900, Voodoo5, RIVA 128ZX, DirectX 8 | [open](../../issues/2026-12-23-gen3-dx8-drops-triangles-past-the-limit.md) |
| `IndexRange.NegativeBase` | 4 | HD 7570, Voodoo5, RIVA 128ZX, DirectX 8 | [open](../../issues/2026-12-23-dx8-negative-base-vertex-draws-nothing.md) |
| `FillFog` | 1 | Voodoo5, DirectX 7 | [open](../../issues/2026-12-23-voodoo5-fogged-draws-vanish.md) |

None of the five has be5bdc4a, so the first two rows are expected here.
DirectX 9 made no device on the HD 7570, Voodoo5 and RIVA 128ZX, and 32 bpp
did not work on the last two.
