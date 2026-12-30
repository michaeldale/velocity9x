# A locked rectangle of a float texture was somewhere else in memory

Date: 2026-12-30. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), boots 100
to 104. **Status: fixed, in the code every card shares; measured on the RTX
3080, the HD 4600 and the t630. The card stopping once is not explained.**

## Seen

Portal at DirectX level 90, once
[its colours were right](2026-12-30-rtx3080-portal-directx-9-far-too-bright.md),
had walls of red, green, yellow and black blocks
([picture](../probe/ga102-srgb-2026-12-30/portal-boot100.png)).

## Cause

The game keeps its lightmaps in one A16B16G16R16F texture on the card and locks
a small rectangle of it for each surface. Our Lock left the address to
DirectDraw, as it does for every format. DirectDraw makes it from the format's
bit count, and a format that has only a D3DFORMAT code gives none.

V9XD9's new `LockRect9` rows on boot 104: A8R8G8B8 and R5G6B5 right, L16 and all
six float formats wrong
([report](../probe/ga102-srgb-2026-12-30/boot104-V9XD9.txt)). The rectangle's
column made no difference, and the address was not in the texture at all.

So the texture kept what had been in that memory before, part of a face from a
DXT texture, and the game wrote its light over something else.

What the evidence ruled out first: the wall's pixel shader, which the host model
runs as the reference does; its constants, logged on the card; and the copies
between surfaces, of which there are none for this texture.

## Fix

The driver hands out the address itself for L16 and the float formats, whole
surface or rectangle (`v9x_d3d_lock_address`). The same test then found DXT
textures locked by rectangle wrong too; they are handled the same way. All
eleven rows pass on boot 106
([report](../probe/ga102-srgb-2026-12-30/boot106-V9XD9.txt)).

It is in the shared core: every engine that offers one of these formats had the
fault. Two more cards ran the rows the same day, on the driver they had and then
on main `26b595da1`:

| Card | Wrong before | After |
|---|---|---|
| HD 4600 (i5-4570), boots 718 and 719 | L16, DXT1, DXT5, all six float formats | all eleven right |
| GCN (t630), boots 128 and 129 | L16, DXT1, DXT5 | the five it offers right |

The GCN card refuses to create the row's float textures. The rest of V9XD9,
`/hwvs` and V9XD32 has no new failure on either
([reports](../probe/lock-rect-2026-12-30/)). No game was run on them. Evergreen,
the GeForce 210, VMware and the older Intel chips have not run it.

## The card stopped once

On boot 100, before this fix, the engine stopped after about 8,000 frames of
Portal's menu
([record](../probe/ga102-srgb-2026-12-30/boot100-V9XGA3D.txt)): one submission
never finished, with no interrupt and no trap. From then on the picture stood
still and no program got a Direct3D device until Windows was started again.

A second run without the fix did not stop in 25,000 frames, and with it a chamber
ran past 35,000. The game was writing its light data to addresses outside its
texture, which could have done it. That is a guess: where they lay was not
found. A stop now also writes the channel's state and the words it stood at
(`C:\V9XDIAG\V9XGASTK.BIN`).
