# NVIDIA GeForce RTX 3080 (GA102): a 3D driver

Date: 2026-12-27. Status: started. Michael decided the same day: **option
A**, the owner fetches the NVIDIA-signed files and we ship none. Step 0 is
done on the host ([record](../decisions/2026-12-27-ga102-3d-host-step.md)).
Step 1 ran on the card on 2026-12-28 and FECS saved the drawing state
([record](../decisions/2026-12-27-ga102-3d-setup-probe.md)). Step 2 ran
the same day: 2D fills and 3D clears byte-exact
([record](../decisions/2026-12-28-ga102-3d-channel-probe.md)), and so did
Step 3: our shaders, a texture and a Z buffer, no wrong pixel
([record](../decisions/2026-12-28-ga102-3d-triangle-probe.md)). Nothing has
been drawn on the screen. Michael chose Step 4 on 2026-12-28; the
installed driver started the engine the same day
([record](../decisions/2026-12-28-ga102-3d-start-in-driver.md)). A
full-screen DOS box and the week of normal use are still to come. Step 5,
Direct3D 7, started on 2026-12-28 at Michael's word: `V9XD32` passes on the
card, 3DMark 99 runs to its score and FIFA 2000 plays, by its owner's
account: the gate is met, with faults in other games
([issue](../issues/2026-12-28-rtx3080-first-games-faults.md))
([record](../decisions/2026-12-28-ga102-direct3d-7.md)).

Parent: [nvidia-ga102-rtx3080.md](nvidia-ga102-rtx3080.md), whose driver
work stops at 2D. Card: `10DE:2216` in M-Y594FB (remote help, GitHub issue
89). It is the only one we can reach.

## Recommendation

1. If 3D goes ahead, take **option A**: the owner fetches NVIDIA's files,
   and we ship none.
2. Decide in two parts. Steps 1 to 3 stay in a probe and end at a triangle
   on the screen. Look again there, before the larger part.
3. The faults the owner sees today
   ([DOS window and full-screen DOS](../issues/2026-12-27-rtx3080-dos-window-and-full-screen-dos.md))
   are smaller work and help sooner. Do them first.

## Where it stands

Proven on the card, in a probe
([record](../decisions/2026-12-27-ga102-graphics-processors-run.md)):

- NVIDIA's signed files are accepted, and both graphics processors run and
  answer.
- A restart puts the card back as it was.
- A channel we build runs on a copy engine, 10,000 submissions without a
  fault ([record](../decisions/2026-12-27-ga102-copy-engine.md)).

At the time of this plan nothing had been drawn by the 3D engine.

## Decision 1: how the files reach the card

3D needs twelve files from linux-firmware's `nvidia/ga102`, about 350 KB.
Their licence is `LICENCE.nvidia`. What its text says:

| Clause | Says |
|---|---|
| 2.1.1 | a customer may install and use copies on their own computers; names no operating system |
| 2.1.2 | redistribution only for use on operating systems under an OSI-approved licence, files unmodified, licence included |
| 2.1.3 | no reverse engineering; only with NVIDIA processors |
| end | changed only in writing signed by NVIDIA |

Windows 98 is not such an operating system, so 2.1.2 does not cover our
package. This is a reading of the text, not legal advice.

| Option | We ship | Owner does | For | Against |
|---|---|---|---|---|
| **A. Owner fetches the files** | code only | copies twelve files into one folder | rests on 2.1.1; the driver still works in 2D without them | an extra step, on another PC; few owners will do it |
| B. Our tool downloads them | a downloader | clicks once | easiest that does not put the files in our package | who is the "customer" is less clear; our updater speaks plain HTTP only, so it would need TLS on Windows 98 or a tool for a modern PC |
| C. Take them from NVIDIA's Windows driver | an extractor | supplies that driver | owner already has a licence for it | not checked that the files are in it or match; its own licence not read; 2.1.3's reverse-engineering ban is close |
| D. Ask NVIDIA for written permission | nothing until they answer | nothing | the only route to a normal package | may never be answered; can run beside A |
| E. Ship them anyway | everything | nothing | simplest to use | 2.1.2 does not allow it. Not recommended |
| F. No 3D | nothing | nothing | no risk, no work | Direct3D, OpenGL and Glide stay on the CPU |

Two points for A:

- **The loader changes one image in memory.** It writes the chosen
  signature and the region's address into it, as nouveau does. The file on
  disk is not changed. Whether 2.1.3 cares is a question for D or a lawyer.
- **A name and hash check is ours to publish.** The driver can name the
  twelve files, check each one's size and SHA-256, and say which is
  missing, without carrying any of their content.

AMD's microcode, which the driver does carry, is under AMD's own licence
and is not a precedent here.

## Decision 2: whether to start

For: the start-up, which looked like the obstacle, works. The open sources
turn out better than the parent plan thought (below).

Against:

- One card, on an owner's PC, over a relay. Every hang needs them there.
- With option A only an owner who fetches files gains anything.
- It is a new engine from the shader words up. The nearest finished one,
  the GeForce 210's, is about 11,800 lines of driver code, 3,600 of them
  the drawing-state tables, plus its probes and tests.
