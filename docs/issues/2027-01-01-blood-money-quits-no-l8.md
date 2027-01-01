# Hitman: Blood Money quits at launch: no L8 textures

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package. **Status: fixed on this card, boot 176 (`decltypes-1`): the films
show, they can be skipped, and the game reaches its menu and its first scene. It runs at
about 2 frames a second. No other engine offers the L8 format yet.**

The owner: "a window comes up for a split second and then the game quits".

A trace of its Direct3D 9 calls (`d3d9_trace_proxy_win32.c` in its folder for one run)
ends with a question for format 50, `D3DFMT_L8`, answered not available, and a
256 x 256 texture of it with nine levels refused. The driver offered no 8-bit texture
format at all.

`V9X_D3D_ENGINE_LIMITS.grey_textures` says which of `L8`, `A8` and `A8L8` an engine
samples. The RTX 3080 offers all three: one or two 8-bit channels, the luminance sent
to red, green and blue. V9XD9's `Grey9` (new) reads each with one level and with nine,
colour and alpha, and `LockRect9` locks a rectangle in each; all pass on boot 159
([report](../probe/blood-money-2027-01-01/rtx3080-boot159-V9XD9.txt)).

The core's list of formats was full to its last place, so three more would have been
written past it; it has room for them now.

## Left

- **About 2 frames a second in its menu and first scene.** The driver places 7,000 to 8,500
  textures in 20 to 23 s there, about 150 a frame, with the pool of tiled copies 9 of 64 MiB full.
  F.E.A.R.'s count of placed textures climbs in its slow scene too (439 to 1,862 to 11,790 on boot
  167). That looks like managed textures thrown out and loaded again each frame; why is not
  looked into.
- **The other engines.** GCN, TeraScale, Haswell and the rest offer none of the three formats,
  by reading. The game would end there too.

## The black screen: ColorFill

The game clears its first full-screen target with `ColorFill`. The driver handed that record
(DDI 9 op 82) back to the runtime, which then sent nothing more: `Dp2Unparsed=1`,
`Dp2UnparsedOpLast=82`, and two DrawPrimitives2 calls in a 50 second run. The film played all the
same, as far as the game could tell. Carried out since `b6109d73c`, written for
[screenshots](2027-01-01-dx9-screenshot-surface-refused.md); with it the films show (boot 175).

## The second end: UBYTE4

Still gone at 48 to 55 s. Under a debugger (`V9XODS`, which now notes each exception) the first
fault is C0000005 in `d3d9.dll` 4.09.00.0904 at offset 6D0B2h, which reads through the device's vertex
declaration, null. The game's own handler then faults in writing its dump, and ends the process
with code -1, so nothing was ever reported.

The last calls before it (`V9XD9TR`'s new ring, `tools/diag/d3d9_ring.py`): the menu's scene draws,
then `SetVertexDeclaration(NULL)`, a vertex shader, and a draw. It has none because making it failed at
the start: `CreateVertexDeclaration` answers 80004005h for the one declaration with a `UBYTE4`
element. The runtime makes those on a hardware vertex processing device only if the driver names the
type in `DeclTypes`, and only the vertex shader 3.0 caps did. The RTX 3080, GCN and TeraScale offer
2.0. All three could read the types already, by their tables.

`DeclTypes` is 33Fh for them now: UBYTE4, UBYTE4N, SHORT2N, SHORT4N, USHORT2N, USHORT4N, FLOAT16_2 and
FLOAT16_4. V9XD9 `/hwvs` has a row for each and for SHORT2 and SHORT4 (`HwvsTypes`): before, the eight
were refused with the same error; after, all ten are right on the RTX 3080. **The Radeons have not
run it.**

## On boot 176

Left alone, the films play to the menu. With Escape, Escape and Enter they are skipped and the
menu comes. Left longer, the scene at the funeral draws and looks right. No level was played.
