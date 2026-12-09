# No original Rage Pro (4742/4744/4750) has run; the forum reports Pro-versus-XL differences our XL-only measurements would miss

Date: 2026-12-09. Status: open (needs a card on the fleet or a field
report).

Source: VOGONS thread "ATi RagePro drivers and software"
(<https://www.vogons.org/viewtopic.php?t=106052>), read in a cross-review
against the tree on 2026-12-09. Post ids are given per item.

## The gap

`README.md:15-16` lists "Rage Pro" among the parts with hardware 3D, and
`docs/STATUS.md` lists "the rest of the Rage II and Rage Pro lines" as
recognised and never run. Only the Rage XL PCI (`4752`) and the Rage
Mobility-M (`4C4D`) have run. Every other Rage Pro class ID is an alias of
the Mobility-M path (`packaging/families/ati/family.psd1`,
`src/chipsets/ati/mach64_engine.c:34-38`), so blend, fog and composite rules
measured on the XL are assumed for the original Pro and the LT Pro.

## What the thread reports, under ATI's own drivers

Differences between chips in the Rage Pro class (not measured by us):

- The XL bilinear-filters alpha-blended textures; the Pro and LT Pro do not
  ([p1392657](https://www.vogons.org/viewtopic.php?p=1392657#p1392657)).
- Drakan's detail texturing draws figures black on a Pro and correctly on an
  XL with the same driver
  ([p1370156](https://www.vogons.org/viewtopic.php?p=1370156#p1370156)).
- 3DCIF games on XL/XC AGP sometimes start only after a resolution or
  colour-depth change
  ([p1378469](https://www.vogons.org/viewtopic.php?p=1378469#p1378469),
  [p1453176](https://www.vogons.org/viewtopic.php?p=1453176#p1453176)).
- 1024x600 is offered on the Pro and not on the XL
  ([p1446541](https://www.vogons.org/viewtopic.php?p=1446541#p1446541)).

Other reports worth a check on the fleet:

- **Dithering.** ATI's "reduce dithering" setting visibly changes Turok
  ([p1379539](https://www.vogons.org/viewtopic.php?p=1379539#p1379539),
  [p1400686](https://www.vogons.org/viewtopic.php?p=1400686#p1400686)).
  The Rage IIC path draws with dithering off
  (`docs/decisions/2026-10-02-rage-iic-triangles-and-gouraud.md`) and no
  Mach64 source mentions it, so we likely show more banding than ATI's
  driver at 16 bpp. Deciding whether to honour the D3D dither render state
  is a plan item.
- **8 bpp horizontal-line snow** on early Rage chips and the VT2, worse when
  the palette or gamma is rewritten, also seen in emulation
  ([p1444557](https://www.vogons.org/viewtopic.php?p=1444557#p1444557),
  [p1449880](https://www.vogons.org/viewtopic.php?p=1449880#p1449880)).
  One palette-rewrite check at 8 bpp on the 86Box VT2 guest and the Rage
  IIC would show whether our DAC writes hit it.
- Many Rage XL PCI boards (215R3LASB41) have a 32-bit memory bus
  ([p1385906](https://www.vogons.org/viewtopic.php?p=1385906#p1385906)).
  Inferred: a possible reason the XL is our slowest Rage Pro-class result.
  Check the bus width on our XL before comparing.

## What would close it

1. An original Rage Pro (AGP `4742` or PCI `4750`) on the test fleet, or a
   field report, running the composite, filtering and fog probes and Drakan.
2. Until then, either move "Rage Pro" in the README's hardware-3D list to
   "recognised, never run", or qualify it as the Rage Pro class measured on
   the XL and Mobility-M.
