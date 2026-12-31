/*
 * Velocity9x 16-bit hardware layer.
 *
 * One statically linked v9x_hw16_ops table per family binary. It carries the
 * data the display driver needs about the cards it supports - PCI identity,
 * the audited VBE mode table, the strings published to C:\V9XDIAG\V9XHW.INI - plus
 * nullable hooks for the few places where a family must run its own code.
 *
 * A NULL hook means "use the chip-agnostic default". A family whose hooks are
 * all NULL is the generic VBE package: that rule is what makes the tier-0
 * backend a consequence of the interface rather than a special case.
 *
 * This header is the 16-bit hardware layer, not the pure policy layer. It is
 * allowed to do port I/O and INT 10h/1Ah/31h, none of which can be host
 * tested; include\velocity9x\backend.h stays I/O-free for that.
 *
 * Hooks must stay near. The driver builds with wcc -mc, so code is near and a
 * hook table costs a near call only as long as every implementation lives in
 * the one code segment.
 *
 * See docs\plans\multi-chip-restructure.md and
 * docs\specifications\family-manifest.md.
 */
#ifndef VELOCITY9X_HW16_H
#define VELOCITY9X_HW16_H

/* Engine type and capability values, shared with the 32-bit HAL. Header has
 * no includes of its own, so this stays inside the no-<windows.h> rule. */
#include "velocity9x/engine_abi.h"
#include "velocity9x/leaf16.h"

/*
 * Deliberately no <windows.h>. A chip module publishes its diagnostics through
 * the writer callback below rather than calling WritePrivateProfileString
 * itself, which keeps src\chipsets free of the OS boundary that
 * check-tree.ps1 confines to src\display16 and src\display32.
 *
 * Plain C types throughout: under wcc -mc a bare pointer is already far, so
 * these signatures match the LPVOID/DWORD spellings on the display16 side.
 */

/*
 * One entry per VBE mode the family publishes.
 *
 * The order is the order GDI enumerates the MODES registry key, which is why
 * 640x400 sits after the other 8-bpp rows rather than first: Doom95 asks
 * DirectDraw for 640x400, and the driver's list has to agree with the
 * registry's.
 *
 * english_low and english_high are the GDIINFO logical-inch dimensions for
 * the mode.
 */
typedef struct v9x_hw16_mode {
    unsigned short width;
    unsigned short height;
    unsigned short bits_per_pixel;
    unsigned short pitch;
    unsigned short vbe_mode;
    short english_low;
    short english_high;
} V9X_HW16_MODE;

/*
 * One entry per chip in the family. The strings are exactly what the driver
 * writes to C:\V9XDIAG\V9XHW.INI, so they are data here rather than #ifdef'd literals
 * in the diagnostics publisher.
 *
 * acceleration and direct3d may be null for a family that publishes neither.
 *
 * The two hooks at the end are per chip rather than per family, because they
 * are where sibling chips in one binary actually differ: the ViRGE opens its
 * new-MMIO window and describes an S3D engine, the Trio64 does neither. The
 * driver calls them on the device that the PCI scan matched, so a family may
 * hold chips whose engines have nothing in common.
 */
