# GCN hardware vertex processing, step 2: the record state rides along

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`), Windows 98
SE, DirectX 9.0c, boot 29, `ati` package of build `2054b122`, which holds
the same code as the step 2 commit on main. Step 2 of
[`ati-gcn-hardware-vertex-processing.md`](../plans/ati-gcn-hardware-vertex-processing.md).
Evidence:
[`docs/probe/gcn-hwvp-step2-2026-12-21/`](../probe/gcn-hwvp-step2-2026-12-21/).

## What changed

Every DDI 9 context now gets a `V9X_VP_STATE` (`d3d_vp.h`), allocated in
the creating process's memory as the T&L and state-block stores are. It
holds all sixteen streams, the index buffer, 32 declaration slots with
their elements, and the declaration or FVF in use. Both DP2 sinks feed it
every record run (`v9x_d3d_vp_feed`), but only in the owning process. The
software path's own handling is unchanged, and nothing draws from the
new state yet. At destroy the context logs `vp-summary` (refused records,
declarations with no slot, the valid slots, the current slot) and frees
the state, on the same owner rule.

The record handling is pure, and was host-tested first against Phase 0's
logged sequences: sixteen SETSTREAMSOURCE2 records for one binding, the
FVF-made declaration, two declarations in one run, delete while selected,
FVF selection, re-creation, an unparsable declaration and slot
exhaustion. 41 checks failed against stubs, then passed.

## Measured (boot 29)

- Release probes: V9XD32 at both depths, V9XGLP, V9XGLIDP, V9XR3DP,
  V9XWPRS and V9XFBCMP, all passing.
- V9XD9, the full run: `Result=PASS`, 158 rows passing.
- 3DMark03 at 1920x1080x32 ran to its score, **239**, recorded and not
  compared. The 287 of 2026-12-20 was an earlier build, and no same-build
  run without the state was made.
- Every `vp-summary` V9XD7.LOG kept for the boot shows 0 refused and 0
  without a slot. One context held five valid declarations
  (`decl_valid` 1Fh). There was no `vp-refused` line. The log's per-boot
  cap of 1,000 lines means not every 3DMark03 context's summary was kept.

## Not covered

- The DX8 runtime's CREATEVERTEXSHADER declarations (D3DVSD tokens, not
  D3DVERTEXELEMENT9s) are not parsed. 3DMark 2001 SE and other DX8
  titles will need them before step 4.
- Nothing reads the state yet, so this checks only that keeping it
  breaks nothing and refuses no record the runtime sends.
