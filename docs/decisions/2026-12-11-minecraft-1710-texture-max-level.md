# Minecraft 1.7.10's blocks untextured: OpenGL 1.2's TEXTURE_MAX_LEVEL refused

Date: 2026-12-11. Report V9X-5N8FTF ("minecraft1.17.10 does not draw
well"). Machine: M-KCC008 (Avon, remote help), HD 2500 `8086:0152`,
Windows 98 SE. Minecraft **1.7.10** from the Minecraft9xLauncher, Java
1.6.0_03. "1.17.10" in the report is 1.7.10: the launcher has that version
and the world, and 1.17 needs OpenGL 3.2. Evidence:
[probe folder](../probe/minecraft-1710-max-level-2026-12-11/).

## Seen

The owner's screenshot (`before-owner-screenshot.png`, driver
`3bd70184-dirty`): every block in the owner's world is one flat colour.
Leaves and grass are biome green, trunks shaded grey, with no texel
detail. The hotbar and sky draw.

V9XGL.LOG for that run: every draw on the hardware path, none refused,
14 to 22 frames a second. The GL errors are INVALID_ENUM in
`glTexParameteri` (1), `glTexParameterf` (3) and `glGetIntegerv` (6).

## Cause

Minecraft 1.7.10 sets up its block atlas through LWJGL's GL12/GL14
constants: `glTexParameteri(TEXTURE_MAX_LEVEL, levels)`, then
`glTexParameterf` for `TEXTURE_MIN_LOD` 0, `TEXTURE_MAX_LOD` levels and
`TEXTURE_LOD_BIAS` 0. That is one integer call and three float calls, the
same counts as the logged errors. It then uploads levels 0 to `levels`
only, not the whole chain to 1x1.

The ICD refused all four pnames. Under OpenGL 1.1's rule (3.8.9) a
mipmapped texture is complete only with every level to 1x1. The atlas
was therefore incomplete, texturing was off for it, and the blocks drew
in their vertex colours: the biome tint and the shading. That matches the
screenshot.

1.5.2 and 1.6.4 did not show this, because their atlas has no mipmaps.
Their one `glTexParameteri` error was already noted as probably
TEXTURE_MAX_LEVEL
([issue](../issues/2026-12-04-minecraft-152-bgra-uploads-refused.md),
"Not checked").

## Changed

- `TEXTURE_MAX_LEVEL` is kept per texture object (default 1000) and
  answered by `glGetTexParameter`. A negative value is INVALID_VALUE.
- Completeness stops at `MAX_LEVEL`. The texture samples levels 0 to
  `min(MAX_LEVEL, log2 size)`.
- `TEXTURE_MIN_LOD`, `TEXTURE_MAX_LOD` and `TEXTURE_LOD_BIAS` are accepted
  and not kept. The engines take no LOD clamp or bias from the ICD, and
  Minecraft's values (0, the level count, 0) change nothing a complete
  chain draws.
- Not changed: `TEXTURE_BASE_LEVEL` (still INVALID_ENUM; Minecraft does
  not set it), MAX_LEVEL in glPushAttrib's texture state, and the
  extension string and GL_VERSION (1.1).

Host test `test_max_level` failed first (12 checks), then passed.
run-checks passed.

## Measured on M-KCC008 (boot 74, build `2c9edbab-dirty`, this change)

- Release probes: V9XD32, V9XGLP, V9XGLIDP, V9XWPRS and V9XFBCMP pass,
  V9XR3DP complete (`probes-hd2500.md`).
- Minecraft 1.7.10 through the owner's launcher, the owner's world
  `1.7.10`: the title screen and its panorama draw (`after-title.png`).
  In the world, the same trees as the owner's screenshot draw textured:
  leaves, birch and oak bark, grass tops and sides, dirt, tall grass
  (`after-world.png`).
- V9XGL.LOG for that process: no glTexParameter error. The only GL error
  is one startup `glGetIntegerv` INVALID_ENUM, as in 1.5.2. About 18
  frames a second, no draw refused, no texture copy failed
  (`after-V9XGL-excerpt.txt`).
- The world was left with Save and Quit to Title, then Quit Game.

## Not covered

- Other Minecraft versions on this build (1.0 to 1.6.4, 1.8.9, 1.12.2)
  were not rerun. The change only matters where MAX_LEVEL is set.
- The `glGetIntegerv` INVALID_ENUM's pname is still not logged.
- Whether the LOD clamp should reach the engines: no program has needed
  it yet.
