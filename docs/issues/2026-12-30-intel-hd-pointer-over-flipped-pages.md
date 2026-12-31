# HD 4600: no Windows pointer in a flipping program's pages but GDI's, and black beside it there

Date: 2026-12-30. Status: open, cause by reading, no fix tried. By reading the HD 2500
to HD 4600, HD 3000, Ironlake, GM965 and GMA 4500 are all like this; the GMA 900, 950,
3100 and 3150 have a hardware pointer and are not.

i5-4570, HD 4600, build `ptrhide1`, whose Intel half is 1.14.0's:

| `flipblk.c` | GDI's page | Other pages |
|---|---|---|
| 2 pages, pointer still | no pointer in 118 of 118 | none in 119 of 119 |
| 2 pages, moved while drawing | pointer; black beside it in 118 of 118, up to 66 pixels | none in 119 of 119 |
| 2 pages, moved after drawing | pointer, no black; older picture in 114 | none in 119 of 119 |

[Report](../probe/pointer-over-flips-2026-12-30/flipblk-hd4600.txt).

**Cause.** The `intel-gma` package keeps no copy of the desktop and does not tell the
HAL of the pointer, so the HAL draws none into the pages it flips. The DIB Engine draws
in GDI's page itself at each move, whether that page is shown or being drawn, and puts
back what it saved there before the program's new picture.

**Way to fix it.** The hardware pointer: `src/display16/cursor16.c` has it for Gen3, for
monochrome shapes. The later chips have the same kind of overlay plane at other
registers. No page is touched then, and the desktop's pointer stops flickering too.
Coloured pointers would still take the DIB Engine's way.
