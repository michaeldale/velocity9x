# Check for updates: offer the release to a test build with the same number

Date: 2026-12-14. Status: **parked, nothing coded.** Michael: plan it, do
it later.

## The fault

Step 8 of `docs/RELEASING.md` moves main to the next version as soon as a
release ships. Every build from main between releases, test zips included,
therefore carries the number of the release that will follow it.

When that release ships, two checks call the test build current:

- **The update server.** `inc/endpoint.php:142` in the
  `v9x_update_checker` plugin offers an update only when
  `version_compare($installed, $latest['version'], '<')`. Otherwise it
  answers `status=current`.
- **V9XUPD.** `tools/diag/update_win32.c:1129` refuses a release unless
  `v9x_update_version_compare(release->version, V9X_VERSION_STRING)` is 1,
  meaning strictly newer.

The result is "Velocity9x X is the latest release" on a build that is
older than release X.

**Seen:** GitHub issue 47. The T60 owner ran
`velocity9x-1.5.0-6f4029f0-ati-x1300-mobility-test.zip` and on 11 Dec
Check for updates said 1.5.0 was the latest. That was answered on the
issue, and they can update now that 1.7.0 is out.

**Affected now:** the 1.8.0 test builds posted on issues 49 (GMA 945
lighting, 5dd3a665) and 50 (HD 2500 decal, 82c2d9d2). When 1.8.0 ships,
tell those testers to install it by hand. This plan cannot reach
binaries that are already out.

## What already exists

- **The signed release file.** SIGNED.TXT carries `Build=<commit>` under
  `[Velocity9xRelease]` (`include/velocity9x/update_release.h`), and
  `v9x_release_read` already fills `struct v9x_release_info.build`. The
  release's build ID is therefore signed and parsed; nothing compares it
  yet.
- **V9XUPD's own build.** V9XUPD knows its build as `V9X_BUILD_ID`: the
  commit, with `-dirty` for an uncommitted tree.
- **The check request.** It sends only `app`, `version` and `family`. The
  confirmation box tells the user so (`update_win32.c:1311`). That text
  changes if the build is sent too.

## Rule

A build is older than release X when its version is lower, **or** when
its version equals X and its build ID is not the release's build ID.

This holds because the version is bumped right after a release: every
commit labelled X predates the commit release X was built from. The one
exception is the window between building release X and the step-8 bump,
when a commit labelled X can postdate the release. Close it by making the
bump the next commit after the release commit (RELEASING.md already
orders it so), or accept that window.

Compare the commit only. Strip a trailing `-dirty` from the local ID
before comparing, so a dirty dev build of the release commit still
counts as that release.

## Steps

1. **Server (`v9x_update_checker`, separate GitLab repo, live on push;
   Michael deploys).**
   - `inc/endpoint.php`: read an optional `build` parameter.
   - When `$installed` equals `$latest['version']` and `build` is present
     and differs from the release's build, answer `status=update`
     exactly as for an older version.
   - With no `build` parameter (every V9XUPD up to 1.8.0), keep today's
     answer.
   - The release row needs its build ID. Take it from the signed file the
     plugin already serves (`endpoint.php:294`) or store it with the
     release. Check `model.php` and `updates_set_release` for where
     releases live.
   - Count these checks as `update` in the stats.
   - Lint with php -l, push, and ask Michael to deploy.
2. **Client (`tools/diag/update_win32.c`).**
   - Send `&build=<V9X_BUILD_ID>` (URL-encoded) on the check.
   - Change the confirmation text to say the build is sent.
   - At line 1129, accept a release whose version equals ours when
     `release->build` differs from our commit, with `-dirty` stripped.
     Keep refusing a lower version.
   - Put the comparison in `src/common/update_proto.c` as a pure function
     (for example `v9x_update_release_is_newer(release_version,
     release_build, own_version, own_build)`) with host tests in the
     existing update test:
     - lower and higher versions;
     - same version with a different build;
     - same version with the same build;
     - the same build with `-dirty`;
     - an empty release build, which must refuse so an old signed file
       does not change behaviour.
3. **Gates and a run.**
   - Run `build-host.ps1` and `run-checks.ps1`.
   - On one tester, install a test build labelled with the current release
     number and run Check for updates. Expect the offer, then the install,
     then "latest" on the release build. The update-cycle fixture
     (`build-update.ps1 -TestKey`) may cover this without a real release.
4. **Record.** Add a CHANGELOG line: test builds from this version on are
   offered the release with their number. Add a RELEASING.md note that
   the bump commit must directly follow the release commit.

## Not in scope

- Rescuing test builds already posted. Their V9XUPD sends no build ID.
- Showing the build ID anywhere new in the UI.
