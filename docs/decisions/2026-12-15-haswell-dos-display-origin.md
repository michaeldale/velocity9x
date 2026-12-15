# A paging DOS program leaves Haswell's plane offset at its last page; the after_mode_set reset clears it

Date: 2026-12-15
Machine: Dell i5-4570, HD 4600 `8086:0412`, Windows 98 SE, desktop
1024x768x16 (stride 840h)
Builds:
- main 6705105a (merged `hsw-gdi-dos`), installed as packages
  `e93063c9-dirty` from the same tree, boot 505.
- The control is boot 506: that set with V9XDISP.DRV alone replaced by a
  build whose `after_mode_set` entry is 0 (build id
  `hsw-noorigin-control`, SHA-256 4A0B0FE9...). It was built from a
  temporary one-line edit that was reverted and not committed.

Evidence: [docs/probe/hsw-dos-origin-2026-12-15](../probe/hsw-dos-origin-2026-12-15/)
Michael allowed DOS programs on this machine for this test.

## Question

GitHub PR 55 (sdz, mobile HD 4600) reports that after a DOS game the
desktop can come back shifted, with stale memory below it. Its fix is
VBE 4F07h to (0,0) after the desktop mode set. Is the fault reproducible
on the desktop HD 4600, and does the reworked fix clear it?

## Method

`V9XPAGE.EXE` (tools\diag\vbe_page_dos.c, new) does what DOOM and Duke
Nukem 3D do:

1. Set VBE mode 111h (640x480x16, linear).
2. Move the display start to the second page with 4F07h (CX=0, DX=480)
   and read it back.
3. Wait three seconds.
4. Set text mode 3, leaving the start where it is.

The test opens an MS-DOS Prompt from Start > Run, presses Alt+Enter, runs
V9XPAGE, and types `exit`. V9XHSWMM's register snapshot is read before
and after the round trip. Before each run, V9XPAGE.TXT was overwritten
with a keyless placeholder.

## Results

| Build | V9XPAGE | PRI_OFFSET_A (701A4h) before | after the return |
|---|---|---|---|
| Control, no reset | PAGED, StartY=480 | 00000000 | **01E00000** (y=480) |
| 6705105a, reset in after_mode_set | PAGED, StartY=480 | 00000000 | 00000000 |

PRI_SURF_A (7019Ch) read 0 and PRI_STRIDE_A 840h in every snapshot. Two
things are shown:

- The VBIOS's 4F02h for the desktop mode does not clear the y offset that
  a DOS program's 4F07h left. Neither does the text mode set in between.
  On the control, Windows came back scanning out from line 480, which
  is PR 55's symptom.
- The hook's 4F07h puts it back to 0.

The machine stayed up through both round trips. The desktop answered the
agent's calls afterwards.

## Killed on the way

The first attempt ran V9XPAGE in a DOS window. There the mode set fails
(`SetModeAx=034F`, function not supported in this mode) and nothing is
paged. The fault needs a full-screen session, as Daniel's games ran.

## Not covered

- Only mode 111h and a y offset were tried. An x offset, other modes and
  a real game were not.
- The "twitchy" image during play that Daniel also describes is a
  different symptom, and this run does not address it.
- The 0416 and 041E rows were not run.
