# Video playback and decoding: hardware scaling and YUV first, MPEG-2 motion compensation second, bitstream engines last

Date: 2026-12-17. Status: proposed, nothing coded, nothing run on a machine.
Answers the feature gap in
[`../issues/2026-11-06-no-yuv-surfaces-or-overlay.md`](../issues/2026-11-06-no-yuv-surfaces-or-overlay.md).
Read at `99e825bb` plus the OpenGL texture-size work since committed as
`0b156974`.

How far each statement can be trusted:

- **[M]** measured by this project; the record is linked.
- **[D]** stated in a vendor datasheet, PRM or errata sheet.
- **[S]** read in a reference driver's source. It says what that driver does,
  not that our machine does the same.
- **[R]** reported by someone else: release notes, a review, a forum.
- **[E]** an estimate or inference made here. Not evidence.

## 1. Executive summary

1. **The first win is probably scaling, not colour conversion or decoding.**
   The HAL does not claim stretched blits, so DirectDraw emulates them on the
   CPU. VLC 0.8.6 puts its picture in video memory and then asks for a
   stretched blit, so that emulation reads video memory, and the netbook's CPU
   reads video memory at **25.7 MB/s** [M]. A 720x576 frame would cost about
   32 ms to read at 16 bpp and 65 ms at 32 bpp [E], against the 40 ms a frame
   lasts. Phase 0 tests this before anything is built.
2. **Unmodified players can benefit through plain DirectDraw.** VLC 0.8.6 asks
   for a YV12 overlay, then a YV12 surface and a blit, then RGB [S]. We offer
   neither of the first two, so it converts every frame to RGB on the CPU.
3. **GMA 900, 950, 3100 and 3150 can share one implementation** for YUV
   blits, overlay and motion compensation. The differences are small and
   known: section 4.2.
4. **On GMA 950, MPEG-2 hardware decoding means motion compensation only.**
   The mobile 945 datasheet withdrew its hardware VLD, and the errata sheet
   says Intel's own driver turned it off for corruption, with no fix
   planned [D]. Bitstream parsing, inverse quantisation and the iDCT stay on
   the CPU.
5. **Motion compensation may not pay.** It is at most 20 to 30 % of MPEG-2
   decoding time [R], and the GPU route adds work: 16-bit residuals written
   to video memory. One XvMC user measured *more* CPU with it than
   without [R]. It has a go/no-go gate after a standalone test.
6. **Shader H.264 and MPEG-4 on Gen3: no.** Section 7.4 gives the reasons.
7. **DXVA 1.0 is a real Windows 98 interface.** Intel's PV 6.2 driver shipped
   it for Windows 95, 98 and Me [R], and 98 SE's DirectDraw asks our driver
   for the motion compensation callbacks each time it describes it [M]. We
   decline them today. It is the preferred decoding interface, subject to a
   cheap probe.
8. **Full decoding starts with the HD 4600**: a documented engine, no
   firmware to load, and a ring of the kind the HAL already drives. AMD's
   UVD needs firmware, clocks and an undocumented message format, so it
   comes after.

**Minimum viable implementation:** Phases 0 to 2, which are the measurement,
the conversion policy, and a stretching YUV and RGB blit on the Gen3 3D
engine. It helps every codec, touches no new hardware unit, and needs no
change to any player.

## 2. What exists, and what is missing

### 2.1 Reusable

| Piece | Where | Use for video |
|---|---|---|
| Runtime engine dispatch | `V9X_ENGINE32_OPS` in `src/display32/ddhal_internal.h`, `v9x_engine32()` in `ddhal_core.c` | Append one pointer to a video table. Null means no video, so each backend opts in alone |
| Gen3 ring, wrap plan, breadcrumb, async submit | `v9x_d3d_i9xx_ring_submit`, `_submit_blt`, `_render_drain` in `d3d_i9xx.c`; `i9xx_ring.c` | All Gen3 video work |
| Gen3 fragment program encoder: 16 samplers, 32 constants, 64 ALU and 32 texture slots | `src/chipsets/intel/i9xx_fs.c`, modelled on the host by `tests/host/i9xx_fs_sim.c` | YUV conversion program, testable without hardware |
| Map and sampler state | `v9x_i9xx_build_map_state`, `v9x_i9xx_build_sampler_state` in `i9xx_texture.c` | Needs 8-bit and 4:2:2 formats |
| Stream decoder allowlist | `v9x_i9xx_decode_*` in `i9xx_3d_decode.c` | Every new packet must be added, or the stream is refused |
| 32 MiB pool of system RAM in the GTT | `intel_pool16.c`, `i9xx_pool.c`, `loader.asm`, `d3d_place.c` | Frames and references. Sampling measured exact [M]; a Z buffer in it draws correctly [M] |
| Write-combined aperture | `src/common/mtrr.c`, `pat.c` | CPU uploads: 2,814 MB/s raw, 4.22 cycles a byte through Lock [M] |
| Page flips through the ring | `i9xx_flip.c`, `engines/i9xx_scanout.c` | Pattern for overlay flips |
| Physically addressed cursor image on 945 | `i9xx_cursor.h`, `cursor16.c` | The overlay register page has the same need |
| Versioned HAL export | `V9xRenderInterface`, `r3d_abi.h` | Pattern for a video interface, if one is needed |
| Haswell ring on a second engine (BCS) | `eng_hsw.c`, `hsw_pipe.c`, `loader.asm` | Pattern for the video ring |
| AMD microcode loading, first 256 MiB of VRAM, ring at 240 MiB | `vi_cp.c`, `si_*`, `V9X_EG_RING_OFFSET` | UVD firmware and buffers |
| CPU use sampler, frame grabs, counters | `V9XCPU.EXE`, `V9XTRACE.EXE` | Benchmarks |

Write-combining figures:
[`2026-10-25-intel-gen3-write-combining.md`](../decisions/2026-10-25-intel-gen3-write-combining.md).
Pool:
[`2026-11-12-intel-gen3-texture-pool-phase3.md`](../decisions/2026-11-12-intel-gen3-texture-pool-phase3.md)
and [`2026-12-07-gen3-depth-in-pool-hang.md`](../issues/2026-12-07-gen3-depth-in-pool-hang.md).

### 2.2 Limits in the current code

1. **No FourCC is published.** `v9x_dd_refresh_info` sets `lpdwFourCC = 0`
   (`dd16.c:1098`). `UpdateOverlay` and `SetOverlayPosition` exist in the
   callback table and nothing fills them.
2. **Blits are one depth and unscaled.** `v9x_srccopy_body`
   (`ddhal_core.c:2808`) takes the bytes per pixel from the desktop and
   returns `NOTHANDLED` when the sizes differ.