typedef struct v9x_hw16_device {
    unsigned short vendor_id;
    unsigned short device_id;
    const char *adapter;
    const char *vendor_text;
    const char *device_text;
    const char *clock_detector;
    const char *mode_switching;
    const char *acceleration;
    const char *direct3d;

    /*
     * Enables linear addressing on this chip once the aperture is known.
     * Non-zero to continue. NULL when the VBE mode set already did everything,
     * which is the tier-0 and Millennium II case.
     *
     * Failure reports stage code 8.
     */
    unsigned short (*enable_aperture)(void);

    /*
     * Describe this chip's 2D/3D engine to the DirectDraw shared block.
     *
     * Called with the framebuffer's linear base, and fills in the control
     * window, its size, the engine type and its capability mask. NULL means
     * the chip has no engine: everything falls back to the CPU, which is the
     * tier-0 answer.
     *
     * The 16-bit side is the authority on capability. dd16.c narrows the
     * description handed to DDRAW from this mask, so a chip that does not
     * claim D3D cannot have it advertised on its behalf - and because the mask
     * is per chip, one member of a family claiming D3D does not give it to the
     * others.
     */
    /*
     * gtt_linear_base is APPENDED, and is zero for every chip but Gen3.
     *
     * The ViRGE derives its control window from the framebuffer base - one
     * BAR at a fixed offset - and so needs no second address. Gen3's
     * registers are in BAR0 and its page table in BAR3, two independent
     * regions this project has measured to move between DOS and Windows, so
     * neither derives from the other and both have to be handed over.
     */
    void (*fill_engine_descriptor)(unsigned long framebuffer_linear_base,
                                   unsigned long *control_linear_base,
                                   unsigned long *mapped_aperture_bytes,
                                   unsigned long *engine_type,
                                   unsigned long *engine_caps,
                                   unsigned long *gtt_linear_base,
                                   unsigned long *ring_linear_base,
                                   unsigned long *ring_bytes);

    /*
     * Which PCI base address register carries the framebuffer aperture, as a
     * configuration-space BAR index: 0 is offset 10h, 1 is 14h.
     *
     * Appended last, and zero is the pre-existing assumption, so every device
     * initialiser that does not mention it keeps reading BAR0 exactly as
     * before - the field is only consulted by a family whose read_aperture
     * hook asks for it, and that hook learns which chip matched from
     * v9x_hw16_active_device().
     *
     * It is per chip because the ordering is not a property of the board or
     * the family: the MGA-2064W puts its 16 KiB control aperture in BAR0 and
     * its framebuffer in BAR1, where the MGA-2164W has them the other way
     * round, and 86Box's own device model puts the boundary at the chip
     * generation
     * (docs\decisions\2026-09-09-millennium-2064w-bar-ordering.md). The
     * 2064W's BIOS agrees: every linear-framebuffer mode it advertises
     * reports PhysBasePtr FD000000h, which is that card's BAR1 base.
     */
    unsigned short framebuffer_bar;

    /*
     * Non-zero: keep the BIOS's packed pitch even in a family whose
     * unalias_pitch is set. Appended 2026-10-17, so every initialiser that
     * stops before it reads zero and keeps the family's behaviour. The
     * Haswell chip sets it: intel-gma unaliases for Gen3, and Haswell's
     * tier-0 desktop was measured at the packed pitch with 4F06h never
     * called (docs\decisions\2026-10-17-haswell-tier0-enable-ok.md).
     *
     * V9X_HW16_PITCH_ROUND_256 (2), in any family: scan every mode out at
     * its pitch rounded up to 256 bytes (v9x_mode_pitch_round_256), set
     * through 4F06h at Enable. The Cezanne sets it: its DCN sheared the two
     * ReBIOS modes whose pitch is not a 256-byte multiple
     * (docs\decisions\2026-12-18-cezanne-scanout-pitch-256.md). The field
     * keeps its name so no initialiser changes.
     */
    unsigned short packed_pitch;

    /*
     * Bytes of aperture to map, when this chip needs more or less than its
     * family's map_pages. Zero keeps the family's. Appended 2026-10-20 for
     * the HD 4600, whose heap grows past the 16 MiB intel-gma maps for Gen3
     * (docs\plans\intel-haswell-heap-beyond-16-mib.md).
     */
    unsigned long map_bytes;

    /*
     * The graphics address of the engine reserve the chip's descriptor
     * opened, for dd16.c to publish as engine.reserve_offset. NULL, or a
     * return of 0, for a chip without one. Appended 2026-10-20 with
     * map_bytes.
     */
    unsigned long (*engine_reserve_offset)(void);

    /*
     * Non-zero: install the write-combining range src\common\mtrr.c plans
     * over this chip's mapped aperture (Stage B,
     * docs\plans\write-combining-stage-b.md). Zero keeps Stage A, the plan
     * reported and nothing written, which is every chip but the ones that
     * opt in after being measured. Appended 2026-10-24, so every
     * initialiser that stops before it reads zero.
     *
     * V9X_HW16_WC_MAPPING (1) plans over the whole mapping, which the chip's
     * maintainer has checked lies inside its BAR. V9X_HW16_WC_VRAM (2) plans
     * over the video memory the BIOS reported, clamped to the mapping: the
     * window Stage A plans for every chip. That is for a family that cannot
     * know its BAR, the vbe family, whose 16 MiB mapping could run past a
     * small card's BAR while the memory its BIOS hands out through the
     * linear frame buffer cannot.
     */
    unsigned short write_combine;

    /*
     * For a chip that opts in: called when the MTRR plan over the mapped
     * aperture refused, with the plan's V9X_MTRR_* reason and the mapping's
     * linear base and bytes. The chip may write-combine the mapping another
     * way (the HD 4600's PAT route, include\velocity9x\pat.h) and records
     * what it did through write, into the boot record. NULL keeps the MTRR
     * refusal as the answer. Not called when the recovery marker exists.
     * Appended 2026-10-27.
     */
    void (*write_combine_fallback)(unsigned long linear, unsigned long bytes,
                                   unsigned short mtrr_reason,
                                   void (*write)(const char *key,
                                                 const char *value));

    /*
     * V9X_HW16_SCREEN_SHADOW: GDI draws this chip's desktop into a copy in
     * system memory, in a family built with V9X_SCREEN_SHADOW
     * (src\display16\shadow16.c). For a chip whose GDI has no engine and
     * whose frame buffer reads slowly: the vbe row, and the ati family's
     * Evergreen, VI and CIK rows, where screen reads ran at 8 MB/s
     * (docs\decisions\2026-11-12-ati-screen-shadow.md). Zero leaves GDI on
     * the frame buffer. Appended 2026-11-12, so every initialiser that
     * stops before it reads zero.
     */
    unsigned short screen_shadow;

    /*
     * The texture pool this chip's family set up at Enable: system RAM the
     * mini-VDD mapped into the aperture, as a graphics offset (returned)
     * and a size (*bytes). dd16.c publishes it as engine.pool_offset and
     * pool_bytes and as DirectDraw's heap 1, textures only. NULL, or a
     * size of zero, for no pool. Appended 2026-11-12 for the GMA 950
     * (docs\plans\intel-gen3-system-memory-textures.md), so every
     * initialiser that stops before it reads zero.
     */
    unsigned long (*engine_pool)(unsigned long *bytes);

    /*
     * Non-zero: in a family with no read_aperture hook, map the chip's
     * framebuffer_bar, read from PCI, instead of the VBE's PhysBasePtr. Zero
     * keeps the VBE's, which is every chip but the ones that opt in. A BAR
     * read that is refused keeps the VBE's too. Appended 2026-11-11 on the
     * nvidia-gt218 branch, and placed after main's screen_shadow and
     * engine_pool when the two were merged, so every initialiser that stops
     * before it reads zero.
     *
     * For a card whose VBE hands out a small window of a larger aperture:
     * the GT218's VBE puts its framebuffer in a 16 MiB window of BAR3 and
     * reports 14 MiB, while BAR1 shows the same desktop at offset 0 and holds
     * writes across 256 MiB (docs\decisions\2026-11-11-gt218-bar-windows.md).
     * The chip's maintainer has measured that the BAR shows the desktop at
     * the same offset the VBE's window does; nothing here checks it.
     * Honoured only in a family whose manifest defines
     * V9X_HW16_APERTURE_FROM_BAR (enable16.c says why), and present only
     * there: the device records are const data in the driver's _TEXT, and
     * two bytes in each of the ati family's rows took its image 27 bytes
     * past the audit's budget when main was merged on 2026-11-15.
     */
#ifdef V9X_HW16_APERTURE_FROM_BAR
    unsigned short aperture_from_bar;
#endif
} V9X_HW16_DEVICE;

