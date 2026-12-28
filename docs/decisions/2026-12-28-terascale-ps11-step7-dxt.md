# TeraScale pixel shaders, step 7: DXT textures on an HD 5450

Date: 2026-12-28. Machine: W9QI0DAD, HD 5450 (Cedar, 1002:68F9), Windows 98
SE. Plan: [ati-terascale-ps11](../plans/ati-terascale-ps11.md). Files:
[w9qi0dad-cedar-dxt-2026-12-28](../probe/w9qi0dad-cedar-dxt-2026-12-28/).

The layout was measured on boot 174, before the driver was touched. Before:
step 6's build, boot 173. After: `a5553afa-dirty`, this step's changes, boot
175, 9 of 9 files hash-checked.

## Result

| Check | Before | After |
|---|---|---|
| V9XD32 T19 Dxt1, Dxt3, Dxt5, 32 and 16 bpp | skip-no-dxt | pass |
| T19 FfDxt1, FfDxt3, FfDxt5 (fixed function), 32 and 16 bpp | skip-no-dxt | pass |
| T19 DxtMips (new), 32 and 16 bpp | not there | pass, no bad pixel |
| Every other V9XD32 verdict, also with `/ddi6` and `/ddi7` | PASS | the same |
| V9XDDP, desktop at 16 and 32 bpp | COMPLETE | differs only in addresses, handles and vblank timing |
| dispbench DB3D8 Draw, `/quick`, 16 bpp: probes passed, failed; variants refused | 280, 0; 3 | the same |

DxtMips draws every level of a 64x64, 64x16, 16x64 and 8x64 chain at its own
size, in DXT1, DXT3 and DXT5, by a pixel shader and by the fixed function. It
then draws all five levels of all six faces of a 16x16 cube in each format.
Every block has one colour that names its level and place, and its face in a
cube, so a block read from elsewhere shows.

## 3DMark 2001 SE

1024x768, 32 bpp, Z16, software T&L, with frame grabs, on boot 175 after the
probes: ran to its score, 4098 (recorded, not compared). **It chose
compressed textures by itself**: its loading screens say DXTC and its
settings "compressed textures", where step 6's run had 32-bit ones. No
refusal, dropped triangle or engine timeout was added during the run.

Eighteen frames were looked at, 15 of them scenes: Car Chase, Dragothic,
Lobby, one of Nature, bump mapping, the vertex shader test and both pixel
shader tests. No wrong block, colour or level was seen. There was no
reference frame. Step 8 still owes Nature a proper look, and a game. The
frames are 3DMark's art and are not committed.

## The layout, measured

V9XEG3D's new `/bcmap` fills the texture's memory with words that make every
block unlike every other, draws one texel a pixel, and writes out every
pixel. `scripts/decode-evergreen-bcmap.py` compares each drawn block with
every block of the memory and names the one it came from, so no layout is
assumed. 47 draws; all but the linear one had every block found.

- **1D tiled (array mode 2) works, linear aligned does not.** Linear, not one
  of 192 blocks matched any block in the texture's 16 KB. What the sampler
  read there was not followed up. GCN did the same
  ([record](2026-11-17-oland-bc-linear-probe.md)).
- **The order of blocks in a tile is not GCN's.** A tile is 8x8 blocks and
  tiles follow in rows on both. Inside a tile GCN uses Morton order. Cedar
  uses what the Oland record calls display order. From bit 0, the block's
  number is:

  | Block | Bits |
  |---|---|
  | 8 bytes (DXT1) | x0 y0 x1 x2 y1 y2 |
  | 16 bytes (DXT3, DXT5) | y0 x0 x1 x2 y1 y2 |

  The starting guess, GCN's order, put half the blocks of a DXT1 texture and
  three quarters of a DXT3 one in the wrong place.
- The resource bit recalled as NON_DISP_TILING_ORDER (word 0, bit 5) changed
  nothing for DXT1. It was not tried with DXT3 or DXT5. The driver leaves it
  clear.
- Pitch, width and height are in texels, the pitch a multiple of 32.
- **Mip levels** are each rounded up to whole tiles both ways and follow one
  another. The sampler is given level 1's address and finds the rest.
  Measured on 64x64, 64x16, 16x64 and 256x64 DXT1 chains and a 64x64 DXT5
  one, to level 3 at least.
- **Cubes** have six face slots at one level and eight per level with
  levels, as step 6 found for plain colour.
- The format numbers 31h, 32h and 33h, recalled, are DXT1, DXT3 and DXT5.
  A block decodes with red in x.

## How it works

The layout is `v9x_eg_3d_bc_block_offset` and the two layout functions step 6
already used. A program sees rows of blocks: Lock hands it a packed copy of
the level and Unlock puts each block in its tile. The Direct3D upload command
goes straight to the tiles. This is the GCN engine's method.

A DXT surface that DirectDraw placed itself is refused and counted, since its
blocks are in rows. So is a source colour key on a DXT texture.

## Which chips

Cedar only. The limits entry is shared with the HD 5570, 5770, 7470 and 7570,
but DXT is offered only in DDI 8's format list, and those chips do not claim
DDI 8. Trinity refuses the formats. The block order has been measured on
Cedar alone.

**Corrected the same day, step 8:** this was wrong about the HD 7570. It uses
Cedar's own engine hook, so it has claimed DDI 8 since step 5's build. The
others claim it since step 8
([record](2026-12-28-terascale-ps11-step8-real-programs.md)).

## What it does not show

- Filtering inside DXT textures was not judged; every row samples points.
- Chains whose sides are not powers of two are refused, not measured.
- DXT2 and DXT4 are not offered.
- The largest texture judged is 64x64 through Direct3D and 256x64 in the
  probe.
- The upload command's own path (`texture_write_cells`) is host-tested for
  the block copy; which of the two paths each test used was not traced.
- One card.

## Gates

`build-host.ps1`, `run-checks.ps1 -SkipHostTests` and `check-tree.ps1`
passed. The new host checks use the offsets read off the card. They were
written first and did not build without the code.
