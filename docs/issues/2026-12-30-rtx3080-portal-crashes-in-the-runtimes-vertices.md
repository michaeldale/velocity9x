# RTX 3080: Portal stops on its blurred loading screen

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080, Windows
98 SE, `nvidia` package, build `ga102-float-1`, boot 96. Reported by the owner,
who saw it the evening before as well. **Status: fixed on
this card the same day: with vertices on the chip Portal reaches its menu
(boot 98, `ga102-vs-2`).**

## What is seen

Portal starts, shows the blurred picture behind its loading panel, and stays
there. The owner had to reset the PC.

## What it is

The game has crashed, and the PC has not. Its full-screen picture stays up and
covers everything, but the agent still answers, and `HL2.EXE` is left with one
thread. The driver's own record has an access violation at `0ED92875`.

The game wrote a crash dump each time. The latest two have the same one:

- `D3D9.DLL+EC294`, reading address 0: `movlps xmm0,[ecx]` with `ecx` 0.
- The call came from `shaderapidx9.dll`, with `stdshader_dx8.dll` in the stack:
  the game draws a panel of its own.

That part of Microsoft's runtime does a draw's vertex work on the processor,
and it reads a stream that has no buffer. Which one, and why, was not looked
into. It is used only because the driver offers no vertex work on the card
([plan, slice 8](../plans/nvidia-ga102-dx8-dx9.md)); a card that does the work
never comes there. So any card here that serves DirectX 9 without it may show
the same. None was tried.

## Not known

- What the game leaves out of that draw.
- Whether Portal runs on any other card here.
