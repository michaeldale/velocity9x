# Family manifest specification

Status: current (schema version 1)
Recorded: 2026-08-16

A *family* is one built package covering one or more chips that share a driver
binary. `packaging\families\<familyId>\family.psd1` is the single declaration
of what that package contains, how it is built, how it is audited, what its INF
says, and which VM validates it. Build scripts read it; they do not hard-code
chip facts.

The file is PowerShell data (`Import-PowerShellDataFile`): built into
PowerShell 5.1, data-only, and it evaluates no code, so regex audit patterns
need no JSON escaping.

Load it with `scripts\lib\family.ps1`. `check-tree.ps1` validates every
manifest on every run, so a schema error is caught before a build.

## Top-level keys

| Key | Meaning |
| --- | --- |
| `SchemaVersion` | Must equal the loader's version (currently 1). |
| `Id` | Lowercase kebab-case, matching the directory name. |
| `DisplayName` | Human name used in build output. |
| `Description` | One line; what the family covers and any limits. |
| `Chips` | One entry per supported chip, each optionally with `Aliases`. See below. |
| `Backend` | The host-testable policy backend. See below. |
| `Build` | Source list, defines, output directories, variants. |
| `Audit` | Family-wide audit additions. |
| `Inf` | INF metadata, or `Generate = $false`. |
| `Package` | Lines the package `MANIFEST.TXT` states. |
| `Floppy` | Whether and where the family rides the transfer disk. |
| `Vm` | Emulator, profile, port and modes for automated validation. |

## Chips

Each chip declares its PCI identity, the strings the driver publishes about it,
its MODES capability, and its instruction signatures.

```powershell
@{
    Id = 'virge-dx'
    Name = 'S3 ViRGE/DX 86C375'
    VendorId = '5333'          # four uppercase hex digits
    DeviceId = '8A01'
    # Optional: eight uppercase hex digits (SSID+SVID as Windows prints it).
    # When present, the generated INF model line leads with the
    # SUBSYS-qualified hardware id and keeps the bare VEN&DEV id as the
    # compatible id, because Win98 Have Disk matches HardwareIDs (always
    # SUBSYS-qualified on PCI) and does not always consult CompatibleIDs.
    # SubsystemId = '1200102B'
    DeviceDesc = 'Velocity9x S3 ViRGE/DX 86C375 (Phase 3 mode matrix)'
    Adapter = 'S3 ViRGE/DX 86C375'   # as written to C:\V9XHW.INI
    Modes = @(
        @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
    )
    Objects = @('virge_hw16')        # this chip's own object(s)
    MapSymbols = @('v9x_virge_device')
    EngineType = 'S3_VIRGE_DX'       # V9X_DD_ENGINE_TYPE_* without the prefix
    EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'VBLANK', 'D3D')
    VideoMemoryBytes = 4194304       # the VRAM Modes is declared against
    Audit = @{ Required = @('mov\s+ax,53H'); Forbidden = @() }
}
```

`Objects` names the objects this chip's code compiles into. It is what makes
the per-object audit layer possible: once two chips share one image, an
image-wide signature check can no longer tell their code apart. Declare it for
every chip in a family or for none - a family that declares it for some would
audit those and silently skip the rest. `EngineType` and `EngineCaps` document
what the chip's `fill_engine_descriptor` hook publishes; they are the per-chip
values the 16-bit caps clamp narrows DDRAW's view from. A chip declaring
`EngineType = 'NONE'` may declare no capabilities: the 32-bit HAL resolves no
ops table for that type, so anything claimed there would be advertised and then
never served.

`VideoMemoryBytes` is the VRAM `Modes` is declared against. It is what the host
family-matrix test binds before asking the backend to lay out each advertised
mode, so it is the number that decides whether a mode list is honest.

`Modes` is the chip's capability, not the driver's mode table. The INF
generator orders it by depth, width, height; `ddi.c`'s table has its own order
(640x400 last, so GDI enumerates it after the other 8-bpp modes).

A PCI ID may be claimed by exactly one family. Two families claiming one device
would give Windows two matching INF models, and which driver installs becomes a
coin toss. `Get-V9xFamilies` enforces this, over chips and aliases alike.

### `ClassOnly`

