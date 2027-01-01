# AquaMark 3 destroys 414,132 surfaces, and each searches two whole tables; the speed of that turns on the driver's layout

Date: 2027-01-01. Measured on the i5-4570 (HD 4600, W9QI5A83), Windows 98 SE, boots 729 to 736,
`VSync=2`, 1024x768x32.

Status: fixed in 1.15 development, at the end; measured on the i5-4570 and the t630.

## Found while checking the upload fix

`6ef290b8a` ([record](2027-01-01-hd4600-dx9-dynamic-texture-writes-slow.md)) against the driver the
PC had before it (main `7d9044766` and later changes, labelled `93bb36ca5-dirty`):

| vsync off | Before | After |
|---|---:|---:|
| 3DMark 2001 SE | 27,340 | 27,375 |
| 3DMark03 | 2,916 | 2,915 |
| AquaMark 3, average | 26.1 fps (4 runs) | 24.3 fps (6 runs) |
| AquaMark 3, chapter 5, terrain | 12.4 fps | 10.0 fps |

The two sets of AquaMark runs do not overlap, over four boots of the newer driver and two of the
older ([every run](../probe/hd4600-aquamark3-2027-01-01/runs.txt)).

## It is not the write combining

The same package with one byte changed in V9XHAL.DLL, a `ret` at the start of `v9x_alias_cover`, so
that DirectDraw's mapping is never typed: 24.66 and 24.50 fps, terrain 10.2 and 10.1. As slow.

The older driver is not the commit's parent. 16 commits lie between, the X1200's command ring among
them. By reading, none of them changes what an HD 4600 does. The parent was not run.

## Where the time goes

V9XPROF over the terrain stretch, as seconds. It sampled about 1,000 times a second on one boot and
290 on the other, so the counts themselves do not compare.

| | Before | After |
|---|---:|---:|
| `v9x_d3d_handles_drop_surface` | 9.4 | 21.7 |
| near `v9x_d3d_exebuf_note`, by its place `v9x_d3d_textures_forget_surface`'s loop | 3.5 | 8.3 |

Every `DestroySurface` runs both. The first reads all 16,384 entries of the handle table, 40 bytes
each, 640 KB; the second all of the texture table. A run destroys 414,132 surfaces, the same number
each time.

So the same searches, the same number of times, take 2.3 times as long. What moved is the code and
the tables' addresses. That this is the reason is an inference: no build with only the layout
changed was made.

## What to do

Find a surface's entries without reading the tables: an index by surface, kept when an entry is
made and freed. It should be worth the 13 s of about 118 they take in the faster driver too, and
end the dependence on layout. The tables are shared by every card, so every card gains.

**For measuring:** two builds can differ by 7 % here with no change to what they do. A comparison
needs a control with the change switched off in the same file.

## Fixed, the same evening

- **The handle table** (`d3d_handles.c`): entries are chained by surface, and a destroy walks one
  chain. The table is one process's, so its chains are too.
- **The texture table** (`d3d_texslot.c`, new): a record's slot is the first free one from a place its
  surface's address gives, and one word for each place keeps how far a record was ever put from it. A
  destroy looks that far. No links, since every process shares this table and one may be interrupted
  by another: an interrupted change leaves a longer look and never a missed record. In the host test
  a look is 8 slots.

### Measured

Boots 737 to 739, `VSync=2`, two runs each. The first two rows are one V9XHAL.DLL with one byte
different, built for the measurement with both ways in it:

| | Average | Terrain |
|---|---:|---:|
| Control: both tables read whole | 23.6, 23.5 | 8.9, 8.8 |
| The same file, looked up | 28.9, 28.7 | 18.9, 18.4 |
| The build committed | 29.0, 29.0 | 18.8, 18.6 |

22 % on the average and twice the speed in terrain, against the control; 11 % and a half against the
fastest build before it. The other chapters are level but for the sixth, 6 % up.

The control reads the tables as both older builds do and is slower than either, a third speed for
the same work. That fits the layout being what moved it.

V9XD9, its `/hwvs` and V9XD32 give the same answer in every row as before (386 rows). `run-checks`
passes. The host tests do tens of thousands of random changes to each table and compare with reading
all of it.

### Not known

- No other card has run it, and every card's driver has it. No game was run.
- DirectX 5 and 6 programs' TextureSwap is covered by the host test alone.
- Seen in the same profile and left: two copies of texels and buffers go a byte at a time
  (`v9x_d3d_texblt_chain`, `v9x_d3d_ddi8_buffer_blt`), some 4 % and 2 % of terrain before this.

## On the t630, the same night

Carrizo R7E, boots 159 and 160, vertical sync as installed, two runs each
([every run](../probe/hd4600-aquamark3-2027-01-01/runs-t630.txt)). Before is GitLab's main
`5d41fa418` with another branch's uncommitted work for the Cezanne; after is the merge of that main
with this fix, `3b4cc4477`.

| | Before | After |
|---|---:|---:|
| Score | 11,652, 11,616 | 11,779, 11,717 |
| Terrain | 9.24, 9.18 fps | 9.41, 9.38 fps |

1 % on the score and 2 % in terrain. Small, and the two sets do not overlap. There was no one-byte
control here. V9XD9 (224 rows), `/hwvs` (88) and V9XD32 (39) pass whole on both.

**Something else has cost the t630 more.** It scored 12,445 on 2026-12-26
([record](../decisions/2026-12-26-gcn-vertex-constant-rows.md)), 6 % over the best of these, and
every chapter is 4 to 7 % down since. One run then, and another 18 minutes later gave 10,803, for a
reason not recorded. Looked into the same night:
[its record](2027-01-01-t630-aquamark3-slower-since-december.md).