/* V9X_HW16_DEVICE.write_combine values; 0 is Stage A, nothing written. */
#define V9X_HW16_WC_MAPPING     1u
#define V9X_HW16_WC_VRAM        2u
/* The 256 MiB from the mapping's base: for an ATI row whose BAR0 holds the
 * command processor's window at 240 MiB, past the mapping. A window there
 * makes BAR0 at least 256 MiB, so the range stays inside it; the window's
 * ring, vertex arena and shader copies were uncached under
 * V9X_HW16_WC_MAPPING, every CPU write to them a single uncached write
 * (the Oland's MTRRs, boot 101: docs\decisions\
 * 2026-11-18-gcn-batch-cost.md). */
#define V9X_HW16_WC_BAR256      3u
#define V9X_HW16_WC_BAR256_BYTES 0x10000000ul

/* V9X_HW16_DEVICE.packed_pitch: round every mode's pitch up to 256 bytes. */
#define V9X_HW16_PITCH_ROUND_256 2u

/* V9X_HW16_DEVICE.screen_shadow: this chip's GDI draws into the shadow. */
#define V9X_HW16_SCREEN_SHADOW  1u
/* Into the shadow at 16 bpp only: for a chip whose GDI has an engine at the
 * other depths, which would draw past the shadow (the RIVA 128, whose engine
 * sets bit 15 at 16 bpp and so draws GDI there on the CPU, eng_nv3.c). */
