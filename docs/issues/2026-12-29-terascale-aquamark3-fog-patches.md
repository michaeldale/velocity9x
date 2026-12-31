# AquaMark 3 on the HD 5450: pale straight-edged patches in the fog scene's sky

Date: 2026-12-29. Status: open; not known to be a fault of ours.

W9QI0DAD, HD 5450 (`1002:68F9`), Windows 98, boot 194, commit `f3670aa6f`,
AquaMark 3 score measurement at 1024x768x32, 4x anisotropy.

## Seen

In "3D Volumetric Fog", frames 3870 and 4120 of the five taken there have flat,
pale, straight-edged shapes in the sky, six-sided where whole
([frame 4120](../probe/hd5450-3dmark03-aquamark3-2026-12-29/aquamark3-fog-frame-4120.png)).
The sky's light shafts go through them. The ground, craft and smoke look right,
and so do the other scenes looked at.

## Not known

Whether AquaMark draws the scene so. The frames kept from the t630's Radeon,
which draws AquaMark 3 right, have none from this scene.

## 2026-12-29, later: a frame without them

With the vertices shaded by the card (boot 200,
[record](../decisions/2026-12-29-terascale-vertex-shaders.md)) frame 3914 of
the same scene has a smooth sky
([frame](../probe/terascale-vertex-hd5450-2026-12-29/aquamark3-fog-frame-3914.png)).
It lies between the two that had the patches, but it is neither of them, so
this does not say they are gone.

A likely cause, not tested: until commit `5aea52550` the core drew the back
faces of every draw under a pixel shader whose vertices the processor had
shaded, on every card
([issue](2026-12-29-rtx3080-dragothic-archers-covered.md)). The run with the
patches was one of those; the card culls for itself.

## Next

Take frames 3870 and 4120 again on the HD 5450. If the patches are gone, close
this.