3. **Claiming a capability is a promise.** For a claimed operation,
   `NOTHANDLED` reaches the program as `DDERR_UNSUPPORTED`; it does not fall
   back to emulation
   ([record](../issues/2026-08-14-directdraw-hal-nohardware.md)). Once
   `DDCAPS_BLTSTRETCH` is claimed, every stretched RGB blit in video memory is
   ours too, so a CPU fallback for each shape is required.
4. **All 32 `engine_caps` bits are taken** (`engine_abi.h`). Video
   capabilities need a new field in `V9X_DD_ENGINE` and an ABI bump. The
   shared block is 20,480 bytes (`runtime.asm:234`).
5. **The pool is for textures only.** Heap 1 excludes
   `DDSCAPS_OFFSCREENPLAIN` (`dd16.c`), and `v9x_d3d_place_pool_wanted` asks
   for `DDSCAPS_TEXTURE`. Stolen memory alone leaves about 5 MiB on the
   netbook.
6. **Lock waits for the whole engine.** There is no per-surface "last used"
   sequence, so locking the next video frame can wait for unrelated drawing.
7. **The Gen3 map builder wants page-aligned bases.** That is this driver's
   choice, not a documented rule. A YV12 surface's U and V planes are not page
   aligned, and programs compute their addresses from the pitch, so they
   cannot be padded.
8. **Aperture reads are slow and have hung this part.** 25.7 MB/s; a bulk
   hash of 600 KB
   [hung the 945GSE](../decisions/2026-09-15-bulk-aperture-reads-hang-the-945gse.md).
   No design here may read frames back in normal use.
9. **OpenGL converts on the CPU.** VLC's OpenGL output is compiled for
   `GL_RGBA` on Windows [S], and the ICD has no YCbCr texture. Larger textures
   fix blank pictures, not conversion cost.

### 2.3 User mode to VxD

None of the first three stages needs a new mini-VDD call per frame. The HAL
runs in ring 3 with the registers, ring and aperture mapped. The mini-VDD is
needed once a boot, for a physical page (overlay on 945) and to open the video
ring (Haswell), through the existing PM API (`V9XMAPI.INC`).

## 3. Where a frame's time goes now

Path for VLC 0.8.6, DirectX output, window not at the video's own size. From
the source of 0.8.6h, the version Debian keeps, not 0.8.6i itself.

```
decode to system memory  ->  convert to RGB  ->  write RGB to video memory
   (codec, CPU)               (CPU)               (CPU, write-combined)
                                                        |
        screen  <-  write RGB  <-  scale  <-  READ video memory (CPU, 25.7 MB/s)
                         DirectDraw's emulation
```

| 720x576, 25 fps | Data | CPU share on a 1.66 GHz Atom |
|---|---:|---:|
| Read back for emulated scaling, 16 bpp | 20.7 MB/s | about 80 % [E from M] |
| The same at 32 bpp | 41.5 MB/s | over 100 %: cannot keep up [E from M] |
| Upload YV12, at 1 to 4.22 cycles a byte | 15.6 MB/s | 1 to 4 % [E from M] |
| Convert YV12 to RGB, at an assumed 4 to 15 cycles a pixel | 10.4 Mpixel/s | 2.5 to 9 % [E] |

The first two rows are why Phase 2 stretches RGB as well as YUV. They are
inference from code and one bandwidth figure. If Phase 0 disproves them, the
order of Phases 2 and 3 should be reconsidered.

Target path:

```
decode to system memory  ->  copy YV12 to video memory  ->  GPU converts and scales
                                  (1.5 bytes a pixel)        or the overlay does at scanout
```

One copy remains. VLC decodes to system memory on purpose because reading
video memory is slow [S]; with 25.7 MB/s reads that is right for any software
decoder, so "decode straight into video memory" is not a goal.

## 4. Hardware capability

### 4.1 Gen3: documented, seen in source, unknown

| Function | Status on 945GM/GSE (GMA 950) | Evidence |
|---|---|---|
| MPEG-2 motion compensation | Documented. Uses the texture cache and filter, with 4:2:0 planar input | [D] 309219 section 10.4.1.7.4; packets in `i915_xvmc.c` [S] |
| Hardware VLD | **Do not use.** Revision 005 removed it. Erratum 8: black blocks, no fix, disabled in Intel's driver | [D] 309219 revision history; 309220 erratum 8 |
| iDCT alone | Not found. The decode-mode field has two named values, MC and VLD+IDCT+MC | `i915_structs.h` [S] |
| YUV to RGB in the sampler | Exists for packed 4:2:2 (`SS2_COLORSPACE_CONVERSION`). Coefficients not documented | [S] `i915_video.c` |
| Planar YUV | Three 8-bit maps and a shader. Intel's author "couldn't get" the planar sampler mode to work | [S] `i915_video.c` |
| Overlay: YUY2, UYVY, YV12; BT.601 and BT.709 | Supported by Linux on every Gen3 chip | [S] `intel_overlay.c` |
| Overlay scaling | 5-tap horizontal, 3-tap vertical on 945G. Up to 8:1 down | [D] 307502, [S] |
| Deinterlacing | Bob and weave documented. Sampler deinterlacer bits exist, values unknown | [D], [S] |
| Asynchronous upload | No copy engine separate from the ring. "Asynchronous" means write-combined CPU writes plus queued blits | [M] |
| Draw from a decoded surface | XvMC's output is sampled by the textured path with no copy | [S] |

**A part-number trap.** The desktop 82945G (`8086:2772`) datasheet does list
"VLD/iDCT" and Pineview's lists VLD [D]. No open driver uses either. They stay
out of this plan unless motion compensation proves worthwhile.

### 4.2 One implementation for GMA 900, 950, 3100 and 3150

| | 915G/GM (2582, 2592) | 945G/GM/GSE (2772, 27A2, 27AE) | G33/G31 (29C2) | Pineview (A011) |
|---|---|---|---|---|
| 3D engine, YUV shader blit | Same builders | Reference | Same | Same; already runs our Gen3 engine [M] |
| Overlay register page | Physical address | Physical address | Graphics address | Graphics address |
| Motion compensation | Refused by Intel's driver ("needs KMS support") | Enabled | Enabled | Covered by the Gen3 test, not by name |
| Pool | Yes | Yes | Yes | Yes (gate in `loader.asm`) |
| Render clock | 133 to 333 MHz, per part | 166 MHz (GSE) to 400 MHz | per part | 200 MHz [D] |

Overlay row from `overlay_needs_physical` in Linux 6.6
`intel_display_device.c` [S]. So: one implementation, one address rule, and
the GMA 900 held back for motion compensation until it has its own run.

### 4.3 Bitstream engines, per generation

Decoding only. "PRM" says whether the volume is in our library.

