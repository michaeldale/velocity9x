# GCN, 3DMark03 on the t630: in-place drawing for ps_1_1, and what still holds the score

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`, 6 CUs,
GPU pinned at level 4, 480 MHz: `V9XCZCLK.TXT` `Level=4`), Windows 98
SE, DirectX 9.0c, boots 33 and 34. Follows
[step 3 wired](2026-12-21-gcn-hwvp-step3-fetch-wired.md). Evidence:
[`docs/probe/gcn-ps11-in-place-2026-12-21/`](../probe/gcn-ps11-in-place-2026-12-21/).

## Why

Michael asked what we lack in speed. Native drivers put the R7E's class
around 20,000 in 3DMark03:
- the nearest published run, a Kaveri R7 with the same 384 shaders at
  720 MHz, scored 21,807 on HWBOT (overclocked, user-submitted);
- the R7E itself is 6 CUs at 200-626 MHz (TechPowerUp).

We score 277-292. He asked for the gap to be fixed.

## Profile, boot 33 (build 8a7d763a, in-place PS 2.0/3.0 draws on)

V9XPROF over 3DMark03, resolved against that build's map. The HAL takes
55.1 % of the main thread over the run, KERNEL32 20.6 % and D3D9.DLL
4.5 %.

| Window | What dominates |
|---|---|
| 140-200 s | HAL about 50 %, KERNEL32 about 30 %; no one HAL function above 6.3 % |
| 360-440 s | HAL 85-88 %: `ps_wide_vertex` 14.9 %, its helpers (`ps_env` bucket) 10.6 %, `dp2_fvf_color` 6.7 %, the d3d_ps11 bucket 8.1 % |
| 620-640 s | HAL: `eg_scanout_live` 52.2 %, the `eg_mc_seq_start` bucket 24.5 %, `eg_flip_pending` 7.1 % |
| 700-720 s | HAL 93 %: the d3d_vi head statics 20.1 %, `dp2_flush_pending` 13.3 %, `ps9_wide_vertex` 12.7 %, `sm_parse` bucket 11.4 % |

**360-440 s.** These are `d3d_ps.c`'s PS 1.x wide vertex. 3DMark03 draws
its game tests with ps_1_1, which stayed on the 1.1 table and the CPU
conversion, so step 3 had not reached them.

**620-640 s.** The CPU is polling scanout around flips: the frame waits
on the GPU there. Which test runs in that window was not identified.

## Change: ps_1_1 to the 2.0 table, on in-place engines only

A DDI 9 context now files a ps_1_1 shader in the 2.0 table when the
engine has `draw_shader9_fetch` (GCN GFX8 and GFX9), so its draws go in
place. Everywhere else it stays as before:
- DDI 8 (3DMark 2001 SE and other DX8 titles) is unchanged;
- every other engine is unchanged;
- ps_1_0 is unchanged: `vi_ps20.c` refuses it.

`vi_ps20.c` runs ps_1_1 and is tested on it in the GCN model
(`test_vi_ps20.c`'s ps11 cases), and the DX9 shader core matches the
1.1 path pixel for pixel on the whole 1.1 corpus
(`test_d3d_shader9_ps11.c`).

## Measured, boot 34 (branch build 7113731f, this code)

- The release probes all pass. V9XD9 passes all 158 rows. No
  `ps9-refused` line.
- 3DMark03 ran to its score, **292**, recorded and not compared.
- Running totals for the boot, against boot 33's:

| | Boot 33 | Boot 34 |
|---|---:|---:|
| Draws in place | 112,599 | 340,507 |
| Declined (plan, split or engine) | 5,640 | 12,799 |
| Left to the CPU for a z off [0, 1] | 33,189 | 112,344 |

## What the evidence says about the gap

- **Per-vertex conversion is not what holds the score.** Tripling the
  in-place draws moved the score from 277 to 292: one run each, inside
  what nobody has measured as the noise.
- **The GPU clock is 77 % of its top** (480 of 626 MHz), chosen for
  stability on 2026-12-13. That accounts for at most a quarter, not a
  factor of sixty.
- **Not measured, and needed before a fix that moves the score:**
  - where the GPU's time goes in the GPU-bound tests: Pixel Shader 2.0
    at 2.5 fps (2026-12-20), and the 620-640 s window here;
  - the per-draw CPU cost that remains: state packets, the per-draw copy
    of shader code and constants, `dp2_flush_pending`;
  - KERNEL32's 20-30 %, unresolved since the 2026-11-18 profile;
  - 112,344 draws still go to the CPU for depth, which the plan's step 5
    (GPU clipping) would take.
- No 3DMark03 frame was checked by eye on either boot.

## Sources

- HWBOT 3DMark03, Radeon R7 384 shaders, 21,807:
  https://hwbot.org/benchmarks/3dmark03/submissions/5700700
- TechPowerUp, Radeon R7E:
  https://techpowerup.com/gpu-specs/radeon-r7e-mobile-graphics.c4041

## Correction (later on 2026-12-21)

Indexed in-place draws (strips, fans, indexed lists) drew nothing on
the builds measured here: the fetch draw never set the index buffer's
high address. Its 3DMark03 scores and in-place counts are of a driver
missing those draws. V9XD9 passed because its shader rows are lists. Found
and fixed in [the GPU-side record](2026-12-21-gcn-gpu-side-measured.md).
