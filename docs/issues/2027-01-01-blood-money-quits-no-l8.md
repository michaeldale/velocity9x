# Hitman: Blood Money quits at launch: no L8 textures

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package. **Status: the cause of the quit at launch is fixed on this card,
boot 159. The game then runs about 50 seconds on a black screen and ends without a
word; why is not known. No other engine offers the format yet.**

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

- **The second end.** The game now makes its device, its textures and about fifty
  vertex and pixel shaders each, then a 768 x 576 texture of the kind a film is played
  through, and is gone at 48 to 55 s with no error box. The card's log has no stop. Occlusion
  and event queries (boot 160) made no difference.
- **The other engines.** GCN, TeraScale, Haswell and the rest offer none of the three,
  by reading. The game would end there too.
