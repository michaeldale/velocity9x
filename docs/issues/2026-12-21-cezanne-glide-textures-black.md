# Cezanne: every textured Glide draw comes out black

Date: 2026-12-21

Status: open. Found by the 1.10.0 release checks; cause not looked into.

## What was seen

M-VEYK4N (Ryzen 9 5900HX, Cezanne `1002:1638`, GitHub issue 27), the `ati`
package of `824ab1e6`, boot 271, V9XGLIDP
([report](../probe/1.10.0-release-checks-2026-12-21/cezanne/glidp-V9XGLIDP.INI)):

| Check | Read | Expected |
|---|---|---|
| Texture565 | 0000 | F800 |
| TexturePalette | 0000 | 07E0 |
| TexturePaletteChange | 0000 | 001F |
| ChromaKeyed | 0000 | F800 |
| ChromaOff | 0000 | 07E0 |

Every other check passes: the open, clears and flips, untextured triangles,
depth, clipping, lines, snapping, BlendHalf and FogTable. So Glide reaches
the engine and draws; only its textured draws come out black.

On the same boot V9XGLP (OpenGL, textured scenes included) and V9XD32 at 32
and 16 bpp pass. Direct3D's textures on GFX9 needed addrlib's 256-byte
linear rows and GFX9's own T#
([record](../decisions/2026-12-19-cezanne-direct3d-first-light.md)). Whether
Glide's texture download takes another path that misses either is the first
thing to check. Not measured.

## Before this

The Cezanne had no 3D before 1.10.0, so Glide had never run on it. The
t630's Carrizo (GCN 3) passes every V9XGLIDP check in the same release run.
