# FirePro W4100 and W7000: 3DMark 2001 SE Image Quality test pictures show late or not at all

Date: 2026-12-04. Status: **open, reported only; may be load time, not
a driver defect.**
Reported on [GitHub issue 15](https://github.com/michaeldale/velocity9x/issues/15)
by lss4, comment of 2026-12-04, on 1.3.0 (`ati` package).

## Seen (reporter's words)

On the W4100 the last two of the four Image Quality tests show no
picture; the first two show theirs late and only briefly. The W7000
shows something similar, most with the last of the four. The reporter
suspects the data takes too long to load. The W9000 was not mentioned.

## Notes

The Image Quality tests render one still frame each at a fixed point of
a demo and show it for a few seconds; a slow load or a slow first frame
leaves less of the display time, so "late and brief" fits a slow load.
"No picture at all" on the W4100 may share a cause with its blank
Advanced Pixel Shader test (`2026-12-04-w4100-aps-blank.md`): both
cases are on the bridge machine.

Not reproduced; not measured. The same V9XTRACE report asked for the
W4100's blank test covers this run too if taken after the full
benchmark.
