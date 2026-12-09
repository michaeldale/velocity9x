# Rage Mobility M/M1 (4C4D) laptops other than the Gateway may not match the INF through Have Disk

Date: 2026-12-09. Status: open (desk finding; no non-Gateway 4C4D board has
been tried).

Source: VOGONS thread "ATi RagePro drivers and software"
(<https://www.vogons.org/viewtopic.php?t=106052>), posts
[p1398584](https://www.vogons.org/viewtopic.php?p=1398584#p1398584),
[p1398758](https://www.vogons.org/viewtopic.php?p=1398758#p1398758) and
[p1453906](https://www.vogons.org/viewtopic.php?p=1453906#p1453906): the
Mobility M (4 MiB) and M1 (8 MiB) share `1002:4C4D` and ship in many Dell
and Compaq laptops with their own subsystem IDs.

## What the tree does

Verified in code:

- The Mobility-M row declares `SubsystemId = '2150107B'`, the Gateway's
  (`packaging/families/ati/family.psd1:106`).
- `scripts/lib/inf.ps1:212-219` then writes that chip's model line with the
  SUBSYS-qualified hardware ID first and the bare `VEN_1002&DEV_4C4D` only
  as the compatible-ID field. Its own comment says Windows 98's Have Disk
  "is not always" consulting the bare ID.

Inferred: on a Dell or Compaq 4C4D laptop the qualified ID does not match,
and whether Have Disk offers our driver depends on the compatible-ID path
the comment calls unreliable. The M1's 8 MiB is also untested; the Gateway
is 4 MiB.

## What would close it

1. One install on a non-Gateway 4C4D machine, or in a guest with the
   subsystem ID changed, recording whether Have Disk lists the driver.
2. If it does not, add the known Dell and Compaq subsystem IDs as further
   model lines, or drop the subsystem qualification for this row as other
   rows in `family.psd1` already do where a bare ID was enough.
3. Check memory sizing and the Direct3D heap on an 8 MiB M1.
