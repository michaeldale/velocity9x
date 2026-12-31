# HD 5450: no Direct3D 7 device on a 32-bit target in a 16-bit mode

Date: 2026-12-29. Status: open, cause unknown.

W9QI0DAD, HD 5450 (`1002:68F9`), Windows 98, boots 201 and 202.

## Seen

V9XD32 `/bpp16` fails its row T26, which came to main with the RTX 3080's
alpha targets. At 640x480x16 it makes an ARGB8888 target and a D24S8 depth
buffer, both of which succeed, and `CreateDevice` on them returns 80004005h
(E_FAIL). The same row makes its device at 640x480x32 and then skips, as this
card claims no destination alpha to DirectX 7.

It fails each time (three runs on boot 201), and alike with plain main's driver
(`5aea52550`, boot 202), so vertex shading on this card, new on boot 201's
build, is not the cause. No earlier version of the row exists to say when it
began.

## Not known

Not this card alone: the t630 (GCN, `1002:9874`) fails the row alike, 80004005h,
with its older driver and with main `347d8083b` (boots 121 and 122, 2026-12-30),
and so does an HD 7570 (`1002:675D`, M-P2BQPT) with main `9074be2f3`.
Whether a card of another make does is not known. The engine claims 16 and 32-bit targets as the others do
(`dwDeviceRenderBitDepth`), and nothing in the driver's log names a refusal.

## Next

Run V9XD32 `/bpp16` from main on a card of another make. Then find whether the runtime
calls the driver's ContextCreate at all, and what it answers.
