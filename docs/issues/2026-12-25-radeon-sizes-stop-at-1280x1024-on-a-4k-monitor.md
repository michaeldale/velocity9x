# Radeon HD 6450, HD 7570 and FirePro W4100: no size above 1280x1024

Date: 2026-12-25. Status: **open; cause found for the HD 7570 on 2026-12-30, fix
built the same day, not run on any PC.** The BIOS has 1400x1050 and 1600x1200 but skips every
timing of 1600 or wider that the monitor declares
([record](../decisions/2026-12-30-route-m-hd7570-phase0.md),
[plan](../plans/display-native-modes-route-m-ati.md)). The other two cards'
BIOSes have not been read.

Machine: M-P2BQPT, the same PC and owner for all three cards
(`v9x_Cards_Tested.txt` on its desktop, read 2026-12-25).

## Seen

| Card | Largest size offered | Owner's note |
|---|---|---|
| HD 6450 | 1280x1024 | "should be higher" |
| HD 7570 | 1280x1024x32 | Windows XP with AMD's driver offers 1920x1200x32 |
| FirePro W4100 | 1280x1024x32 | "should be higher" |
| GeForce 8400 GS Rev. 3 | 1600x1200x32 | but stretched, below |

The HD 7570 is fitted now, and `V9XBOOT.INI` says
`Display=3840x2160 source=edid outcome=unpublished`: the monitor reports a 4K
size that the video BIOS does not list.

2026-12-30: the owner reports the same again by chat for the HD 7570 with
1.13.1, 1280x1024 the largest. 1.13.1's fix for the HD 4000 on this monitor is
Intel's and does not touch this. Nothing new was measured.

## Reading

Written 2026-12-25, before the BIOS was read. "Does not list" is right for
1920x1080 and wrong for 1600x1200.

This is the gap that [route M](../plans/display-native-modes-route-m-ati.md)
describes, an external monitor whose size the BIOS does not list. Route M has
been built for the X1300 only; the Evergreen parts and GCN are later steps in
that plan. Whether these three BIOSes would accept 1920x1080 on this monitor is
not measured. The 4K size itself is not a target the BIOS route can promise.

A detail for whoever builds it: the size to patch in cannot simply be the EDID's
preferred one here. It has to be the largest the monitor accepts within the
output's limit, as was done for the HD 4600
([record](../decisions/2026-12-23-hd4600-vbios-modes.md)).

## Beside it: the 8400 GS stretches 4:3 sizes

With the 8400 GS, 1024x768 fills a 16:9 screen instead of showing as 4:3. The
Radeons got 1:1 and aspect scaling for the same complaint (GitHub 82); `nvidia`
has nothing like it. Whether the card or the monitor does the stretching is not
known.

## 2026-12-31: the HD 7570 PC can be written now

M-P2BQPT has an AMD processor on an NVIDIA board, where the fix answered
`no-bridge`. The driver can now write the BIOS copy on AMD processors, measured on an
FX-6300 with an HD 5450
([record](../decisions/2026-12-31-amd-shadow-write.md)). Not run on M-P2BQPT yet. Its
owner reports the monitor receiving 1280x1024 with the desktop at 1280x960, as the
record of 2026-12-30 worked out from the BIOS.

## 2026-12-31: run on M-P2BQPT

1600x1200 is right, by the owner's eye. 1920x1080 has a dark border and smaller 4:3
sizes are stretched inside it, so this stays open
([record](../decisions/2026-12-31-route-m-hd7570-4k-run.md)).

The border and the stretching were fixed the same day, `36b5c9223`: the owner finds
1920x1080, 1600x1200 and 1280x960 right. The HD 6450 and FirePro W4100 have not run it.
