# Native display size: who is below their display's size, and by which route

Step 1 of [the native-modes plan](../plans/display-native-modes.md), desk
only. Nothing here was run on a machine today.

## Sources

- All 38 `V9XMODES*.INI` files under `docs\probe\` (every one has a
  `Recommendation=` line), read 2026-12-10.
- Machine notes for panels that never produced a `V9XMODES.INI` with an
  EDID line, and report V9X-498VHM (the T60).

`Recommendation=` reasons mean:

- `edid-preferred`: the EDID's preferred size is a mode the VBE lists.
  Nothing to do.
- `edid-unpublished`: the EDID prefers a size the VBE does not list. This
  is the gap.
- `no-edid`: no EDID came back over VBE 4F15h or DDC, so the size is
  unknown. A panel may still have one in LCD_Info or the VBT.

The 38 files: 13 `no-edid`, 12 `edid-preferred`, 13 `edid-unpublished`.
Several are the same machine on different boots or cards.

## Built-in panels (route P)

| Machine | Chip | Panel | Source | VBE lists it | State |
|---|---|---|---|---|---|
| M-08VNTK | Mobility HD 4200 (RS880M) | 1366x768 | AtomBIOS LCD_Info (EDID on boot 13 too) | no | route P, step 0; owner: "picture looks good" |
| TOMMOHP (M-KYHT4Q) | GM965 | 1280x800 | EDID | no | BIOS slot patch, native since boot 47 |
| Acer 4720Z (GitHub 46) | GM965 | 1280x800 | EDID | no; panel slots blank | blank-slot patch built, not run; waiting |
| Acer NAV50 | Pineview | 1024x600 | EDID | no | nothing ([record](2026-08-28-pineview-vbe-mode-list.md)) |
| TOMMO33 | Pineview | 1024x600 | EDID | yes | none needed |
| Netbook W9QI2BE2 | 945GSE | 1024x576 per machine notes | notes | not checked | not audited from a mode file |
| M-ZJQ2DX | HD 4000 mobile | 1366x768 (LGD033B) | EDID (tier 0) | not recorded | not audited from a mode file |
| T60 (GitHub 47) | Mobility X1300 | 1600x1200 | report V9X-498VHM | yes | runs at 1600x1200x32 |
| Gateway | Rage Mobility | 1024x768 | notes | yes | none needed |

So two panels are waiting with nothing that works for them: the Acer
4720Z (an open GitHub issue) and the NAV50 (an old record). Both are
Intel. The GM965 has the slot patch, which needs a writable BIOS table and
does not cover blank slots. Route P on Gen4 (`PIPEBSRC` and
`PFIT_CONTROL`, the two registers TOMMOHP's boot 47 read showed change)
would cover both GM965s without the patch.

Two panels (the netbook and M-ZJQ2DX) were never captured with an EDID
line in a mode file. Their gap is unknown, not absent.

## External monitors the VBE cannot drive at their size (route M)

| Machine | Card (at capture) | Monitor wants | File |
|---|---|---|---|
| W9QI5A83 | HD 5450 | 1280x720 (TV) | `2026-12-02-hd5450-hdmi-audio-driver-w9qi5a83` |
| M-5CAPM3 | X1300 (vbe then) | 1920x1080 | `m-5capm3-rv515-2026-11-21` |
| M-BXMFA8 | HD 5770 Juniper, then P650 | 1920x1200 | `m-bxmfa8-juniper-survey-2026-10-31`, `p650-bxmfa8-vbe-2026-11-18` |
| M-D7TFW4 | HD 6450 Caicos | 1920x1080 | `m-d7tfw4-caicos-vbe-2026-10-31` |
| M-NZHWBR | HD 2600 XT, then X600 | 1920x1080, then 1920x1200 | `w9qi54f0-hd2600xt-audit-2026-11-13`, `rv380-x600-survey-2026-12-08` |
| W9QI3DAB (M-6B21TJ) | GL40 (GM45) | 1920x1080 | `w9qi3dab-gl40-audit-2026-11-08` |
| A8U4I5 | Millennium, Rage XL, Trio3D | 1920x1080 | three tier-0 captures |

ATI is most of this: six machines. Five are AVIVO or later (X1300,
HD 2600 XT, Juniper, Caicos, Cedar); the X600 has the legacy CRTC.
The AtomBIOS interpreter already exists (`src\common\atombios.c`), though
it runs only in the 32-bit HAL. One Intel machine (the GL40) and the
A8U4I5's old cards make up the rest; on the old cards 1920x1080 is likely
beyond the RAMDAC anyway.

One correction to the plan's table: M-D7TFW4's Trinity capture
(`m-d7tfw4-trinity-vbe-2026-11-03`) reads `1920x1080 reason=edid-preferred`,
so the VBE lists it there. The 1400x1050 limit belongs to the HD 6450
Caicos in the same machine.

## No EDID at all

13 captures: the Mystique, Rage XL (two boots), Rage 128, the RV280s on
Windows 95 and 98, the Toshiba 852GM, the G96 (two), the Haswell (two),
the Quadro FX 550. Most are desktop cards on KVMs or capture devices.
Nothing in them says a size was missed. Step 2's record should say
`unsupported reason=no-edid` for these so a report shows it.

## What this decides

- **Route P next: Intel Gen4**, for GitHub 46, and to retire the slot
  patch on TOMMOHP if it measures the same (decision owed 3 in the
  plan). The Pineview (NAV50) is Gen3 and would follow.
- **Route M first: ATI AtomBIOS** (six machines, an interpreter in the
  tree). It gets its own plan, as step 5 says.
- **Step 2's record** must cover four outcomes seen here: listed,
  route P (panel), route M (external, unpublished), and no source.
- **The 16-colour trap (5a)** comes before either route reaches a new
  machine, as the plan says.
