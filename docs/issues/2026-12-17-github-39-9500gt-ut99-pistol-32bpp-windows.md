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

**First suspect: the window copies run on the CPU.** GDI uses the engine only
once a program has used DirectDraw in that boot, because only the HAL builds the
channel
([plan](../plans/nvidia-gt218-gdi-engine.md), choice A). Until then each copied
pixel is read back from the card: 1,970 cycles a pixel on the GT218, against 6
to 26 on the engine, at 16 bpp
([2026-11-15](../decisions/2026-11-15-gt218-write-combining.md)). In that same
run 32 bpp ran entirely on the CPU, after dispbench's own switch to it, and why
was never settled. The reporter's comparison fits either: the boot after a
colour-depth change may not have seen DirectDraw, or the engine declines at 32
bpp.

To check on a card, at 32 bpp on a fresh boot: `V9XGDI /accel` before and after
a DirectDraw program runs. The reporter can do the same by opening DxDiag's
Display tab, running its DirectDraw test, and dragging a window again. If it is
smooth after that, it is the missing channel.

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

## Machines

No Tesla card is online: Avon1's 9500 GT came out on 2026-12-02. Avon1 asked
the reporter on 2026-12-16 to offer their PC through remote help; no answer
yet.