`ClassOnly = $true` marks a chip that claims no PCI id: `VendorId` and
`DeviceId` are `0000`, and it may not declare `SubsystemId`, `Aliases` or
`RevisionModels`. The family must declare `Inf.ManualSelect` with a
`CompatibleId`, because that model is the only route onto such a card.
The chip still carries the family's modes, objects, map symbols and strings.
It gets no INF model line, install section or per-chip registry section, no
backend registry row and no release hardware id
(`Get-V9xFamilyPciChips` / `Get-V9xFamilyPciEntries` leave it out). In the
host family matrix it must resolve to no backend, and the mode-layout check
skips it. The vbe tier's chip has been ClassOnly since 2026-12-15, when
QEMU's 1234:1111 moved to the vm family (docs\plans\vm-family.md).

## Aliases

A chip may declare `Aliases`: further PCI device ids that the chip's own code
drives unchanged.

```powershell
Aliases = @(
    @{ DeviceId = '8814'
       Name = 'S3 Trio64UV+ 86C767'
       DeviceDesc = 'Velocity9x S3 Trio64UV+ 86C767' }
)
```

An alias inherits everything from its chip - the same registers, the same
engine and capability mask, the same `Modes`, the same INF install and registry
sections, so the same MODES key and the same mini-VDD. It contributes:

* one further model line in the generated INF, with its own `DeviceDesc`, so
  Device Manager names the part the machine has rather than the sibling whose
  code drives it;
* one further row in the generated backend registry, dispatching to the same
  family backend - an id the INF binds and the registry does not know would
  install and then resolve nothing;
* one further `V9X_HW16_DEVICE` in the family's device list, which the chip's
  own module declares, since the PCI scan matches one entry per id.

**An alias is a binding, not a claim.** It is not a chip precisely because
chips carry evidence: every chip must have a `Vm.Targets` entry and is covered
by the family's mode matrix, and an alias has run under neither. That
distinction is the whole point of the mechanism - the alternative was either
inventing a guest per id or quietly listing ids among the validated chips.
Promoting an alias to a chip is what a guest profile licenses, and it costs
that profile and a VBE mode inventory of that ROM.

An alias may carry an optional `MeasuredOn`, a one-line string naming the
physical machine it has been run on. The generated INF header then reads
`(alias of <chip>; measured on <MeasuredOn>)` instead of
`(alias of <chip>, not validated)`. The field says where, not what: the
measurements themselves live in `docs/decisions/`, and a card that has been
measured on real silicon but has no emulator profile stays an alias, because
the mode matrix still does not cover it. The Trio3D/2X `8A13` is the first.

`Objects` and `MapSymbols` stay on the chip. An alias adds no code, so there is
no separate object for the per-object audit to check.

The count of chips plus aliases in a family is bounded by `V9X_PCI_ID_LIMIT` in
`src\display16\ddi.c`, which sizes the arrays the 16-bit scan walks and
truncates past it silently; `check-tree.ps1` asserts the manifest against that
constant. `test_hw16_modes.c` asserts each family's device list has exactly one
entry per manifest id, and `test_family_matrix.c` asserts every alias resolves
to its own chip's backend.

## Revision models

A chip may declare `RevisionModels` when one PCI device id covers two parts
that Windows can tell apart by the PCI revision register. Each listed
revision is its own model line, with `PCI\VEN_&DEV_&REV_` as its only id
and the model's description, as S3's own INF lists the Trio64V+. Every line
uses the chip's install section, mode list and mini-VDD.

```powershell
RevisionModels = @(
    @{ Name = 'S3 Trio64V+ 86C765'
       DeviceDesc = 'Velocity9x S3 Trio64V+ 86C765'
       Revisions = @('40','53') }
)
```

A revision model does not add a device-table entry or a backend-registry row.
The device id is already the chip's, and a second entry would either be
rejected or never reached. `Get-V9xFamilies` keeps one owner of the bare id
and one owner of each `vendor:device:revision`. The description is unique
across chips, aliases and manual-select rows. The revisions themselves are
the evidence for that chip, recorded in a decision, not invented to fill a
range.

## Audit signatures and cross-family derivation