| GPU | Engine | MPEG-2 | H.264 | VC-1 | VP8 | HEVC | VP9 | Firmware | PRM |
|---|---|---|---|---|---|---|---|---|---|
| Gen3 | none | MC only | - | - | - | - | - | - | none public |
| GM965 (Gen4) | none | MC in shaders | - | - | - | - | - | - | yes |
| GM45 (Gen4.5) | VCS | yes | not offered by the VA driver | - | - | - | - | none | yes |
| Ironlake (Gen5) | VCS | yes | yes | - | - | - | - | none | yes |
| Sandy Bridge HD 2000/3000 | VCS | yes | yes | yes | - | - | - | none | yes |
| Ivy Bridge HD 2500/4000 | VCS | yes | yes | yes | - | - | - | none | no: video codec part missing |
| **Haswell HD 4400/4600** | VCS | yes | yes | yes | - | - | - | none | commands yes, video volumes 8 and 9 missing |
| Broadwell | VCS | yes | yes | yes | yes | - | - | none | no |
| Skylake | VCS | yes | yes | yes | yes | 8-bit | - | none | commands yes |
| UHD 630 (Coffee Lake) | VCS | yes | yes | yes | yes | 8 and 10-bit | 8 and 10-bit | none for decode | as Skylake |

From `i965_device_info.c` (Intel VA-API driver), Intel Media Driver's README
and Linux's `i915_pci.c` [S]. Velocity9x has no Broadwell, Skylake or later
display support today, so their rows depend on that work first.

| AMD GPU | Engine | MPEG-2 | MPEG-4 ASP | H.264 | VC-1 | HEVC | VP9 | Limit |
|---|---|---|---|---|---|---|---|---|
| HD 2900 (R600) | none listed | - | - | - | - | - | - | - |
| RV610/RV630/RV670 (HD 2000/3000) | UVD 1 | shaders | - | yes | yes | - | - | 2048x1152 |
| RS780/RS880 | UVD 1, absent on five ids | shaders | - | yes | yes | - | - | 2048x1152 |
| RV7xx (HD 4000) | UVD 2 | shaders | - | yes | yes | - | - | 2048x1152 |
| Cedar, Redwood, Juniper (HD 5000) | UVD 2.2 | shaders | - | yes | yes | - | - | 2048x1152 |
| Caicos, Turks, Cayman, Trinity | UVD 3 | yes | yes | yes | yes | - | - | 2048x1152 |
| **Oland, Cape Verde (R7 250)** | UVD 3 | yes | yes | yes | yes | - | - | 2048x1152, level 4.1 |
| Mullins (GCN 2) | UVD 4 | yes | yes | yes | yes | - | - | 2048x1152 |
| Carrizo (GCN 3) | UVD 6 | yes | yes | yes | yes | yes | - | 4096x4096 |
| Cezanne | VCN | yes | yes | yes | yes | yes | yes | 4096 and up |

From Mesa 22.3 `radeon_video.c` and `si_get.c`, Linux `radeon_asic.c` and
`radeon_uvd.c` [S]. "Shaders" is Mesa's own fallback. Every UVD and VCN engine
needs AMD firmware. Hainan has no UVD. UVD engine numbers are AMD's naming as
used by those sources; where a chip sits between two it was not checked.

## 5. Windows 98 interfaces

| Interface | On 98 SE? | Evidence | Verdict |
|---|---|---|---|
| DirectDraw FourCC surfaces and blits | Yes | 98 DDK S3 sample publishes YUY2 (`DDDRV.C:845-859`) | **Use first** |
| DirectDraw overlay | Yes | The same sample, `UpdateOverlay32` in `S3_DD32.C` | **Use second** |
| DXVA 1.0 (DirectDraw motion compensation DDI) | Yes | See below | **Preferred for decoding**, after a probe |
| Vendor MPEG-2 interfaces, 1998 to 2000 | Yes, undocumented | WinDVD 1.2 listed chips by name [R] | No: no specification, long-dead players |
| XvMC as an API | No | X11 only | Copy its *data model* if DXVA fails |
| VA-API subset | No | Linux | Copy its picture and slice structures for bitstream engines |
| Own DLL, `V9XVIDEO.DLL` | Ours to make | - | Only for what DXVA 1.0 cannot carry |

### 5.1 The case for DXVA 1.0

- On an unmodified 98 SE guest with DirectDraw 4.06.03.0518 (DirectX 6.1a),
  DirectDraw asks for GUID `B1122B40-...`
  ([record](../decisions/2026-09-20-the-runtime-asks-for-twelve-guids-and-now-gets-extended-caps.md)) [M].
  That record left it unnamed. It is `GUID_MotionCompCallbacks` in the
  Windows SDK's `ddrawi.h:126`.
- On the i5-4570 the runtime passes an expected size of 30h for it
  (`docs/probe/hsw-4570-ddi7-step5-2026-10-26/`) [M]. That is 48 bytes: two
  DWORDs and ten pointers, exactly `DDHAL_DDMOTIONCOMPCALLBACKS`. The
  structures are in `ddrawi.h`, the Windows 9x header, not only in NT's
  `ddrawint.h`.
- Intel's release notes say PV 6.1 added motion compensation through DXVA for
  Windows 2000, and **PV 6.2 for Windows 95, 98 and Me**, on the 810 and
  815 [R].
- Microsoft's current page says "Windows 2000 Professional" as the minimum.
  The three points above dispute it for this DDI. The page is not evidence
  about 98.

What is **not** known: whether DirectDraw on 98 SE lets a program reach the
callbacks without DirectShow, which DirectX runtime each player needs, and
whether the Overlay Mixer on 98 forwards to them. Phase 0's probe settles the
first.

Limits: DXVA 1.0 covers MPEG-2 (MC, iDCT and VLD modes) and, by later GUIDs,
H.264 and VC-1 VLD. It has no VP9. Colour range and BT.709 signalling are
weak.

### 5.2 What unmodified players should gain

| Player | Last for 98 SE | Expected with no change to it |
|---|---|---|
| VLC 0.8.6i | yes [R] | Overlay or YV12 blit. Read in source, high confidence |
| MPlayer (Ringo builds) | still 98 SE [R] | `-vo directx`: overlay. Not read |
| Media Player Classic 6.4.9.1 | separate 9x build [R] | Overlay Mixer or old renderer. To test |
| Windows Media Player 6.4 | - | Overlay through DirectShow. To test |
| PowerDVD 5 and 6 | 6 [R] | Overlay. Version 5's readme lists DXVA on Intel chips and supports 98 [R], so motion compensation is possible |
| WinDVD 6 | 6 [R] | Overlay. A 2001 version used DXVA on 9x, by Intel's notes [R] |
| ffdshow | - | Overlay. Its DXVA covers H.264 and VC-1, not MPEG-2 [R] |

Nothing in this table has been run on Velocity9x except VLC's OpenGL output.

