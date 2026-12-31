# Header byte 1 of a panel slot is a mask of display outputs

Date: 2026-12-31. Machine: a Samsung N150 (Atom N450, GMA 3150 `8086:A011`,
1024x600 panel, system BIOS 01KE of 03/26/2010, graphics BIOS build 1907),
Windows 98 SE.

## The fault

1.14.0 stopped at 800x600. The panel-slot patch had worked: after the second
restart `VbiosPanel=already 125A 91 03 2C15006A...`, the panel's own timing in
the slot. VBE still did not list 160h-162h, and `V9XHW.INI` said
`Display=1024x600 source=edid outcome=unpublished`.

The slot as Samsung ships it, at 1252h:

```
03 01 00 04 58 02 06 3C   header, 1024x600
64 19 00 40 41 00 26 ...  1024x768 at 65.00 MHz, the placeholder
```

It is headed with the panel's size, so the plan took it as a filled slot and
replaced the timing only. Header byte 1 is `01` where the slots known to work
have `FF` (TOMMOHP), `08` (Lenovo TOMMO33) and `0D` (the 945GSE netbook).

## What the byte is

[2026-12-17](2026-12-17-pineview-panel-slot-patch.md) guessed a mask of panel
types. The BIOS's code says otherwise. Its check for modes 60h-71h, at 3C57h
in this image:

```
3C5F  test byte [cs:si],1       ; header byte 0, bit 0
3C6C  test [cs:si+6],cl         ; header byte 6 against a depth bit
3C73  mov  bl,[cs:si+1]         ; header byte 1
3C83  call 2705h                ; dl = a byte of the register at 71410h
3C86  and  bl,dl
3C88  cmp  bl,dl
3C8A  jne  refuse
```

The routine at 2705h reads 71410h and returns its low byte, or the next one
when bit 2 of 71415h is set. So a slot is offered only when byte 1 has every
bit of that byte.

Read on the N150 with the desktop on its panel: 71410h = `01000800h`, 71414h =
`00001C00h`. Bit 2 of 71415h is set, so the byte is `08`. `61180h` =
`C0308300h`: the LVDS port is on, on pipe B. The VBT's panel type is 2, whose
bit would be `04`.

`08` is therefore the built-in panel. This was read with only the panel lit;
what the other bits stand for was not measured. `01`, `08` and `0D` fit a mask
of outputs, and the Lenovo's `08` fitted panel type 3 by coincidence.

## What was built

Where the slot headed with the panel's size lacks bit `08h`, the plan carries
the header too, with that one bit added, in the `VbiosPanelHeader` record that
a blank slot already uses. The mini-VDD does not change.

- Only for the plans of a built-in panel (`v9x_vbios_panel_plan` and
  `_plan_vbt`), and only when the BIOS's VBT describes one. Sandy Bridge's and
  Haswell's plans are as before.
- With the timing in place already, the plan is `planned` again for the
  header. The stored descriptor record then stays: its old bytes are the
  BIOS's own, and a record made from the patched slot would be refused at the
  next start.

The planner run offline on this BIOS's image, with the shipped bytes:

```
VbiosPanelPatch=125A 91 03 641900404100263018883600000000000019 2C15006A415834206D487D00DE7D00000018
VbiosPanelHeader=1252 91 03 030100045802063C 030900045802063C
```

Two host tests hold this layout and slots that need nothing. The first failed
before the change.

## On the machine

Not run yet. The planner was run on a copy of this BIOS and the host tests pass,
but the changed driver has not been installed on the N150 or any other machine.

## Not shown

- Any other machine. No other BIOS with this fault is known here.
- The other bits of the byte, or a slot used with an external monitor.