`Chips[].Audit.Required` lists `wdis` patterns that must appear in this chip's
code. Every *other* family's required patterns automatically become this
family's forbidden set, minus anything this family legitimately produces. That
is the whole cross-contamination rule, and it means adding a family
strengthens every existing family's audit with no script edit.

Only patterns that no manifest declares need an explicit `Forbidden` entry.

Not every chip fact is an instruction. The PCI identity and the VBE mode-set
flag live in the chip's `hw16` object as data and are stamped into DGROUP at
load, so no signature can find them. Those are audited instead through
`Chips[].MapSymbols` (the chip's device table must be in the link map, and no
other family's may be) and through the generated INF's hardware-ID set
equality. What remains in `Audit.Required` is the chip register sequence,
which is still instructions.

Match the disassembler's spelling, not the assembler's: `wdis` prints small
immediates bare, so `or al,08h` in the source is `or\s+al,8\b` in a pattern.

**Anchor the immediate.** The `\b` is not decoration. These patterns are
regexes over disassembly text, so an unanchored `test\s+al,8` also matches
`test al,80H`, and because required patterns become other families' forbidden
patterns, the false positive surfaces as a build failure in a *different*
family from the one that owns the pattern. That happened: the ViRGE's CR53
pattern shipped unanchored and convicted the Matrox image the moment shared
code gained a `test al,80H`. See
`docs\decisions\2026-08-16-vbe-tier0-family.md`.

**Only claim instructions your own objects own.** The audit scans every object
in the image, including shared ones that every family links. An instruction in
`src\common\` or `src\display16\` appears in all families, so declaring it as a
required pattern forbids it everywhere else and fails those builds while
proving nothing about yours. The `vbe` family declares no required patterns for
exactly this reason - its 4F00h/4F01h calls live in shared `vbe16.c`. If a
family needs a signature, move the code that produces it into that family's own
object first.

`scripts\audit-family-binary.ps1` applies three layers:

1. **Cross-family** - the family image matches all its chips' signatures and no
   other family's.
2. **Per-chip objects** - `Chips[].Objects` names objects that must carry that
   chip's signatures and none of its siblings'. This is the layer that does the
   work in a multi-chip family: the S3 image contains both chips, so only this
   can assert that the ViRGE's CR53 new-MMIO poke is absent from the Trio64's
   object. A chip whose identity is entirely data declares no required patterns
   and is covered by the derived forbidden set, its map symbol and the INF
   hardware-ID equality - declaring a signature it does not own would be a
   check that proves nothing.
3. **Link-map symbols** - `Audit.RequiredMapSymbols`, `Audit.DispatchSymbol`,
   `Chips[].MapSymbols` are required; other families' `Audit.BackendSymbols`
   are forbidden.

Chip-agnostic audits (VDD handoff, DIB thunk guards, NE header, exports,
segment flags) stay as script logic in the auditor - they are the same for
every family.

## Build

```powershell
Build = @{
    Sources = @( @{ Name = 'ddi'; Path = 'src\display16\ddi.c' } )
    Defines = @('V9X_TARGET_S3_TRIO64=1')     # wcc
    RuntimeDefines = @('V9X_TARGET_S3_TRIO64=1')  # wasm, runtime.asm
    SkeletonOutput = 'build\win16-ddi-s3'
    PackageOutput = 'build\win98se-s3'
    VmStageDirectory = 'build\vm-probe\S3'
    MiniVddVbeCollect = $false
    Variants = @( @{ Id = '8bpp'; Defines = @(); AllowedModeIndexes = @(0); Default = $true } )
}
```

`Sources` is both the compile order and the link order. Reordering it changes
the linked image, so a reorder needs a golden re-baseline.

### `Sources[].CodeSegment`

Optional per-source key naming the CODE segment that source compiles into:

```powershell
@{ Name = 'intel_exec16'; Path = 'src\display16\intel_exec16.c'; CodeSegment = 'I9XXCODE' }
```

It exists because the Win16 64 KiB limit is **per segment, not per image**, and
the `intel-gma` family reached it - 63,410 bytes of `_TEXT` with 2,126 free,
with nothing in the tree watching. A family that names no `CodeSegment` links
byte for byte as before, which is what keeps the other four families' images
and the s3/mga2 goldens valid; that inertness is measured, not assumed.

The build script turns the key into both `wcc -nt=<name>` (segment) and
`-nc=<name>` (class), and emits one `segment '<name>' preload fixed shared`
line into the link file per distinct value. **Both compiler options are
required**: `wlink` combines same-class segments into one physical NE segment,
so `-nt=` alone yields a second *map row* inside the same 64 KiB segment - the
map looks split and the image is not. `FIXED` is not stylistic: an internal far
call is fixed up to a real selector at load time, and a `MOVEABLE` segment may
be moved afterwards, leaving that selector stale.

**Moving a source is not a local change.** Open Watcom's compact model compiles
every C call near, and a near call cannot cross a segment, so every call over
the new boundary must be declared `__far` on both sides. Three consequences,
all of which bit during the Intel split:

- Compiler-generated helpers (`__U4M`, the 32-bit multiply) and C library
  functions (`strcmp`, `strcpy`, `strlen`, `strcat`) live in `clibc.lib`, whose
  objects declare segment `_TEXT`. There is no linker mechanism to place a
  second copy elsewhere, and `__U4M` cannot be declared `__far` at all, so a
  moved source must not reference them. See `src\chipsets\intel\i9xx_ring.c`
  for the shift-add multiply that replaces one and
  `src\display16\intel_str16.c` for the four that replace the others.
- A hook table is near and lives in `_TEXT`, so a slot may not hold the address
  of a moved function - it holds a near forwarder that makes the far call.
  `src\chipsets\intel\intel_hw16.c` is the one instance.
- Declarations must live in one header that both sides read, so a mismatch is a
  compiler diagnostic rather than a wild jump.
  `include\velocity9x\intel16.h` is that header for Intel, and
  `check-tree.ps1` refuses a bare `extern` for anything it declares.

`audit-family-binary.ps1` asserts, on every build, that the map's CODE rows
match the manifest's expected set - so a `CodeSegment` that never reached the
compiler is caught there rather than by a link failure three steps later - and
that each is within `-CodeSegmentBudgetBytes` (default 57,344, i.e. 8 KiB below
the hard limit).

`MiniVddVbeCollect` is optional for a tier-0 family, where absent means
`$true` and `$false` is refused: without the collection it has no aperture.
`$false` builds the family's `V9XMINI.VXD` with the boot-time VBE collection
assembled out (`build-minivdd-skeleton.ps1 -DisableVbeCollect`).

A family whose chips have a `read_aperture` hook must state the key. Such a
driver never needs the 4F9Ch cache for its aperture; with `$true` the scan
feeds only the runtime mode merge, under
`V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN`, and with `$false` the family's table is
its baseline. `s3` collects (since 2026-10-04). The
`PCIRebalance` INF value follows the hook, not this key. See
`docs\decisions\2026-08-18-minivdd-vbe-collect-gating.md` and
`docs\decisions\2026-10-04-trio3d-8904-on-the-virge-path.md`.

When collection is on, each chip mode's `VbeMode` is also a build input to the
mini-VDD: `build-minivdd-skeleton.ps1 -Family <id>` generates the bounded
rescue-probe list from the family's distinct mode numbers, deduplicated across
chips, so a mode with no `VbeMode` or one that is not four hex digits fails the
build. The reserved capacity is `V9X_VBE_BASELINE_PROBE_MAX` in
`include\asm\V9XMAPI.INC`; a family needing more probes than that is a decision
to raise the capacity in both halves of the contract, never to truncate the
list. A family with collection off contributes no probes.

`Variants` are build-time flavours of one family (the Matrox 8-bpp and 16-bpp
drops). A family with no variants omits the key.

`LegacyOutputName` and `LegacySwitch`, which kept the pre-restructure directory
names and command-line switches alive, were retired at phase 8 along with the
byte-for-byte golden compare they existed to serve.

## Inf

`scripts\lib\inf.ps1` generates a Chicago INF from this section plus `Chips`:
one `[Velocity9x.Models]` line and one install section per chip, shared copy
and registry sections, per-chip `MODES` AddReg. A single-chip family produces
exactly one install section named `Velocity9x.Install`.

The generated hardware-ID set is asserted equal to the family's declared set -
that set equality is what lets a family carry more than one chip.

A family that installs by guarded file replacement sets `Generate = $false` and
supplies no other INF keys.

### Inf.ManualSelect

Optional. It adds one more models line, with **no hardware ID field at all**:

```powershell
Inf = @{
    # ... Provider, Manufacturer, DiskName, DefaultMode, ForcedModes
    ManualSelect = @{
        Description = 'Velocity9x S3 (VLB manual select)'
        VideoMemoryBytes = 2097152
    }
}
```

```
"Velocity9x S3 (VLB manual select)"=Velocity9x.Install.Manual
```

That is Windows' own pattern for a manual-select display model - `MSDISP.INF`
carries eight of them - and it is the only way to reach a card on a bus Windows
does not enumerate. The case it was written for is the 486: an S3 Trio64 on
VESA Local Bus, root-enumerated by Win95 as `*PNP0913`, on a machine with no
PCI bus for SetupX to match a `PCI\VEN_` model against. The display class
permits the override, so the entry installs over a device whose real ID nothing
in the INF claims, and `identify_without_pci` picks the chip at Enable.

Binding `*PNP0913` instead would be wrong: that ID covers every S3 801/805/928
card Win95's `DETECTS3801` finds, and claiming it would offer this driver for
parts it has no code for.

| Key | Meaning |
| --- | --- |
| `Description` | The entry as it appears in the Have Disk list. |
| `VideoMemoryBytes` | The VRAM the *physical* card has, which narrows the mode list. |
| `CompatibleId` | Optional. Emitted in the compatible-ID field, hardware-ID field left empty. |
| `MiniVdd` | Optional, default `$true`. `$false` gives this model no mini-VDD. |

`MiniVdd = $false` moves `HKR,DEFAULT,minivdd` out of the shared
`[Velocity9x.Registry]` and into each `[Velocity9x.Registry.<chip>]`. The manual
model AddRegs only the shared section plus its own, so it ends up with no
mini-VDD, while every PCI model still gets one. It is done by omission rather
than by writing an empty value afterwards, so it does not depend on SetupX
applying `AddReg` sections left to right; the per-chip sections are always
present because declaring `ManualSelect` forces them.

Why it exists: a Win9x display devnode is started by the VDD loading the
mini-VDD named there. On the 486's Win95 4.00.950 `v9xmini.vxd` does not load,
so the devnode never reached `DN_STARTED`, Device Manager reported **Code 24**,
Display Properties then offered no modes at all, and the desktop stayed on the
4-bpp `vga.drv` row — a driver that was working perfectly underneath and never
being asked to enable. Clearing that one value took the devnode to `Problem 0`
and the driver to `enable-ok`. Measured 2026-08-22; see
[the handover](../handoffs/2026-08-22-vlb-manual-select-handover.md).

What it costs is the mini-VDD's DPMS and mode-save callbacks, not the
framebuffer: a family setting this should have chips that read their own
aperture. `Assert-V9xInf` checks both directions — the value absent from the two
sections the manual model reads, and present in every per-chip section so no
PCI model loses it.

`Description` is emitted inline and double-quoted, matching the per-chip model
lines. It may not contain `,`, `=` or `%` - the first two are SetupX field
separators and the third would read as a `%token%` the INF never resolves - nor
`DDC` or `carddvdd`, which `Assert-V9xInf` forbids anywhere in a generated INF.
`Get-V9xFamilies` additionally requires it to be unique across every family's
manual descriptions *and* every chip's `DeviceDesc`: it is the only thing
distinguishing the entry, with no hardware ID to fall back on, so a duplicate
would make the pick a coin toss for a human the way a duplicate PCI ID does for
Windows.

**The MODES list is derived, never declared.** `Get-V9xFamilyManualSelectModes`
returns the intersection of every chip's `Modes`, in the first chip's order,
narrowed to those where `width * height * bpp/8 <= VideoMemoryBytes`. The
intersection is because a model with no hardware ID can be picked over any card
in the family, so it may only offer what all of them serve; the fit is exact
rather than approximate because `test_mode_pitches_are_packed`
(`tests\host\test_hw16_modes.c`) proves every mode is packed linear. Modes are
pruned here rather than refused at Enable, where the failure is a black screen
and a stage code at the next boot. The 2 MiB S3 card drops two of the twelve
rows its chips declare against 4 MiB: 16bpp 1280x1024 (2.5 MiB) and 32bpp
1024x768 (3 MiB).

The generated model gets its own `[Velocity9x.Install.Manual]` and
`[Velocity9x.Registry.Manual]`, and AddRegs the shared `Velocity9x.Registry`
alongside its own. Declaring `ManualSelect` therefore also forces per-chip
registry sections even in a single-chip family, so no chip's full list leaks
into the shared section the manual model reads.

It also gets a `LogConfig=Velocity9x.LogConfig`, and that is not optional. A
PCI model needs no such thing: the bus reports what the card decodes, and the
Configuration Manager builds the devnode's resource list from it. A model with
no hardware ID sits on a device the enumerator only knows exists, so unless the
INF states the resources, the devnode has none — and Device Manager reports
**"This device is not present, not working properly, or does not have all the
drivers installed. (Code 24)"**, while Display Properties refuses with "your
display adapter is not configured properly". The driver loads and runs in that
state; it is simply never asked to enable, so the symptom looks like a driver
fault and is not one. Measured on the 486 on 2026-08-22.

The emitted section is the standard VGA resource map, and it is what every
display model in Win95's own `MSDISP.INF` uses — all twenty of them share one
`VGA.LogConfig`:

```
[Velocity9x.LogConfig]
ConfigPriority=HARDWIRED
IOConfig=3B0-3BB
IOConfig=3C0-3DF
MemConfig=A0000-AFFFF
MemConfig=B8000-BFFFF
MemConfig=C0000-C7FFF,D0000-D7FFF,E0000-E5FFF,E0000-E7FFF
```

The linear framebuffer is deliberately not declared, exactly as it is not
there: `MSDISP.INF`'s own S3 models have linear apertures and use this same
section, and on the 486 the aperture sits at `0x7F000000`, far above anything
the Configuration Manager arbitrates. `Assert-V9xInf` requires the reference
and a section carrying `ConfigPriority` with at least one `IOConfig` and one
`MemConfig`; a family declaring no `ManualSelect` must not mention it at all.

`LogConfig` is applied by SetupX when the model is installed, so changing it
means re-running the install — replacing the driver files on disk does not
revisit the devnode.

`Generate = $false` and `ManualSelect` are incompatible: a family with no
models section has nowhere to put the model.

What pins all of this, beyond the schema checks above:

* the hardware-ID set equality is unaffected - an ID-less line contributes no
  `PCI\VEN_` match, so it passes by construction;
* every line in the models section must be either a `PCI\VEN_...&DEV_...`
  model or, when `ManualSelect` is declared, the one literal manual line. Any
  accidental second ID-less model fails the build, and a family that declares
  none may not mention `Velocity9x.Install.Manual` at all;
* `[Velocity9x.Registry.Manual]` must hold exactly the derived `MODES` list and
  nothing else, so a pruned mode cannot reappear;
* the effective default mode - `Inf.DefaultMode`, or whatever
  `build-active-package.ps1 -ForceModeIndex` overrides it with - must be one
  the manual model advertises, because `DEFAULT,Mode` is written by the shared
  registry section this model also AddRegs. A forced index outside the derived
  list is refused at build time rather than shipped.

There is deliberately no host test and no family-matrix row for the pruned
list. A pseudo-row would break `test_mode_tables_match_manifests`, which
insists every matrix row equals the family's hand-written C table row for row,
and C-side servability of every member mode is already proven at the chips'
declared VRAM by `test_advertised_modes_are_servable`. The 2 MiB packed fit is
the only new claim, and the assertions above are what hold it.

## Package

`ModesSummary` and `HalDescription` are lines `MANIFEST.TXT` states.

`GlideWrappers` is optional and defaults to `$true`: the package carries
`GLIDE2X.DLL` and `GLIDE3X.DLL`, the Glide wrappers over the render
interface, and the INF copies them with the version check that keeps a newer
one. `$false` drops both from the package, the INF, `INSTALL.TXT` and the
floppy text, so a card with its own Glide keeps it. `check-tree.ps1` requires
`$false` of every family that claims a vendor `121A` (3dfx) chip, and
`Assert-V9xInf` forbids any Glide line in such a family's INF.

## Vm

```powershell
Vm = @{
    Emulator = '86box'      # or 'none' for physical-hardware-only families
    Controller = 'virge_dx_pci'
    Profile = 'Win86SE'
    Port = 9869             # remote-agent port for this guest
    ReferenceProfile = 'Win98SE-Native-S3'
    ReferencePort = 9870
    Modes = @('640x480x8', '1024x768x16')
    Targets = @(                       # one per chip; required when >1 chip
        @{ ChipId = 'virge-dx'; Profile = 'Win86SE'; Port = 9869 }
        @{ ChipId = 'trio64'; Profile = 'Win98SE-Trio64'; Port = 9871 }
    )
}
```

`run-vm-mode-matrix.ps1 -Family <id> [-ChipId <chip>]` takes the port, the
package directory and the mode list from here. `Emulator = 'none'` makes it
refuse with an explicit real-hardware-only error rather than silently testing
the wrong guest.

`Targets` is one VM per chip, and a multi-chip family with an emulator must
declare it: without it a matrix pass on one guest would read as a pass for the
whole family, which is exactly the claim a merged binary has to prove. The
family is green only when every target passes from the same package.

## Backend

The family's I/O-free policy backend — the half under `src\chipsets` that the
backend registry dispatches to by PCI id and the host tests exercise.

```powershell
Backend = @{
    Getter = 'v9x_s3_virge_backend'     # C function returning the ops table
    Header = 'velocity9x/s3_virge.h'    # include that declares the getter
    Sources = @(                        # what the host test builds compile
        'src\chipsets\s3\virge\backend.c'
    )
}
```

Two things are generated from it, so a family never edits them by hand:

* `src\common\backend_registry_table.inc` — one dispatch row per chip in
  `Chips`, all pointing at this family's `Getter`. Regenerate with
  `scripts\update-backend-registry.ps1` after adding a family or changing a
  PCI id; `check-tree.ps1` regenerates and compares, so a stale checked-in
  table fails the tree check. The table keeps the registry's allowlist
  meaning: a row exists only because a manifest lists the chip.
* the host builds' chipset source list — `build-host.ps1` and
  `build-host-msvc.ps1` compile the union of every family's
  `Backend.Sources`, so the backend joins the host tests by existing.

`Build.Sources` is separate and unaffected: it is the driver binary's compile
list, and tier-0 families deliberately ship no policy-backend code in it.

## Adding a family

1. Create `packaging\families\<id>\family.psd1`.
2. Run `scripts\check-tree.ps1`; fix schema and cross-family errors.
3. Run `scripts\build-host.ps1`. It regenerates `build\host\v9x_family_matrix.h`
   from every manifest and runs the family-matrix tests, which will refuse a
   chip the backend registry does not resolve, a chip that shares a backend
   with another family, an engine capability declared against no engine, and a
   mode the backend cannot lay out in the declared VRAM. This is the cheapest
   feedback in the sequence — no emulator, no Windows.
4. Run `scripts\update-backend-registry.ps1` and commit the regenerated
   `src\common\backend_registry_table.inc`; `check-tree.ps1` fails while it is
   stale.
5. Build it: `scripts\build-active-package.ps1 -Family <id>`.
6. The audit will report any signature that the manifest claims but the
   binary does not produce, and vice versa.

No script edit is needed anywhere in this sequence: manifests are discovered
by glob, and the host builds and registry table derive from them.

## The generated family matrix

`build-host.ps1` writes `build\host\v9x_family_matrix.h` from the manifests and
compiles `tests\host\test_family_matrix.c` against it. The point is that the C
side restates parts of the manifest by hand — the backend registry dispatches
on literal PCI ids, and each backend decides for itself which modes it can lay
out — and nothing else makes the two agree.

The mode check runs one way only, deliberately. `validate_mode` is a layout
calculator bounded by VRAM, not a whitelist, so it cannot be asserted to accept
*only* the advertised modes; it will lay out plenty no INF mentions. What it is
held to is the direction that matters: every advertised mode must be servable,
and a mode that does not fit the declared VRAM must be refused.
