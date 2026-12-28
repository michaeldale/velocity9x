# Releasing Velocity9x

From a tested `main` to a release people can download from GitHub and that
installed copies can update to with **Check for updates...**. The order
matters: the update server mirrors the GitHub release, and the updater
trusts only what `SIGNED.TXT` in that release says.

Building itself is in [BUILDING.md](BUILDING.md); the updater's design is in
[plans/optional-update-checker-and-auto-updater.md](plans/optional-update-checker-and-auto-updater.md).

## What you need

- The build toolchain from BUILDING.md (Open Watcom, the Windows 98 DDK).
- `gh`, signed in with permission to create releases on
  `michaeldale/velocity9x`.
- The **release signing key**: a 64-hex-digit Ed25519 seed whose public half
  is `V9X_RELEASE_PUBLIC_KEY_HEX` in `include/velocity9x/release_key.h`.
  It is never committed. Provide it one of three ways:
  - `V9X_SIGNING_KEY` set in the environment;
  - `V9X_SIGNING_ENV_FILE` naming a private `KEY=value` file that holds a
    `V9X_SIGNING_KEY=` line;
  - `build-release.ps1 -EnvFile <that file>`.

  `build-release.ps1` refuses to sign unless the key derives exactly the
  public key in `release_key.h`.
- Admin access to the update server (the `v9x_update_checker` plugin), either
  through its MCP tools (`updates_*`) or its admin page, **Updates >
  Releases**.

## 1. Finish the changelog

The version in `include/velocity9x/build.h` is already the one being
released; it was bumped when the previous release went out (step 8).

- In `CHANGELOG.md`, change `## X.Y.Z - not yet released` to
  `## X.Y.Z - YYYY-MM-DD`, and check that every user-visible change since the
  last release is listed with its evidence.
- In `README.md`, update the **Current version** paragraph and its
  `releases/X.Y.Z` link.
- Review the whole of `README.md` against the changelog, not only that
  paragraph. It is the first page people read, and it drifts:
  - **Supported cards** and **What each card runs**: add every chip the
    release newly claims, with its package, and correct the row of every
    chip whose support changed (a new API, a lifted limit, a fix).
  - **Measured limits**, the per-API sections (Direct3D, OpenGL, Glide,
    ATI 3DCIF) and **Common questions**: the features and extensions
    listed match what the release offers.
  - **Measured frame rates**: add a row or update a figure only from a
    recorded measurement, with its version.
  - Remove or reword anything the release made untrue, such as "not yet",
    "untested" or a warning that no longer applies. Keep each claim to
    what a record in `docs/decisions/` measured.

Commit: `Date the X.Y.Z changelog for release`.

## 2. Build and gate from a clean tree

```powershell
./scripts/run-checks.ps1
./scripts/build-vga-survey.ps1
```

`run-checks.ps1` builds every family package (`build-all-packages.ps1`) and
must pass. The tree must be clean: a `-dirty` build id is refused in step 3.

Then check those packages on hardware. First see which machines answer:

```powershell
./scripts/run-release-checks.ps1 -MachineList <release-machines.psd1> -List
```

It asks every machine in the list once, in parallel, and prints which are
online, their agent, boot and whether the desktop is ready, ending with a
`-Machine` line for the ready ones. It also runs the family package's
V9XTRACE on each machine to read which display card is present this boot
(its `[Card]` section), and compares that with the entry's `PciId`
(`'1002:9901'`, or an array). A machine whose present card differs is
refused before anything is installed, in the listing and in a real run, and
the record's Builds table names the card it found. Remote-help owners swap
cards: on 2026-11-19 the 0.57.0 checks ran the `ati` package on an HD 7470
fitted where the list said HD 7660D. Pick from it and run:

```powershell
./scripts/run-release-checks.ps1 -MachineList <release-machines.psd1> -Machine <names>
```

A machine that has not answered within `-ReachSeconds` (65: a remote-help
machine checks in once a minute when idle) is skipped and the run goes on.
It prints one line per machine as each finishes.

