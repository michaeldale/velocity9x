# DOS VESA page flipping on mobile HD 4600

Duke Nukem 3D exposed two issues on a Dell Precision M4800 running Windows 98 SE with Intel graphics (8086:0416). At 800×600 the BIOS advertised 126 additional pages. When Duke selected row 4200, the primary plane showed row 104. At 1024×768, rows 4608 and 5376 likewise wrapped to 512 and 1280. Limiting the page count corrected the vertical jumps. A diagonal piece of the Atomic logo could still disappear when the game reused a page the display was scanning.

## Page count and reuse

The mini-VDD limits the applicable additional-page fields in the BIOS mode information to the number of complete pages that fit in the 4096-row display-origin range. A lower BIOS count is preserved.

| 8-bit packed-pixel VBE mode | Maximum complete pages | Last page starts at row |
| --- | ---: | ---: |
| 101h · 640×480 | 8 | 3360 |
| 103h · 800×600 | 6 | 3000 |
| 105h · 1024×768 | 5 | 3072 |
| 107h · 1280×1024 | 4 | 3072 |

For V86 INT 10h display-start requests, the driver checks full-screen ownership, Pipe A source dimensions, indexed plane format and stride. It observes a complete sequential rotation before requesting retrace flips. If the next page in that rotation might still be visible, it waits for the Pipe A frame counter to advance. The wait is bounded. An unexpected sequence, mode change or timeout discards the prediction. The drawing page is inferred from the rotation because VBE reports display starts only.

## Hardware validation

The same Duke executable and MIDI configuration rendered correctly on the Voodoo4 comparison machine. On the Intel machine, the four-mode fix eliminated the reported vertical jumps, flicker and stutter in Duke. Repeated 800×600 launches were clean, and the tester saw no regressions in the other DOS games tried. In one 800×600 run, 1,326 of 9,091 handled flips needed a wait (14.6%). Every wait observed a frame advance.

## Reproduce the sequence test

Build the probe with NASM, then run it from a writable directory in an already full-screen Windows 98 DOS box. Select 101h, 103h, 105h or 107h at assembly time. For example:

```sh
nasm -f bin -DMODE=0x103 tools/diag/hsw_dos_flips.asm -o RINGCHK.COM
```

The probe returns to text mode and writes SEQCHK.BIN. Its first three little-endian words contain the VBE mode-set status, flip-error count and additional-page count. Three snapshots follow, taken before testing, after twelve irregular requests and after six sequential rotations. Each contains the 16-bit D143h signature and three 32-bit cumulative counters for handled flips, waits and completed waits. Compare consecutive snapshots.

In all four modes the irregular requests added zero handled flips. The sequential runs added 41, 31, 26 and 21 respectively, with zero BIOS errors and all waits completed. Protected-mode VBE entry points and other Intel devices are outside the tested scope.
