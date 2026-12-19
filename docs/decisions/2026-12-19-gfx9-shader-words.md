# GFX9 shader words: one opcode gone, every other word GCN 3's

Date: 2026-12-19. Phase 4 of
[`../plans/ati-cezanne-gfx9-3d.md`](../plans/ati-cezanne-gfx9-3d.md):
check every instruction `vi_shader.c`, `vi_ps11.c` and `vi_ps20.c` emit
against GFX9 (the Cezanne, GC 9.3) before the Direct3D HAL runs them
there. No hardware run: this is a check against two reference tables
and a host test.

## Sources

AMD's *Vega Instruction Set Architecture* guide is not in the personal
research folders, and was not fetched. Two machine-readable tables stood
in for it:

- Mesa's `src/amd/compiler/aco_opcodes.py` (MIT, `main` on 2026-12-19),
  which gives each instruction one opcode per generation
  (`Opcode(gfx6, gfx7, gfx8, gfx9, gfx10, ...)`, a generation left out
  inheriting the one before). It was read as text by a small parser that
  evaluates each row's `op(...)` the way the file's own `op()` does; the
  file was never imported. The VOPC compares are generated in a loop
  whose rule gives GFX8 and GFX9 the same number
  (`Opcode(gfx6, gfx6, gfx8, gfx8, ...)`).
- LLVM's assembler tests `llvm/test/MC/AMDGPU/gfx9_asm_sopc.s`,
  `gfx9_asm_sopp.s`, `gfx9_asm_vop1.s` and `gfx8_asm_vop1.s` (`main` on
  2026-12-19), for exact words, and `GCNHazardRecognizer.cpp` for wait
  states.

## Result

Every opcode the three emitters use has the same number on GFX8 and
GFX9, except `v_movrels_b32`:

| Encoding | Instructions checked | GFX9 |
|---|---|---|
| VOP1 | v_mov_b32, v_cvt_f32_ubyte0-3, v_rcp/fract/exp/log/rsq/sin/cos_f32 | same |
| VOP1 | **v_movrels_b32 (37h)** | **absent** |
| VOP2 | v_cndmask_b32, v_add/sub/subrev/mul/mul_legacy/min/max/mac_f32, v_lshlrev_b32, v_and_b32, v_add_u32 (GFX9's v_add_co_u32), v_addc_u32 (v_addc_co_u32) | same |
| VOPC | v_cmp(x)_{f,lt,eq,le,gt,ge,neq,tru}_f32, v_cmp_eq_u32 | same |
| VOP3 | v_mad_f32, v_cube{id,sc,tc,ma}_f32, v_cvt_pkrtz_f16_f32 (296h) | same |
| VINTRP | v_interp_p1_f32, v_interp_p2_f32 | same |
| SOP1, SOP2, SOPC, SOPP | s_mov_b32, s_and_saveexec_b64; s_add/sub/addc_u32, s_and/or/xor/andn2_b64; s_cmp_*_u32; s_nop, s_endpgm, s_branch, s_cbranch_*, s_waitcnt | same |
| SMEM | s_load_dword(x2,x4,x8), s_buffer_load_dword(x4) | same |
| MIMG | image_sample, _l, _b, _d | same |
| DS | ds_swizzle_b32 | same |
| FLAT | flat_load_dwordx4, flat_store_dword | same opcode; GFX9's SADDR field differs, already handled by `v9x_vi_shader_tl_vs_gfx9` (2026-12-12) |

aco gives `v_movrels_b32`, `v_movreld_b32` and `v_movrelsd_b32` no GFX9
opcode, and lists GFX9's VOP1 37h as `v_screen_partition_4se_b32`. The
LLVM tests agree word for word: `7E0A6F01` is `v_movrels_b32 v5, v1` in
`gfx8_asm_vop1.s` and `v_screen_partition_4se_b32 v5, v1` in
`gfx9_asm_vop1.s`. On the Cezanne the GFX8 word would have run a
different instruction, not faulted.

The only emitter of it is `vi_ps20.c`'s ps_3_0 `v#[aL]` (an input read
relative to the loop counter). The host model held it to the reference
interpreter, but the model runs GCN 3 rules, so nothing caught it.

## Change

GFX9 reads `v#[aL]` through GPR index mode, which GFX8 also has:
`s_set_gpr_idx_on m0, gpr_idx(SRC0)` (`BF11017C`; LLVM's
`s_set_gpr_idx_on s1, gpr_idx(SRC0)` is `BF110101`, so ssrc1 holds the
mode bits), `v_mov_b32` from the parameter's VGPR, then
`s_set_gpr_idx_off` (`BF9C0000`). M0 already holds 4 aL from the two
`s_add_u32`. GCN 3's `s_nop` before the read is not emitted on GFX9:
`GCNHazardRecognizer` has no hazard between `s_set_gpr_idx_on` and an
indexed VALU (its M0 read hazard covers VINTRP and `s_movrel*` only).

- `vi_ps20.h`: `desc.gfx9`; `d3d_vi.c` sets it on an `ATI_SOC15` engine,
  which nothing selects yet (Phase 5).
- `gcn_sim.c` (the host model): a `gfx9` switch under which VOP1 37h
  stops the model, and `s_set_gpr_idx_on`/`_off` run. While the mode is
  on, only a VGPR `v_mov_b32` is modelled; any other non-SALU word stops
  it.
- `test_vi_ps20.c`: the `v0[aL]` program (loop, rep, inner loop) built
  and run again with GFX9 on, held to the interpreter as before; the
  GFX8 build must contain `v_movrels` and no index-mode word, the GFX9
  build no `v_movrels` and as many `_on` as `_off`; `texldl` on a volume
  also run in GFX9 mode. Disabling the GFX9 branch makes the model stop
  at `7EE86F36`, "v_movrels on GFX9", and the count check fail (watched
  failing, then restored).

Gates: `build-host.ps1` and `run-checks.ps1` green.

## Not checked

- Instruction *semantics* that changed between GFX8 and GFX9 under the
  same number. None is known for the instructions above, but the Vega
  guide was not read to rule it out. The Gouraud, texture and depth
  draws on the card (boots 161-206) ran `v_interp`, `v_cvt_pkrtz`,
  `image_sample`, `exp` and the TL VS's FLAT loads correctly.
- Wait states beyond GPR index mode (for example VALU writing an SGPR
  read by a later VALU's lane select): the GCN 3 rules the emitters
  follow were not compared with GFX9's table.
- The GFX9 `v#[aL]` words on the card: no ps_3_0 program has run on the
  Cezanne, which needs Phase 5.