#define V9X_HW16_SCREEN_SHADOW_16BPP 2u
/* Into the shadow, on a chip whose display start the driver cannot move or
 * whose memory the CPU reads too slowly for a program's frames: in a mode
 * other than the one Windows started in, DirectDraw draws in system memory
 * too and each flip is copied to the screen (a copied mode,
 * velocity9x\convert16.h). In a family built with V9X_CONVERT_16BPP. */
#define V9X_HW16_SCREEN_SHADOW_COPY 3u
/* The same, and in the mode Windows started in too on a machine with the RAM
 * for it (v9x_convert_in_first_mode): for a chip with no engine at all here,
 * whose 3D the CPU draws. Not the RTX 3080, whose engines and flips serve
 * that mode. */
#define V9X_HW16_SCREEN_SHADOW_COPY_FIRST 4u

/* VBE 4F02h mode-set flags. The S3 BIOS wants the S3/VBE no-clear bit; the
 * generic linear-framebuffer bit is what a tier-0 card needs. */
#define V9X_HW16_VBE_NO_CLEAR   0x8000u
#define V9X_HW16_VBE_LINEAR     0x4000u

/*
 * Writes one key to the driver's hardware diagnostics file. Supplied by the
 * display16 side, which owns the section name and the path; the chip module
 * owns the key order, which is part of the diagnostic contract.
 */
typedef void (*v9x_hw16_write_fn)(const char *key, const char *value);

#define V9X_HW16_EVENT_BOOT_ENABLE  1u
#define V9X_HW16_EVENT_ENABLE       2u
#define V9X_HW16_EVENT_DISABLE      3u
#define V9X_HW16_EVENT_MODE_SWITCH  4u
#define V9X_HW16_EVENT_MODE_RESTORE 5u
#define V9X_HW16_EVENT_DPMS         6u

struct v9x_mode_masks;
/* velocity9x\panel_controls.h's V9X_PANEL_READINGS, for panel_controls. */
struct v9x_panel_readings;

