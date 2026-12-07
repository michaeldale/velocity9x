@ECHO OFF
REM 440 Hz tone, 20 s. ~0-6 s as WDMHDA sets it (tag 5); ~7-13 s on tag 1
REM (Linux) with converter 08h; ~14-20 s back on tag 5, restored while the
REM stream still runs, since WDMHDA keeps its tag between streams and
REM hangs at the next open otherwise (2026-12-06, boot 55).
START C:\WINDOWS\SNDREC32.EXE /play /close C:\V9XDIAG\TONE440.WAV
CD C:\V9XDIAG\RNAU
V9XRNHD.EXE
COPY C:\V9XDIAG\V9XRNHD.INI C:\V9XDIAG\RNHDT5A.INI
V9XRNHV.EXE retag 1
COPY C:\V9XDIAG\V9XRNHV.INI C:\V9XDIAG\RNHVT1.INI
V9XRNHD.EXE
COPY C:\V9XDIAG\V9XRNHD.INI C:\V9XDIAG\RNHDT1.INI
V9XRNHV.EXE retag 5
V9XRNHD.EXE
