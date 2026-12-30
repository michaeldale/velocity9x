# VelocityCore's library

What a program links to run code on the processor cores VelocityCore starts and
Windows 9x leaves idle. It is part of [VelocityCore](https://github.com/michaeldale/velocitycore),
under its [MIT licence](LICENSE), and is compiled into `V9XHAL.DLL` for
[`d3d_soft_rows.c`](../display32/d3d/d3d_soft_rows.c).

**Carried unchanged from commit 82d5224 (0.1.4 in development; the same as
0.1.3's library).** Change it there, then copy it here:

| Here | There |
|---|---|
| `velcore.c`, `cpu.h` | `src/lib/` |
| `include/velocitycore/*.h` | `include/velocitycore/`, the six `velcore.c` includes |

`scripts/build-ddraw-hal-dll.ps1` compiles it with VelocityCore's own flags.

VelocityCore's driver, `VELCORE.VXD`, is not here and is in no Velocity9x
package. Without it the library reports no workers. Interface version 1 is
frozen, so this copy works with later drivers.
