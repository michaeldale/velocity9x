# RTX 3080: Max Payne stops for seconds when it takes a picture of the screen

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package. **Status: fixed for Direct3D 8 and 9 programs on every card
whose processor has SSE4.1; measured on this one, boot 143. The owner finds the game
"completely smooth now without pauses".**

The owner reported freezes of a few seconds in Max Payne (Direct3D 8, 1920x1080),
and that the benchmark mod's exploding truck scene shows one. They played it under
`V9XPROF` on boot 142 and saw three: at the start, about 16 s in and about 21 s in.

## What the recording shows

One sample a millisecond of the game's main thread. From 1,006.3 s to 1,008.7 s
2,396 of 2,398 samples are at one instruction, `D3D8.DLL+55853`, called from the
game. The driver is not entered for 2,782 ms. Disassembled, it is the loop of
`IDirect3DDevice8::GetFrontBuffer` that turns a 32-bit screen into A8R8G8B8, one
pixel a turn, from the locked primary. The primary is video memory, so each pixel
is a read across the bus: 1.2 us, 2.4 s for 1920x1080.

It is the only stop of its size in the scene. No wait inside the driver lasts
longer than 231 ms. The owner's other two are not accounted for: the first falls
where the scene loads, and the third within seconds of the one found.

## Measured alone

`V9XFRNT` (`tools\diag\d3d8_front_win32.c`, new) presents a picture of four
colours, calls `GetFrontBuffer`, times it and compares every pixel, three times
with the colours moved on. At 1920x1080x32:

| Boot | Build | Each call | Pixels |
|---|---|---|---|
| [142](../probe/ga102-front-buffer-2027-01-01/boot142-V9XFRNT.txt) | `ga102-gl-1` | 2,420 to 2,423 ms | 230 wrong, taken to be the mouse pointer |
| [143](../probe/ga102-front-buffer-2027-01-01/boot143-V9XFRNT.txt) | `ga102-front-1` | 104 to 110 ms | all right |

The probe hides the pointer since the second run, so that the 230 were the pointer
is not shown by itself.

## The fix

`v9x_front_copy_lock` in `ddhal_core.c`: the page is copied to ordinary memory with
the streaming load (`stream_read.h`, 64 bytes a trip), and the runtime is handed the
copy.

The runtime's lock is told from a DirectDraw program's by its flags. It asks for the
whole surface with `DDLOCK_NOSYSLOCK` (0841h), where the probe's own DirectDraw lock
comes as 0441h. A program that draws a film on the screen through DirectDraw keeps
the real page; the copy would cost it the read each frame. Should one ask the same
way, rows it changed go back at Unlock. The probe's `Draw` row checks the ordinary
DirectDraw lock in a process with Direct3D 8 loaded; nothing has exercised the rows
going back.

A processor without SSE4.1 reads as slowly as before.