typedef struct v9x_hw16_ops {
    /* Family id, matching packaging\families\<id>. Diagnostic only. */
    const char *family_id;

    /*
     * One pointer per chip, not one array of chips: each entry is defined by
     * its own chip module, so a chip's identity and its hooks stay in the
     * object the per-object audit checks. A flat array would have had to live
     * in one file and pull every chip's data with it.
     */
    const V9X_HW16_DEVICE * const *devices;
    unsigned short device_count;

    const V9X_HW16_MODE *modes;
    unsigned short mode_count;

    /*
     * OR'd into BX for the VBE 4F02h mode set. The S3 BIOS wants the S3/VBE
     * no-clear bit; a generic card wants the linear-framebuffer bit.
     *
     * Known limit: the ViRGE/DX BIOS ignores the generic 0x4000 bit, which is
     * why the S3 families cannot simply use the tier-0 value.
     */
    unsigned short vbe_mode_flags;

    /*
     * Size of the DPMI physical mapping, as the page count DPMI 0800h wants
     * in SI:DI and 0008h wants in CX:DX. Every family maps the whole 64 MiB
     * PCI aperture today; a card with a smaller BAR sets less. A chip's
     * map_bytes overrides it.
     */
    unsigned short map_pages_hi;
    unsigned short map_pages_lo;

    /*
     * Publish this family's C:\V9XDIAG\V9XHW.INI block. The caller has already
     * cleared the section.
     *
     * Not nullable today: every family describes itself. It stays a hook
     * rather than data because the S3 families read live registers - CR36 for
     * installed memory, SR10/SR11 for the PLL.
     */
    void (*publish_diagnostics)(const V9X_HW16_DEVICE *device,
                                v9x_hw16_write_fn write);

    /* Optional read-only hardware-ownership event publisher. Intel Gen3 uses
     * it for Phase 3; other families leave it null. Context is the VBE mode
     * number for display events. */
    void (*publish_event)(unsigned short kind, unsigned short context);

    /*
     * Runs immediately after the VBE 4F02h mode set and before the aperture is
     * read. Non-zero to continue. NULL when the mode set is sufficient, which
     * is the S3 and tier-0 case; the Millennium II forces its scan-line pitch
     * through 4F06h here and rejects a BIOS that picks a different stride.
     *
     * Failure reports stage code 9.
     */
    unsigned short (*post_mode_set)(void);

    /*
     * Returns the physical framebuffer aperture, or 0 if it cannot be trusted.
     *
     * NULL means ask the BIOS through VBE 4F01h, which is the chip-agnostic
     * answer and the one tier-0 will use. The S3 families read CR59/CR5A and
     * the Matrox family reads PCI BAR0, because neither card has a 4F01h that
     * can be relied on.
     *
     * Failure reports stage code 3.
     */
    unsigned long (*read_aperture)(void);

    /*
     * Returns installed video memory in bytes, or 0 if it cannot be decoded.
     *
     * NULL means "this family does not know its own memory size". Tier-0 fills
     * the figure in from VBE 4F00h instead, and a family with neither leaves
     * dd16.c on its 4 MiB default.
     *
     * That default is why this hook exists. A family with a read_aperture hook
     * never calls 4F00h, so before this hook the DirectDraw heap on every
     * native family was 4 MiB by assumption - correct on the 4 MiB cards this
     * driver was brought up on, and a 2x over-advertisement on a 2 MiB S3.
     * dwVidMemFree is what DirectDraw allocates against and what
     * ddhal_core.c bounds every blit with, so believing it hands out surfaces
     * past the end of installed VRAM, where an S3 aliases rather than faults.
     *
     * The answer is clamped to the mapping and floored at the visible bytes by
     * the same helper the tier-0 path uses, so a card that under-reports
     * cannot underflow the heap arithmetic either way.
     */
    unsigned long (*read_video_memory)(void);

    /*
     * Build the screen PDEVICE, returning non-zero on success.
     *
     * NULL uses the DIB Engine's CreateDIBPDevice, which is the proven S3
     * path. A family supplies its own only when its BIOS-selected scan-line
     * layout is not reconstructed reliably from the BITMAPINFO - the
     * Millennium II case, where every surface field is set explicitly so it
     * can be audited.
     */
    unsigned long (*build_screen_pdevice)(void *device_info,
                                          void *bitmap_info,
                                          const V9X_HW16_MODE *mode,
                                          unsigned short screen_selector,
                                          unsigned short pdevice_flags);

    /*
     * Non-zero when the enable sequence may proceed even though the PCI scan
     * matched none of this family's device ids.
     *
     * Zero - the default, and what every family with chip-specific code sets -
     * means the card has to be one this family names, because the code that
     * follows pokes its registers or reads its BAR and would otherwise be
     * poking a stranger.
     *
     * A tier-0 family sets this. It touches no chip register, takes its
     * aperture from 4F01h and its memory size from 4F00h, so the PCI identity
     * tells it nothing it needs. Requiring a match there would add a second,
     * invisible allowlist behind the INF's, and a Have-Disk install onto an
     * untested card - the documented route for exactly this situation - would
     * bind a driver that then refused at stage 1 with only a stage code to say
     * why. Measured on an ATI Mach64 VT2; see
     * docs\issues\2026-08-16-tier0-defects-deferred.md D3.
     *
     * The INF remains the honest claim of what is supported. This only stops
     * the driver adding a second veto the INF cannot reach.
     */
    unsigned short pci_match_optional;

    /*
     * Identify the card without PCI, returning a device index or 0xFFFF.
     *
     * For the machine PCI cannot describe: a VESA Local Bus or ISA card, where
     * there is no configuration space to scan and so nothing for
     * V9xFindPciDevice to match. pci_match_optional above says "proceed without
     * knowing"; this says "find out another way", which is a different and much
     * narrower claim.
     *
     * Called only when there is no PCI BIOS at all, which is the situation it
     * is for. A machine that has one and still did not match is this package
     * bound to somebody else's card, and reading a stranger's extended
     * registers is exactly what this must not become.
     *
     * A family supplies it when its silicon publishes its own identity. The S3
     * parts do: CR2D/CR2E hold the same 16-bit device id the PCI parts put in
     * configuration space, so the hook reads the id off the chip instead of off
     * the bus and the answer feeds the same v9x_pci_match the scan would have
     * set - which is what lets every per-chip dispatch downstream work
     * unchanged.
     *
     * Reads only, and returns 0xFFFF unless the id is one this family already
     * names. That is the whole safety argument: it is not a licence to run on
     * an unrecognised card, it is a second route to the same recognition, and a
     * card that does not answer with one of the family's own device ids is
     * refused exactly as the PCI scan would have refused it.
     *
     * Measured on a 486 VLB Trio64 on 2026-08-21: CR2D/CR2E read 88h/11h with
     * the extended bank exactly as the BIOS left it, which is the 8811 the s3
     * manifest lists. See docs\decisions6-08-20-vlb-survey-schema2.md for
     * why a locked read is trustworthy on these parts.
     */
    unsigned short (*identify_without_pci)(void);

    /*
     * Reduce the framebuffer bytes exposed to DirectDraw by a family-owned
     * top-of-memory reservation.  The raw BIOS/chip answer remains available
     * to diagnostics and the VDD; this affects only surface allocation and
     * address containment in the shared DirectDraw block.  NULL publishes the
     * complete usable range, as every pre-Intel family does.
     *
     * Under V9X_CONVERT_16BPP a chip whose surfaces do not follow the screen
     * also sets v9x_dd_heap_start (dd16.c), where they start; what it
     * returns is their end (velocity9x\ga102_fb.h).
     */
    unsigned long (*reserve_video_memory)(unsigned long usable_bytes,
                                           unsigned long visible_bytes);

    /*
     * Non-zero: scan every mode out at v9x_mode_pitch_unaliased's stride
     * rather than the BIOS's packed one, programmed through VBE 4F06h at
     * Enable. APPENDED 2026-09-25 so every family's positional initialiser
     * keeps its meaning with zero here. Only the Gen3 family sets it, where
     * the power-of-two pitch was measured to multiply the cost of every
     * rendered pixel.
     */
    unsigned short unalias_pitch;

    /*
     * The memory figure to use, measured through the mapped framebuffer, or
     * 0 to keep the one the enable sequence already has. APPENDED
     * 2026-10-10, zero in every family that does not name it.
     *
     * For a card whose BIOS misreports its memory and whose chip has no size
     * register: the MGA-2164W in A8U4I5 reports 4 MiB through 4F00h and holds
     * 8 (docs\issues\2026-10-10-mga2164w-vbe-reports-half-its-memory.md).
     * Called on every Enable after V9XMAPAPERTURE has mapped mapped_bytes,
     * with reported_bytes the BIOS's figure; the family walks the memory
     * once and decides with include\velocity9x\vram_probe.h. read_video_memory
     * above cannot do this: it runs before there is a mapping to walk.
     */
    unsigned long (*measure_video_memory)(unsigned long mapped_bytes,
                                          unsigned long reported_bytes);

    /*
     * Where the desktop starts in video memory, as a byte offset from the
     * aperture, or 0 for the start, which is every other family. APPENDED
     * 2026-10-12, zero in every family that does not name it.
     *
     * Called after the mode set and the tier-0 pitch step, on every Enable
     * and on every return from a full-screen DOS box that does not take the
     * post_mode_set branch (no family has both), with the mode's pitch:
     * the family programs whatever scans the desktop out from there and
     * returns the offset, which Enable adds to the aperture it maps. Every
     * consumer of the mapping - the screen PDEVICE, DirectDraw's primary and
     * heap - then starts at the desktop without knowing.
     *
     * For the VSA-100, whose Glide puts its command FIFO at 18000h: a
     * desktop at the start of memory sits inside it, and GDI's drawing jams
     * the 3D engine (docs\issues\2026-10-12-glide-cmdfifo-overlaps-the-
     * desktop.md). The offset must be the same on every call; a family
     * returns 0 when it could not program the chip.
     */
    unsigned long (*place_desktop)(unsigned short pitch_bytes);

    /*
     * Load a gamma ramp into the DAC table that this family's 15, 16 and
     * 32 bpp modes are scanned out through. `registers` is the engine's
     * register window from its device's fill_engine_descriptor, mapped by
     * ddi.c, `register_bytes` its size, and `table` 3 x 256 bytes, red then
     * green then blue, eight bits an entry. Returns non-zero when written.
     * APPENDED 2026-10-14, NULL in every family that does not name it; only
     * with it does the driver claim C1_GAMMA_RAMP and answer GDI's
     * DdiGammaRamp.
     *
     * A hook and not the VGA ports: on the Rage XL ports 3C8h/3C9h do not
     * reach the DAC in this mode (reads FFh, writes lost), while DAC_REGS
     * through the register window does (ATIRX /pro /dacport, A8U4I5 boot
     * 476).
     */
    unsigned short (*load_gamma)(volatile unsigned char *registers,
                                 unsigned long register_bytes,
                                 const unsigned char *table);

    /*
     * Whether load_gamma's table is the one `device` scans out through.
     * APPENDED 2026-11-23, NULL in every family without load_gamma. A
     * family with load_gamma must name it: one family can hold chips with
     * different DACs, and the ati hook writes the Mach64 DAC at 04C0h,
     * which on the Rage 128, Radeon, Evergreen and GCN rows is some other
     * register (docs\issues\2026-11-09-ati-gamma-hook-writes-mach64-dac-
     * on-evergreen.md). Where it answers 0 the driver claims no gamma ramp
     * and SetDeviceGammaRamp fails, as on the vbe family.
     */
    unsigned short (*gamma_device)(const V9X_HW16_DEVICE *device);

    /*
     * Runs after every completed mode set, on both the Enable path and the
     * reset path (a full-screen DOS box's return), once the family's own
     * follow-up (post_mode_set or the tier-0 pitch) has succeeded, with the
     * device the PCI scan matched. On the reset path a family with a
     * post_mode_set hook returns from it before this point, so a family
     * that wants both has to move that return first; none has both today.
     * It cannot fail the mode set: what it
     * turns on is extra. APPENDED 2026-12-02, NULL in every family that
     * does not name it. For HDMI audio, which every VBIOS mode set turns
     * off again (docs\plans\display-audio-hdmi-dp.md): the ati family
     * points it at src\chipsets\ati\evergreen\eg_audio16.c.
     *
     * A far pointer in the 16-bit build (V9X_LEAF_FAR) so it can name a
     * LEAFCODE function directly: _TEXT has no room for a thunk, and a
     * LEAFCODE function cannot call back into _TEXT, which is why the
     * device is passed rather than asked for.
     *
     * Present only in a family whose manifest defines
     * V9X_HW16_AFTER_MODE_SET, as V9X_HW16_APERTURE_FROM_BAR is: the field
     * and its two call sites in enable16.c took the nvidia image 9 bytes
     * past its _TEXT budget when every family carried them.
     */
#ifdef V9X_HW16_AFTER_MODE_SET
    void (V9X_LEAF_FAR *after_mode_set)(const V9X_HW16_DEVICE *device);
#endif

    /*
     * Rows the VBE does not list, appended to the committed mode table at
     * load: for a chip that scans a built-in panel's own size out over a
     * smaller VBE mode (the Mobility HD 4200's 1366x768 over 1024x768,
     * src\chipsets\ati\r600\rs880_panel16.c). Given the matched device and
     * the table, returns the new count; the hook picks its own chips and
     * leaves every other device's table alone. panel_scanout widens the
     * scanout after the carrier's mode set. Far and given the device, as
     * after_mode_set is, for the same reason. Present only in a family
     * whose manifest defines V9X_HW16_PANEL_ROWS, because modes16.c runs
     * the PCI scan at load to find the device.
     */
#ifdef V9X_HW16_PANEL_ROWS
    /* struct v9x_mode_masks is vbe_modes.h's, which includes this file. */
    unsigned short (V9X_LEAF_FAR *panel_rows)(
        const V9X_HW16_DEVICE *device, V9X_HW16_MODE *table,
        struct v9x_mode_masks *masks, unsigned char *publication,
        unsigned short count, unsigned short capacity);

    /*
     * The other half of panel_rows: after every mode set, on the Enable
     * path (stage 8, after the aperture read) and on a full-screen DOS
     * box's return, with the device and the selected row's geometry. For a
     * row of the panel's size the family points its scanout at a surface
     * of that size, unscaled, on the timing the BIOS drives the panel at;
     * for any other row it returns 1 and leaves the VBE's mode alone.
     * Returns 0 to refuse, as enable_aperture does, when the hardware is
     * not driving a timing of the panel's size (step 3 of
     * docs\plans\display-native-modes.md). The hook picks its own chips.
     */
    unsigned short (V9X_LEAF_FAR *panel_scanout)(
        const V9X_HW16_DEVICE *device, unsigned short width,
        unsigned short height, unsigned short bpp, unsigned short pitch);
#endif

    /*
     * Built-in panel controls (velocity9x\panel_controls.h): image size,
     * filter, backlight and colour for a laptop's internal panel. One
     * entry for every chip: src\display16\panel16.c owns the profile, the
     * DCI command and the timing, and calls this with the device the PCI
     * scan matched and one of the V9X_PANEL_OP_* operations:
     *
     *   QUERY     profile and readings null: what the panel offers;
     *   APPLY     put back the last apply, then apply PROFILE;
     *   READBACK  fill READINGS, writing nothing;
     *   RELEASE   put back the last apply, before a BIOS mode set.
     *
     * Returns V9X_PANEL_SIGNATURE with the V9X_PANEL_CAP_* bits, or 0 for
     * a device the family has no backend for. The hook picks its own
     * chips. Far and given the device, as after_mode_set is. APPENDED
     * 2026-12-14; present only in a family whose manifest defines
     * V9X_HW16_PANEL_CONTROLS (docs\plans\panel-controls.md).
     */
#ifdef V9X_HW16_PANEL_CONTROLS
    unsigned short (V9X_LEAF_FAR *panel_controls)(
        const V9X_HW16_DEVICE *device, unsigned short operation,
        const unsigned char *profile, struct v9x_panel_readings *readings);
#endif

    /*
     * Set the mode from registers instead of VBE 4F02h, on the Enable path
     * and on a full-screen DOS box's return, with the device the PCI scan
     * matched and the selected row's geometry. Returns 0 to refuse, which
     * is the same stage 2 refusal a failed 4F02h is. The row's vbe_mode
     * number is not used. For an adapter whose BIOS lists fewer modes than
     * its registers set: the vm family's SVGA II and Bochs DISPI
     * (src\chipsets\vm\vm_hw16.c, docs\plans\vm-family.md). The family's
     * read_aperture and read_video_memory hooks then report the frame
     * buffer, since 4F01h knows nothing of a mode it did not set. Far and
     * given the device, as after_mode_set is. APPENDED 2026-12-14; present
     * only in a family whose manifest defines V9X_HW16_SET_MODE.
     */
#ifdef V9X_HW16_SET_MODE
    unsigned short (V9X_LEAF_FAR *set_mode)(
        const V9X_HW16_DEVICE *device, unsigned short width,
        unsigned short height, unsigned short bpp, unsigned short pitch);
#endif

    /*
     * Load COUNT palette entries from START, before palette16.c's VGA DAC
     * or 4F09h route: TABLE is GDI's RGBQUAD array (blue, green, red,
     * reserved per entry, eight bits each). Returns 0 to leave it to the
     * default route. For an adapter whose 8 bpp mode does not scan through
     * the VGA DAC: SVGA II reads its own 8-bit palette registers, and the
     * DAC's 6-bit values left VMware's 8 bpp desktop at a quarter of its
     * brightness (docs\plans\vm-family.md Phase 1). The AVIVO Radeons
     * scan through their display controller's table (ati_gamma16.c). Far,
     * as set_mode is; present in a family whose manifest defines
     * V9X_HW16_LOAD_PALETTE or V9X_HW16_SET_MODE.
     */
#if defined(V9X_HW16_SET_MODE) || defined(V9X_HW16_LOAD_PALETTE)
    unsigned short (V9X_LEAF_FAR *load_palette)(
        const unsigned char *table, unsigned short start,
        unsigned short count);
#endif

#if defined(V9X_HW16_SET_MODE) || defined(V9X_HW16_LEAVE_MODE)

    /*
     * A full-screen DOS box is taking the display (INT 2Fh AX=4001h,
     * src\display16\sswitch16.c): hand the scanout back to the VGA. The
     * VDD restores the DOS box's VGA registers, but an adapter whose own
     * mode overrides the VGA keeps showing the desktop: on VMware the DOS
     * box went full screen with the host still displaying Windows, because
     * SVGA II was left enabled (docs\plans\vm-family.md Phase 1). The
     * return calls set_mode through the reset path. This is MINIVDD's
     * PreHiResToVGA duty, "restore your hardware to a standard VGA mode",
     * done from the driver, which knows the registers. Also called when
     * the driver stops driving the display (ddi.c v9x_release_hardware):
     * Restart in MS-DOS mode, shutdown, a failed Enable. Present under the
     * same define, or V9X_HW16_LEAVE_MODE alone: the Cezanne's BIOS sets
     * its modes, but leaves the colour path of a 256-colour one as it is
     * (cezanne_palette16.c).
     */
    void (V9X_LEAF_FAR *leave_mode)(void);
#endif
} V9X_HW16_OPS;

/* Defined once per family binary, in src\chipsets\<vendor>\*_hw16.c. */
extern const V9X_HW16_OPS v9x_hw16;

/*
 * The device the PCI scan matched, or the first entry before the scan has run.
 *
 * Supplied by the display16 side, which owns the match index that
 * V9xFindPciDevice records. Never null while device_count is non-zero, so a
 * caller checks the hook it wants rather than this.
 */
const V9X_HW16_DEVICE *v9x_hw16_active_device(void);

#endif /* VELOCITY9X_HW16_H */
