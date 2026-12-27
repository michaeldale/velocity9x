# The RTX 3080's graphics processors run under Windows 98

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216`, boots 18
and 19, desktop 1920x1080x32. Probe build `fw3`, from a dirty tree: the
sources are those committed with this record.
[Plan](../plans/nvidia-ga102-rtx3080.md), "What 3D would need".
Follows [the secure loader](2026-12-27-ga102-secure-loader-runs.md).

**Stage 3, the last of the start-up chain, works on its first run.** SEC2's
program answered, loaded the graphics engine's two processors from the
protected region, and both run. FECS then answered three questions.
Nothing was drawn, and there is no 3D driver for this card.

## What ran

`V9XGAFW.EXE /start`, one run on boot 18:

1. The graphics engine reset (PMC 600h bit 12, from the card's own device
   table), then stages 1 and 2 as before, with the same results.
2. SEC2 started through 840130h. Its first message, 64 bytes, named two
   queues of 80h bytes: commands at 01000000h, messages at 01000080h.
3. The start of `gf100_gr_init`: the engine off, four memory registers
   copied to the GPCs, the 604 writes of `gr/NET_img`'s lists 48 to 51.
4. Two commands to SEC2: load FECS, load GPCCS. Both answered with error 0,
   and both processors' control registers went from 10h to 50h.
5. Both started through their 130h registers. FECS set 409800h bit 0,
   nouveau's sign that it is ready.
6. FECS asked for sizes, which only a running program can give:

| Question | Answer |
|---|---|
| a program's drawing state (10h) | 129B00h, 1,219,328 bytes |
| depth culling (16h) | F0C00h, 986,112 bytes |
| performance counters (25h) | FB00h, 64,256 bytes |

409604h reads 0A050006h; nouveau takes its low five bits as the number of
GPCs, here 6.

The desktop stayed up. The owner watched, saw nothing unusual, and the
mouse was normal. Boot 19, read only: no region, the memory locked, SEC2 and
both processors as they were. A restart undoes it all.

## One thing that differs from the reading

After the lists, 40060Ch bit 0 (busy) stayed set for the whole wait of
1,000,000 reads. nouveau's `gf100_gr_wait_idle` would not have waited: it
returns at once if 000200h bit 12 is clear, as it is here (40000000h). The
bit cleared once the two processors ran. The probe records the wait and
goes on.

## What was left out

Against nouveau, before the processors start: everything
`gf100_gr_init` writes after the lists (depth culling, shader maps, which
errors interrupt), and `ga100_mc_init`'s all-ones to 000200h. Neither was
needed for the processors to run. The first will be needed to draw.

## Checked before the card

The program ran against the model of the card, extended with SEC2's queues
and the two processors: seven planted faults each ended the run at its own
step. The model holds our reading of nouveau, not the card. The VxD loaded
and refused in a Windows 98 guest without the card.

No new files went to the PC but the probe itself. NVIDIA's files stay out
of this repository and any package.

Evidence, registers only:
[ga102-graphics-processors-2026-12-27](../probe/ga102-graphics-processors-2026-12-27/).

## What is left before a triangle

None of it started, and the first item is a decision, not work:

- Whether a driver may be built around files an owner fetches.
- The rest of the graphics set-up, and a first "golden" drawing state saved
  by FECS.
- A channel with the 3D class (AMPERE_B) on it, with page tables.
- A shader compiler for this generation, by far the largest part.

## Not known

- Whether a mode change or a game is disturbed while these run: only the
  idle desktop was watched.
- Any other card. It was run once, and not repeated.