## 6. Presentation

### 6.1 Overlay against textured blit

| | Textured blit (3D engine) | Hardware overlay |
|---|---|---|
| New hardware risk | None: the ring and engine already in use | Register page, filter table, off sequence that "may hang" without it [S] |
| GPU work a frame | One fill of the window: 15 to 18 Mpixel/s full screen at 25 to 30 fps | None |
| Headroom | 70.7 MTexel/s in 3DMark 2000 on the netbook [M]: about a quarter used [E] | Display bandwidth only |
| Tearing | Yes in a window unless timed to the blank | None: double-buffered at the blank |
| Number of videos | Any | One |
| Screenshots and frame grabs | Show the picture | Show the colour key |
| Covered by other windows | Clipped by DirectDraw, one call a rectangle [M] | Colour key |
| Works on other families | Any with a sampler | Each chip differs |
| Known trouble here | None | The 945GSE's display FIFO has underrun before ([record](../decisions/2026-09-20-intel96-the-watermark-is-programmed-correctly-and-the-pipe-still-underruns.md)) |

Decision proposed: **textured blit first, overlay second.** The blit can be
checked by reading pixels, and it also fixes RGB scaling. The overlay is then
the better full-screen path for an Atom, and it is what VLC and DVD players
try first.

### 6.2 Formats

| Format | Gen3 textured | Gen3 overlay |
|---|---|---|
| YV12, I420 | Three 8-bit maps | Planar 4:2:0 |
| NV12 | 8-bit luma and `MT_16BIT_AY88` chroma; channel order unmeasured | No |
| YUY2, UYVY | `MAPSURF_422` | Packed 4:2:2 |
| RGB565, XRGB8888 | Existing formats | Not implemented by Linux; skip |

YV12 and I420 differ only in plane order. Publish YV12, YUY2 and UYVY first.
I420 and IYUV follow at no cost. NV12 waits for a producer (the bitstream
engines). Planar pitch is a multiple of 128 so that both the luma pitch and
its half satisfy the overlay's 64-byte rule [S].

### 6.3 Colour

- The program is three samples, one offset and three dot products: under 12
  ALU slots of 64. Coefficients are constants, so BT.601, BT.709, limited and
  full range are the same program with different numbers.
- DirectDraw carries no matrix or range. Rule: limited range always; BT.709
  when the source is 1280 wide or more, or over 576 lines; otherwise BT.601.
  A pure function with a host test.
- For 4:2:2, measure the sampler's built-in conversion. If its numbers are not
  BT.601 limited, sample unconverted and use the program.
- Chroma siting: MPEG-2 places chroma half a luma pixel left of centre.
  Getting this wrong is a faint colour shift. Pinned by the host model.

### 6.4 Buffers and waiting

- Video surfaces prefer the pool (heap 1). A 720x576 YV12 frame is 0.6 MiB,
  720p 1.3 MiB, 1080p 3.0 MiB.
- Each placed video surface keeps the breadcrumb sequence of its last GPU
  use. Lock waits for that sequence only, not for an idle engine.
- VLC uses one off-screen surface, so two or three buffers only help programs
  that flip. For the overlay, accept flip chains of up to three.
- A windowed blit goes in after the line the beam is on, using the existing
  scan-line read, and never spins for it: a late frame tears rather than
  burning an Atom's CPU. Full-screen exclusive flips already wait at the
  blank.
- The CPU copy into a locked surface is the player's. We cannot speed it up,
  only keep the surface write-combined and the pitch regular.

## 7. Partial decoding on Gen3

### 7.1 Split of the work

| Stage | Where | Why |
|---|---|---|
| Container, start codes, headers | CPU | Always |
| Variable-length decoding, inverse scan, inverse quantisation | CPU | Hardware VLD is withdrawn on mobile 945 |
| Inverse DCT | CPU (MMX or SSE2) | No separate hardware mode found |
| Motion compensation, averaging, adding residual, clamping | GPU | `3DMPEG_MACROBLOCK` |
| Intra blocks | GPU copies residual as pixels | `3DMPEG_MACROBLOCK_IPICTURE` |
| Scaling, conversion, display | GPU | Section 6 |

### 7.2 What a frame needs [S, `i915_xvmc.c`]

- **Surfaces:** planar 4:2:0, 8-bit colour buffers. Luma and chroma pitches
  are multiples of 1,024. 720x576 takes about 1.2 MB a frame. Four to six
  frames: two references, the current one, and one to three waiting for
  display. That is 5 to 7 MB, so the pool is required on the netbook, and so
  is *rendering* to it. Only Z rendering to the pool is measured.
- **Residuals:** 16-bit, 64 values a coded block, packed in macroblock order.
  At worst 3 bytes a pixel: 1.24 MB a frame. XvMC's buffer is 512 KiB, so
  split a frame by slices.
- **State:** `3DSTATE_BUFFER_INFO` for Y, U, V and the residual buffer,
  `3DSTATE_DEST_BUFFER_VARIABLES` and its `_MPEG` form, maps for both
  references, four small programs. XvMC loads them through
  `3DSTATE_LOAD_INDIRECT`; whether the ring takes them inline is not known.
- **Commands:** 1 to 6 DWORDs a macroblock. 1,620 macroblocks at 720x576 is
  under 40 KB a frame, in about five submissions of the HAL's 2,304-DWORD
  limit.
- **Size limit:** Intel's driver declares 720x576. The packet fields reach
  2,032 pixels, and the 945G datasheet says sources to 1920x1080. Above
  720x576 is unverified.
- **Safety:** the source notes that a macroblock coordinate too far out
  "can" lock the chip. The builder refuses it, and the decoder checks again.

### 7.3 Synchronisation and bandwidth

One ring, in order. A picture's commands follow its references' commands, so
the GPU needs no waits between pictures, only a render-cache flush before a
new frame is sampled. The CPU waits only to reuse a residual buffer: a ring of
three, each with its breadcrumb.

| 720x576, 25 fps | MB/s |
|---|---:|
| Residual writes by the CPU, worst case | 31 |
| Reference reads, B pictures | about 35 |
| Decoded writes | 16 |
| For scale: the panel's own scanout, 1024x576x32 at 60 Hz | 142 |

Memory bandwidth is not the obstacle at this size [E]. The CPU cost of
residuals is: 1 to 4.2 cycles a byte is 2 to 8 % of the Atom at worst, set
against the 20 to 30 % *of decoding time* that motion compensation takes.

**Gate.** Continue past the standalone test only if the same stream decodes
with at least 15 % less total CPU time than the best software path
(libavcodec with its own SIMD) with output within the MPEG-2 limits. Below
that, record the result and stop.

### 7.4 H.264 and MPEG-4 in Gen3 shaders: not worthwhile

