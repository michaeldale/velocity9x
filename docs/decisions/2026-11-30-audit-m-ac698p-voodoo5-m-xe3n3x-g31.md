# Two new remote-help machines: a Voodoo5 5500 and the G31 behind V9X-XBWAX7

Date: 2026-11-30
Status: **read-only audit over the relay.** `note`, `info`, `inventory`,
`display`, `reg` (read), `list`, `cat` and one screenshot each. Nothing
written to either machine, no driver change, no reboot.

Captures: [`2026-11-30-audit-m-ac698p-m-xe3n3x/`](../probe/2026-11-30-audit-m-ac698p-m-xe3n3x/)
(inventory and display mode; owner names, host names and install ids
removed, screenshots not committed).

## M-AC698P: Voodoo5 5500 AGP on 3dfx's driver

| | |
|---|---|
| Owner | the owner of `M-7V636C` (RIVA 128), registered 2026-11-30, agent 0.20.1 |
| CPU | Pentium III-S 1400 (family 6 model 11 stepping 4) |
| Memory | 512 MiB |
| Board | Intel 82801BA (ICH2) with `SUBSYS 80271043` (ASUS), Award 6.0 BIOS 09/20/02 |
| OS | Windows 98 4.10.2222 A, DirectX 6.1 |
| GPU | `121A:0009 SUBSYS_0002121A REV_01`, on AGP (`\000800`) |
| Driver | 3dfx-provided `Voodoo5 5500 AGP` (11-6-2001); SYSTEM.INI names Amigamerlin 2.9 |
| Desktop | 800x600x16 |

- `SUBSYS_0002121A` is the 5500; A8U4I5's Voodoo4 4500 was
  `SUBSYS_0004121A`. Same device id, so the `3dfx` family's
  `[121A:0009]` binding takes it; its package describes the Voodoo5 as
  untested, and the 1.0 plan lists it as *recognised*. This is the first
  two-chip VSA-100 the project can reach.
- `tdfx_hw16.c` expects a Voodoo5 BIOS to report memory summed across
  the two chips; not measured.
- `C:\V9XDIAG` does not exist: Velocity9x has never been installed here.
- Display class keys `0000`, `0001`, `0002` exist; which is live and
  what the other two are was not read.
- A `Standard PS/2 Port Mouse` has problem 24 (absent); USB mouse in use.

## M-XE3N3X: GMA 3100 on a G31/ICH7 board, Velocity9x 1.1.0

| | |
|---|---|
| Registered | 2026-11-29, agent 0.20.1; owner: "do anything you want here", wants short summaries |
| CPU | Pentium Dual E2140, 1.6 GHz |
| Memory | 2 GiB (2,137,198,592 bytes) |
| Board | `SUBSYS 294F1019` (ECS), AMI BIOS 09/07/07; ICH7 (`27C0`, `27C8`-`27CC`) |
| OS | Windows 98 SE 4.10.2222 B |
| GPU | `8086:29C2 SUBSYS_294F1019 REV_02` at 00:02.0 |
| Driver | Velocity9x `intel-gma`, `Display\0000` only, 1.1.0 |
| Desktop | 1280x1024x32 |

- This is the machine behind report V9X-XBWAX7
  ([G33 decision, field report](2026-10-26-g33-gma3100-from-a-survey.md)):
  same subsystem id, 2 GiB, 1280x1024x32, `C:\V9XDIAG` holds the files
  the report carried.
- ICH7 makes it a G31, by the same reasoning as the survey's board.
- On screen at the audit: Display Properties on the Velocity9x tab, a
  game launcher (Hydra98) and two "There is not enough memory available
  to run this program" dialogs. Windows reports a 10 MiB swap total with
  0 free. 2 GiB on Windows 98 is a known source of that message; nothing
  ties it to the display driver, and it was not investigated.

## Not done

Driver installs, probes, Direct3D on the G31, anything on the Voodoo5.