It rebuilds the probes with the packages' build id, then on every
machine at once installs the machine's family package by WININIT renames
and `reset`, checks each installed file's hash, and runs V9XD32 (once per
switch the list gives), V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS, V9XD9 and
V9XFBCMP. V9XD9 is the only one that draws with DirectX 9 shaders.
V9XWPRS presents into a window through DirectDraw and OpenGL, times it and
reads the window back through GDI; the record sets its times beside the
previous release's. V9XFBCMP, last, compares the frame buffer with what
GDI reads, which matters wherever GDI draws into a copy of the desktop
(the `vbe` package, the `ati` package's Radeons from 0.47.0). Both came
out of 0.47.0, where only a windowed Quake 3 run found a slow present and a
fault in that copy. The evidence goes to
`docs/probe/<version>-release-checks-<date>/`, one folder per machine, and
the record to `docs/decisions/<date>-<version>-release-checks.md` (never
over an existing one): status, builds, results, every verdict that changed
since the previous release's checks folder, and what was not covered.
`-Baseline` first records the drivers the machines have now (`-baseline`
record).

3DMark 2000 is slow and does not run unless asked for: `-ThreeDMark` adds a
grabbed default run (V9XTRACE frame grabs) on the machines whose list
entry gives its `ThreeDMark` input sequence. From 0.48.0 it stops three
minutes after it starts drawing (`-ThreeDMarkMinutes`, 0 for the whole run
and its score screenshot): the grabs and every counter below come from the
first game test, and a whole run took 6 to 16 minutes in the 0.47.0
checks. Run it on
one or two machines with `-Machine`, when a release changes what 3DMark
draws, not on every check. It runs before the probes, and the record
reports its V9XTRACE counters for that run alone. Three findings are
flagged for a look at the grabs, because each once needed someone watching
the screen to catch: draws into the page on screen (`DrawsIntoPresented`,
the 0.34.0 HD 4600 flicker), no linear magnification asked for
(`FilterMagSeen` without LINEAR, the 0.34.0 point-sampled sky), and
engine timeouts or resets. The run stops early, with a screenshot, if
3DMark crashes, shows a dialog that is not its own, or stops flipping for
two minutes.

Finish the record by hand only where it says `TODO`: whether this release
caused each change, with the evidence. `-SummaryOnly` rewrites it from the
evidence folder after a machine is rerun (move the old one aside first).

The machine list names hosts and remote-help machines, so it is kept
outside this repository (`V9X_RELEASE_MACHINES` can name it).

## 3. Build the release folder

```powershell
./scripts/build-release.ps1
```

This writes `releases/X.Y.Z/`:

- one `velocity9x-X.Y.Z-<family>.zip` per family, plus
  `velocity9x-survey-X.Y.Z.zip`;
- `SHA256SUMS.txt` over the zips;
- `SIGNED.TXT`: each family zip's name, size and SHA-256 under the release
  key's Ed25519 signature, already verified by the script;
- `README.md`, the per-version index, and an updated `releases/README.md`.

It compiles nothing and refuses if `build/packages.json` disagrees with
`build.h` or was built from a dirty tree. A published version folder is
fixed: `-Force` replaces it, and is only for a version that has not gone out.

## 4. Commit the downloads

Commit `releases/X.Y.Z/` and `releases/README.md`:
`Publish the X.Y.Z downloads`, naming the commit the packages were built
from. Push `main`.

## 5. Create the GitHub release

Tag the publish commit and attach every zip, `SHA256SUMS.txt` and
`SIGNED.TXT`:

```powershell
$v = "X.Y.Z"
gh release create "v$v" --repo michaeldale/velocity9x --target main `
    --title "Velocity9x $v - <one-line headline>" `
    --notes-file <notes.md> `
    (Get-ChildItem "releases/$v/*.zip").FullName `
    "releases/$v/SHA256SUMS.txt" "releases/$v/SIGNED.TXT"
```

The notes follow the previous releases: one paragraph on what the release
is, `Built from <commit>`, a link to `CHANGELOG.md` at the tag, and the
"read before installing" warning about what was and was not tested from
these archives. Mark it `--prerelease` only for a beta: the update server
then puts it on the beta channel, which installed updaters do not ask for.

Zip names must stay `velocity9x-<version>-<family>.zip`: the server takes
the family from the name. A family renamed since an earlier release (0.14.0
called the Matrox package `matrox-m2`) needs an alias on the server
(**Updates > Apps**, `matrox-m2=matrox`).

## 6. Mirror it to the update server

Through MCP:

```
updates_publish_github_release(app: "velocity9x", tag: "vX.Y.Z")
```

or **Updates > Releases > Fetch from GitHub** in the admin page. The import
downloads every zip, checks each against `SHA256SUMS.txt` and GitHub's own
digest, takes `SIGNED.TXT` (the asset, else the committed copy at the tag),
and **refuses the whole release** if a zip's signed SHA-256 differs from the
one it mirrors. Read the warnings it returns: "No SIGNED.TXT" means installed
updaters cannot update to this release.

## 7. Check what clients will see

```bash
curl "http://michaeldale.com.au/v9update/check?app=velocity9x&version=<previous>&family=s3"
```

expect `status=update`, `latest=X.Y.Z` and a `signed=` line. Then confirm
the server serves the signed file and a package byte for byte:

```powershell
$v = "X.Y.Z"
Invoke-WebRequest "http://michaeldale.com.au/v9update/signed/velocity9x/$v" -OutFile signed.txt
(Get-FileHash signed.txt).Hash -eq (Get-FileHash "releases/$v/SIGNED.TXT").Hash
```

and the same for one zip's `url=` from the check reply against its file in
`releases/$v/`. Finally, on a machine running the previous release, click
**Check for updates...** on the Velocity9x tab and take it through to the
restart. Updaters exist from 0.15.0 on; anything older updates by hand once.

## 8. Open the next version

Bump `include/velocity9x/build.h` (the string and the three numbers) and add
`## <next> - not yet released` to `CHANGELOG.md`. Commit:
`Bump the version to <next>, unreleased: ...`.

## 9. Update the website (optional)

[velocitydrivers.org](https://velocitydrivers.org) is built from the
separate `velocity-drivers` repository (Astro, static). Its downloads page and
release history read the GitHub releases at build time, so a rebuild alone
shows the new version there. The rest is hand-edited and is worth updating
after a release that adds a chip, changes what a chip runs, or records a new
measurement. It does not block the release; skipping it leaves the site one
version behind until the next update.

In that repository:

1. **Hardware** (`src/data/hardware.ts`): add a record for each chip the
   release newly claims, and update the record of each chip whose support,
   known issues or results changed. Use the README's **Supported cards**,
   **What each card runs** and **Known issues** as the source, link each
   claim to its record in `docs/`, and claim no more than they do.
2. **Games and benchmarks** (`src/data/games.ts`): add each new measured
   result with its machine, resolution, settings, driver version and a link
   to the record it came from. Only recorded measurements; never a figure
   from an intermediate build presented as the release's.
3. **Docs**: the package table in `src/content/docs/supported-hardware.md`
   when a family gains a chip, and the homepage's fallback version in
   `src/pages/index.astro`.
4. **Release post**: `src/content/blog/velocity9x-X-Y-Z.md`, summarising the
   changelog entry, and a line in the site's own `CHANGELOG.md`.
5. **Build and check**: `npm run build` (fetches the releases, validates the
   data's cross-references, mirrors the downloads for period browsers), then
   `npm run check:links`. Commit and push.
6. **Deploy**: `scripts/deploy.sh --no-build` uploads `dist/` and keeps the
   previous copy for rollback. It needs an SSH key the web server accepts
   for the site's account; the site repository's README has the details.
   Then check the homepage shows the new version and the new pages load.

## Things not to do

- Never sign with the test key (`release-sign.ps1 -TestKey`,
  `build-update.ps1 -TestKey`). They exist for local update-cycle fixtures;
  anyone can sign with the test key.
- Never commit the signing key or a file that holds it.
- Never replace a published zip. Publish a new version: installed updaters
  refuse anything that is not newer, and changed bytes under an old version
  break every checksum already handed out.
- Replacing the release key means every installed updater refuses releases
  signed with the new key. Ship the new public key in a release still signed
  with the old one first.
