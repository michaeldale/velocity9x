# The HAL's crash recorder calls a program's dead exception filter, and loops

Date: 2027-01-01. Status: fixed in `4982c4a13`, measured on the HP t630; the game not run with it.

## Reported

The owner of M-VEYK4N (Cezanne, `1002:1638`), on `07b61abbe`: Need for Speed Porsche crashes at
1024x768 in 32 bpp, after about five minutes, at a random moment, always on the same map. Windows shows a page
fault of `PORSCHE` in `KERNEL32.DLL` at `bff7cae5`. Alt+Tab works after it.

## What the files say

- Windows' message: `ESP=00820000`, the last byte of the thread's stack. On that stack is the
  address of the HAL's text `C:\V9XDIAG\V9XTRACE.INI`: the recorder was opening its file when the
  stack ran out. (Addresses by a rebuild of `07b61abbe`.)
- `V9XTRACE.INI` holds six fault contexts, five at `7FC39E61`, one in KERNEL32. In the first,
  `ESI` is `7FC39E61` too and the top of the stack is `B040A655`, in the HAL.

## Cause

`v9x_watch_filter` (`src\display32\ddhal_watch.c`) writes its report and then calls the filter the
program had set, `local->chained`, without looking whether it is still there. `7FC39E61` is that
filter, and jumping to it faults. That it belonged to a DLL the game has unloaded since is inferred. The
fault inside the filter brings Windows back to the same filter, each time deeper in the stack.

Each round writes the report anew, so **the first fault, the game's own, is lost**. Why the game
crashes is unknown, and so is whether the driver has a part in it.

## What a fix needs

Ask `IsBadCodePtr` before the call, and when a fault comes while the filter is already at work in that
thread, record nothing and pass it on. Then have the owner reproduce it.

## Fixed (2027-01-01)

`DEADFLT` (`deadflt.c`) loads the HAL, sets a filter and reads address 10h. On the t630:

| The program's filter | Before | `4982c4a13` |
|---|---|---|
| none | right fault, one context | the same |
| there | called once, right fault | the same |
| its memory freed | never ended; the report named the filter's address | ends; right fault, one context |

The release checks change no verdict there. The owner has not reproduced the game's crash with it yet, so
that one stays unexplained.

On M-VEYK4N with `68abe683a` the owner made the game crash again. The report names C0000005 at `56679B97`, not in
the HAL. **That is the second fault, not the first.** Under it on the stack are C0000005 and `005A2263`, and that
address in the game is the one behind its call of `ExitProcess`: its start-up code had caught a crash and was ending
the program with the crash's code, and a library faulted as it was taken down. The recorder began its file anew for
it.

## The first report stays (`ce1bf6109`)

A program's later faults now go below its first, as `[Velocity9xLaterFault]`. `DEADFLT /twic` faults twice: one
report before, both after, the first on top. The other three cases are as in the table. No release check verdict
changed on the HD 5450 and the t630. The owner is to make the game crash once more with it.

Files: [`../probe/nfs-porsche-veyk4n-2027-01-01/`](../probe/nfs-porsche-veyk4n-2027-01-01/).

Added later that day: Need for Speed Porsche's own first fault is known. A small debugger caught it, as the
game handles it itself ([record](2027-01-01-nfs-porsche-reads-above-the-back-buffer.md)).
