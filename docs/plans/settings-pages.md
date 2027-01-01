# Velocity9x and Velocity9x Advanced in Display Properties

Layout reviewed 2027-01-01 against `6ef290b8a`. Native implementation
and Windows 95 and 98 guest tests are still pending.

Keep **Velocity9x** read-only. It should answer which driver is running,
which paths are accelerated and what to send with a problem report.
**Velocity9x Advanced** owns global settings and per-program exceptions.
Keep the optional **Velocity9x Panel** tab independent. Use the native
Windows 95 and 98 controls and add no further tabs.

## 1. Fit the screen and make Apply reliable

Start in the [dialog resources](../../tools/diag/settings_propsheet.rc)
and [property sheet](../../tools/diag/settings_propsheet.c). The stock page
is 252 × 222 dialog units. Advanced grew to 252 × 234 when the startup logo
got its own row. The largest page determines the size of Display Properties.
Capture the current window at 640 × 480 before changing it. Clipping is a
risk to verify. The [README screenshots](../../README.md#display-properties)
predate the current controls.

### Reviewed layout

Use the interactive mockup as the layout reference. At a 640 × 480 browser
viewport the whole Display Properties window measured 404 × 473 pixels
on either tab, including the two tab rows and OK, Cancel and Apply. Keep
the native page target in dialog units and measure the actual window in
each guest, including machines with the extra Panel tab.

| Page | Group | Contents |
|---|---|---|
| Velocity9x | Adapter | Name, video memory, memory type, core and memory clocks |
| | Display mode | Current and native resolution, refresh, colour depth and switching |
| | Acceleration | GDI, cursor, DirectDraw, Direct3D, OpenGL, Glide 2 and 3 |
| | Status and actions | Driver state, version, Details, Report and Check for updates |
| Advanced | 3D | Direct3D, interface, Program settings, software textures and startup logo |
| | Display | VSync, 16-bit colour, GDI acceleration, hardware cursor and write combining |
| | Settings | Diagnostic logging, Restore defaults, Import and Export |
| | Change summary | When the selected changes take effect |

Keep the logo above Adapter. Pair current and native resolution on one
row. Show driver state and version just above the three action buttons.
On Advanced, show the rule count beside **Program settings...**, pair
the cursor and write combining checkboxes, and reserve the last line for
change timing. Keep OK, Cancel and Apply in the same position on both tabs.

Return both pages to 252 × 222. Reuse the old clocks and reporting area
on Advanced. On the main page, pair short values, move PCI ID, revision,
mini-VDD build and interface detail into **Details...**, and retain About
there. Put **Copy**, **Save as...** and **Send...** together in **Report...**.
If long values do not fit, keep a concise summary on the tab and the full
value in Details and the report. Check the closed drop-downs as well as
the open lists. Keep all existing information reachable by keyboard.

### Make changes predictable

- [ ] Keep separate copies of the last saved settings, pending edits and
  driver observations. Refresh observations on `PSN_SETACTIVE` and before
  reporting. Returning to a tab must preserve pending edits.
- [ ] Stage edits in **Program settings...**. Its OK updates the Advanced
  page, its Cancel discards that dialog's edits. The sheet's Apply or OK
  writes all staged changes. Cancel discards everything since the last
  successful Apply. Returning every control to its saved value clears Apply.
- [ ] Give each write a distinct result for unchanged, saved or failed.
  Today a failed write and an unchanged value both return zero, and the
  page always returns `PSNRET_NOERROR`. On partial failure list what saved
  and what failed, keep the page open, retain failed edits and allow retry
  or Cancel. Never claim that all changes were saved after a failed write.
- [ ] Show the timing before Apply and list only the changes actually saved
  afterwards. For mixed edits use a short summary with details available.
  Keep the current state visible, for example **On now · Off after power cycle**.
  A failed hardware request should show its reason, not a pending restart.

| Effective time | Changes |
|---|---|
| Next applicable program | Direct3D interface, VSync and program rules. The logo applies to the next eligible full-screen game. |
| Restart Windows | Direct3D mode, 16-bit layout, GDI acceleration, software textures, hardware cursor, logging and enabling write combining |
| Switch the computer off and on | Disabling write combining. A warm restart can retain the processor setting. |

**Check before continuing.** At 640 × 480, verify that OK, Cancel and Apply
are visible and clickable. Change VSync, edit an exception, switch tabs and
cancel. Compare the files byte for byte. Repeat with Apply, then with a
read-only `SYSTEM.INI` and a separate failing marker write. Confirm that
retry writes only outstanding changes.

## 2. Add recovery controls and context help

- [ ] **Restore defaults** previews the global overrides it will clear.
  Apply removes recognised overrides so the installed package supplies its
  defaults. Read `Direct3DDefault` from `V9XHW.INI` for the preview. The
  VBE package defaults to software Direct3D. Preserve unknown keys and
  values, program rules and panel settings. Offer a separate **Clear program
  settings** action in the program dialog.
- [ ] Treat `C:\V9XDIAG\NOWC.TXT` as a recovery choice. Keep it by default
  and require an explicit selection to remove it in the reset preview.
  Leave `NOSHADOW.TXT` alone. Explain the file exception in About.
- [ ] **Hardware cursor** uses the existing [cursor setting](../../src/display16/cursor16.c).
  Off writes `HwCursor=0`. On restores the default by removing the key.
  Offer it on supported hardware and allow a stale override to be cleared.
  Distinguish hardware ready, disabled by the user, unsupported and setup
  failure using the driver's `HwCursor` record. Colour pointers can still
  use software.
- [ ] **Diagnostic logging** uses [DebugOutput](../../README.md#turning-off-the-debug-files).
  Off writes `DebugOutput=0`. On removes it. Explain that debug files and
  COM1 output stop after restart, status files remain and old logs stay on
  disk. Warn before sending a report if logging was off during the failure.
- [ ] Support **?**, right-click help and F1 for focused controls. Give
  the default, a reason to change it and the effective time. Explain
  tearing, 5:5:5 colour compatibility, software textures and the global
  DirectX 5 limit. Keep short labels in the controls themselves.

**Check before continuing.** Test reset and Cancel on VBE and a hardware
Direct3D package. Include a manual recovery marker and an unknown INI value.
On a supported Intel Gen3 machine verify cursor changes after restart. With
logging off, check that status still works and existing logs survive.

## 3. Refresh status and reports

Share collection and formatting between the [status reader](../../tools/diag/settings_status.c),
the property sheet and the [standalone window](../../tools/diag/settings_win32.c).
Keep `V9XSET.EXE` usable when Display Properties is unavailable. The pages
must not probe hardware or load a graphics runtime to populate a row.

- [ ] Use the existing `V9XMODES.INI` display and recommendation records for
  native size. Show **Unknown** when the evidence is missing. Distinguish a
  known native size unavailable in Windows from a selectable mode.
- [ ] Move the existing clocks to Adapter. Preserve shared-clock wording
  and show unavailable readings explicitly. Add the cursor state from step 2.
- [ ] For OpenGL, Glide 2 and Glide 3, first inventory reliable evidence of
  the installed provider and last successful renderer. Distinguish installed,
  last used, software, hardware and unknown. A DLL or an old log alone cannot
  establish acceleration. Check packages that retain vendor Glide. If needed,
  have each Velocity9x provider publish a small status record on successful
  use with build and session identity. Reject stale records and keep the
  feature useful with logging disabled.
- [ ] Build Copy and Save from the same fresh snapshot. Include active and
  saved values, restart requirements, cursor, logging, logo, program rule
  count and marker state. Label old observations. Exclude unsaved edits.
  Save plain text offline with overwrite confirmation and write-error handling.
  Keep **Send...** on the existing [V9XUPD preview and consent path](../../tools/diag/update_win32.c).
  Explain that sending can include more diagnostic files than the summary.

**Check before continuing.** Apply a change and copy without reopening
Display Properties. Confirm the saved value changed while a boot-time value
still records the previous state. Compare copied and saved text. Test missing
records, a driver upgrade, a software renderer, vendor Glide and no network.
Check the longest report for truncation. Leave sensor polling and engine
health to the [live health plan](settings-page-live-health.md).

## 4. Extend program settings

Ship the editor improvements first. Add each new override only after its
runtime reads it and a guest test demonstrates the effect.

1. Rename **Interface exceptions...** to **Program settings...**. Add
   **Browse...** for an EXE, retain manual entry and show the matched file
   name. Matching is case-insensitive by basename, so two copies of
   `GAME.EXE` share a rule. Warn before replacing an existing entry. Ensure
   OK cannot silently discard a typed edit awaiting **Add or change**.
2. Give each field **Use global setting**. Keep existing
   `[Velocity9x.Direct3DDdi]` entries and levels 5–8. Explain hardware
   fallback and flag rules blocked by global DirectX 5 only. Preserve
   inactive rules. Removing the last override removes the program row.
3. Add per-program VSync. Proposed `[Velocity9x.VSync]` values are 0 for
   Game decides, 1 for Always on and 2 for Always off. An absent entry
   inherits the global value. Zero therefore matters when the global value
   forces sync. [dd16.c](../../src/display16/dd16.c) currently sets shared
   flags that the [HAL](../../src/display32/ddhal_core.c) reads at flip time.
   Resolve the calling program separately, cache the choice per process,
   avoid file access during flips and leave shared flags unchanged. Explain
   that copied presentations may see no effect.
4. Add per-program startup logo choices in proposed
   `[Velocity9x.StartupLogo]` with 0 for Off and 1 for On. Use the same
   lookup rules in [Direct3D](../../src/display32/d3d/d3d_core.c),
   [OpenGL](../../src/opengl/gl_surface.c) and [Glide](../../src/glide/glide_surface.c).
   Preserve the [existing eligibility and skip rules](3d-startup-logo.md).

**Check before continuing.** Test a listed and unlisted executable in both
launch orders, then together while sharing DirectDraw. Verify actual flip
waits, logo behaviour and interface selection. Include conflicting global
settings, duplicate names, deleted rules, a renamed EXE and a fresh launch
after Apply. A rule for one process must never change another's behaviour.

## 5. Export and import

- [ ] Export saved global settings and program rules to a versioned,
  human-readable INI file. Represent inherited values explicitly so an
  import can restore the destination package's defaults. Exclude unrelated
  `SYSTEM.INI` sections, diagnostic logs, panel values and recovery markers.
  State the exclusions in the dialog.
- [ ] Parse into a temporary model. Validate names, sizes, versions,
  duplicate keys, ranges and hardware support. Reject truncated input.
  Preview changes and skipped entries before staging them. Keep unrelated
  program rules and unsupported settings untouched. Apply and Cancel use
  the same path as manual edits.

**Check before continuing.** Round-trip a configuration and compare its
effective settings. Import it on a different family. Test malformed and
oversized files, an unknown version, a read-only destination and Cancel.
No input may direct writes outside the supported settings.

## Verification and delivery

Deliver the five steps separately. The editor and status work can proceed
independently once step 1 is in place. Export follows the program rule format.

- [ ] Write failing host tests for reproducible defects first. Cover dirty
  state, partial saves, defaults, stale status, precedence and import parsing.
  Follow the [driver boundaries](../specifications/win9x-driver-boundaries.md)
  for shared policy. Run `scripts/check-tree.ps1`, `scripts/build-host.ps1`
  and `scripts/run-checks.ps1` for the implementation.
- [ ] Capture Windows 95 and 98 at 640 × 480 and 1024 × 768. Check normal
  and large fonts, keyboard navigation, long labels, both tab arrangements
  with and without Panel, and the stock Display Properties tabs.
- [ ] Record the build, machine, before and after files, screenshots and
  observed results in [decisions](../decisions/). Identify checks still
  unrun. Update the README screenshots, settings instructions, recovery
  guidance and this plan as each step ships.
