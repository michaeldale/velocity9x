# Software Direct3D: a dotted line along a corner of Ballance's sky

Date: 2026-12-30. Machine: i5-4570, `vbe` package at `347d8083b`, boot 698. Status: open,
cause unknown.
Record: [the first games](../decisions/2026-12-30-software-d3d-first-games.md).
Picture: [sky-corner-hd4600-left-software-right.png](../probe/vbe-first-games-2026-12-30/sky-corner-hd4600-left-software-right.png).

Where two faces of the sky box meet there is a grey, dotted line one pixel wide. It is in
the frames the driver presented, not only in screenshots. The HD 4600 draws the same corner
clean.

Not looked into. Two things would look like this: the bilinear filter reading the far edge
of the texture where the coordinate wraps, or pixels neither face covers. The colour of the
line against the texture's far edge would tell them apart.