- The BIOS leaves the clocks, fan and power as they are, and the firmware
  that manages them is not ours to talk to. Speed is unknown.

## What the open sources give

Read and sized 2026-12-27. The parent plan said the shader reference had to
come from Mesa's Vulkan driver. **That was wrong:** Mesa's older driver for
these cards now lists this chip (170h) and its 3D class, in C and C++.

| Part | Source | Lines |
|---|---|---:|
| First drawing state | nouveau `ctxga102.c`, `ctxtu102.c`, `ctxgv100.c`, `ctxgf100.c` | 1,981, most of it older chips' tables |
| Graphics channel | nouveau `fifo/ga102.c`, `fifo/ga100.c` | 677 |
| 3D set-up and state | Mesa `nvc0_screen.c`, `nvc0_state_validate.c`, `nvc0_vbo.c`, `nvc0_tex.c` | 5,139 |
| Shader header | Mesa `nvc0_program.c` | 1,018 |
| Shader words | Mesa `nv50_ir_emit_gv100.cpp` | 2,130 |
| Shader words, second opinion | Mesa NAK `sm70_encode.rs` | 4,923 |
| 3D methods, by name | NVIDIA `clc797.h` | 4,827 |

The two shader sources are independent programs, so a host test can hold
our encoder against both. We need about 20 of the 99 instructions NAK
encodes for fixed-function drawing: move, add, multiply, multiply-add,
minimum/maximum, compare, select, reciprocal, interpolate, texture, kill,
exit. All instructions are 128 bits, and each carries its own wait counts:
the chip does not check that a result is ready. That is the part with no
equivalent in the GeForce 210's encoder.

## Memory comes first

The driver uses the BIOS's 16 MiB, with 14 MiB for DirectDraw. That is not
enough for 3D. By nouveau's formulas:

| Buffer | Bytes | Basis |
|---|---:|---|
| Drawing state | 1,219,328 | the card's own answer |
| Attributes | 7,222,272 | computed for 6 GPCs (measured), 34 TPCs, 3 PPCs a GPC, 2 TPCs a PPC (not measured) |
| Depth culling | 986,112 | the card's own answer |
| Unnamed ("unknown") | 524,288 | nouveau |
| Page pool, bundle | 143,360 | nouveau |

About 10 MB before a screen, a Z buffer or a texture. The card has 10,240
MiB, and its memory at 128 MiB was reached through BAR1, so room exists.
Unknown: how large BAR1 is, what the BIOS keeps above 16 MiB besides the
data found at 010E0000h, and how much address space Windows 98 can spare.

## Steps

Each has a gate. Steps 1 to 3 are a probe; the driver is not touched. The
BIOS image, `/state` and the owner at the screen are the safety net, as in
the start-up runs. No step starts before Decision 1, because each needs the
files on the owner's PC. They are there now for the test the owner agreed
to; more tests need their yes again.

### Step 0: on the host, no card

- Shader encoder and shader header in host-tested C, every instruction
  checked against both Mesa encoders' words.
- Builders for the graphics channel, the state buffers and a first draw.
- The file check of option A.

Gate: host tests pass. This is the only step that needs nobody else, and
it is lost if Step 1 or 2 fails.

### Step 1: finish the graphics set-up

- Read the unit counts, BAR1's size and what lies between 16 and 128 MiB.
- The rest of `gf100_gr_init`: unit maps, depth culling, exceptions on.
- Make the first drawing state (`gf100_grctx_generate`): bind a context,
  play the lists in `NET_img`, have the FECS processor save it, read it
  back.

Gate: FECS saves the state, the image is not empty, no exception is raised,
and the same thing happens twice.

### Step 2: a graphics channel

- The copy engine's channel, on the graphics runlist, with the saved state.
- Bind the 2D class (902Dh) and fill a rectangle, then the 3D class
  (C797h) and clear one.

Gate: both rectangles byte-exact, no pixel outside them, 10,000
submissions, clean stop.

The 2D class would also be the first engine here with raster operations and
colour keys, which the copy engine lacks. That is useful without any
shader.

### Step 3: a triangle

- Two shaders from Step 0's encoder: position and colour through.
- One Gouraud triangle at 32 bpp, then a texture.
- Then Z, which needs a tiled colour buffer: Mesa gives a linear one no Z.
  The GeForce 210 has the same limit. So draw tiled and copy to the linear
  screen, as it does; the copy engine's class can do that copy.

Gate: pixels compared with the software renderer's, as on the GeForce 210.

**Stop here and decide again.** Everything after this is driver work of a
known kind; everything before it could fail for reasons we cannot see.

### Step 4: into the driver

- Move the start-up out of the probe. It runs at the first Direct3D use,
  never at boot, once per Windows start.
- Any missing file, refused signature or timed-out wait leaves the driver
  as it is today, in 2D, with the reason in a log.
- Raise the memory the driver uses, from Step 1's figures.
- Find out what a mode change, a full-screen DOS box and a restart do to a
  running engine. The protected region stays until a restart.

Gate: a week of the owner's normal use with no new fault.

How it is built (2026-12-28):

