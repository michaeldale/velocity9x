# A Velocity9x package for Windows 98 QuickInstall

Date: 2026-12-09

Status: Proposed, nothing coded or measured. Four decisions owed (below).

## Context

Windows 98 QuickInstall (oerg866/win98-quickinstall) ships a driver
library that its installer applies to whatever hardware it finds. GitHub
issue 180 there asked for Velocity9x to be included. The maintainer's
position, as stated in the thread (2026-11 to 2026-12-08):

- Vendor drivers stay preferred wherever a card has one, unless there is a
  clear, proven advantage.
- Velocity9x can never be in the base library while it overwrites the
  Glide DLLs: a Voodoo beside the 2D card would lose its own.
- The GMA family might go into the "extra library".
- Concrete ask: a QuickInstall build of the driver whose file names do not
  conflict with any known driver's.

Michael offered in the thread to split out the chips that never had a
Win9x driver and to build without Glide.

## What the tree does today

Read from `scripts/lib/inf.ps1` and the family manifests on 2026-12-09:

- Every family except 3dfx (`Package.GlideWrappers = $false`) installs
  `GLIDE2X.DLL` and `GLIDE3X.DLL` into SYSTEM with copy flag 40
  (`COPYFLG_NO_VERSION_DIALOG` plus in-use): the file already there is kept
  if its version resource is newer.
- **Defect, independent of QuickInstall.** The comment at the Glide copy
  lines says the 3dfx GLIDE2X builds on hand are versioned 1.00 and 2.61,
  and that the comparison "has to be revisited" at Velocity9x 1.0. It was
  not. At 1.5.0 ours is newer than a 1.00 GLIDE2X and replaces it. The
  2.61 GLIDE2X and the 3.10 / 3.03 GLIDE3X builds recorded in
  `docs/decisions/` are still kept.
- Every family installs `ATI3DCIF.DLL` with flag 12, overwriting, on
  purpose (ATI's talks only to ATI's driver). On a machine that also runs
  ATI's own Rage driver, ours replaces theirs.
- Every other file is `v9x*`: `V9XDISP.DRV`, `V9XMINI.VXD`, `V9XSETP.DLL`,
  `V9XHAL.DLL`, `V9XGL.DLL`, `V9XTRACE.EXE`, `V9XUPD.EXE`.
- Registry writes are under Velocity9x's own names: the `OpenGLDrivers`
  value `Velocity9x`, `Run\V9xSyncModes`, `RunOnce\V9xSettingsPage`, the
  Display `shellex` handler `Velocity9x`. None replaces another driver's.
- No generated INF has a `DriverVer` line.
- The vbe family matches `PCI\CC_0300` as a compatible id, so it can
  claim any VGA-class adapter that nothing better matches.

## Which chips have a vendor Win9x driver

From memory, not checked against vendor archives; Phase 0 confirms the
uncertain rows before the list is used.

| Family | Vendor Win9x driver exists | None |
|---|---|---|
| ati | mach64-vt2, rage-iic, rage-mobility-m, rage128, rv280 | cedar, caicos, juniper, redwood, turks, trinity, carrizo, mullins, oland, rs690, rv515, rv610, rv630, cezanne |
| ati, unsure | rv380 (X600: last Catalyst for 9x may or may not cover it) | |
| intel-gma | | every chip in the family (915GM and later) |
| nvidia | riva128, nv34 | gt218, gt218-g210, g96 |
| matrox, s3, sis, 3dfx | every chip | |
| vbe | n/a (generic) | |

## Decisions owed

1. **Which chips.** (a) Only chips with no vendor driver, which is what
   the maintainer asked for. (b) Every chip, with an INF that Windows ranks
   below a vendor INF. Proposed: (a). It needs no ranking trick and matches
   the stated policy.
2. **Glide and 3DCIF.** (a) Leave all three DLLs out of the QuickInstall
   build. (b) Ship them under `v9x*` names that no game loads, which is
   the same as leaving them out. Proposed: (a). The user can add them
   later from the full package.
3. **The updater.** `V9XUPD.EXE` installed from a QuickInstall build would
   offer the full package and bring the Glide and 3DCIF DLLs back.
   (a) The QuickInstall build carries an edition marker that the updater
   and the update server honour. (b) Leave the updater out of it.
   Proposed: (a), with the server change in the `v9x_update_checker` repo.
