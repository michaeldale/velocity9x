# RTX 3080 3D, Step 1: the graphics set-up probe, written and not yet run

Date: 2026-12-27

Status: **the probe is built and passes on this PC. It has not run on the
card.** Step 1 of [the 3D plan](../plans/nvidia-ga102-3d.md). No driver
package contains any of it.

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

None of this shows that the card accepts the set-up. The model answers as
nouveau's source says a card should.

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
65 degrees. The probe reports the register before and after, so a change
with load would show whether it can be used.

## Not known

- Everything the card decides: whether FECS binds our instance block, saves
  the state, and gives the same one twice. Two states could differ for a
  harmless reason, so the probe lists where they do.
- Which units are switched off. 34 TPCs in 6 GPCs is assumed in the tests,
  not read.
