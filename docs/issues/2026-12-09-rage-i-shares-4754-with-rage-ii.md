# The original 3D Rage (Rage I) shares device ID 4754 with the Rage II, and we drive it as a Rage II with depth buffering

Date: 2026-12-09. Status: open (desk finding from a forum thread; no Rage I
has run anywhere, nothing measured).

Source: VOGONS thread "ATi RagePro drivers and software"
(<https://www.vogons.org/viewtopic.php?t=106052>), posts
[p1439040](https://www.vogons.org/viewtopic.php?p=1439040#p1439040) and
[p1420854](https://www.vogons.org/viewtopic.php?p=1420854#p1420854).
Read in a cross-review of that thread against the tree on 2026-12-09.

## What the thread says

- The first 3D Rage (Mach64 GT, "Rage I") reports `1002:4754`, the same
  device ID as the 3D Rage II PCI. The two are told apart only by the chip
  revision.
- The Rage I has no depth buffer, no paletted textures and no fog. ATI's own
  later drivers did not support it.

## What the tree does

Verified in code:

- `src/chipsets/ati/mach64_engine.c:31-33` lists `4754` in the Rage II
  class table, and `v9x_m64_chip_class` (`:40-60`) chooses the class from
  the low 16 bits of `CONFIG_CHIP_ID` only. The revision is never read.
- `packaging/families/ati/family.psd1:265-267` binds `4754` as an alias of
  the Rage IIC row ("ATI 3D Rage II PCI"), and
  `src/common/backend_registry_table.inc:46` routes it to the Mach64
  backend.
- The Direct3D HAL publishes a 16-bit Z buffer for the class
  (`src/display32/d3d/d3d_mach64.c:70`, `:249`) and counts depth draws at
  `:829-830`.

Inferred, not measured: on a Rage I the HAL would accept a Z buffer and send
depth-tested draws to a chip with no depth unit. What the chip does with them
(ignore the enable, hang, or draw garbage) is unknown.

## What would close it

1. Find the revision field that separates GT (Rage I) from GT-B (Rage II)
   in `CONFIG_CHIP_ID` bits 31:24, from a source the tree already cites or
   a register dump from a real card. Record it in a decision doc.
2. Either refuse the hardware 3D path on a Rage I (tier-0 or 2D-only), or
   publish no Z buffer, no fog and no paletted formats for it.
3. Host-test the class choice with the revision included.
4. Ideally one real Rage I card, or a field report from one.
