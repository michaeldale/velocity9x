# Cezanne: GTA San Andreas crashed once after a long session

Date: 2026-12-29. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open. Seen twice by the owner's account, one recorded; cause unknown,
not reproduced.

## Reported

By the owner in the remote-help chat, 2026-12-29 00:51 UTC, on 1.13.0: an
error window "after a long playsession". How long is not known; asked. The
same message says the black buildings are gone and everyone is visible.

## The fault

The owner saved the window's text. Translated from German: "GTA_SA caused an
invalid page fault in module GTA_SA.EXE at 017f:007f18cf".

    EAX=00020000 EBX=00000000 ECX=00000178 EDX=05abe0c0
    ESI=087c97b8 EDI=00b64200 EBP=02466088 ESP=019ffb7c
    Bytes at CS:EIP: 8b 7e 0c 25 00 00 02 00 85 c3 74 12 8b 44 24 14

`8b 7e 0c` is `mov edi, [esi+0Ch]`: the game read through ESI, `087c97b8`,
and that address was not readable.

The HAL's fault log holds the same fault, with the same registers:

- HAL build `15281c5e8`, 1920x1440 at 32 bpp.
- No engine FIFO timeout, idle timeout or reset.
- Its last recorded call into the HAL had returned. The ring ends in
  ordinary page flips.

## What this does not say

The faulting code is the game's, and no driver call was open. That does not
clear the driver: a bad pointer can be left by something that happened
earlier, a failed allocation among them. Neither file says where ESI came
from. No V9XTRACE snapshot of the session was found, so the state of video
memory and of the texture table at the crash is not known.

Files: [`../probe/cezanne-gta-sa-crash-2026-12-29/`](../probe/cezanne-gta-sa-crash-2026-12-29/).

## Open

- Whether it comes again, after how long, and at the same address. The owner
  was asked to copy the text again.
- If it does: V9XTRACE from `C:\WINDOWS\SYSTEM` before a restart.

## 2026-12-29, later: seen before 1.13.0 too

The owner: "I got this message in GTA once before the fix. But it's very
rare." They suspect the heap. So 1.13.0's larger texture table did not bring
it, if it is the same fault; the earlier message's address was not kept.
