# RTX 3080: Episode Two's water is not to be seen

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package. **Status: fixed. The owner says the water "renders very nicely
... with refractions and reflections". Radeons with DirectX 9 vertex shaders on the
card (GCN and TeraScale) claimed no clip planes either; they cut to them since the
same day, held to Microsoft's software device on two cards. No Source game has been
run on a Radeon, before or after.**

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

Not run: Portal and Half-Life 2, which now take real planes too.

## The Radeons

GCN (`d3d_vi.c`) and TeraScale (`d3d_eg.c`) claimed none, so the engine would take
the same way round there. These chips need no shader change: they hold six planes in
registers (`PA_CL_UCP_0_X`, `285BCh`) and cut the position against each that
`PA_CL_CLIP_CNTL` enables (bits 5:0). The address is the same in Linux's headers for
GFX6 to GFX9 and for Evergreen, and Mesa's radeonsi and r600 use them so.

**The first build cut nothing** (t630 boot 144, HD 5450 boot 245). Case 5 differed on
1,049 and 1,050 pixels, exactly the part of the quad the software device leaves out,
on two unlike chips. The registers were not at fault. The core took the planes from
`context->tnl`, which only an engine with DirectX 7 hardware transform has; the RTX
3080 has one and the Radeons do not. They now come from the vertex processing state
(`context->vp`), which the fixed function's programs are made from already, on every
engine.

V9XD9 has two cases more: 18, planes 0, 2 and 5 at once under a vertex shader with
plane 1 set and left off, and 19, the same planes in the world for the fixed function
under a turned and moved view. Pixels of 4,096 that differ from the software device
([reports](../probe/radeon-clip-planes-2027-01-01/)):

| | Case 5, one plane | Case 18, three | Case 19, in the world |
|---|---|---|---|
| t630, GCN 3, first build, boot 144 | 1,049 | 833 | 1,146 |
| t630, boot 145 | 0 | 0 | 0 |
| HD 5450, TeraScale 2, first build, boot 245 | 1,050 | 816 | 1,146 |
| HD 5450, boot 247 | 0 | 0 | 0 |
| RTX 3080, planes from the same place, boot 155 | 0 | 0 | 0 |

V9XD9, its `/hwvs` and `/lost` runs and V9XD32 at the desktop's depth pass on both
Radeons.

Not run: a Source game on any Radeon; GCN 1, GCN 2 and the Ryzen's Vega; the HD
5570 to HD 7570. A point under a plane is cut as the square it is drawn as on the
Radeons, and kept or dropped whole on the RTX 3080; neither is tested, and the caps
do not claim it (`CLIPPLANESCALEDPOINTS`).
