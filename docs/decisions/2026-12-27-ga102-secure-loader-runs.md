# The RTX 3080's secure loader runs under Windows 98

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216`, boots 15
and 16, desktop 1920x1080x32. Probe build `fw2`, from a dirty tree: the
sources are those committed with this record.
[Plan](../plans/nvidia-ga102-rtx3080.md), "What 3D would need".
Follows [the first signed file](2026-12-27-ga102-runs-signed-firmware.md).

**Stage 2 of the chain works, on its first run.** The card's secure loader
accepted an image we built, protected it, and prepared the processor that
starts the graphics engine's own. None of those processors has been
started: this is not 3D.

## What ran

`V9XGAFW.EXE /acr`, one run on boot 15, in nouveau's order:

| File | On | Result word | What it left |
|---|---|---|---|
| `nvdec/scrubber` | NVDEC0 | 0, success | memory unlocked, as before |
| `acr/ucode_ahesasc` | SEC2 | 0, success | a protected region, 1FA81Ch / 1FA820h |
| `acr/ucode_asb` | GSP | 0, success | SEC2 prepared |

- **The region is where we asked.** The registers went from "none"
  (1FFFFE00h, 0) to 00080400h and 00080600h: 256 KiB at 128 MiB + 256 KiB,
  which is what nouveau's `ga100_acr_wpr_check` demands before going on.
- **The CPU can no longer read it.** The window read zero before the run;
  after it, reads give BAD0ACxxh values. So the state the loader writes
  into its table could not be read.
- **SEC2 changed as the next step needs.** After the second file its
  control register, 840100h, reads 50h: halted, with bit 6 set, on which
  nouveau's `nvkm_falcon_v1_start` starts it through 840130h. Its security
  state, 840240h, went from 3002h to 7021h; what that value means was not
  looked up.
- The first file halted after 15,756 polls, the second after 3,118.
- The desktop stayed up. The owner watched and saw nothing unusual; the
  mouse was normal.
- **A restart undoes it.** Boot 16, read only: no region, the memory
  locked again, SEC2 as it was.

## The image

`tools/diag/ga102_wpr_image.c` builds it, following
`subdev/acr/ga102.c`: a table, and for FECS, GPCCS and SEC2 a header with
NVIDIA's signature, the program and its start-up data. 2C600h bytes of a
256 KiB region. It is written at 128 MiB, which the
[copy engine survey](2026-12-27-ga102-copy-engine.md) found unused and which
lies below the range the BIOS locks; the loader copies it up by 256 KiB.

SEC2's own program has its own fuse, slot 5 (824150h = 1), not the slot 1
its loader uses. The program reads it from the card.

## Checked before the card

- A second builder, in Python with nouveau's structures as ctypes, gave the
  same sum for each of the 64 pages. It was written by the same reader of
  the same sources, so it could not have shown a misreading of them.
- The whole program ran against a model of the card that uses the VxD's own
  access lists. Four planted faults ended the run where they should. The
  model does not run the VxD's code.
- That review found one real fault: the loader's 128 transfers do not fit
  one op list, and would have ended the run with SEC2 already reset.
- The VxD loaded and refused in a Windows 98 guest without the card.

## The files

As before: NVIDIA's, for the owner's own use on their own PC, not in this
repository or any package, and not disassembled. Eleven more were put
there. The program writes the region's address into the loader's data, as
nouveau does, and a signature into its place.

Evidence, registers only:
[ga102-secure-loader-2026-12-27](../probe/ga102-secure-loader-2026-12-27/).

## Not known

- Whether SEC2's program starts, and then the graphics processors
  ([they do](2026-12-27-ga102-graphics-processors-run.md)).
- Whether a mode change or a game is disturbed while the region exists:
  only the idle desktop was watched.
- Any other card. It was run once, and not repeated.
