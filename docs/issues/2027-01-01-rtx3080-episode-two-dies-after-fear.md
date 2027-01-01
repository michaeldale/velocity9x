# RTX 3080: Half-Life 2: Episode Two dies while loading when F.E.A.R. was played before it

Date: 2027-01-01. M-Y594FB, desktop 1920x1080x32, both games at 1024x768, Episode Two by the
owner's shortcut (`-steam -game ep2 -appid 420 -dxlevel 90`).

Status: open. Cause unknown. No fix tried.

## Reported

The owner: Episode Two gets stuck at the loading screen before its main menu. They had started F.E.A.R.
first.

## Measured

| Boot | Driver | Before it on that boot | Episode Two |
|---|---|---|---|
| 167 | `ga102-tex-2` | nothing known | menu, drawing |
| 167 | the same | Episode Two | quits at once, no window |
| 167 | the same | the two above | menu with its 3D scene |
| 167 | the same | F.E.A.R. into its first scene, closed by Alt+F4 | 4 frames, then gone |
| 167 | the same | the above | gone after 17 s, no fault reported |
| 168 | `nvidia-dither-1` (boot 163's driver) | F.E.A.R. the same way | 4 frames, then gone |

- It is no wait: the process ends, and the screen is left in 1024x768 with what lay in video memory.
- In both failures after F.E.A.R. the driver counts one DrawPrimitives2 call more than it finished
  (220,085 against 220,084, and 5,017 against 5,016). The process may have ended inside that call.
- The game writes no crash dump, and the agent sees no fault window.
- V9XD9 passes whole right after, on the same boot. The engine record says nothing stopped.

## Ruled out

- The copies of one-level textures (`d9ddc01d5`) and the write-combined mapping (`6ef290b8a`): boot
  168's driver has neither.
- The card or Direct3D being stopped: V9XD9 draws.

## Not known

Whether it needs F.E.A.R., or any game before it: one start straight after Episode Two itself also quit.
Whether a driver older than boot 163's does it: Direct3D 9's queries, the answer to ValidateDevice and the
dithering cap are the day's other changes. Restarting the PC between the two games should avoid it;
boot 167 is the one case seen.
