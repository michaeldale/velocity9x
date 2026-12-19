# About one reset in ten leaves the 4570's multimedia timer dead: 3DMark03 says "Timer hardware not found"

Date: 2026-12-19

## Why

3DMark03 on the i5-4570 (HD 4600, Windows 98 SE) sometimes stops before
its menu with its own "Timer hardware not found" and exits at OK:
- boot 425 on 8 Dec, with the R7 250
  (`2026-12-08-1.4.0-release-checks.md`);
- boots 527, 530, 531, 532 and 539 on 18 and 19 Dec, with the HD 4600
  (`2026-12-18-ps9-gather-cache.md`).

Each time it was first read as something else: the driver set, then the
vertex cache, then VelocityCore. This record is what measurement on
19 Dec showed.

## What 3DMark03 checks

From VelocityCore's disassembly of `3DMark03.exe` 3.6.x (its
`docs/issues/2026-12-19-3dmark03-timer-hardware-not-found.md`):

- The message is `MO::Exception_NoTimerHardware`.
- `MO::Timer` raises it when `QueryPerformanceFrequency` fails (mode 2),
  or when `timeBeginPeriod(1)` does not return 0 (mode 1). Nearly every
  timer it makes uses mode 1.
- `QueryPerformanceFrequency` read 1,193,180 Hz on failing boot 425, so
  the failure is `timeBeginPeriod(1)`.

## Method

`VCPERIOD.EXE`, a small tool from the VelocityCore project, uses no
VelocityCore code:
- it calls `timeBeginPeriod(1)` up to 1000 times, then ends what it was
  granted;
- it calls `timeGetDevCaps` and times `timeGetTime` against a 200 ms
  sleep;
- it ends its log line with a verdict: "timer works", "used up" or "timer
  not answering".

A working Windows 98 SE grants 255 periods and then refuses with 97
(`TIMERR_NOCANDO`). A period that a program does not end, because it
forgot or was killed, stays taken until Windows restarts. That is the
"used up" case.

It ran on the 4570 first after each boot, before anything else, and
between programs on some boots. Restarts were the agent's `reset` (a
hard reset through port CF9h) unless marked as a power cycle.
Driver: the intel-gma set of the local measurement branch
`velocitycore-trial`, as on boot 535.

## Measured

**Nothing used up periods.** V9XD9, 3DMark 2000 and 3DMark03, open at
their menus, at their scores and after closing, left all 255 periods
every time (boots 538, 540, 546). So did a 3DMark 2000 and a 3DMark03
killed by the agent (boot 535).

**A dead timer from the first reading after some resets.** The line on
those boots:

    0 of 1000 granted, refusal 4199992; timeGetDevCaps 0,
    periods 8 to 4200245 ms; timeGetTime moved 200 ms in 200;
    timer not answering

- `timeBeginPeriod` returns junk, not 97. The number is an address inside
  the program, left over from the call.
- `timeGetDevCaps` reports success, with junk periods.
- `timeGetTime` advances normally.
- On such a boot 3DMark03 shows "Timer hardware not found" (boot 539).
  3DMark 2000 hung the machine (boot 537): ping still answered, but the
  agent did not, until a power cycle.

**How often, and that VelocityCore is not needed:**

| Boot | Came from | VelocityCore driver | Timer |
|---|---|---|---|
| 537 | `reset` | loaded | dead |
| 538 | power cycle | loaded | works |
| 539 | `reset` | loaded, its `Off=1` set | dead |
| 540, 541 | `reset` | removed | works |
| 542-551 | `reset` (547b, 548: a power cycle, then a `reset`) | loaded | works |
| 552 | `reset` | loaded | dead |
| 553-559 | `reset` | device disabled, driver not loaded | works |
| 560 | `reset` | device disabled, driver not loaded | dead |
| 561 | `reset` from 560 | loaded | works |

- Boot 560 broke with VelocityCore's device disabled (problem 22) and
  its driver not loaded (its setup tool: "Windows has not loaded the
  driver").
- Boot 425 broke on 8 Dec, before VelocityCore existed.
- So the failure is the 4570's, or this Windows install's, own behaviour
  after a `reset`.
- **How often:** 2 of the 20 resets in a row from boot 541 to 561 (552,
  560). Counting 537 and 539 as well, 4 of 24.

**Devices look normal on a dead boot.** Every devnode's live status and
problem code under `HKEY_DYN_DATA\Config Manager\Enum` was dumped on good
boot 541 and on dead boots 552 and 560. They are identical, apart from
VelocityCore's own devnode, which 541 did not have. That includes the
system timer (`*PNP0100`), PIC, DMA, RTC and the motherboard resources.
SYSTEM.INI was byte-identical on good and dead boots.

**Another reset or a power cycle clears it** (561, 538). Three dead
boots in a row (530 to 532) were bad luck, not a state that sticks.

## Practice on the 4570

- **Check first.** After a `reset`, and before a benchmark whose result
  matters, check the timer. VCPERIOD's verdict does it; so does a
  3DMark03 start that reaches its menu.
- **"Timer hardware not found" is not a driver failure.** Reset again and
  rerun; do not count the message against the build under test.
- **Never start 3DMark 2000 on a dead-timer boot.** It can hang the
  machine until someone power-cycles it.

## Not known

- What breaks the timer. Every dead boot so far followed an agent
  `reset`, none a power cycle. With one power cycle tested (538), that is
  not evidence that power cycles are safe.
- Whether MMSYSTEM.DLL and TIMER.DRV were loaded on dead boots: the agent
  cannot list 16-bit modules.
- Whether other machines do it. The netbook gave 255 on every boot
  VelocityCore checked there.
- Boot 528's loss of the network (18 Dec) was not reproduced.

## Evidence

On GitLab, branch `velocitycore-trial`:
- the full series, logs and devnode dumps:
  `docs/decisions/2026-12-19-4570-timer-breaks-after-reset-with-velocitycore.md`
  (its file name keeps the first, disproved reading) and
  `docs/probe/velocitycore-4570-2026-12-19-timer/`;
- commits 48a7e18e and 0b0380f1.
