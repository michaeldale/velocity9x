# R3E (Mullins, `1002:9854`): DirectX 9, 25 and 26 December 2026

M-JJN1ZZ through remote help. Read with
[the record](../../decisions/2026-12-26-mullins-directx9.md).

- `V9XD9.TXT`, `v9xd32-*`, `glp-*`, `glidp-*`, `r3dp-*`, `wprs-*`,
  `fbcmp-*`, `cards-*`: boot 71, the first DirectX 9 build.
- `3dmark2001/`: boot 71's snapshots, score and first frames; `frames-2.png`
  is boot 72, every 1,150th flip.
- `3dmark03/`: boot 71.
- `clear-refusals/`: `marks-boot73.txt` is every refused clear and failed
  engine start in `V9XD7.LOG` (the log is appended to, so its first eight
  refusals are boot 72's). `mark-validate`: fence, sequence, `RB_RPTR`,
  `STATUS_REG`. `mark-validate2`: `SRBM_STATUS2`, `F32_CNTL`, `RB_CNTL`,
  heap address. The marks were in that build only.
- `local-r7-250/`, `local-t630/`: the regression runs of the same source.
