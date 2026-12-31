# RTX 3080: Episode Two's water is not to be seen

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package. **Status: fixed on this card, boot 145, `ga102-clip-1`; its
owner has not looked at it yet. Radeons with DirectX 9 vertex shaders on the card
(GCN and TeraScale) claim no clip planes either, by reading, and are likely to show
the same; none was run.**

The owner reported that in Half-Life 2: Episode Two (DirectX 9) water is present but
not visible, and nothing is reflected in it. Their quicksave stands in it at the
start of the game.

## The cause: the driver claimed no user clip planes

The game's `mat_info` said `m_MaxUserClipPlanes: 0` and `m_UseFastClipping: yes`.
Told of no planes, the engine still has to cut the reflected and refracted scenes at
the water. It does so by bending the depth row of the projection.

Its vertex shaders write that row's result, `dot(position, c6)`, to `oT4.w`, and its
pixel shaders use it as the distance from the eye to work out how much water lies in
front of a pixel. They keep that in the refraction picture's alpha. With a bent row
it is far too small. The water shader takes 0.05 from the alpha before it scales the
reflection, and multiplies the waves by it:

| | Alpha of the refraction picture over the ground |
|---|---|
| Read from the card's memory, boot 143 | 0 to 10 of 255, 0.04 at most |
| Wanted for ground about 95 units away, by estimate from the picture | about 0.30 |

Every pixel fell under 0.05, so neither reflection nor waves were left, and what was
drawn was the ground beneath, from a 256x256 picture.

A build that claimed six planes and did not cut with them (boot 144) brought the
water back, which settled the cause.

## Ruled out on the way

- **A lost draw.** 329 draws in the frame, none lost, the water's among them.
- **A failed reflection or refraction pass.** Both pictures are drawn, and right.
- **The wrong shader.** For a while the water seemed to run a shader without
  reflection. The draw list prints a shader's handle, the driver's table its serial,
  three apart; the neighbour had been read.
- **sRGB writing changing alpha.** The target format leaves alpha as it is.
- **The game's own list of cards** (`dxsupport.cfg`, `NoUserClipPlanes`): this card
  falls under "NVidia Unknown", which does not set it.

## The fix

The vertex program gives the chip a distance for each enabled plane, the position in
clip space times the plane (`v9x_ga102_vs_planes`), at the attributes NVIDIA's chips
take clip distances from, and the draw switches them on (1510h) and off again after.
Fixed-function planes are the world's and are brought to clip space by the inverse
of view and projection, the code the processor path had
(`v9x_d3d_tnl_clip_planes`). `V9X_D3D_DX9_CLIP_PLANES` claims
`MaxUserClipPlanes` 6, for this engine only.

## Measured

- Host: every vertex shader of the suite built with 0 to 6 planes and run in the
  model, its distances held to the reference's position. A point's are not checked.
- V9XD9, boot 145 ([report](../probe/ga102-clip-planes-2027-01-01/boot145-V9XD9.txt)):
  PASS. Its case 5, a vertex shader cut by a user plane, ran for the first time on
  this card, and no pixel of 4,096 differs from Microsoft's software device.
- V9XD32 at 32 bpp: PASS.
- Episode Two at the save, same view:
  [before and after](../probe/ga102-clip-planes-2027-01-01/episode-two-water.png).

Not run: a fixed-function draw under a plane in the world, two or more planes on the
card, and Portal and Half-Life 2, which now take real planes too.

## Left

GCN and TeraScale: `d3d_vi.c` and `d3d_eg.c` have no planes. Both chips take clip
distances from the vertex shader as well.
