# RTX 3080 3D, Step 1: the graphics set-up runs, and the drawing state is saved

Date: 2026-12-27, run 2026-12-28

Status: **the set-up ran on the card, first time. FECS saved the first
drawing state twice, with no error.** Step 1 of
[the 3D plan](../plans/nvidia-ga102-3d.md). Nothing was drawn, and no
driver package contains any of it.

## Written

| Part | What |
|---|---|
| `ga102_gr.c` | the unit maps, the rest of nouveau's engine set-up, the first drawing state, and NVIDIA's five lists as steps |
| `V9XGAFW /look` | the units present, BAR1's size, interrupts allowed, and how much of the memory from 16 to 144 MiB is not zero. Writes nothing to the card |
| `V9XGAFW /setup` | everything `/start` does, the full set-up, then the drawing state made and saved twice and compared |
| `GAFW.VXD` | a masked write, a register copy, a memory fill, a memory look, and a wait that gives up for its whole list |

`/setup` writes video memory from 130 to 144 MiB, which it clears first.
The driver stays inside the first 16 MiB. As with `/start`, it is once a
boot and wants a restart afterwards.

## Checked, and against what

**The steps.** nouveau's own functions, compiled unchanged, against ours on
3,000 random unit maps with random starting registers: every write in the
same order with the same value, 23.6 million writes and waits. Six errors
were planted in our code to see whether this notices. One did not compile
into a change, three were caught, and two passed on 40 maps:

- a slightly different weight in the shader numbering (1,023 for 1,024),
  which gave the same numbering on those maps;
- reading 502C90h for 502C94h. Both hold the same value by then.

**The whole run.** The probe against a model of the card. The model recorded
what the probe wrote, and nouveau's functions on the same registers gave the
same: 454 for the set-up, 7,715 for each of the two states. Eleven faults
planted in the model for `/setup`, and the seven older ones for `/start`,
each ended in the result that names them, or in a report that the two states
differ.

**The VxD.** Its assembled code in a simulator: both ends of every window,
400 random masked writes and copies, the fill and the look at both ends of
their range, and 130 requests it must refuse.

None of this showed that the card accepts the set-up. The model answers as
nouveau's source says a card should. The runs below are the evidence.

## The look, on the card

M-Y594FB, boot 28, 2026-12-28, build `1f6d985d`, desktop 1920x1080x32. It
writes nothing to the card.

- **Units.** 34 TPCs in 6 GPCs, as assumed: 5, 5, 6, 6, 6, 6. Three PPCs in
  each. The two short GPCs lack different units: masks 09h, 12h, 04h and
  01h, 0Ah, 14h. The attribute buffer comes to 7,222,272 bytes.
- **BAR1.** Its control register gives 256 MiB, as inferred before.
- **Interrupts.** The top and all sixteen leaves allow none.
- **Memory.** One dword in every 16 bytes from 16 to 144 MiB: 28 are not
  zero, all in MiB 16. The set-up's 130 to 144 MiB is readable and zero.
- **Before the set-up** the engine reports no interrupt, trap or error.

## The set-up, on the card

Same boot, the owner at the PC. `/setup`, once, 5.5 seconds. The owner saw
nothing change on the screen.

- The start-up chain ran as on boot 18, then all 454 steps of the set-up.
- FECS took our context both times (409800h read 10h) and saved it both
  times (1h). No wait timed out and no list entry stuck.
- After each state no interrupt, trap, data error or GPC trap was set, and
  every unit's error register read as before the run.
- Each state: 1,219,328 bytes, 27,042 of its 304,832 dwords not zero, the
  last at 128708h.

**The two differ in 71 dwords.** `/keep`, added after the run, copied both
states to files in the same boot. The differences:

| Count | Where | What |
|---|---|---|
| 3 | D0h, F0h, F4h of the header | 1 in the first, 2 in the second |
| 34 | one for each TPC | lower in the second, by one amount for all TPCs of a GPC and a different one for each GPC |
| 34 | one for each TPC, F78h later | no pattern seen |

34 is the number of TPCs, so the last two rows read as counters or similar
that run on by themselves. That is an inference: no source we have names
them. The plan's gate asked for "the same thing twice"; taken as every
dword it fails, taken as everything but these it passes.

**The restart afterwards: Windows came up, the network did not.** After
`v9xctl reset` at 13:42 UTC the PC never checked in. The owner reports that
it reached the desktop normally, with nothing unusual on the screen, but
the LAN connection was down; they switched it off and on, and it came back.
Why the network was down is not known. It had survived earlier resets,
the one after `/start` among them.

`/look` on boot 31, after that power-off, equals the look before the
set-up in every register but the temperature (40004130h) and the fault
registers, whose status says not valid both times. The memory from 130 to
144 MiB is zero again. As the PC was powered off in between, this does not
show that a reset alone clears it.

**The memory fault it reports is ours.** B83080h to B83094h show a valid
fault at 08040000h, before the first state and unchanged after both. The
look, before the chain ran, showed none valid. That is the start of the protected
region, which `/acr` reads on purpose to see that the CPU cannot
(BAD0ACF2h came back).

The states stay out of the repository: they are made by NVIDIA's lists and
programs. Evidence, registers and the list of differences only:
[ga102-3d-setup-2026-12-28](../probe/ga102-3d-setup-2026-12-28/).

## Differences from nouveau, on purpose

- Its zero-bandwidth-clear tables are left out. Only compressed surfaces
  use them.
- It waits for idle only while 000200h bit 12 is set, which reads clear on
  this card. We wait, count the timeouts, and stop waiting after three.
- It answers the engine's interrupt. Nothing in Windows 98 does, so the run
  ends before anything is loaded if the chip would deliver it.
- A bundle the engine never takes ends the run. nouveau goes on.
- A PPC switched off between two others: nouveau's loops count past it
  wrongly, ours do not. Only the host test covers this.

## Temperature

020460h read 40004148h on the last run. nouveau calls a reading valid when
bit 29 is set, and it is clear; bit 30 says "shadowed". The field would be
65 degrees. Across the run it went 40004228h, 40004248h, 40004248h,
40004230h, about 66 degrees if the field is one. A load of seconds is too
short to show whether it can be used.

## Not known

- Whether a channel using a copy of this state draws: Step 2 and 3.
- What the 68 changing dwords are, and whether a copied state needs them
  cleared. nouveau copies the whole state as it was saved.
