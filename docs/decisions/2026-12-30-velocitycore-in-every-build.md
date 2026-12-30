# Every build shares the software renderer with the cores VelocityCore offers

2026-12-30. i5-4570 and the Atom N280 netbook, both on the `vbe` package. Builds: the
working tree on `8390715e1`. Evidence:
[velocitycore-every-build-2026-12-30](../probe/velocitycore-every-build-2026-12-30/).

Michael's aim: VelocityCore handles the cores, no number of them is fixed in this driver,
and there is no separate build for it.

## The change

- **The library is in the repository** (`src/velocitycore`, MIT, unchanged) and in every
  `V9XHAL.DLL`, which grows by 18 KB. `V9X_VELOCITYCORE_ROOT` is gone.
- **The number of workers is VelocityCore's answer.** This driver took seven at most; it now
  has room for the library's own maximum, 16. Its panel's limit applies here too.
- **On when VelocityCore is installed.** `VelocityCore=1` was needed. `VelocityCore=0` in
  SYSTEM.INI still turns it off.
- **One pair of limits for small batches**, 100 pixels and 16 a triangle, for 1000 and 128.
- `V9XVC.INI` is written only with VelocityCore there and debug output on.

VelocityCore's driver, `VELCORE.VXD`, is in no package. People install it themselves.

## Measured

Half-Life's mwd5, frames a second. On the i5-4570 in a 400x300 window, VelocityCore 0.1.3;
on the netbook full screen at 640x480, with the 0.1.0 test build it already had.

| i5-4570, one boot (710) | |
|---|---|
| No VelocityCore | 29.8, 29.9 |
| VelocityCore installed, no restart, no setting | 65.2, 66.0 |
| `VelocityCore=0` | 30.0, 29.9 |
| VelocityCore's own limit at 1 worker | 47.7, 47.8 |
| ... at 2 workers | 55.1, 55.2 |

| Netbook, one hyperthread (boot 546) | |
|---|---|
| `VelocityCore=0` | 2.35; the first run gave no figure in 200 s |
| Limits of 1000 and 128 | 2.92, 2.91 |
| Limits of 100 and 16 | 2.95, 2.96 |

- Ballance's menu on the i5-4570 went from 13.7 to 29.6 flips a second. 3DMark 2000's first
  scene ran at 12.5, then 7.9, where one core gave 3.9 and 2.8.
- With VelocityCore running, V9XD32 gives the results it gave without it.
- Without VelocityCore the report file was not touched.
- No worker was lost.

**A hypothesis killed.** The build under test chose the larger limits where every worker is a
hyperthread, from triangles that had lost 4 to 8 % on the netbook in December's first trial.
Half-Life there is no slower with the smaller ones, so the choice was taken out. The two
values were run on both machines through SYSTEM.INI and as the i5-4570's default. The final
build, `21f89e76e`, ran on the i5-4570 (boot 712): 30.1 without VelocityCore, 65.2 and 66.0
with it. It was not run on the netbook.

## Not shown

- More than three workers. The room for 16 is untested, and with many cores each still sets up
  every triangle, so the gain must flatten.
- OpenGL and Glide on the CPU still draw on one core. The sharing is opened by Direct3D.
- No game was played. Windows 95 was not run; the new imports are ones it has.
- A program killed with a scene open, beyond the kills these runs ended 3DMark with.

VelocityCore was removed from the i5-4570 and left on the netbook, where it was. Both have
their own driver back (boots 713 and 547).
