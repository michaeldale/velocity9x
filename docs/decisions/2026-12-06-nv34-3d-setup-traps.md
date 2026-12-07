# FX 5200 3D: the first triangle, after a PGRAPH context load

Date: 2026-12-06
Machine: M-28DFMK, boot 23 (driver 5f8dc2f0, config B, desktop
1280x1024x8). No restart during any of this.
Build: V9XN343D from the worktree at 18f8769b-dirty (the probe and the
builder below, uncommitted at the time of each run).
Plan: [docs/plans/nvidia-nv34-3d.md](../plans/nvidia-nv34-3d.md), Phases 1
and 2.
Evidence: [`3d/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/3d/), one INI
per run, named below.

## The instrument

V9XN343D and N343D.VXD (`tools/diag/nv34_3d*`). Unlike the 2D write
probe it does no bring-up: the driver's 2D engine owns channel 0, so each
batch goes into the driver's push buffer at the PUT PFIFO shows, as the
HAL and the GDI arm do. An op list runs at ring 0 without yielding, so
neither of those can interleave. The words come from the new builder
`src/chipsets/nvidia/nv34/nv34_3d.c` (host-tested), modelled on
xf86-video-nouveau's NV30 EXA init and Mesa's nv30 driver. The 3D object
(class 0697h) goes on subchannel 7, which the 2D opening binds to the
unused image-from-CPU object; each batch binds it back after.

A preflight reads first and writes nothing. It refuses when the push
buffer's DMA object is not at the driver's reserve, or when a RAMHT slot
the probe uses holds one of the driver's handles. Its first run did
refuse, because slots 8 and 9 and the object's instance read
FDFFFFFFh/FFFFFFFFh (`V9XN343D-setup-preflight-refused.INI`). The BIOS
never clears instance memory and the bring-up writes only slots 0-7, so
those words were noise, and the check was narrowed to the driver's
handles.

## What trapped, and why

1. **The live context.** The setup trapped at FP_REG_CONTROL (1450h)
   with PGRAPH ERROR, NSOURCE 00040000h (DMA_WIDTH_B) and NSTATUS
   01000000h (INVALID_STATE) (`V9XN343D-setup-trap-1450.INI`).
   Draining it trap by trap (`recover1`, `recover2`) found the same
   failure on one set of methods, while the rest of the setup went
   through. Trapped: 1450h, 1E98h, 17E0h-17E8h, 1F80h-1FBCh,
   MULTISAMPLE_CONTROL 1D7Ch, TEX_ENABLE 1A0Ch/2Ch/4Ch/6Ch, the stipple
   pattern 1480h-14FCh, DEPTH_RANGE 394h/398h, RC_ENABLE 8FCh and
   VIEWPORT_TRANSLATE A20h-A2Ch. Through: the DMA slots, viewport clip
   and size, RT_ENABLE and the render target, scissor, 1454h, 1D80h,
   1D88h, 1DA4h, blend, depth, stencil, cull, logic op, dither, shade,
   polygon mode, the matrices and VIEWPORT_SCALE.
2. **nouveau's PGRAPH values (`/kernel`)** did not change that set
   (`V9XN343D-setup-kernel.INI`), and added a trap of their own: each
   DMA slot method failed with DATA_ERROR on data 1200h. 1200h is the
   instance of xf86-video-nv's whole-memory DMA object, whose class word
   is 0 (00003000h), where nouveau's DMA objects are class 3Dh. The 2D
   objects never check it. The probe now makes its own class-3Dh object
   at 120B0h, as nouveau's `nv04_dmaobj_bind` does (0000303Dh, length,
   base|2 twice). With it, the DMA slots go through at both PGRAPH
   settings (`setup-dma3d`), and the first set still traps.
3. **The context image.** nouveau gives every new channel a 46DCh-byte
   PGRAPH context of default values (`gr/nv34.c` `nv34_gr_chan_new`).
   This driver never loaded one, so 3D state was whatever the VBIOS POST
   left. Saving the live context (CTX_POINTER 400784h, CTX_XFER 400788h
   = 2, as `nv20_gr_chan_fini` saves) and loading it back changed
   nothing: CTX_CONTROL 10110000h and CTX_USER unchanged, and the 2D fill
   after it exact (`ctxsave`). The saved image has 1,691 non-zero words
   and none of nouveau's 975 default words
   ([`V9XN34CX-saved-boot23.BIN`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/3d/V9XN34CX-saved-boot23.BIN)).
   Loading nouveau's defaults instead (`/ctx`), then re-sending the 2D
   opening (the eight binds, pattern, ROP, clip) ahead of the 3D setup,
   **cleared every trap**.

The fixes are the context image and the class-3Dh DMA object. The
kernel's PGRAPH register values were not needed: the passing runs use
the xf86-video-nv values the driver boots with.

## Results with the context loaded

- **Phase 1 (`setup-ctx`): PASS.** 242 setup words, no trap, the kick
  reaches idle, the target untouched, the 2D fill after it exact.
- **Phase 2 (`tri-ctx`): PASS at 32 and 16 bpp.** Mesa's colour program
  (MOV H0, f[COL0], from VRAM), then two triangles by immediate
  attributes with identity matrices and viewport scale 1 / translate 0
  (the X driver's setup). Every pixel of the rectangle (16,8)-(48,24),
  given by its pixel edges, is red: FFFF0000h at X8R8G8B8 (the engine
  writes alpha into the top byte) and F800h at R5G6B5. Every pixel
  outside it is unchanged, so coverage is exact with edge coordinates.
  No trap; the 2D fill after it exact.

## What it costs the driver (Phase 4)

- The HAL's bring-up must load nouveau's context image, then send the
  2D opening, before any 3D batch.
- The idle test the HAL and the GDI arm share (GET at PUT, PGRAPH STATUS
  0) also passes while a trap holds the engine: the methods wait in
  CACHE1. The probe now also requires PGRAPH_INTR 0. With a trap
  pending, the HAL and the GDI arm would take a stalled engine for idle
  and keep queueing work behind it.

## Side effects on boot 23

- The first trapped run stopped before restoring the scratch window
  (video memory 8 MiB to 8.25 MiB, possibly a DirectDraw surface), and
  the channel stayed held until `/recover` drained it, roughly 3
  minutes later. The GDI arm likely timed out and poisoned itself for
  the rest of the boot; not checked.
- The `/kernel` run held the channel again until `recover4`.
- The PGRAPH context is now nouveau's default plus the 2D opening.
  Instance memory holds the probe's 3D and DMA objects, RAMHT slots 8
  and 9, and the image at 13000h.

## Not measured

- Gouraud shading, textures, Z, blending, fog: Phase 3.
- Whether the engine divides by w on this fixed-function path.
- Whether the context load disturbs anything the 2D opening does not
  re-send.
