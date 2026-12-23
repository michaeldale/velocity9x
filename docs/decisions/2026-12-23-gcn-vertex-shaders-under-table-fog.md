# GCN's GPU vertex path ignored table fog, and could run the last device's shader

Date: 2026-12-23. HP t630 (Carrizo), HAL `cae2df91` before (boot 75) and the
fix after (boot 76, SHA-256 `f443f0e8...`, built from a dirty tree that is this
record's commit). Found while looking for
[GTA San Andreas's untextured characters](../issues/2026-12-23-cezanne-gta-sa-characters-untextured.md)
on the Cezanne, which runs the same code.

Evidence: [`../probe/gcn-table-fog-2026-12-23/`](../probe/gcn-table-fog-2026-12-23/).

## Test

`V9XD9 /hwvs` gained eleven rows: a green texture 50 units from the eye,
red fog, no pixel shader. They run on a hardware vertex processing device and
again on a software one, the control, where Microsoft's runtime runs the
shader.

| Row | Expected | Software | Hardware, before | Hardware, after |
|---|---|---|---|---|
| Plain, no fog | green | 00FC00 | 000000 | 00FC00 |
| VtxFull, `oFog` 0, no table | red | F80000 | 000000 | F80000 |
| TabNear, table 100-200, `oFog` 0 | green | 00FC00 | 000000 | 00FC00 |
| TabMid, table 10-110 | 0.6 green | 609800 | 00FC00 | 609800 |
| TabFar, table 10-20, `oFog` 1 | red | F80000 | 000000 | F80000 |
| TabZ, table 0-1 | half | 788000 | 00FC00 | 808000 |
| TabExp, density 0.01 | 0.607 green | 609800 | 00FC00 | 609800 |
| TabExp2, density 0.02 | 0.368 green | A05C00 | 00FC00 | A05C00 |
| Skin, matrix by blend index, as TabNear | green | 00FC00 | **F80000** | 00FC00 |
| FfNear, fixed function, as TabNear | green | 00FC00 | 00FC00 | 00FC00 |
| FfMid, fixed function, as TabMid | 0.6 green | 609800 | 00FC00 | 609800 |

## Two faults

**Table fog.** Under a fog table Direct3D ignores the factor a vertex shader
writes. The GPU path knew nothing of the table: it used `oFog`, or no fog
where the program writes none. A program writing 0 drew solid fog colour
(Skin). The CPU path has always worked the factor per vertex. The translator
now works it after the program, from the position it wrote, by the CPU path's
rule for which depth (`v9x_d3d_fog_table_program`), for shaders and fixed
function alike.

**A stale shader.** The rows that were black used the device's first shader.
Function serials and the constant versions counted from 1 in each device's
state, and the driver's program and code caches tell states apart by address,
which a new device's state often shares with the last one's. So the first
shader ran as the previous device's first, whose colour input this
declaration lacks. The HAL's data is one copy for all processes, so by
reading, one program's shader could also be taken for another's. Both now
come from one count over all states.

The host tests failed first on each: the state made twice in the same
memory, and the fog modes over programs that do and do not write `oFog`.

## Checks

On the t630 after the fix: `V9XD9 /hwvs` 26 of 26, V9XD9 158 of 158, DB3D8
Draw with hardware vertex processing 280 of 280 at 32 bpp. `run-checks.ps1`
passed.

## Not shown

- **That this is GTA's fault.** The colours the owner describes, white or
  yellow by day and black by night, are its fog's, and Skin fails that way.
  The game has not been run on the fix. Answered the same day: it is not.
  The owner saw no change on it; [the next record](2026-12-23-dx9-claims-eye-depth-fog.md).
- **The greyed mip mapping option.** Nothing here explains it.
- `DeclTypes` is 0 in the caps, so the runtime refuses `UBYTE4` elements on a
  hardware vertex processing device. Seen while writing the rows; not
  changed.
