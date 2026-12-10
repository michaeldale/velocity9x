# Straight-line ps_2_0 as Haswell EU kernels, on the host (step H2)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H2. Gen3's equivalent:
[`2026-12-07-gen3-ps20-straight-line.md`](2026-12-07-gen3-ps20-straight-line.md).

## What was built

`src\chipsets\intel\hsw_ps20.c` (header `intel_hsw_ps20.h`) lowers the
shared instruction list (`v9x_sm_parse`) to a SIMD8 Align1 Gen7.5 pixel
kernel, in the style of `hsw_ps11.c` and with its encoder:

- **Ops:** mov, add, sub, mad, mul, rcp, rsq, dp3, dp4, dp2add, min,
  max, slt, sge, exp, log, frc, cmp, abs; texld and texldp on 2D
  samplers; texkill.
- **Operands:** r0-r11, v0-v1, t0-t7, c0-c31; the negate and abs source
  modifiers; write masks and _sat; oC0.
- **Inputs are interpolated where they are read** (one PLN a component
  read), not up front. Ten attributes of four components would take 40
  of the 128 registers, beside 48 for r0-r11 and 16 for the push
  constants.
- **Samplers:** sampler s is sampler state s and binding table entry
  1 + s, all sixteen.
- **Constants:** a 16-register push block, c_k at dwords 4k to 4k + 3,
  the shader's def over the application's
  (`v9x_intel_hsw_ps20_constants`).
- **The interpreter's rules where the EU differs:**
  - rsq and log take |x|, by the abs source modifier;
  - log of 0 is -FLT_MAX, not the EU's minus infinity, by a sel.ge;
  - sge is the inverse of slt's compare, so NaN gives 1 as !(a < b)
    does;
  - every temporary the program names, and oC0, start at 0.
- **Texkill and fog** as `hsw_ps11.c`: the smallest x, y, z kept, the EOT
  write predicated on it being non-negative; fog blends the saturated
  colour by v1's alpha.
- **Refused** with `V9X_STATUS_UNSUPPORTED`, before any code is made:
  texldb, cube and volume samplers, lrp, pow, nrm, crs, sincos, the
  m#x# macros, oDepth, oC1-oC3, predication, relative addressing, ps_1_x,
  ps_2_x and ps_3_0.

The host EU model (`tests\host\hsw_eu_sim.c`) gains FRC.

The kernel also reports the samplers and attributes it reads, for H4's
binding.

## What was measured

`tests\host\test_intel_hsw_ps20.c` parses each shader with the shared
parser, lowers it, runs it on eight pixels at once in the EU model (one
pixel a channel; barycentrics (p, 0) against planes that give each
attribute exactly), and holds oC0 to the shared reference interpreter
(`d3d_shader9_ref.c`) within 2e-4 relative. Killed pixels must match.

- **Shaders that must match (11, all pass):** arithmetic, scalar and
  comparing (test_i9xx_ps20.c's), abs modifiers with log of 0, texld
  with a dependent read, a masked saturated result and texldp, texkill,
  texkill ignoring w, a partial first write, samplers s3, s9 and s15,
  all ten inputs, and fog after a texture shader and after a texkill.
- **Shaders that must be refused (6, all refused):** texldb, a cube
  sampler, lrp, oDepth, oC1, ps_1_4.
- **Planted bugs, six, each caught:** sge computed as slt; log clamped
  to -1 instead of -FLT_MAX; binding table entry s instead of 1 + s;
  texkill testing w; rsq without |x| (inf against 1.14); oC0 starting
  at 0.5 (the partial-write case).
- `build-host.ps1` and `run-checks.ps1` pass.

## Not measured

- **Anything on the HD 4600.** The kernel is not wired into the HAL
  until H4. That the hardware's PLN, sampler message and predicated EOT
  behave as the model does rests on `hsw_ps11.c`'s card runs, not on
  these kernels.
- **The EU's own precision.** The model computes in IEEE double rounded
  to float (its header says so).
- **Level of detail.** Neither side computes it.