- **Precision.** H.264's inverse transform is exact integer arithmetic. Gen3
  shaders compute in floating point and write 8-bit targets. Intermediate
  values need 16 bits; the target formats available do not hold signed 16-bit
  data. One wrong bit spreads through every later frame.
- **Filters.** Quarter-pixel luma uses 6-tap filters in two passes. Each
  sample takes 6 to 36 texture reads; a program may chain only four dependent
  phases.
- **Order.** Deblocking and intra prediction depend on finished neighbours.
  On a ring with a fixed cost of about 5 us a batch [M], a diagonal of
  macroblocks at a time means hundreds of batches a frame.
- **Share.** Entropy decoding stays on the CPU, and for CABAC streams it
  limits an Atom by itself.
- **Fill rate.** 70 MTexel/s is already the budget for showing the picture.

MPEG-4 ASP without quarter-pixel or global motion could use the same packets
(the header has an H.263 four-vector bit [S]). Revisit only if MPEG-2 passes
its gate, and read the rounding-control bit first.

## 8. Bitstream engines

### 8.1 Intel, from the HD 4600

The engine has its own command streamer (VCS), registers at 12000h, the same
layout as the blitter's at 22000h that `eng_hsw.c` drives. Needed:

1. **Ring.** Page, status page and breadcrumb for VCS in the engine reserve,
   opened by the mini-VDD beside BCS and RCS under the same forcewake.
2. **MPEG-2 first** on that ring: fewer buffers, and a known answer from the
   software decoder. `MFX_PIPE_MODE_SELECT`, `_SURFACE_STATE`,
   `_PIPE_BUF_ADDR_STATE`, `_IND_OBJ_BASE_ADDR_STATE`, `MFX_MPEG2_PIC_STATE`,
   `_QM_STATE`, then `MFD_MPEG2_BSD_OBJECT` a slice.
3. **H.264**: adds `MFX_AVC_IMG_STATE`, `_DIRECTMODE_STATE`, `_SLICE_STATE`,
   `_REF_IDX_STATE`, `_WEIGHTOFFSET_STATE`, `MFD_AVC_*` and row-store and
   motion-vector scratch. Baseline, Main and High, 8-bit 4:2:0.
4. **Output** is NV12, Y-tiled. The HD 4600's sampler path must read that and
   convert it. The HAL already handles Y tiling for depth.
5. **Memory.** 1080p is 3.1 MB a frame; level 4.1 needs five frames or so plus
   scratch. The 31 MiB heap and 32 MiB pool hold it, not beside a game.
6. **Hang handling.** Per-engine reset exists on this part; the first version
   only bounds its waits and gives the engine up for the session, as the
   render engine does.

`gen75_mfd.c` is the reference. Sandy and Ivy Bridge follow with
`gen6_mfd.c` and `gen7_mfd.c`. Broadwell and later wait for display support.
HEVC and VP9 exist only from Skylake and Kaby Lake on, through a second
pipeline (HCP). HuC firmware is for encoding rate control, not decoding [S].

### 8.2 AMD UVD, from Oland

1. **Firmware** in VRAM: `TAHITI_uvd.bin` for Oland, from linux-firmware, with
   a stack, heap and session area behind it.
2. **Clocks.** `si_set_uvd_clocks` programs a PLL of its own. The HAL already
   applies VBIOS clocks on SI, a different PLL.
3. **Start.** Reset order, memory controller, VCPU boot, then poll
   `UVD_STATUS` (`uvd_v1_0_start`, `uvd_v2_2_resume`).
4. **Ring** and a command form of register writes naming four buffers:
   message, decoded-picture store, target, bitstream.
5. **Messages** are firmware structures known only from Mesa's
   `radeon_uvd.c`.
6. **Placement.** Those buffers must share one 256 MiB segment. The mapped
   window is the first 256 MiB, so the rule is already met.

UVD is more opaque than Intel's engine: a wrong message is refused by firmware
with little explanation. Hence the order.

## 9. Proposed software

```
 unmodified players            DVD players, test app          patched FFmpeg
        |                              |                             |
  DirectDraw: FourCC,          DirectDraw motion comp        V9XVIDEO.DLL (only if
  stretch, overlay             callbacks (DXVA 1.0)          DXVA 1.0 cannot carry it)
        +-------------+----------------+-----------------------------+
                      |
         V9XHAL.DLL   |   core\video: policy, no registers, host-tested
                      |   formats, matrices, rectangles, buffer rings, checks
                      |
                V9X_VIDEO32_OPS, one per backend, null when absent
        +-------------+---------------+------------------+
   eng_i9xx_video.c   eng_hsw_video.c (VCS)        vi_uvd.c
        |                    |                          |
      Gen3 ring           VCS ring                  UVD ring + firmware
```

One operations table, three layers that can each be absent:

```c
typedef struct v9x_video32_ops {
    DWORD present_caps;   /* V9X_VIDEO_PRESENT_*: formats, stretch, overlay */
    DWORD decode_caps;    /* V9X_VIDEO_DECODE_*: codec and entry point      */
    int (*blt)(const V9X_VIDEO_BLT *blt, int wait);
    int (*overlay_show)(const V9X_VIDEO_OVERLAY *overlay);
    int (*overlay_flip)(DWORD offset);
    int (*overlay_hide)(void);
    int (*surface_busy)(DWORD offset, int wait);
    int (*decode_begin)(const V9X_VIDEO_PICTURE *picture);
    int (*decode_run)(const V9X_VIDEO_PAYLOAD *payload);
    int (*decode_end)(DWORD *sequence_out);
} V9X_VIDEO32_OPS;
```

A sketch, not an ABI. Rules:

- **The 16-bit side stays the authority on what is claimed.** A new
  `V9X_DD_ENGINE.video_caps` says what this boot may advertise; `dd16.c`
  publishes FourCCs and overlay caps from it, as it does Direct3D's.
- **Independent per backend** by that field and by the null pointer. No INI
  key, per the standing rule on gated defaults.
- **Pure code for anything with a right answer**: `src/common/video_fmt.c`
  (sizes, pitches, plane offsets, matrices, source clipping) and a CPU
  converter used both as the fallback and as the test reference.
- **Motion compensation is host-checked** by a small model of the packets that
  rebuilds a frame, in the manner of `i9xx_fs_sim.c`.
- Two payload shapes: macroblocks with residuals (DXVA mode A, XvMC) and
  slices of bitstream (DXVA VLD, VA-API). No third until something needs it.

## 10. Players and libraries

**Recommendation:** change nothing for presentation. For decoding, test with
our own program first, then DXVA 1.0 for existing DVD players, then FFmpeg
inside MPlayer, and VLC last.

FFmpeg 0.5 and 0.6 already have an XvMC path: the decoder produces macroblock
descriptions and residuals and calls the application to render them. That is
exactly the Gen3 payload, so the decoder itself needs no change.

