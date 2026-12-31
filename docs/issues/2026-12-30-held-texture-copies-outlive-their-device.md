# DirectX 8 and 9: a closed device's texture copies stay in memory until the program ends

Date: 2026-12-30, the night to the 31st. Measured on the GMA 950 netbook (W9QI2BE2),
Windows 98 SE, boot 552, driver 1.14.0 build e4467f5d8 (`V9XHAL.DLL` CRC32
`3024F097`), 640x480x16 full screen, dispbench 76e0e29.

Status: open. The amount is measured; the cause is found by reading and fits it to
the byte or nearly. No build with a change has been run.

## Measured

dispbench's `handles` soak through DirectX 9 makes 3,000 small textures and draws them
all, lets them go, then makes 21 devices one after another, each with 1,286 textures
made, drawn and released; and round again. Every texture and device is released.

| | Free physical memory | Free page file |
|---|---|---|
| 5 minutes, first to last sample | 689 to 183 MB | 957 to 451 MB |
| 10 minutes | 677 to 0.1 MB, gone after 7 minutes | 954 to 11 MB |

(MB of 1,000,000 bytes.) In 20 minutes both reached nothing, and the soak still ran to
its end with no wrong colour and nothing refused. All of it came back when the program
ended.

A fit over the samples gives 3.26 MB for a device that had 1,286 textures, which is
**2,530 bytes a texture**. The device that had 1,286 and then 3,000 cost 7.6 MB, 2,550
for each of the 3,000: it goes by the most textures alive at once, not by how many were
made.

What loses nothing on the same night:

- `churn`, one device that makes and releases textures all the time: 310,352 in 20
  minutes;
- `ring`, one device with 64 textures.

A Windows 11 PC keeps nothing in the same soak.

## Cause, by reading

At DDI 8 `CreateSurfaceEx` keeps a copy of each surface's halves for up to 16 mip
levels (`V9X_D3D_HELD`, `d3d_core.c`), from the program's own heap. By the structures
it is 16 x (68 + 72 + 16) + 28 = **2,524 bytes**, whatever the texture's size or levels.

It is freed in one place, `v9x_d3d_held_drop`, when the runtime retires the handle.
When the device goes, `V9xDdDestroyDDLocal` calls `v9x_d3d_handles_drop_local`, which
empties the entries and does not free what they point to. The comment above the
structure says so: "Entries dropped with their local object (DestroyDDLocal) leave
theirs to the process's end."

That fits the rest: on one device a released texture's handle is given out again and
its copy filled anew, so nothing grows.

## Who meets it

By reading, every card offered DDI 8, in programs that use DirectX 8 or 9 and make
their device again within one run. A game that has 3,000 textures and buffers would
lose some 7.6 MB each time. Which games do that, and whether a `Reset` counts as a new
local object, was not looked into.

It is likely most of what
[the cost of a device](2026-12-30-each-direct3d-device-costs-system-memory.md) found
through DirectX 8 and 9, 45 and 31 KB: that is 18 and 12 copies. It is not the 13 KB
there through DirectX 7, which keeps no copies.

## Next

1. Free the copies of a local object in `V9xDdDestroyDDLocal`, with
   `v9x_d3d_textures_forget_surface` for each as `v9x_d3d_held_drop` does. To settle
   first: that no context still draws from them when it is called.
   This is not 8172bc03, which dropped copies at `DestroySurface` by their memory and
   was reverted for breaking GTA San Andreas's radar: here the whole object is gone.
2. Run the soak below: free memory should stay level from the second round on.
3. Run GTA San Andreas again all the same.

A copy with room for the levels a surface has, and not always 16, would be some 200
bytes for a texture without mipmaps. A separate matter.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D8 -Db3d8Interface dx9 -Soak handles -SoakSeconds 300
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-215231` (5
minutes) and `20261230-233311` (10), `DB3D8.SOAK-handles.TXT`, `[Soak.Beats]`: `phys=`
and `page=` are bytes free, `units=` textures made. The 20-minute run and the `churn`
and `ring` runs were not committed there.