4. **The vbe family.** Its `CC_0300` match competes with whatever generic
   driver QuickInstall chooses. Proposed: leave vbe out of the
   QuickInstall build.

## Phases

### Phase 0: measure how Windows picks between two INFs

The thread disagrees on what decides "newer". Two different mechanisms are
involved, and neither has been measured here:

- **INF selection.** Rank first (hardware id over compatible id). Between
  equal ranks, Win98 is believed to compare the `DriverVer` date, falling
  back to the INF file's date when there is none (corma16's screenshot
  points that way). Win95 is believed to ignore `DriverVer`.
- **File copy.** Version resource of the file against the one in SYSTEM,
  under the copy flags (oerg866's point; flag 40 above).

On 86Box Win98 SE and Win95 guests (the B10 Have Disk clones), install
two INFs that match the same hardware id and vary `DriverVer` and file
date; note which one Windows picks. Record in
`docs/decisions/YYYY-MM-DD-inf-ranking-win98-win95.md`, including the
hypotheses the runs kill. Confirm the vendor-driver table's unsure rows at
the same time. Only decision 1 (b) depends on the ranking result.

### Phase 1: fix the Glide version guard in every package

Done 2026-12-09 for 1.5.0, the second option: our GLIDE2X.DLL and
GLIDE3X.DLL carry FILEVERSION 1.0.0.N (N = major * 10000 + minor * 100 +
patch, 10500 for 1.5.0; `scripts\common.ps1`, `-BelowVendorGlide`), below
every 3dfx build on record (lowest 1.0.1.106), and still rising with each
release. The updater replaces a Glide file that is ours by its
ProductName whatever its number, so the 1.1.0-1.4.1 copies (product
version, "newer" than 1.0.0.N) are replaced on the update after 1.5.0's
updater is installed; a Have Disk reinstall over them keeps them, which
costs nothing at 1.5.0 because Glide is unchanged since 1.4.1. check-tree
asserts both Glide builds pass the switch, and the build checks the
stamped version. Not run: the Have Disk case below; the agent refuses to
start `RUNDLL.EXE` (it can start a DOS VM), and no 86Box guest was up.
The original text of this phase follows.

This ships in the normal packages, whatever happens with QuickInstall.
Make sure a 3dfx GLIDE2X or GLIDE3X of any version is never replaced,
while our own older build still is. Options, to settle in the phase:
copy only if absent (`COPYFLG_NO_OVERWRITE`, 0x10) and have the INF or
updater replace ours only when it carries our marker (the Glide 3 plan
already identifies ours by its `V9XGLD3.LOG` marker); or stamp our Glide
DLLs with a version below every 3dfx one. Add a check-tree assertion so
the rule cannot drift again. Evidence: a Have Disk install on a guest
with a 1.00 GLIDE2X in SYSTEM, which survives.

### Phase 2: a QuickInstall edition in the build

- A per-chip manifest field saying whether a vendor Win9x driver exists,
  validated by `scripts/lib/family.ps1` and required for every chip.
- `build-all-packages.ps1 -Edition QuickInstall` produces a separate zip
  per family (or one combined zip, if QuickInstall's library layout wants
  that). Its INF lists only the chips decision 1 allows, copies no Glide or
  3DCIF DLL, and carries the edition marker from decision 3.
- check-tree assertions on the generated INF: every copied file is
  `v9x*`, and no listed chip has a vendor driver.
- The release still builds and signs the normal packages unchanged.

### Phase 3: fit QuickInstall's library

Ask the maintainer for the library's layout and how the installer picks
an INF from it. That's a post on the issue, so Michael's approval comes
first. Then match it. Not known yet: whether QuickInstall wants one INF
or one per family, and whether it re-packs files.

### Phase 4: install from a QuickInstall image

- An 86Box guest with a chip that has a vendor driver in QuickInstall's
  library: the vendor driver installs and Velocity9x does not.
- A real machine with no vendor driver (the GMA 950 netbook, or the
  Haswell): Velocity9x installs from the QuickInstall image; release
  probes pass; SYSTEM has no Glide or 3DCIF DLL from us.
- Record both in `docs/decisions/`.

## Not in this plan

- WINVBE or any other third-party VBE driver. The maintainer has refused
  it, and it is not ours to package.
- Changing what the full packages install, beyond Phase 1's guard fix.