| Project | Files | Change |
|---|---|---|
| FFmpeg 0.5/0.6, motion compensation | `libavcodec/mpegvideo_xvmc.c`, `xvmc.h`, `xvmc_internal.h`; `mpeg12.c` (`mpeg_get_pixelformat`, `mpeg_xvmc_decoder`) | Replace the X11 structures with ours. Keep `ff_xvmc_decode_mb`'s logic |
| FFmpeg 0.6 and later, bitstream | `dxva2.c`, `dxva2_h264.c`; from later versions `dxva2_mpeg2.c` (present in 2.8) | Model for a small hwaccel filling our picture and slice structures. DXVA 2 itself does not exist on 98 |
| VLC 0.8.6, presentation | `modules/video_output/directx/directx.c` (`NewPictureVec`, `DirectXCreateSurface`, `DirectXGetDDrawCaps`, `OverlayDisplay`) | **None expected** |
| VLC 0.8.6, decoding | `modules/codec/ffmpeg/video.c` (`ffmpeg_GetFrameBuf`, new `get_format`), `modules/codec/libmpeg2.c`, `directx.c`, `src/video_output/vout_pictures.c` | A new opaque picture type from decoder to output. Invasive |
| VLC 0.8.6, OpenGL output | `modules/video_output/opengl.c` (`VLCGL_FORMAT`) | Not worth it once DirectDraw works |
| MPlayer | `libvo/vo_directx.c`, `libmpcodecs/vd_ffmpeg.c`, and `vo_xvmc.c` as the model | An XvMC-style video output. Names from memory, not read |

VLC needs the most work because its decoders write into plain memory
pictures. MPlayer already has XvMC output, so it is the cheaper host.

The public VLC Git mirror has no 0.8.6 tags. The files above were read in
Debian's 0.8.6h. The 0.8.6i source archive is on download.videolan.org and has
not been fetched.

Standalone program, `V9XVID.EXE`: raw YUV and MPEG-2 elementary streams, a
software reference, each path selectable, checksums and timings to
`C:\V9XDIAG`. No audio, no container.

## 11. Source changes

| File | Change | Phase |
|---|---|---|
| `include/velocity9x/win9x_ddraw_abi.h` | FourCC, stretch and overlay constants from the 98 DDK (`DDCAPS_BLTFOURCC` 100h, `BLTSTRETCH` 200h, `OVERLAY` 800h); overlay and motion compensation structures; `V9X_DD_ENGINE.video_caps`; FourCC table; ABI bump | 1, 3, 5 |
| `include/velocity9x/video_fmt.h`, `src/common/video_fmt.c` (new) | Formats, layout, matrices, rectangles, CPU converter | 1 |
| `src/display16/dd16.c`: `v9x_dd_refresh_info`, `V9xDdCreateDriverObject` | Publish FourCCs from DGROUP, caps from `video_caps`, heap 1's restriction | 2, 3 |
| `src/display32/ddhal_core.c`: `DriverInit` | Stretch and FourCC caps, `DDFXCAPS_BLTSTRETCHX/Y`, overlay callbacks | 2, 3 |
| the same: `V9xHalCanCreateSurface`, `V9xHalCreateSurface`, `V9xHalDestroySurface` | Accept and place FourCC surfaces | 2 |
| the same: `v9x_blt_body` | Route FourCC and scaled blits before `v9x_srccopy_body` | 2 |
| the same: `v9x_lock_body`, `V9xHalUnlock` | Per-surface wait | 4 |
| the same: `V9xHalFlip`, `V9xHalGetFlipStatus`, `V9xHalSetColorKey` | Overlay chains and destination key | 3 |
| `src/display32/ddhal_internal.h` | Append `video` to `V9X_ENGINE32_OPS` | 2 |
| `src/display32/ddhal_video.c` (new) | Video core, `V9xHalUpdateOverlay`, `V9xHalSetOverlayPosition`, motion compensation callbacks | 2, 3, 5 |
| `src/display32/engines/eng_i9xx_video.c` (new) | Gen3 operations | 2, 3, 5 |
| `src/chipsets/intel/i9xx_video.c`, `i9xx_overlay.c`, `i9xx_mpeg.c` (new) | Pure packet builders | 2, 3, 5 |
| `src/chipsets/intel/i9xx_texture.c`: `v9x_i9xx_map_format_known`, `v9x_i9xx_build_map_state` | 8-bit, AY88, 4:2:2; plane base alignment | 2 |
| `src/chipsets/intel/i9xx_3d_decode.c` | Allowlist entries with bounds | 2, 3, 5 |
| `src/display32/d3d/d3d_place.c`: `v9x_d3d_place_pool_wanted` | Video surfaces in the pool | 2 |
| `src/display32/d3d/d3d_core.c`: `V9xHalGetDriverInfo` | Answer `GUID_MotionCompCallbacks` | 5 |
| `src/chipsets/intel/gma950/gma950_hw16.c`, `src/display16/intel_ring16.c` | Stamp `video_caps`; overlay register page | 2, 3 |
| `src/display16/enable16.c`, `sswitch16.c` | Overlay off before a mode set or DOS box | 3 |
| `src/minivdd32/loader.asm`, `include/asm/V9XMAPI.INC` | Physical page for 945; VCS ring open | 3, 7 |
| `src/display32/engines/eng_hsw_video.c`, `src/chipsets/intel/hsw_mfx.c` (new) | VCS and MFX | 7 |
| `src/display32/engines/vi_uvd.c`, `src/chipsets/ati/si/si_uvd.c`, firmware source (new) | UVD | 9 |
| `tools/diag/video_probe_win32.c`, `video_accel_probe_win32.c` (new), build scripts, `scripts/check-tree.ps1`, `scripts/build-host.ps1`, `scripts/run-release-checks.ps1` | Tests and gates | all |

## 12. References and licences

Velocity9x is GPL version 3.

