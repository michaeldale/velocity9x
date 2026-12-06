# M-28DFMK's GeForce FX 5200 (NV34) under the `vbe` package: first look

Date: 2026-12-06
Machine: M-28DFMK (remote help, owner GitHub `Skelefits`, computer
W9QI7073), registered 2026-12-06 01:21Z, agent 0.20.1.

Read from the guest over the relay: `inventory`, then `pull-tree` of
`C:\V9XDIAG`. Nothing was written to the card or the machine; the only
guest-side change is the activity-log note announcing the audit. The
V9XSURV report in the folder was run by the owner (`/rom`, query-only)
before this session, from DOS.

Evidence: [`docs/probe/m-28dfmk-nv34-fx5200-2026-12-06/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/)
— V9XSURV.INI (PCI config space, VBE, EDID, the 60 KiB video BIOS), and
the `vbe` driver's V9XBOOT, V9XHW, V9XMODES, V9XSYNC, V9XDDH and V9XESC.
The agent inventory (it carries the LAN address) stays in
`build/driver-results/m-28dfmk-nv34-firstlook/` (gitignored). V9XSURV.INI
carries the monitor's EDID serial number.

## What the machine is

| | Value | Source |
|---|---|---|
| Display | NVIDIA GeForce FX 5200, `10DE:0322` rev A1, subsystem `1682:203E` (XFX), PCI bus 0 device 9 | `[PciDevice.0]`, inventory |
| Video BIOS | "NV34 Board - p162-1n", VBE 3.0, OEM rev 0434, 60 KiB at C000, checksum good | `[VBE]`, `[VideoBios]` |
| VRAM | 128 MiB by VBE `TotalMemory64K=2048`; not checked against PFB | `[VBE]` |
| Second display | SiS 6300 IGP `1039:6300` (subsystem `1014:01C3`, IBM) on bus 1 behind the SiS AGP bridge, Command 0000, Device Manager problem 10 | `[PciDevice.1]`, inventory |
| Chipset | SiS 630 (`1039:0630`), SiS 5513 IDE, SiS 7001 USB, SiS 900 Ethernet | `[PciInventory]` |
| Other | Creative `1102:0004` (Audigy class) audio at device 0D | `[PciInventory]` |
| CPU / RAM | Pentium III Coppermine (6/8/10) at 864 MHz, 704 MiB | `[Platform]`, inventory |
| System BIOS | Award Modular v6.00PG, 01/03/01 | inventory |
| Monitor | Dell 1908FP (EDID `DEL4025`), preferred 1280x1024 | `[EDID]` |
| OS | Windows 98 4.10.2222 A (SE) | inventory |

The DirectX version the inventory reports is the registry's, 4.06.03.0518
(DirectX 6.1). Whether a later runtime is installed was not checked.

## Findings

1. **It is a PCI card.** It sits at bus 0 device 9, not behind the AGP
   bridge (bus 1 holds the disabled SiS 6300). The capability list starts at
   60h and holds only power management (`01`, next 00). Bytes 44h-4Bh hold
   an AGP status block (`02 00 30 00 17 02 00 1F`) that no capability pointer
   reaches, consistent with the PCI board variant of an AGP chip. Any
   push buffer or texture DMA from system memory runs over 33 MHz PCI; a
   push buffer in VRAM avoids that.

2. **BARs.** BAR0 = `D8000000` (memory, non-prefetchable: registers),
   BAR1 = `D0000008` (prefetchable: framebuffer). Every LFB mode's
   PhysBasePtr is `D0000000`. Sizes were not read: query-only does not size
   BARs. BAR0 at D8000000 leaves BAR1 at most 128 MiB, which matches the
   VBE figure but does not prove it.

3. **The `vbe` package uses 16 of the 128 MiB.** V9XMODES
   `Vram=reported=134217728 usable=16777216`; `DpmiMap=01000000:ok` and
   `VddReserve vram=16777216`. The 16 MiB cap is the `vbe` package's, not the
   card's. MTRR: one 16 MiB write-combining range written at `D0000000`
   (`MtrrWrite=ok`).

4. **Modes.** 29 published, none dropped: 320x200 to 1600x1200 at 8 and
   16 bpp, to 1280x1024 at 32, and 2048x1536x32. No 1400x1050x32 or
   1600x1200x32 from this BIOS. 16 bpp is 5:6:5, 32 bpp x8r8g8b8. The
   desktop runs 1280x1024x8.

5. **DirectDraw.** V9XDDH `Stage=setinfo-callback-missing`. dd16.c calls
   this frequently a transient from a retry; not investigated further here.

6. **No family claims the card.** `10DE:0322` is not in any family
   manifest. The `nvidia` family's trees are NV3 (`riva128`) and NV50
   (`gt218`, which also carries the G210 and G96 rows). NV34 is neither:
   it is an NV30-generation (Rankine) chip with the NV04-style PFIFO,
   RAMHT and RAMFC in PRAMIN, and NV04/NV10-era 2D object classes. The
   `sis` family claims only `1039:6326`, so the disabled SiS 6300 is not
   ours either.

## What supporting it needs (assessment, nothing measured)

Ordered by cost. Each step's facts come from sources (nouveau, envytools,
xf86-video-nv, Mesa nv30) and have not been checked on this card.

1. **Tier-0 claim.** An `nvidia` row for `10DE:0322`, VBE mode set as the
   RIVA 128 and GT218 tier-0 rows did. Gains a named adapter and the
   chance to map more than 16 MiB of BAR1 once its size is read.
2. **Register probe.** Read PMC_BOOT_0 (chipset 34h expected), PFB for
   memory size and type, BAR sizes from config space, PFIFO/PGRAPH state
   under VBE, where PRAMIN lives. Read-only, as the GT218 and RIVA probes
   were.
3. **2D engine.** A new per-generation tree: one PFIFO channel (DMA push
   buffer, VRAM-resident given finding 1), RAMHT entries for
   NV04 surfaces-2D (0062h), rectangle/GDI (005Eh/004Ah) and image blit
   (005Fh/009Fh). This core is shared by NV4 through NV40, so the TNT/TNT2
   baselines (2026-09-11) and the GeForce2 Go survey (2026-11-04) would
   land on the same tree.
4. **Direct3D.** NV34's 3D class (0362h) has no fixed-function pixel
   pipeline; the source for fixed-function emulation is Mesa's nv30
   driver's fragment programs. Its own plan, after 2D.

## Open

- BAR1 size and real VRAM size (step 2).
- Whether the owner keeps the machine on: asked in chat 2026-12-06 01:41Z
  ("leave machine on for 1-2 days?"), no reply at the time of writing.
