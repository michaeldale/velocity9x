# Eleven sibling ids claimed from the Linux tables and pci.ids, without a survey

Date: 2026-12-15

Status: **claimed, not surveyed, not run.** Michael chose to claim these on
the upstream tables alone, as the five of
[2026-11-20](2026-11-20-bus-siblings-claimed-unrun.md) were. No card or
machine with any of them is in reach.

The candidates come from a second pass over the
[PCI ID audit](../reference/2026-11-13-pci-device-id-audit.md) for parts
that differ from a bound one by market (desktop, laptop, OEM), not by chip.
The Linux tables and `pci.ids` were fetched again on this date.

| Id | Alias of | Upstream evidence | What is assumed |
|---|---|---|---|
| `8086:27A2` GMA 950, 945GM/GMS, 940GML/943GML | `27AE` | i915 `INTEL_I945GM_IDS` lists 27A2 and 27AE together | The 945GSE's BAR layout, stolen memory decode and VBE behaviour |
| `8086:2772` GMA 950, 945G/GZ/GC | `27AE` | i915 `INTEL_I945G_IDS`; the same Gen3 rules as the 945GM | The same, and that a desktop's display pipe suits the flip path |
| `1002:6779` HD 6450, 7450, R5 230 | `6778` | `drm_pciids.h`: `CHIP_CAICOS` with the 6778's flags | 256 MiB or more of memory, which the mini-VDD checks |
| `1002:68FA` HD 7350, 8350, R5 220 | `68F9` | `drm_pciids.h`: `CHIP_CEDAR` with the 68F9's flags | The same |
| `10DE:0A62`, `0A63`, `0A66`, `0A67`, `0A7B`, `10C3`, `10C5` | `0A65` | `pci.ids` names each GT218; nouveau has no id table | The GeForce 210's 128 MiB BAR1 and VBE layout |

## Why the 945 exclusion is withdrawn

[2026-09-17](2026-09-17-intel-945gse-pci-id-survey.md) kept `27A2` and
`2772` out because the errata assessment that opened the Gen3 engine was
written for the 945GSE. Since then the same engine has run on the 915GM,
on Pineview and on the G31, none of which that assessment covered either.
The specification update was not read again for these two parts.

## What changed beyond the id lists

- **The 945 pair** joins both texture pool gates (`intel_pool16.c`,
  `loader.asm`) and the pool diagnostics. `i9xx_cursor.c` already listed
  both; a host test now pins them.
- **Cedar `68FA`** joins the HDMI audio gate (`eg_audio16.c`), which is for
  the DCE4 chips by id.
- **Caicos and GDDR5.** The HD 7470 we measured is not GDDR5
  ([register probe](2026-10-31-caicos-register-probe.md)), but HD 6450
  boards were sold with it. Linux loads `CAICOS_mc.bin` into a stopped
  memory sequencer before such a board's memory clock rises. This driver
  carries only Turks's. `eg_clock_apply.c` now reads the memory type and
  the sequencer on a Caicos and leaves the memory clock at the BIOS's when
  the microcode would be needed (`McSeq=no-caicos-microcode` in
  `V9XCLK.TXT`). The HD 7470's path is unchanged.
- **The GT218 ids** needed only the id lists. The mini-VDD maps BAR0 only
  when `PMC_BOOT_0` names a claimed chipset. `nvidia_hw16.c` finds the
  Tesla rows as one run of its device list, which a host test holds.
- **intel-gma's `_TEXT`** was 5 bytes short of its budget, so `pat.c` moved
  to LEAFCODE, where the ati and nvidia families already keep it.

## Not given to them

- **The panel-mode patch** (`intel_panel16.c`) stays with the GM965 and the
  945GSE: its rule is that a chip gets it once that chip's BIOS has been
  read. A widescreen 945GM laptop may therefore offer only its BIOS's own
  4:3 modes, as GitHub issue 49's HP 530 did.
- **The renderer names** in Direct3D and OpenGL stay the sibling's: an
  HD 6450 reads "Radeon HD 7470" there. Device Manager and `V9XHW.INI`
  name the part.

## What would show these wrong

A card that stops at Enable (`Stage=fail-*` in `V9XBOOT.INI`), an engine
that maps nothing (`EngineCaps=00000000` in `V9XHW.INI`), or a BIOS without
the family's baseline modes. A desktop 945G set to 1 MiB of stolen memory
may leave no room for the ring: Direct3D would be withheld and
the desktop still work. A `V9XSURV` report from DOS is the cheapest check.

## Surveyed since

- **`27A2`**: a Fujitsu laptop, GitHub issue 59, 2026-12-16. The assumptions
  above hold ([record](2026-12-16-945gm-27a2-survey-issue-59.md)). Not run.

## Left for later

Each needs more than an id:

- B43 `2E42`/`2E92`, Q35/Q33 `29B2`/`29D2`, desktop Pineview `A001`,
  GME965 `2A12`: the Gen4 ones need `runtime.asm`'s two id lists.
- Laptop HD 3000 `0116`/`0126`, Ivy Bridge GT1 `0156`: `0156` must join
  `d3d_hsw.c`'s two GT1 tests or it takes the HD 4000's thread limits.
- HD 6570/6670 `6759`/`6758`: four places test for `675D` exactly.
- X300 `5B60`: the X600's row maps a fixed 64 MiB as video memory, which a
  smaller board may not have.
- Sandy Bridge and Haswell GT1: their own thread limits.

The ati family now has 60 of `V9X_PCI_ID_LIMIT`'s 64 ids; `check-tree.ps1`
fails past it.