| Source | Use | Licence |
|---|---|---|
| [xf86-video-intel](https://gitlab.freedesktop.org/xorg/driver/xf86-video-intel) `src/xvmc/i915_xvmc.c`, `i915_structs.h`, `src/i915_video.c`, `src/intel_hwmc.c` | Gen3 motion compensation and YUV | MIT |
| [Linux i915](https://github.com/torvalds/linux/blob/v6.6/drivers/gpu/drm/i915/display/intel_overlay.c) `intel_overlay.c`, `gt/intel_engine_cs.c`, `i915_pci.c` | Overlay, ring bases, engine lists | MIT in the files used |
| [intel-vaapi-driver](https://github.com/intel/intel-vaapi-driver) `src/gen6_mfd.c`, `gen7_mfd.c`, `gen75_mfd.c`, `gen9_mfd.c`, `i965_device_info.c` | VCS programming | MIT |
| [intel media-driver](https://github.com/intel/media-driver) | Gen8 and later; codec table | MIT and BSD, check each file |
| [Mesa](https://gitlab.freedesktop.org/mesa/mesa/-/tree/22.3) `drivers/r600/radeon_uvd.c`, `radeonsi/radeon_uvd.c`, `si_get.c` | UVD messages | MIT |
| [Linux radeon](https://github.com/torvalds/linux/tree/v6.6/drivers/gpu/drm/radeon) `radeon_uvd.c`, `uvd_v1_0.c`, `uvd_v2_2.c`, `si.c` | UVD start and clocks | MIT in the files used |
| [FFmpeg](https://github.com/FFmpeg/FFmpeg/blob/n0.6.7/libavcodec/mpegvideo_xvmc.c) | Decoder side | LGPL 2.1 or later, some parts GPL |
| [VLC](https://download.videolan.org/pub/videolan/vlc/0.8.6i/) | Player | GPL 2 or later |
| Intel PRMs, 309219, 309220, 307502 | Documentation | Facts may be used; do not redistribute |
| AMD UVD firmware | Binary | Redistributable under its own terms, as the CP microcode shipped today |
| Windows SDK and DDK headers | Structure layouts | Transcribe layouts, do not copy files, as now |

- MIT code may go into a GPL 3 program if its notice stays. Where a table or
  sequence is taken, name the file and keep the notice, as the tree does.
- FFmpeg and VLC changes live in those projects' own trees and licences, not
  in the driver.
- MPEG-2, H.264 and HEVC have had patent pools. The driver feeds hardware and
  contains no codec, but shipping a patched player is a separate question to
  ask before doing it. This is not legal advice.

## 13. Phases

Size is relative: S is one new probe or pure module; M a few modules and
several boots; L a new hardware unit; XL a new unit plus firmware or an
undocumented interface.

| Phase | Delivers | Needs | Size | Main risk |
|---|---|---|---|---|
| **0. Measure** | Baselines and three answers | - | S | None |
| **1. Policy** | Host-tested formats, matrices, CPU converter | - | S | None |
| **2. Gen3 scaled YUV and RGB blit** | Faster playback in unmodified players | 0, 1 | M | Claimed stretch affects every program |
| **3. Gen3 overlay** | Tear-free full screen with no GPU fill | 1, pool rule of 2 | M to L | Display hangs, underruns |
| **4. Buffer waits and placement** | No stall on Lock | 2 | S to M | Ordering bugs |
| **5. MPEG-2 motion compensation** | Standalone result and gate, then DXVA 1.0 | 2, 4, own errata decision | L | May not pay |
| **6. Players** | FFmpeg in MPlayer; DVD players tested | 5 passed | M | Old build systems |
| **7. HD 4600 bitstream** | MPEG-2, then H.264 | 1, YUV blit on Haswell | L | Missing PRM volumes |
| **8. Sandy and Ivy Bridge** | The same | 7 | M | An HD 2500 by remote help only; no Sandy Bridge machine reachable when last recorded (2026-12-11) |
| **9. UVD on Oland** | H.264, MPEG-2, VC-1, MPEG-4 ASP | 1, YUV blit on GCN | XL | Firmware interface |
| **10. Gen8 and later, HEVC and VP9** | UHD 630 | Gen9 display support, a loaned machine | XL | Depends on other work |

Phases 5 and 7 are independent of each other. Changes from the order in the
request: the test program moves to the front, because every later phase needs
it; RGB scaling joins the first delivery; the overlay follows the blit; upload
work shrinks to waits and placement, since write-combining is already done.

### Phase 0: measure

1. VLC 0.8.6i with the current driver on the netbook: 720x576 MPEG-2 at its
   own size, then full screen, DirectX output, at 16 and 32 bpp, with
   `V9XCPU`. This tests section 3. **Stop and re-plan if the two differ
   little.**
2. `V9XVAQ`: query the motion compensation container from DirectDraw on 98 SE
   with DirectX 6.1a, 7 and 9, against a HAL build that answers the GUID with
   logging stubs. Does a program reach `GetMoCompGuids` without DirectShow?
3. What DirectDraw sends for a scaled and partly covered blit once stretch is
   claimed: one rectangle or many, and are source rectangles adjusted?
4. Read the Gen3 overlay registers (30000h to 30024h) as the BIOS leaves them.
   Read-only.

### Phase 1: policy

`video_fmt.c` and its tests, written to fail first. BT.601 and BT.709 known
values, limited and full range, odd widths, plane order, clipping a scaled
source by a covered destination.

### Phase 2: Gen3 blit

Builder and host simulation, allowlist, a probe that draws each format at 1:1
and scaled and reads it back, then caps. Claim stretch only on backends that
have it, with a CPU fallback for every shape declined. Accept when: the probe
matches the reference within one level a channel at 1:1; release probes are
unchanged; VLC's log says it created a YV12 surface; a run of Phase 0's table
shows lower CPU. Then Pineview, G31 and GMA 900, one record each.

### Phase 3: Gen3 overlay

Register block, filter table, on, flip and off through `MI_OVERLAY_FLIP`,
colour key, panel-fitter scale, watermark check, off before mode sets and DOS
boxes. Accept when VLC and one DVD player show video through it, moved, scaled
and covered, with `DOVSTA` free of underruns, and a program killed mid-play
leaves no overlay behind.

### Phase 4: waits and placement

Sequence per surface; count Lock waits and their cycles. Accept when the wait
for a surface not in use is zero in the counters.

### Phase 5: motion compensation

A dated decision first: erratum 12 covers unpublished CPU and GPU access
sequences, and this is a new one. Then the packet model, one hand-made frame,
a whole stream, the gate in 7.3. Only after it passes, the DXVA 1.0 callbacks,
mode A.

### Phases 7 and 9

Each gets its own plan file when it starts. Phase 7's first boot only opens
the ring and lands a breadcrumb.

## 14. What to expect

| Case, Atom 1.6 GHz | Now | After | Basis |
|---|---|---|---|
| Copy into video memory, 576p | RGB 21 to 42 MB/s | YV12 15.6 MB/s | Arithmetic |
| Colour conversion, 576p | 2.5 to 9 % CPU | 0 | [E] |
| Scaling, 576p, 16 bpp | about 80 % CPU | 0 | [E] from a measured read rate |
| MPEG-2 576p, whole playback | not measured; a review shows 35 % for DVD on an N270 under XP | 30 to 45 % with Phase 2 | [R], [E] |
| Motion compensation, further saving | - | 0 to 15 % of decoding | [E]; the gate decides |
| MPEG-4 ASP 720p | - | Probably playable | [R]: 32 % under XP |
| H.264 720p | - | Borderline | [R]: 71 % under XP with a commercial decoder |
| H.264 1080p on an Atom | - | No | [E] |
| H.264 1080p on the HD 4600 engine | CPU decoding | Low CPU; engine rated for 1080p | [E] |

The XP figures come from a 2008 reader test that does not say whether
acceleration was on. They show what the hardware class can do, not what we
will get. No number in this table was measured on Velocity9x.

## 15. Testing

**Machines**

| Role | Machine | Note |
|---|---|---|
| GMA 950 | Netbook, Atom N280 at **1.66 GHz**, 945GSE | Not 1.6 GHz; state it with results |
| GMA 3150 | TOMMO33, Atom N455, over remote help | Someone else's machine: `reset`, not `reboot` |
| HD 4600 | i5-4570 | |
| R7 250 (Oland) | In the same i5-4570 when last used | Whether it is fitted now was not checked |

A fast desktop hides CPU savings. Judge presentation on the Atoms.

**Clips.** Made once from one free source, hashes recorded: MPEG-2, MPEG-4 ASP
and H.264 Main at 640x480, 720x480, 720x576, 1280x720 and 1920x1080, 60
seconds, constant frame rate, with an audio track. Add interlaced MPEG-2, the
MPEG-2 conformance streams for motion types, and colour bars in BT.601 and
BT.709. 1080 is expected to fail on an Atom in software; record it once.

**Four configurations:** software everything; accelerated presentation; with
motion compensation; full hardware. One build, the path chosen in `V9XVID` or
the player, so binaries do not differ.

| Measure | How |
|---|---|
| CPU use | `V9XCPU`. A busy wait counts as busy |
| Decoding speed | `V9XVID` without display; MPlayer `-benchmark` |
| Dropped frames | Player's own count and presents counted by the HAL |
| Latency | Cycle counter from Unlock to the breadcrumb, and to the flip |
| GPU use | Ring idle time sampled from head and tail: a proxy, named as one |
| Upload rate, copies, stalls | New HAL counters: bytes locked, video blits, wait cycles |
| Correctness | Checksum against the reference decoder. Read back on request only, in small pieces, because of section 2.2 item 8 |
| Audio and video sync | Clap clip filmed or captured by OBS; player statistics |

Play with vsync on. Two runs each; a third only if they disagree in kind. The
overlay is not in screenshots: use capture or a camera.

**Regression:** `check-tree.ps1`, `build-host.ps1`, `run-checks.ps1`, the
release probes, a windowed and a full-screen game while a video plays, mode
switch, DOS box and killing the player during playback.

## 16. Risks and open questions

| Risk | Handling |
|---|---|
| Section 3 is wrong | Phase 0 item 1 runs before any code |
| Claiming stretch breaks programs that relied on emulation | CPU fallback for every shape; games in the regression set; claim per backend |
| Erratum 12 with new access patterns | Own decision record; async off as the first suspect |
| Overlay hang or underrun | After the blit, off by default on a chip until its own run |
| Motion compensation slower than software | Gate in 7.3 |
| Rendering colour into the pool fails | Probe it before Phase 5; only depth is measured |
| Plane addresses off a page boundary misread | First check in Phase 2. If they fail, copy chroma by blitter into an aligned buffer |
| Players reject our caps | Log what each asks; test VLC first because its source is known |
| DVD copy protection checks in players | Out of scope. Test with unprotected discs or files |
| Remote machines hang with nobody there | Probes bounded; overlay and motion compensation start on the netbook |

Not known:

1. Can a program reach DXVA 1.0 on 98 SE without DirectShow?
2. Which modes did Intel's Windows driver expose on 945 and Pineview? Forum
   reports conflict. A query under XP on the same hardware would say.
3. The sampler's built-in YUV coefficients.
4. Whether MPEG state can be sent inline.
5. Motion compensation above 720x576.
6. Where to get Haswell's PRM volumes 8 and 9; our set lacks them.
7. Whether Gen3's two-field deinterlacing is worth exposing. Bob through the
   overlay's field mode is the cheap version.

## 17. Decisions owed

1. Order: textured blit, then overlay. Proposed yes.
2. BT.709 by picture size, with no setting. Proposed yes.
3. The 15 % gate for motion compensation. Proposed as written.
4. DXVA 1.0 first; `V9XVIDEO.DLL` only if the probe fails or for H.264 in
   FFmpeg. Proposed yes.
5. Other families: publish YUV only where a GPU converts it, not by CPU code
   everywhere as the 2026-11-06 issue proposed. Proposed yes: on a slow CPU
   the codec's own converter is as good as ours.

## 18. External sources

- Intel PV 6.4 release notes (DXVA on Windows 95/98/Me since PV 6.2):
  <http://ftp.infania.net/pub/Windows%20Drivers/Intel/downloadmirror.intel.com/RELEASE_64.pdf>
- Microsoft, IAMVideoAccelerator:
  <https://learn.microsoft.com/en-us/previous-versions/windows/desktop/api/videoacc/nn-videoacc-iamvideoaccelerator>
- Microsoft, motion compensation callbacks:
  <https://learn.microsoft.com/en-us/windows-hardware/drivers/display/motion-compensation-callbacks>
- PC 98 guide, video playback (overlay formats; motion compensation
  "recommended"): <https://techshelps.github.io/MSDN/PC98/HTML/14grfx98_3.htm>
- WinDVD 1.2 readme, 1999:
  <https://discmaster.textfiles.com/view/22311/VPR0004B.BIN/WINDVD/windvdevalfull.exe/ReadMe.txt>
- PowerDVD 6 system requirements:
  <https://cyberlink.com/stat/product-tutorial/enu/powerdvd/6/other.jsp>
- VLC versions for Windows 98: <https://wiki.videolan.org/VLC_Features_OS>
- MPlayer Ringo builds:
  <https://github.com/RamonUnch/MPlayer-Ringo-builds/releases>
- MPEG-2 stage shares: Lee, Academia Sinica,
  <https://homepage.iis.sinica.edu.tw/file/entry/10151/FULLTEXT/zh/tr98017.pdf>
  (352x240; 19 % reconstruction with MMX), and libmpeg2's author,
  <https://mailman.videolan.org/pipermail/vlc-devel/2001-June/000706.html>
  (about 30 %)
- XvMC against Xv, one user's 13 % against 9 %, chip not confirmed:
  <https://lists.freedesktop.org/archives/intel-gfx/2011-October/012388.html>
- Atom N270 and GMA 950 under XP, reader test:
  <https://www.computerbase.de/forum/threads/test-intel-atom-n270-vs-via-cn700.567698/>
- VLC 0.8.6h source: <https://sources.debian.org/src/vlc/0.8.6.h-4+lenny3/>

The PowerDVD 5 readme, the XvMC message and the Media Player Classic listing
were seen only as search extracts.
