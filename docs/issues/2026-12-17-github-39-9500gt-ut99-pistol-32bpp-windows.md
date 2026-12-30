# GeForce 9500 GT on 1.8.0: UT99's pistol flickers, and windows redraw slowly at 32 bpp

Filed 2026-12-17 from JuandresPUCE's two comments of 2026-12-15 on
[GitHub issue 39](https://github.com/michaeldale/velocity9x/issues/39).
**Open: nothing reproduced.** The report's videos have not been watched; what
follows is its text and the two files attached.

The card is the one in
[the brightness record](2026-12-03-github-39-nvidia-no-gamma-ramp.md):
10DE:0640, 512 MB DDR2, Windows 98 SE, DirectX 9.0b. Now on 1.8.0.

## 1. Unreal Tournament 99: the pistol comes and goes

The pistol "sometimes disappears and reappears". Four videos, the first named
"stable". Not given: the resolution, the colour depth, the renderer, or what
differs in the stable one.

Cause not known. No UT99 run on a Tesla card is on record here. A
V9XTRACE grab of a frame with the pistol and one without would show whether
its draws arrive and are refused, or arrive and are hidden.

## 2. Windows drag slowly at 32 bpp, not at 16

Moving a window at 32 bpp lags; at 16 bpp it does not. The desktop size is not
given. Not measured here: on Avon1's 9500 GT the first GDI run was 640x480x8,
and no GDI timing at 32 bpp is on record for a G96.

The report's `V9XHW.INI` says `GdiAcceleration=gdi-copy-overlap`: copies may go
to the engine, and fills stay on the CPU. `gdi_accel.c` takes fills off this
engine only when the mapping is write-combined, so it is here.

**First suspect: the window copies run on the CPU at 32 bpp.** GDI copies on the
engine only while the HAL's channel is up, and reads every pixel back from the
card otherwise: on the GT218 at 16 bpp, 1,970 cycles a pixel against 6 to 26
([2026-11-15](../decisions/2026-11-15-gt218-write-combining.md)). Since then a
helper at logon, `V9xEngineStart`, brings the channel up
([record](../decisions/2026-11-15-gt218-gdi-engine-at-logon.md)), so it should be
up on 1.8.0. But in the one timing run at 32 bpp, on a GT218 and before the
helper, every copy stayed on the CPU for a reason never found, and the helper's
record leaves that open. The reporter's symptom would fit it.

To ask for, from a fresh boot at 32 bpp: `C:\V9XDIAG\V9XENG.INI` (`Result=filled`
means the helper brought the channel up). On a card: `V9XGDI /accel` at 32 bpp,
which counts the copies declined and why, after a fresh boot and after a switch
from 16 bpp.

## 3. DxDiag says 94 MB: expected

Not a fault. The driver maps 128 MB of the card, and takes off 2 MB for the
engine and 32 MB for the pool of tiled textures (`gt218_reserve.h`,
`V9X_GT218_RESERVE_BYTES` and `V9X_GT218_POOL_BYTES`). The 94 left is what
DirectDraw is told. `VideoMemoryBytes=536870912`: the driver does know the card
has 512.

## The clocks file answers an older question

`V9XN5CLK.INI` from this card: `Result=kept`, `PerfLevel3=found`, level 3 at
550/1375/400, running at 400/800/399.6. That is the reporter's half of the
"done when" in
[the reclock record](2026-12-05-g96-reclock-another-boards-level3.md), and the
first run of the VBIOS parser on a real image. The memory is already at level
3; HWiNFO's 370 was not what our decode reads. Core and shader are still 150
and 575 MHz short, because the reclock knows one board's coefficients only.

## 2026-12-25: Direct3D only, and a suspect

The reporter answered on 2026-12-24, still on 1.8.0:

- All four videos are Direct3D at the same settings. The pistol flickers in
  Direct3D and not in OpenGL; on Windows 2000 with NVIDIA's driver both are
  right.
- `V9XENG.INI` says `Result=filled`, `Hr=0`, `Build=fbfe582b`, so the helper
  brought the channel up at logon. The file does not say which depth that boot
  used, so CPU copies at 32 bpp stay the first suspect for section 2, weaker
  than before. `V9XGDI /accel /noinject` at 32 bpp is still the measurement.

**Suspect for the pistol, by reading only:** `d3d_nv50.c` drops a whole
triangle when any corner is past `V9X_D3D_NV50_GUARD` (16384 pixels), and
these chips do not go through the core clipper that was fixed for the same
kind of loss on 2026-12-23
([record](2026-12-23-gen3-dx8-drops-triangles-past-the-limit.md)). A weapon
held at the camera could produce such triangles. Not shown for UT99.

Each drop is counted under reason 19, `M64Policy19` in a V9XTRACE snapshot,
in 1.8.0 too. Above 0 after the flicker supports the suspect; 0 rules it out;
another `M64PolicyNN` count would show refused draws. The counts run from the
boot, so the run must start with a restart.

The reporter was
[asked for that report](https://github.com/michaeldale/velocity9x/issues/39#issuecomment-8035197233)
on 2026-12-25. They are waiting for a stable mains supply, for this, the
32 bpp test and remote help alike.

## 2026-12-26: the two reports rule the guard band out

The reporter posted two V9XTRACE folders, each from its own boot, on 1.8.0
([evidence](../probe/github-39-ut99-pistol-9500gt-2026-12-26/)). `glitch`: only
the pistol in view, no match, flickering on its own. `match`: a normal match
with 5 bots, where it also came and went. Desktop 1280x1024x32, game 1024x768.

| | glitch | match |
|---|---|---|
| Flips | 6,662 | 40,992 |
| Triangles received | 4,515,808 | 33,387,268 |
| `M64Policy19` (dropped past the guard band) | **0** | **0** |
| Every other refusal reason | 0 | 0 |
| `Nv50PoolRefused` | 1,285 | 1,285 |
| Vertices with z outside 0..1 | 1,638 | 164,388 |
| Largest z | 145.8 | 205.6 |
| 4,096-list samples in which such vertices came | 2 of 61 | 130 of 465 |

**The suspect above is dead**: no triangle was dropped and no draw refused, in
either run. The pistol's draws reach the engine, or the game does not send
them. The z rows are as of each log's last sample.

Two leads are left, both by reading, neither shown to be the pistol:

1. **Corners behind the eye.** UT99 sends vertices whose z is far past 1,
   which on Gen3 came with a negative rhw
   ([record](../decisions/2026-11-07-gen3-depth-edge.md)); the log here does
   not hold the rhw. `v9x_nv50_push_d3d_vertex` draws such a vertex with a
   weight of 1 at its mirrored place, and nothing cuts the triangle at the
   near plane, as `d3d_cut.c` does for Haswell and Gen3. Against it: in
   `glitch` they came in 2 samples of 61, next to each other, so they fit one
   short disappearance and not a steady flicker.
2. **Textures without a pool record.** The table holds 512
   (`V9X_D3D_NV50_MIPS`); 512 and the 1,285 refused make 1,797 of the 1,801
   surfaces the game created. Those textures are sampled from their linear
   level 0. UT99 keeps a fixed set of surfaces and loads textures into them, so
   the pistol's skin can move between the two kinds. A fault in one kind would
   come and go. No such fault is known.

### The videos: it is the vsync-off fault

The four videos were watched on 2026-12-26, frame by frame. The pistol does not
go as an object. It is missing in **horizontal bands with sharp edges**, at a
different height each frame, with the world whole behind it
([video 1](../probe/github-39-ut99-pistol-9500gt-2026-12-26/video1-pistol.jpg));
in video 2 a floor polygon is black in such a band
([frames](../probe/github-39-ut99-pistol-9500gt-2026-12-26/video2-floor.jpg)).
That is a buffer on the panel while it is still being drawn: the pistol and the
HUD come last. Neither lead above gives bands.

The reports agree: the vsync setting is Off (`EngineCaps` bit 1000h), all 6,662
and 40,992 flips were overridden to unsynced, `FlipUnsyncedHeld=0`, and the game
flipped about 120 to 140 times a second.

This is
[the GeForce 210's open issue](2026-11-26-gt218-vsync-off-clears-scanned-buffer.md):
NV50 is not among the scanouts whose unsynced flips are held until the panel has
left the old buffer. The code is the same in 1.8.0 and now. **Not confirmed by a
change**: the test is UT99 in Direct3D with vertical sync on, on the reporter's
PC. The two leads above stay as gaps found by reading, not as this fault.

The reporter was
[asked to try vertical sync Always on](https://github.com/michaeldale/velocity9x/issues/39#issuecomment-8082796275)
on 2026-12-26. The fix is in the source since that day, not run on a card.

**Cause confirmed the same day:** with Always on, on 1.8.0, at the same place in
Deck16, the pistol
[stays solid](https://github.com/michaeldale/velocity9x/issues/39). The
reporter still asks for the brightness slider and faster windows at 32 bpp.

## Machines

No Tesla card is online: Avon1's 9500 GT came out on 2026-12-02. Avon1 asked
the reporter on 2026-12-16 to offer their PC through remote help; no answer
yet.

## 2026-12-30: section 2 measured and fixed: GDI's copies were kept off the card at 32 bpp

The reporter lent the PC (M-AM8SGR, 1280x1024). `V9XGDIT` times GDI's calls; the
rows that say something, in microseconds a call
([files](../probe/github-39-9500gt-gdi-32bpp-2026-12-30/)):

| Call | 32 bpp, 1.13.1 | 32 bpp, `55c3385f5` | 16 bpp, 1.13.1 |
|---|---|---|---|
| Copy 256x256 on the screen | **35,764** | **95** | 96 |
| Fill 256x256 | 92 | 92 | 46 |
| Drag frame, 400x300 | 4,433 | 4,444 | 2,459 |
| Invert 256x256 | 51,666 | 51,666 | 26,956 |
| Read 256x256 back | 36,764 | 38,062 | 18,303 |

The first suspect was right. `BitBlt`'s depth gate in `gdi_accel.c` names the
engines it lets through at 32 bpp, and the NV50 was not one, though its builder
takes that depth and DirectDraw uses it. The FX 5200 had been missing from the same
gate until 2026-12-06. The GeForce 210's run of 2026-11-15 that stayed on the CPU at
32 bpp "for a reason never found" fits it, by reading; not run again.

On `55c3385f5` (agent start 11) the release probes pass but V9XD32's T5, a 24-bit Z
case that also fails on the first 9500 GT. V9XD9 got no Direct3D 9 on this PC
(DirectX 9.0b).

Left as they were: the outline a window is dragged with, and inversions, which read
the screen with the CPU at both depths. Whether dragging feels right now is the
reporter's to say.