| Part | Where |
|---|---|
| The whole start-up, no I/O of its own, tested against a model of the card with 29 faults | `ga102_start.c`, `ga102_wpr.c` |
| When it runs, the owner's files, the log | `engines\eng_ga102_3d.c` |
| 16 MiB of video memory at 128 MiB, and 128 KiB of fixed RAM | mini-VDD call `V9XMINI_FN_GA102_3D_MAP` |

- The files go in `V9XGA102` in the Windows folder, under NVIDIA's names in
  linux-firmware (`scrubber.bin`, `ucode_ahesasc.bin` and ten more). Each is
  checked by size and SHA-256 before the card is touched. A missing file may
  be added without a restart.
- What happened is kept in the last page of the mini-VDD's RAM, because the
  32-bit driver unloads with the last DirectDraw program. A start that
  failed, or never ended, is not tried again before a restart.
- `C:\V9XDIAG\V9XGA3D.TXT` holds each stage and the reason of a failure.
- Each later Direct3D context draws one rectangle with each class and
  compares it. That is how a mode change or a DOS box is judged.
- Direct3D reaches the driver on this card only with CPU Direct3D chosen
  (`Direct3D=2`, or the settings page). By default Windows' own software
  Direct3D draws and the start-up never runs.
- The memory for 3D is the 16 MiB above. DirectDraw's heap stays at 14 MiB
  until Step 5 has something to put in more.

### Step 5: Direct3D 7

State, texture formats, blending, fog, alpha test, Z, in a `d3d_ga102.c`
beside `d3d_nv50.c`, sharing the common core. The class header has an alpha
test (12ECh) but no fog, so fog goes in the shader.

Michael started it on 2026-12-28. The design:

- **Drawing goes to tiled copies.** The chip takes no Z buffer beside a
  linear target, so a linear target is drawn in a tiled shadow and copied
  back when something else reads it, as on NV50. Eight colour slots and
  eight Z slots, in video memory above the 16 MiB the CPU sees.
- **A Z buffer is 32-bit float**, or, since boot 43, Z16 when the application
  asked for 16 bits. No stencil in this step.
- **One window for DirectDraw's surfaces** in the graphics channel's page
  table, 112 MiB since 2026-12-30 (64 from boot 52, 16 before). In the mode
  Windows started in it is video memory. In the copied modes, whose surfaces
  are in system memory, it is that memory, up to 256 MiB (64 until
  2027-01-01), page by page; the mini-VDD gives the page numbers.
- **Textures** without mipmaps are read where they lie. Mipmapped and DXT
  ones are copied to tiled chains in a 256 MiB pool (64 until 2027-01-01).
- **Commands, vertices, constants and tables** go through a 2 MiB area in
  eight segments, each with a fence, so a draw does not wait for the last.
- **The chip is offered only when it can draw**: NVIDIA's files are there and
  no start has failed. Otherwise Windows' software Direct3D stays.

| Address, as the channel sees it | What |
|---|---|
| 08200000h, 14 MiB | the work area of Step 4 |
| 0D000000h, 8 x 6 MiB | 16-bit Z slots |
| 10000000h, 8 x 16 MiB | colour slots |
| 18000000h, 8 x 16 MiB | 32-bit Z slots |
| 20000000h, 272 MiB | DirectDraw's surfaces: video memory, or system memory in its first 256 |
| 30000000h, 16 MiB | the screen, beside system memory only |
| 40000000h, 256 MiB | tiled textures |

Gate: `V9XD32`'s rows, 3DMark 99 or 2000, and one game.

### Step 6: the rest, each on its own decision

**OpenGL and Glide ran 2026-12-31**
([record](../decisions/2026-12-31-ga102-opengl-and-glide.md)). DirectX 8 and 9 and
vertices are done too ([plan](nvidia-ga102-dx8-dx9.md)).

As first listed: OpenGL and Glide through the existing layers; textures outside the visible
window; pixel shaders for DirectX 8 and 9; vertex work on the chip.

## Risks

- **A hang on an owner's PC.** Held by the bounded waits, the restart that
  has cleared every run so far, and the owner being there.
- **Heat.** The 3D engine draws far more power than the copy engine, and we
  have no usable temperature reading (its valid bit is not understood).
  Solve that in Step 1. Until then keep runs to seconds.
- **Clocks.** The card may be slow at its start-up speed. We cannot change
  that without more of NVIDIA's firmware.
- **The owner may move on.** They swap cards. Nothing here helps another
  card we have, though another GA102 or a Turing card would share most of
  it.

## Not known

- Whether FECS will save a state from the context we build.
- Whether the 2D class works here as on older cards.
- How much of the drawing-state list the BIOS's own set-up affects.

## Not planned

GSP-RM, ray tracing, compute, video decoding, changing clocks.

## Sources

- nouveau in Linux master and Mesa main, the files named above, read
  2026-12-27. Both MIT-licensed; code taken from them keeps its notice.
- NVIDIA open-gpu-doc `classes/3d/clc797.h`, MIT-style licence.
- linux-firmware `LICENSES/LICENCE.nvidia`.
- [GeForce 210's 3D plan](nvidia-gt218-3d.md), for the order of steps.
