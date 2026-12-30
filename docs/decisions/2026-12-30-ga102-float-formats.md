# RTX 3080: float textures and render targets

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Boot 96, build `ga102-float-1`
(`c9c1795d1` before its rebase). Slice 7 of
[nvidia-ga102-dx8-dx9.md](../plans/nvidia-ga102-dx8-dx9.md).

## What changed

R16F, G16R16F, A16B16G16R16F, R32F, G32R32F and A32B32G32R32F are published as
textures and as offscreen render targets, as on the HD 4600. A channel a format
lacks reads one.

- **Copies.** A target is drawn in a tiled slot and copied to and from its
  surface. Pixels of 8 and 16 bytes are copied as two or four A8R8G8B8 ones, so
  no float is converted on the way.
- **Slots in a row.** A slot is 16 MiB, and 1920x1080 of A16B16G16R16F, the
  usual size and format of a frame with high dynamic range, takes 16.9 MiB
  tiled. A target may now take up to four slots, which holds the largest there
  is, 2048x2048 of 16 bytes. The slots chosen are those whose latest use is
  longest ago, and every target they held is given back first. The host test of
  that choice caught a fault in its first version.
- **StretchRect.** The copy engine took 1, 2 or 4 bytes a pixel, so a copy of 8
  or 16 would have gone to the CPU. It now takes them.
- **Clears** go through the drawing engine, as an A8R8G8B8 colour from 0 to 1,
  which is what Direct3D 9 gives.

## Measured on the card

V9XD9 ([report](../probe/ga102-float-2026-12-30/boot96-V9XD9.txt)) passes on its
first run, all of it, and V9XD32
([report](../probe/ga102-float-2026-12-30/boot96-V9XD32.txt)) as before.

| Row | What it shows |
|---|---|
| Float9 | each format sampled; 1.5 comes back as 1.5, missing channels as 1 |
| FloatRt9 Cleared, Drawn | each format as a target; a drawn 2.0 is kept, not held to 1 |
| FloatRt9 Copied (new) | StretchRect from a plain target into a texture |
| FloatWide9 (new) | 1920x1080 of A16B16G16R16F across two slots, right in the drawn corner, the middle and both lower corners after another target was cleared |

A game may choose another way to draw by the formats a card has, so two were run
again:

- Half-Life 2 (build 2187 of November 2004) draws its opening as before, with
  the same two refused draws.
- 3DMark 2001 SE runs whole and scores 8,610; it had 8,627 on boot 92.

## Not known

- No game or benchmark known to use float formats has been run.
- Blending into a float target, filtering a float texture, and float cubes,
  volumes and mipmaps are offered and have no row in V9XD9.
- Targets of three and four slots have run in the host test of the choice only.
- The speed of a target of several slots was not measured.
