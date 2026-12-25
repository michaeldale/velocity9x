# Radeon R3E (M-JJN1ZZ): stopped when the mouse was unplugged, and did not come back from a reset

Date: 2026-12-25. Status: **open, cause unknown.** No fault record for any of
the three.

Machine: M-JJN1ZZ (W9QI0DA2, AMD GX-412HC, Radeon R3E `1002:9854`), `ati`.

| When (UTC) | What | Driver | Source |
|---|---|---|---|
| 24 Dec, before 09:06 | "it did crash when I disconnected the mouse I think" | 1.11.0 | owner, chat |
| 25 Dec, 00:14 | "restarting, activity icon hang up" | 1.11.0 | owner, chat |
| 25 Dec, 07:58 | reset over the agent to install `7e4b0306-tex`; offline for three hours | 1.11.0 going down | relay |

## The reset

The PC was back at about 11:05 on boot 69, one boot after the 68 it was reset
from. The new set was installed (hashes match), `V9XBOOT.INI` reads
`Stage=enable-ok` and `V9XHW.INI` `MullinsEngine=engine`. The staged files were
gone, so the renames had been done.

So the new driver starts, and it is not what kept the PC down on this boot. Only
one boot was counted, so either the PC never got past its BIOS after the reset,
or it stopped in Windows before the agent counted the boot. The logs cannot tell
these apart. The owner has not said what the screen showed or whether they
power-cycled it. The PC has failed to return from a reset before: an earlier
chat asks for a power-cycle for the same reason.

A second reset the same day, at about 11:37 to install `7e4b0306-both`, was
normal: back in about two minutes on boot 70, nothing changed on the machine
in between that we know of. So the reset does not fail every time.

## Next

Ask what was on the screen. Nothing else is worth running for it: the mouse
unplug needs someone at the PC.
