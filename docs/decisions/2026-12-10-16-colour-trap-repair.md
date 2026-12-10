# The 16-colour trap: repaired at logon, not avoided in Enable

Date: 2026-12-10

Step 5a of [the native-modes plan](../plans/display-native-modes.md).
Measured on the 86Box clone `Win98SE-B10-S3b` (ViRGE/DX, `s3` package).
Evidence: [`../probe/mode-trap-repair-2026-12-10/`](../probe/mode-trap-repair-2026-12-10/).

## Why not a fallback inside Enable

The plan proposed that Enable try the last good mode, then the first
published row, when the selected row's mode set fails. Enable cannot do
that. GDI's first call fills GDIINFO (`v9x_fill_gdi_info`, `ddi.c`), which
fixes `dpHorzRes`, `dpVertRes` and `dpBitsPixel` from the selected row
before the hardware is touched. The mode set and the refusals that cause
the trap (stage 8's `stride-disagrees` on M-08VNTK, boot 11) come after,
in the PDEVICE call. Setting another mode there would give GDI one
geometry and the screen another. So the repair is after the fact, at the
next logon.

## Measured: a repair under vga.drv survives a normal restart

The machine notes said Windows rewrites the live mode into the registry at
shutdown (seen with `V9XMSW /set`). If that applied under vga.drv, a
repair written at logon would be undone. `trap-measure.ps1`:

| Step | `HKLM\Config\0001\Display\Settings` | Boot, screen |
|---|---|---|
| Known state | `16` / `800,600` | 93, 800x600, driver enabled |
| Trap written, `reset` | `4` / `640,480` | 94, 640x480 (vga.drv) |
| Repair written under vga.drv, `reboot` (ExitWindowsEx) | `16` / `800,600` kept | 95, 800x600, driver enabled |

The shutdown did not rewrite it. An earlier run of the same script lost its
output; afterwards both values read empty, and whether they were empty
before it is not known. With them empty the driver came up at its first
published row, 640x480x8. That run is not evidence of anything else.

## The repair

- The driver writes `Active=g=WxHxB` in `V9XMODES.INI` after each
  successful Enable (`modes16.c`, from `ddi.c`).
- `V9xSyncModes` (`settings_syncmodes.c`), already run from the `Run`
  key at every logon, asks `v9x_mode_trap_decide` (`src\common\mode_trap.c`,
  host-tested): repair when `HKCC\Display\Settings\BitsPerPixel` is `4`,
  the driver's last `V9XBOOT.INI` `Stage=` is not `enable-ok`, and the
  inventory still publishes `Active=`. It writes `BitsPerPixel` and
  `Resolution` back and counts the repair in `V9xTrapRepairs` on the class
  instance. A 4 bpp setting with the driver's last Enable good is left
  alone (the user's choice). After three repairs with no good Enable
  between, it stops (`Trap=gave-up`). A good Enable clears the count.
- `V9XSYNC.INI` reports `TrapState=`, `TrapStage=` and `Trap=`.

## Measured end to end

`trap-e2e.ps1`, the `s3` package of this tree (`965aa493-dirty`):

| Step | Settings | Driver | `V9XSYNC.INI` |
|---|---|---|---|
| Installed, boot 97 | `16` / `800,600` | `Stage=enable-ok`, `Active=g=800x600x16` | `Trap=none` |
| `Stage=fail-mode-map` and `4` / `640,480` written, `reset`, boot 98 | `16` / `800,600` after logon | not loaded, 640x480 | `TrapState=depth=4 repairs=0`, `Op12=trap-repair 16,800,600`, `Trap=repaired` |
| `reboot`, boot 99 | `16` / `800,600` | `Stage=enable-ok`, 800x600x16 | `TrapState=depth=16 repairs=1`, `Trap=cleared` |

## Not measured

- A real refused Enable. The failure was simulated by writing the stage
  the driver writes (`fail-mode-map`) and the values Windows was seen to
  store on M-08VNTK. That Windows stores them at the failure, and not at
  that boot's shutdown, is not known; the limit of three allows for the
  second.
- The give-up path on a machine, and a real machine at all.
- Whether the repaired boot's first logon in vga.drv shows anything to
  the user: nothing does in this code (no dialog, per the no-modal-UI rule).
