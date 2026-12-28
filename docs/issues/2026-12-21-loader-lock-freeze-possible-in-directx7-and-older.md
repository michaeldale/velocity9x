# The Max Payne start-up freeze is still possible in DirectX 7 and older programs

Date: 2026-12-21. Status: open, not seen in any program. Left alone on
purpose (sdz, 2026-12-21) until one shows it.

## The freeze that was fixed

Max Payne (demo 1.02, Direct3D 8) as the first 3D program after a boot
froze the M4800 (mobile HD 4600) on 6 of 9 starts: black screen at
1024x768, only the pointer moving, the power switch the only way out.
Fixed in cab3f722 on `hsw-mobile-perf`; 16 of 16 starts clean after it.

A recorder on the serial port showed the disk, timers and other threads
running, and the game's main thread waiting inside KERNEL32 in
`GetModuleFileNameA`, called by `v9x_d3d_ddi_listed` from GetDriverInfo
right after the mode change. QUARTZ.DLL was being loaded in the game at
that moment.

Inferred, not seen: a DirectDraw callback runs under the Win16 mutex. A
thread loading a DLL holds KERNEL32's loader lock and waits for that
mutex; the callback asks KERNEL32 for a module and waits for the lock.

The fix does this work once a process, at a DirectX 8 or 9 program's
first GetDriverInfo2 (`v9x_d3d_program_prepare`), which comes before the
mode change.

## What remains

A DirectX 7 or older program never sends GetDriverInfo2, so these still
run in later callbacks, where the same wait is possible:

1. `v9x_d3d_place_vidmem_resolve`: `GetModuleHandleA` and
   `GetProcAddress` on DDRAW.DLL, once a boot, in the first CreateSurface
   or logo flip that needs it.
2. `v9x_watch_note`: `LoadLibraryA` of the HAL, once a process, in the
   first CreateSurface.
3. `v9x_d3d_runtime8_loaded`: `GetModuleHandleA` for D3D8.DLL and
   D3D9.DLL, at every query while neither is loaded.
4. `v9x_d3d_program_here`: `GetModuleFileNameA`, SYSTEM.INI and the
   logo's module checks, once a process, at the first query, surface or
   context.

## How to recognise it

- Black screen after a mode change, pointer moving, Ctrl+Alt+Del and
  Alt+Tab dead. The agent stops accepting connections.
- The start-up logo has not appeared: the freeze is before the first
  flip. A freeze after the logo is something else.
- It comes and goes, and running another 3D program first may prevent it.

Do not switch the machine off before recording it. The recorder names the
call; disk logs, stage marks and dozens of cold starts did not. It is kept
outside the repo, on sdz's PC, in
`W98_debug\HD4600M-Perf-20261217\hangrec` (V9XHREC.EXE on the guest,
serlog.ps1 on the host, COM1 at 115200 8N1).

## Proposed change, if it is ever needed

| Item | Change | Risk |
|---|---|---|
| 1 | Look the entries up in DriverInit, before any program runs | Very low |
| 2 | Call `v9x_watch_note` on entering exclusive mode, before the mode change | Low; narrows the window, does not close it |
| 3 | Leave as it is | High if changed, see below |
| 4 | Make the record at the same point as item 2 | Low; the same limit |

Item 3 must not remember a "no". 3DMark 2001 SE and dxdiag open DirectDraw
before they load D3D8.DLL, and lost hardware Direct3D 8 when the level was
decided too early
(2026-12-10-dx8-unavailable-when-ddraw-precedes-d3d8.md).

None of this is written or tested.

## Acceptance

The program that froze starts clean at least 10 times as the first 3D
program after a reset, without the recorder, which makes the freeze
rarer. 3DMark 2000, 3DMark 2001 SE, dxdiag, Max Payne and the release
probes as before.
