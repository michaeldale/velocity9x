# A switch for the debug files and COM1: `DebugOutput=0`

Date: 2026-12-16. Asked for in
[GitHub issue 48](https://github.com/michaeldale/velocity9x/issues/48). On by
default (Michael).

`SYSTEM.INI`, `[Velocity9x]`, `DebugOutput=0`, read once by each part, so it
takes effect at the next start. No key, or any other number, leaves it on.

## What it covers

| Part | How |
|---|---|
| Mini-VDD | reads the key first in `Dynamic_Init`; `V9xMini_Serial_Write` returns |
| 16-bit driver | `debug16.c`: COM1, and the `INTEL*`, `V9XDDH`, `V9XESC` and `V9XHWC` files |
| HAL | `v9x_debug_file` in `ddhal_core.c` opens every engine, shader, clock, fault and frame file |
| OpenGL, Glide 2 and 3, 3DCIF | each log function |

Still written: `V9XBOOT.INI`, `V9XHW.INI`, `V9XMODES.INI` and `V9XN5CLK.INI`,
which the settings page reads, and what a tool is run to write
(`velocity9x\debug_switch.h` has the list). The request was for no files on
`C:\` at all. These stay because the page would otherwise show nothing.

The Intel captures still run. They read hardware into globals that later steps
may use, so only their files are withheld.

`check-tree.ps1` fails on a debug file opened or written past the switch. Both
halves of the rule were tried with a planted violation.

## Measured

Build `3273d640-dirty`: this change before it was committed.

**VMware 26 guest**, with a serial port recording to a file and `C:\V9XDIAG`
moved aside before each start:

| | Files after a start | COM1 | Added by six probe runs |
|---|---|---|---|
| Default | BOOT, HW, MODES, DDH, ESC | 58 bytes | `V9XD7.LOG`, `V9XPS.LOG`, `V9XGL.LOG`, `V9XGLIDE.LOG`; 787 bytes on COM1 |
| `DebugOutput=0` | BOOT, HW, MODES | 1 byte, then 0 on the next start | none but the probes' own files; 0 bytes |

The 1 byte fell between the old session's shutdown, which still had it on, and
the new start. It did not come again. Six of six probe runs pass each time.

**GMA 950 netbook** (boots 429 to 434): seven of seven probe runs pass with it
on and off. With it off, the CRCs of 11 debug files did not change over a
restart. With the line removed, the event, GTT, MMIO and DirectDraw hook files
changed again at the next start. DirectDraw reports 37.5 MB in two heaps both
ways, so the texture pool is mapped with it off.

## Not covered

- COM1 on real hardware: the netbook's port was not recorded.
- 3DCIF and Glide 3 logs, and the other families' engine files: built and held
  by the tree check, not run with it off.
- No settings page box. The line is edited by hand.
- V9XTRACE and Send report still work with it off but have less to send.
