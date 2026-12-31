#ifndef VELOCITY9X_WIN9X_DDRAW_ABI_H
#define VELOCITY9X_WIN9X_DDRAW_ABI_H

/* Engine type and capability values are shared with the 16-bit hardware
 * layer, which cannot include this header. */
#include "velocity9x/engine_abi.h"
/* The snapshot identity, written by both sides; fixed-width fields only. */
#include "velocity9x/diag_identity.h"
/* The screen shadow's stale rectangle, written by the HAL and read by the
 * 16-bit side; fixed-width fields only. */
#include "velocity9x/shadow.h"
#include "velocity9x/flip_cursor.h"

/*
 * Minimal Windows 9x DirectDraw HAL ABI used by Velocity9x, written from
 * the published Windows 98 DDK interface documentation (DDRAWI.H layouts).
 * The same header compiles in the 16-bit display driver (wcc) and the
 * 32-bit V9XHAL.DLL (wcc386). Every structure is packed to one byte so the
 * cross-bitness shared block has one layout.
 *
 * Pointer-width rule: fields DDRAW dereferences on the 16-bit side are
 * 16:16 far pointers, which are 4 bytes wide - the same width as the flat
 * 32-bit pointers the DDRAW32/HEL side uses. Both compilers therefore see
 * identical offsets; the 16-bit compilation uses FAR pointer types and the
 * 32-bit compilation uses flat types through V9X_DD_PTR/V9X_DD_CODE_PTR.
 */

#ifdef __386__
#define V9X_DD_PTR(type)        type *
#define V9X_DD_VOID_PTR         void *
typedef void *V9X_DD_CODE_PTR;
#else
#define V9X_DD_PTR(type)        type FAR *
#define V9X_DD_VOID_PTR         void FAR *
typedef void (FAR PASCAL *V9X_DD_CODE_PTR)();
#endif

/* Escape plumbing (values from the DDK DCI/DDRAWI contracts). */
#define V9X_QUERYESCSUPPORT               8u
#define V9X_DCICOMMAND                 3075u
/*
 * The OpenGL client's discovery escape (docs\plans\opengl-1.1-icd.md, Phases
 * 0.1 and 3). OPENGL32.DLL asks QUERYESCSUPPORT for this code and then issues
 * it, and the driver answers with the name of the registry value under
 * HKLM\Software\Microsoft\Windows\CurrentVersion\OpenGLDrivers whose data is
 * the ICD's file name. The 9x layout below - two longs and an ANSI name, not
 * NT's WCHAR one - is what vmdisp9x measured from shipping vendor drivers
 * (docs\decisions\2026-09-26-opengl-icd-interface-research.md, section 1);
 * the Dd16OpenGL* trace events are how a guest confirms or kills it here.
 */
#define V9X_OPENGL_GETINFO             0x1101u
#define V9X_OPENGL_INFO_VERSION        2ul
#define V9X_OPENGL_DRIVER_VERSION      1ul
#define V9X_OPENGL_DRIVER_NAME         "Velocity9x"
#define V9X_OPENGL_NAME_BYTES          262u
#define V9X_DD_VERSION           0x00000200ul
#define V9X_DD_HAL_VERSION           0x00ffu
#define V9X_DD_RUNTIME_VERSION   0x0000050aul

#define V9X_DDCREATEDRIVEROBJECT         10ul
#define V9X_DDGET32BITDRIVERNAME         11ul
#define V9X_DDNEWCALLBACKFNS             12ul
#define V9X_DDVERSIONINFO                13ul

/* Project-private DCICOMMAND: copy the HAL trace snapshot to the output
 * buffer. The value is far outside the documented DCI/DDRAW command range
 * so a runtime that does not know it cannot collide with it. */
#define V9X_DDGETTRACE           0x56395452ul /* 'V9TR' */

/* Project-private DCICOMMAND: arm the engine fault injector. dwParam1 is the
 * number of subsequent bounded engine waits that must report a timeout
 * instead of completing, which drives the recovery path deterministically
 * without needing the hardware to actually hang. See fault_inject below. */
#define V9X_DDFAULTINJECT        0x56394649ul /* 'V9FI' */

/* Project-private DCICOMMAND: ask the scanout to capture the next sampled
 * frame, image included, replacing the retained one only once the new write
 * succeeds. The automatic trigger fires on a mode change, which cannot reach
 * a later scene in a benchmark that never changes mode. */
#define V9X_DDARMFRAME           0x56394652ul /* 'V9FR' */

/* Project-private DCICOMMAND: grab every dwParam1-th accepted flip's
 * presented buffer, dwParam2 times (at most V9X_D3D_FRAME_GRAB_FILES), as
 * C:\V9XDIAG\V9XGRAB<n>.BMP. Any engine with page flips (frame_grab.h). A
 * count of 0 disarms. */
#define V9X_DDGRABFRAMES         0x56394742ul /* 'V9GB' */

/* Project-private DCICOMMAND, measurement only: dwParam1 becomes the HD
 * 4600 batch builder's omit mask (V9X_HSW_OMIT_* in intel_hsw_3d.h), each
 * bit one flush or state group a batch leaves out, for the variant runs of
 * docs\plans\intel-haswell-batch-cost.md. Zero, the value at every boot,
 * is the shipped batch. */
#define V9X_DDFLUSHVARIANT       0x56394656ul /* 'V9FV' */

/*
 * Project-private DCICOMMANDs for the 16-bit GDI acceleration path
 * (docs\plans\gdi-acceleration.md). They are answered by src\display16, not by
 * the HAL, and are served on every family - including one with no DirectDraw
 * HAL at all - because GDI acceleration is a display-driver service and its
 * counters are the only evidence that a primitive fired.
 *
 * V9X_GDIGETSTATS copies a V9X_GDI_STATS to the output buffer.
 * V9X_GDIFAULTINJECT arms the GDI bounded waits' fault injector with dwParam1,
 * mirroring V9X_DDFAULTINJECT: an armed count is consumed by production waits
 * falling into their existing timeout tail, so the injector drives the
 * shipping recovery path rather than a parallel test one.
 */
/* Internal panel capability query / apply a saved profile; returns one DWORD. */
#define V9X_DDPANEL              0x5639504cul /* 'V9PL' */
#define V9X_GDIGETSTATS          0x56394753ul /* 'V9GS' */
#define V9X_GDIFAULTINJECT       0x56394749ul /* 'V9GI' */
/* V9X_GDITEXTDUMP copies a V9X_GDI_TEXT_DUMP: the arguments of the last
 * string-bitmap callback and the first bytes of its bitmap, so the shape of
 * what the DIB Engine hands the driver can be read on the host instead of
 * inferred from a screenshot. */
#define V9X_GDITEXTDUMP          0x56395444ul /* 'V9TD' */
/* V9X_GDITEXTPROBE arms ordinal 14 to accept dwParam1 screen text calls
 * through the engine path while GdiAccelText is off, so one known string can
 * be the first accelerated string a machine draws - and if it hangs, the one
 * with known arguments. Requires the engine to be live (another primitive
 * enabled) and the chip to be one the text path serves. */
#define V9X_GDITEXTPROBE         0x56395450ul /* 'V9TP' */

/* Driver-side return conventions. */
#define V9X_DDHAL_DRIVER_NOTHANDLED  0x00000000ul
#define V9X_DDHAL_DRIVER_HANDLED     0x00000001ul
#define V9X_DD_OK                    0x00000000ul
#define V9X_DDERR_WASSTILLDRAWING    0x8876021cul
/* MAKE_DDHRESULT(380): no room in video memory for the surface. */
#define V9X_DDERR_OUTOFVIDEOMEMORY   0x8876017cul
/* DDERR_GENERIC is E_FAIL (DDRAW.H). */
#define V9X_DDERR_GENERIC            0x80004005ul

/* Caps and flag bits used by this driver (DDK values). */
#define V9X_DDCAPS_BLT               0x00000040ul
#define V9X_DDCAPS_3D                0x00000001ul
#define V9X_DDCAPS_GDI               0x00000400ul
#define V9X_DDCAPS_VBI               0x00080000ul
#define V9X_DDCAPS_BLTCOLORFILL      0x04000000ul
/* DDRAW.H:1745. Says the Blt callback serves DDBLT_DEPTHFILL; without it the
 * runtime clears a Z buffer by locking it and writing every word from the
 * CPU, once per frame. */
#define V9X_DDCAPS_BLTDEPTHFILL      0x10000000ul
/* DDRAW.H:1714 and 2366: the driver keys blits by a source colour key.
 * Without them DirectDraw refuses a keyed video-memory surface
 * (DDERR_NOCOLORKEYHW); see blt_key.h. */
#define V9X_DDCAPS_COLORKEY          0x00400000ul
#define V9X_DDCKEYCAPS_SRCBLT        0x00000200ul
/* Overlays (DDRAW.H): the driver shows overlay surfaces, stretched, with
 * their stride aligned to dwAlignStrideAlign. Claimed only for the
 * Cezanne's DCN 2.1 (dd16.c). */
#define V9X_DDCAPS_ALIGNSTRIDE       0x00000020ul
#define V9X_DDCAPS_OVERLAY           0x00000800ul
#define V9X_DDCAPS_OVERLAYSTRETCH    0x00004000ul
#define V9X_DDSCAPS_OVERLAY          0x00000080ul
/* dwFXCaps (DDRAW.H): overlays stretched and shrunk by any factor along
 * each axis. Without them the runtime fails a stretched UpdateOverlay
 * with DDERR_NOSTRETCHHW before the driver sees it (M-VEYK4N boot 246). */
#define V9X_DDFXCAPS_OVERLAYSHRINKX  0x00080000ul
#define V9X_DDFXCAPS_OVERLAYSHRINKY  0x00200000ul
#define V9X_DDFXCAPS_OVERLAYSTRETCHX 0x00800000ul
#define V9X_DDFXCAPS_OVERLAYSTRETCHY 0x02000000ul
/* IDirectDrawSurface::UpdateOverlay's dwFlags (DDRAW.H DDOVER_*). */
#define V9X_DDOVER_HIDE              0x00000200ul
#define V9X_DDOVER_SHOW              0x00004000ul
/* DDRAW.H:1840, a dwCaps2 bit: video-memory surfaces may be wider than the
 * primary. */
#define V9X_DDCAPS2_WIDESURFACES     0x00001000ul
#define V9X_DDSCAPS_3DDEVICE         0x00002000ul
#define V9X_DDSCAPS_BACKBUFFER       0x00000004ul
#define V9X_DDSCAPS_COMPLEX          0x00000008ul
#define V9X_DDSCAPS_OFFSCREENPLAIN   0x00000040ul
#define V9X_DDSCAPS_PRIMARYSURFACE   0x00000200ul
#define V9X_DDSCAPS_TEXTURE          0x00001000ul
#define V9X_DDSCAPS_MIPMAP           0x00400000ul
/* ddraw.h: an execute buffer - what a DX7 or DX8 vertex, index or command
 * buffer is to the driver. */
#define V9X_DDSCAPS_EXECUTEBUFFER    0x00800000ul
#define V9X_DDSCAPS_SYSTEMMEMORY     0x00000800ul
#define V9X_DDSCAPS_FLIP             0x00000010ul
#define V9X_DDSCAPS_VIDEOMEMORY      0x00004000ul
#define V9X_DDSCAPS_ZBUFFER          0x00020000ul
#define V9X_DDPF_ALPHAPIXELS         0x00000001ul
#define V9X_DDPF_FOURCC              0x00000004ul
#define V9X_DDPF_RGB                 0x00000040ul
#define V9X_DDPF_PALETTEINDEXED8     0x00000020ul
#define V9X_DDPF_ZBUFFER             0x00000400ul
/* ddraw.h: the Z format carries a stencil, its bit depth in the R slot
 * (dwStencilBitDepth), its mask in the B slot (dwStencilBitMask). */
#define V9X_DDPF_STENCILBUFFER       0x00004000ul
#define V9X_VIDMEM_ISLINEAR          0x00000001ul
#define V9X_DDMODEINFO_PALETTIZED        0x0001u
#define V9X_DDHALINFO_ISPRIMARYDISPLAY 0x00000001ul
#define V9X_DDHALINFO_GETDRIVERINFOSET 0x00000004ul
/* DX8's "driver supports GetDriverInfo2", in neither the 98 DDK's nor the
 * SDK's ddrawi.h; the value is vmhal9x's (vmhal9x.c:55-58). Without it the
 * runtime never asked (docs\specifications\ddi8-on-win9x.md section 1). */
#define V9X_DDHALINFO_GETDRIVERINFO2   0x00000008ul

#define V9X_DDHAL_CB32_CREATESURFACE        0x00000002ul
#define V9X_DDHAL_CB32_WAITFORVERTICALBLANK 0x00000010ul
#define V9X_DDHAL_CB32_CANCREATESURFACE     0x00000020ul
#define V9X_DDHAL_CB32_SETEXCLUSIVEMODE     0x00000100ul
#define V9X_DDHAL_CB32_FLIPTOGDISURFACE     0x00000200ul
#define V9X_DDHAL_SURFCB32_DESTROYSURFACE  0x00000001ul
#define V9X_DDHAL_SURFCB32_FLIP          0x00000002ul
#define V9X_DDHAL_SURFCB32_LOCK          0x00000008ul
#define V9X_DDHAL_SURFCB32_UNLOCK        0x00000010ul
#define V9X_DDHAL_SURFCB32_BLT           0x00000020ul
#define V9X_DDHAL_SURFCB32_SETCOLORKEY   0x00000040ul
#define V9X_DDHAL_SURFCB32_ADDATTACHEDSURFACE 0x00000080ul
#define V9X_DDHAL_SURFCB32_GETBLTSTATUS  0x00000100ul
#define V9X_DDHAL_SURFCB32_GETFLIPSTATUS 0x00000200ul
#define V9X_DDHAL_SURFCB32_UPDATEOVERLAY 0x00000400ul
#define V9X_DDHAL_SURFCB32_SETOVERLAYPOSITION 0x00000800ul

#define V9X_DDFLIP_NOVSYNC           0x00000008ul
#define V9X_DDFLIP_DONOTWAIT         0x00000020ul
#define V9X_DDWAITVB_I_TESTVB        0x80000006ul
#define V9X_DDWAITVB_BLOCKBEGIN      0x00000001ul
#define V9X_DDWAITVB_BLOCKEND        0x00000004ul
#define V9X_DDGFS_CANFLIP            0x00000001ul
#define V9X_DDGFS_ISFLIPDONE         0x00000002ul
#define V9X_DDGBS_CANBLT             0x00000001ul
#define V9X_DDGBS_ISBLTDONE          0x00000002ul

#define V9X_DDBLT_ASYNC              0x00000200ul
#define V9X_DDBLT_COLORFILL          0x00000400ul
/* DDRAW.H:2799. Not 0x00002000, which is what its position in the flag list
 * suggests and what guessing it produces: the DDBLT_ flags are not densely
 * packed and this one sits well above DDBLT_ROP. Fill the destination
 * rectangle with bltFX.dwFillDepth. */
#define V9X_DDBLT_DEPTHFILL          0x02000000ul
#define V9X_DDBLT_ROP                0x00020000ul
/* DDRAW.H:2733 and 2739: key by the source surface's colour key, or by
 * bltFX.ddckSrcColorkey. */
#define V9X_DDBLT_KEYSRC             0x00008000ul
#define V9X_DDBLT_KEYSRCOVERRIDE     0x00010000ul
#define V9X_DDBLT_WAIT               0x01000000ul
#define V9X_DDBLT_DONOTWAIT          0x08000000ul
/* DirectX 8's ddraw.h, set by the runtime alone, from DDI 8 on: a copy that
 * shows a frame, and the frame's last (velocity9x\blt_present.h). */
#define V9X_DDBLT_PRESENTATION       0x10000000ul
#define V9X_DDBLT_LAST_PRESENTATION  0x20000000ul
#define V9X_DDROP_SRCCOPY            0x00cc0020ul
#define V9X_DDLOCK_WAIT              0x00000001ul
#define V9X_DDLOCK_NOSYSLOCK         0x00000800ul
#define V9X_DDLOCK_DONOTWAIT         0x00004000ul

#define V9X_DDSD_CAPS                0x00000001ul
#define V9X_DDSD_PITCH               0x00000008ul
#define V9X_DDSD_WIDTH               0x00000004ul
#define V9X_DDSD_LINEARSIZE          0x00080000ul
#define V9X_DDSD_PIXELFORMAT         0x00001000ul
/* DDRAWI.H:341: fpVidMem set to this by CreateSurface asks DirectDraw to
 * allocate dwBlockSizeX bytes by dwBlockSizeY rows for the surface. */
#define V9X_DDHAL_PLEASEALLOC_BLOCKSIZE 0x00000002ul
#define V9X_DDRAWISURF_HASPIXELFORMAT 0x00002000ul

#pragma pack(push, 1)

/* DCI escape command block (DCIDDI.H layout). */
typedef struct v9x_dcicmd {
    DWORD dwCommand;
    DWORD dwParam1;
    DWORD dwParam2;
    DWORD dwVersion;
    DWORD dwReserved;
} V9X_DCICMD;

/* DDGET32BITDRIVERNAME output (DDRAWI.H DD32BITDRIVERDATA layout). */
typedef struct v9x_dd32bitdriverdata {
    char szName[260];
    char szEntryPoint[64];
    DWORD dwContext;
} V9X_DD32BITDRIVERDATA;

/* DDVERSIONINFO output (DDRAWI.H DDVERSIONDATA layout). */
typedef struct v9x_ddversiondata {
    DWORD dwHALVersion;
    DWORD dwReserved1;
    DWORD dwReserved2;
} V9X_DDVERSIONDATA;

/* DDRAW16 function table delivered by DDNEWCALLBACKFNS (DDHALDDRAWFNS). */
typedef struct v9x_ddhalddrawfns {
    DWORD dwSize;
    V9X_DD_CODE_PTR lpSetInfo;
    V9X_DD_CODE_PTR lpVidMemAlloc;
    V9X_DD_CODE_PTR lpVidMemFree;
} V9X_DDHALDDRAWFNS;

/* DDPIXELFORMAT (32 bytes). */
typedef struct v9x_ddpixelformat {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwFourCC;
    DWORD dwRGBBitCount;
    DWORD dwRBitMask;
    DWORD dwGBitMask;
    DWORD dwBBitMask;
    DWORD dwRGBAlphaBitMask;
} V9X_DDPIXELFORMAT;

typedef struct v9x_ddcolorkey {
    DWORD dwColorSpaceLowValue;
    DWORD dwColorSpaceHighValue;
} V9X_DDCOLORKEY;

/* DDSCAPS/DDSURFACEDESC v1, used by D3DHAL_GLOBALDRIVERDATA's texture
 * format array. The union members in the public DDK layout are DWORD-sized. */
typedef struct v9x_ddcaps {
    DWORD dwCaps;
} V9X_DDSCAPS;

typedef struct v9x_ddsurfacedesc {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwHeight;
    DWORD dwWidth;
    LONG lPitch;
    DWORD dwBackBufferCount;
    DWORD dwMipMapCount;
    DWORD dwAlphaBitDepth;
    DWORD dwReserved;
    V9X_DD_VOID_PTR lpSurface;
    V9X_DDCOLORKEY ddckCKDestOverlay;
    V9X_DDCOLORKEY ddckCKDestBlt;
    V9X_DDCOLORKEY ddckCKSrcOverlay;
    V9X_DDCOLORKEY ddckCKSrcBlt;
    V9X_DDPIXELFORMAT ddpfPixelFormat;
    V9X_DDSCAPS ddsCaps;
} V9X_DDSURFACEDESC;

/* DDBLTFX (100 bytes). Pointer-valued union members are all DWORD-sized on
 * both sides of the Win9x DirectDraw boundary. */
typedef struct v9x_ddbltfx {
    DWORD dwSize;
    DWORD dwDDFX;
    DWORD dwROP;
    DWORD dwDDROP;
    DWORD dwRotationAngle;
    DWORD dwZBufferOpCode;
    DWORD dwZBufferLow;
    DWORD dwZBufferHigh;
    DWORD dwZBufferBaseDest;
    DWORD dwZDestConstBitDepth;
    DWORD dwZDestConst;
    DWORD dwZSrcConstBitDepth;
    DWORD dwZSrcConst;
    DWORD dwAlphaEdgeBlendBitDepth;
    DWORD dwAlphaEdgeBlend;
    DWORD dwReserved;
    DWORD dwAlphaDestConstBitDepth;
    DWORD dwAlphaDestConst;
    DWORD dwAlphaSrcConstBitDepth;
    DWORD dwAlphaSrcConst;
    /* A union in DDRAW.H:223-229: dwFillColor, dwFillDepth, dwFillPixel and
     * lpDDSPattern share this DWORD. Named for the colour fill because that
     * is the older reader; the depth fill takes the same bytes and means
     * dwFillDepth by them. Adding a second member here would move
     * ddckDestColorkey and break the ABI. */
    DWORD dwFillColor;
    V9X_DDCOLORKEY ddckDestColorkey;
    V9X_DDCOLORKEY ddckSrcColorkey;
} V9X_DDBLTFX;

/* VIDMEM heap descriptor (24 bytes). ddsCaps fields are restriction
 * masks: what the heap can NOT be used for. */
typedef struct v9x_vidmem {
    DWORD dwFlags;
    DWORD fpStart;
    DWORD fpEnd;
    DWORD ddsCaps;
    DWORD ddsCapsAlt;
    DWORD lpHeap;
} V9X_VIDMEM;

/* VIDMEMINFO (80 bytes at pack(1)). */
typedef struct v9x_vidmeminfo {
    DWORD fpPrimary;
    DWORD dwFlags;
    DWORD dwDisplayWidth;
    DWORD dwDisplayHeight;
    LONG lDisplayPitch;
    V9X_DDPIXELFORMAT ddpfDisplay;
    DWORD dwOffscreenAlign;
    DWORD dwOverlayAlign;
    DWORD dwTextureAlign;
    DWORD dwZBufferAlign;
    DWORD dwAlphaAlign;
    DWORD dwNumHeaps;
    V9X_DD_PTR(V9X_VIDMEM) pvmList;
} V9X_VIDMEMINFO;

/* DDHALMODEINFO (36 bytes). */
typedef struct v9x_ddhalmodeinfo {
    DWORD dwWidth;
    DWORD dwHeight;
    LONG lPitch;
    DWORD dwBPP;
    WORD wFlags;
    WORD wRefreshRate;
    DWORD dwRBitMask;
    DWORD dwGBitMask;
    DWORD dwBBitMask;
    DWORD dwAlphaBitMask;
} V9X_DDHALMODEINFO;

#define V9X_DD_ROP_SPACE 8

/* DDCORECAPS (312 bytes = 78 DWORDs). */
typedef struct v9x_ddcorecaps {
    DWORD dwSize;
    DWORD dwCaps;
    DWORD dwCaps2;
    DWORD dwCKeyCaps;
    DWORD dwFXCaps;
    DWORD dwFXAlphaCaps;
    DWORD dwPalCaps;
    DWORD dwSVCaps;
    DWORD dwAlphaBltConstBitDepths;
    DWORD dwAlphaBltPixelBitDepths;
    DWORD dwAlphaBltSurfaceBitDepths;
    DWORD dwAlphaOverlayConstBitDepths;
    DWORD dwAlphaOverlayPixelBitDepths;
    DWORD dwAlphaOverlaySurfaceBitDepths;
    DWORD dwZBufferBitDepths;
    DWORD dwVidMemTotal;
    DWORD dwVidMemFree;
    DWORD dwMaxVisibleOverlays;
    DWORD dwCurrVisibleOverlays;
    DWORD dwNumFourCCCodes;
    DWORD dwAlignBoundarySrc;
    DWORD dwAlignSizeSrc;
    DWORD dwAlignBoundaryDest;
    DWORD dwAlignSizeDest;
    DWORD dwAlignStrideAlign;
    DWORD dwRops[V9X_DD_ROP_SPACE];
    DWORD ddsCaps;
    DWORD dwMinOverlayStretch;
    DWORD dwMaxOverlayStretch;
    DWORD dwMinLiveVideoStretch;
    DWORD dwMaxLiveVideoStretch;
    DWORD dwMinHwCodecStretch;
    DWORD dwMaxHwCodecStretch;
    DWORD dwReserved1;
    DWORD dwReserved2;
    DWORD dwReserved3;
    DWORD dwSVBCaps;
    DWORD dwSVBCKeyCaps;
    DWORD dwSVBFXCaps;
    DWORD dwSVBRops[V9X_DD_ROP_SPACE];
    DWORD dwVSBCaps;
    DWORD dwVSBCKeyCaps;
    DWORD dwVSBFXCaps;
    DWORD dwVSBRops[V9X_DD_ROP_SPACE];
    DWORD dwSSBCaps;
    DWORD dwSSBCKeyCaps;
    DWORD dwSSBFXCaps;
    DWORD dwSSBRops[V9X_DD_ROP_SPACE];
    DWORD dwMaxVideoPorts;
    DWORD dwCurrVideoPorts;
    DWORD dwSVBCaps2;
} V9X_DDCORECAPS;

/* DIRECTDRAW object callbacks (48 bytes: 2 DWORDs + 10 pointers). */
typedef struct v9x_ddhal_ddcallbacks {
    DWORD dwSize;
    DWORD dwFlags;
    V9X_DD_CODE_PTR DestroyDriver;
    V9X_DD_CODE_PTR CreateSurface;
    V9X_DD_CODE_PTR SetColorKey;
    V9X_DD_CODE_PTR SetMode;
    V9X_DD_CODE_PTR WaitForVerticalBlank;
    V9X_DD_CODE_PTR CanCreateSurface;
    V9X_DD_CODE_PTR CreatePalette;
    V9X_DD_CODE_PTR GetScanLine;
    V9X_DD_CODE_PTR SetExclusiveMode;
    V9X_DD_CODE_PTR FlipToGDISurface;
} V9X_DDHAL_DDCALLBACKS;

/* DIRECTDRAWSURFACE object callbacks (68 bytes: 2 DWORDs + 15 pointers). */
typedef struct v9x_ddhal_ddsurfacecallbacks {
    DWORD dwSize;
    DWORD dwFlags;
    V9X_DD_CODE_PTR DestroySurface;
    V9X_DD_CODE_PTR Flip;
    V9X_DD_CODE_PTR SetClipList;
    V9X_DD_CODE_PTR Lock;
    V9X_DD_CODE_PTR Unlock;
    V9X_DD_CODE_PTR Blt;
    V9X_DD_CODE_PTR SetColorKey;
    V9X_DD_CODE_PTR AddAttachedSurface;
    V9X_DD_CODE_PTR GetBltStatus;
    V9X_DD_CODE_PTR GetFlipStatus;
    V9X_DD_CODE_PTR UpdateOverlay;
    V9X_DD_CODE_PTR SetOverlayPosition;
    V9X_DD_CODE_PTR reserved4;
    V9X_DD_CODE_PTR SetPalette;
} V9X_DDHAL_DDSURFACECALLBACKS;

/* DIRECTDRAWPALETTE object callbacks (16 bytes). */
typedef struct v9x_ddhal_ddpalettecallbacks {
    DWORD dwSize;
    DWORD dwFlags;
    V9X_DD_CODE_PTR DestroyPalette;
    V9X_DD_CODE_PTR SetEntries;
} V9X_DDHAL_DDPALETTECALLBACKS;

/* DIRECTDRAWEXEBUF pseudo-surface callbacks (28 bytes). */
#define V9X_DDHAL_EXEBUFCB32_CANCREATE 0x00000001ul
#define V9X_DDHAL_EXEBUFCB32_CREATE    0x00000002ul
#define V9X_DDHAL_EXEBUFCB32_DESTROY   0x00000004ul
#define V9X_DDHAL_EXEBUFCB32_LOCK      0x00000008ul
#define V9X_DDHAL_EXEBUFCB32_UNLOCK    0x00000010ul
typedef struct v9x_ddhal_ddexecutebuffercallbacks {
    DWORD dwSize;
    DWORD dwFlags;
    V9X_DD_CODE_PTR CanCreateExecuteBuffer;
    V9X_DD_CODE_PTR CreateExecuteBuffer;
    V9X_DD_CODE_PTR DestroyExecuteBuffer;
    V9X_DD_CODE_PTR LockExecuteBuffer;
    V9X_DD_CODE_PTR UnlockExecuteBuffer;
} V9X_DDHAL_DDEXEBUFCALLBACKS;

/* DDHALINFO (V2 layout, 456 bytes at pack(1)). */
typedef struct v9x_ddhalinfo {
    DWORD dwSize;
    V9X_DD_PTR(V9X_DDHAL_DDCALLBACKS) lpDDCallbacks;
    V9X_DD_PTR(V9X_DDHAL_DDSURFACECALLBACKS) lpDDSurfaceCallbacks;
    V9X_DD_PTR(V9X_DDHAL_DDPALETTECALLBACKS) lpDDPaletteCallbacks;
    V9X_VIDMEMINFO vmiData;
    V9X_DDCORECAPS ddCaps;
    DWORD dwMonitorFrequency;
    V9X_DD_CODE_PTR GetDriverInfo;
    DWORD dwModeIndex;
    V9X_DD_VOID_PTR lpdwFourCC;
    DWORD dwNumModes;
    V9X_DD_PTR(V9X_DDHALMODEINFO) lpModeInfo;
    DWORD dwFlags;
    V9X_DD_VOID_PTR lpPDevice;
    DWORD hInstance;
    DWORD lpD3DGlobalDriverData;
    DWORD lpD3DHALCallbacks;
    V9X_DD_VOID_PTR lpDDExeBufCallbacks;
} V9X_DDHALINFO;

#define V9X_DDHALINFO_SIZE 460ul

/* Minimal Direct3D HAL v1/DX5 ABI (D3DHAL.H/D3DCAPS.H). */
#define V9X_D3DDD_COLORMODEL             0x00000001ul
#define V9X_D3DDD_DEVCAPS                0x00000002ul
#define V9X_D3DDD_TRICAPS                0x00000040ul
#define V9X_D3DDD_DEVICERENDERBITDEPTH   0x00000080ul
#define V9X_D3DDD_DEVICEZBUFFERBITDEPTH  0x00000100ul
#define V9X_D3DCOLOR_RGB                         2ul
#define V9X_DDBD_16                      0x00000400ul
#define V9X_DDBD_24                      0x00000200ul
#define V9X_DDBD_32                      0x00000100ul
#define V9X_D3DDEVCAPS_FLOATTLVERTEX      0x00000001ul
#define V9X_D3DDEVCAPS_SORTEXACT          0x00000008ul
#define V9X_D3DDEVCAPS_EXECUTESYSTEMMEMORY 0x00000010ul
/* DDI 8 (d3dhal.h): the driver allocates vertex buffers, and index
 * buffers, through its execute-buffer callbacks. */
#define V9X_D3DDEVCAPS_HWVERTEXBUFFER     0x02000000ul
#define V9X_D3DDEVCAPS_HWINDEXBUFFER      0x04000000ul
#define V9X_D3DDEVCAPS_TLVERTEXSYSTEMMEMORY 0x00000040ul
#define V9X_D3DDEVCAPS_DRAWPRIMTLVERTEX  0x00000400ul
/* D3DDEVCAPS_TEXTURESYSTEMMEMORY, DDK D3DCAPS.H. The software engine
 * publishes it beside the video-memory cap when its own setting allows a
 * system-memory texture; no hardware path here can. */
#define V9X_D3DDEVCAPS_TEXTURESYSTEMMEMORY 0x00000100ul
#define V9X_D3DDEVCAPS_TEXTUREVIDEOMEMORY 0x00000200ul
#define V9X_D3DDD_LINECAPS               0x00000020ul
/* D3DPMISCCAPS_MASKZ, DDK D3DCAPS.H: depth writes can be turned off
 * (D3DRENDERSTATE_ZWRITEENABLE). */
#define V9X_D3DPMISCCAPS_MASKZ            0x00000002ul
#define V9X_D3DPMISCCAPS_CULLNONE         0x00000010ul
#define V9X_D3DPMISCCAPS_CULLCW           0x00000020ul
#define V9X_D3DPMISCCAPS_CULLCCW          0x00000040ul
#define V9X_D3DPRASTERCAPS_DITHER         0x00000001ul
#define V9X_D3DPBLENDCAPS_ZERO            0x00000001ul
/* D3DCAPS.H: the driver honours a source colour key on textures. */
#define V9X_D3DPTEXTURECAPS_TRANSPARENCY  0x00000008ul
#define V9X_D3DPBLENDCAPS_ONE             0x00000002ul
#define V9X_D3DPSHADECAPS_SPECULARFLATRGB 0x00000080ul
#define V9X_D3DPRASTERCAPS_ZTEST          0x00000010ul
#define V9X_D3DPRASTERCAPS_SUBPIXEL       0x00000020ul
#define V9X_D3DPRASTERCAPS_FOGVERTEX      0x00000080ul
#define V9X_D3DPRASTERCAPS_FOGTABLE       0x00000100ul
#define V9X_D3DPCMPCAPS_NEVER             0x00000001ul
#define V9X_D3DPCMPCAPS_LESS              0x00000002ul
#define V9X_D3DPCMPCAPS_EQUAL             0x00000004ul
#define V9X_D3DPCMPCAPS_LESSEQUAL         0x00000008ul
#define V9X_D3DPCMPCAPS_GREATER           0x00000010ul
#define V9X_D3DPCMPCAPS_NOTEQUAL          0x00000020ul
#define V9X_D3DPCMPCAPS_GREATEREQUAL      0x00000040ul
#define V9X_D3DPCMPCAPS_ALWAYS            0x00000080ul
#define V9X_D3DPSHADECAPS_COLORFLATRGB    0x00000002ul
#define V9X_D3DPSHADECAPS_COLORGOURAUDRGB 0x00000008ul
#define V9X_D3DPSHADECAPS_SPECULARGOURAUDRGB 0x00000200ul
#define V9X_D3DPSHADECAPS_ALPHAFLATBLEND  0x00001000ul
/* D3DCAPS.H: alpha as a screen-door stipple, one value a triangle - the
 * MGA-2164W's DWGCTL.trans (added 2026-10-10). */
#define V9X_D3DPSHADECAPS_ALPHAFLATSTIPPLED 0x00002000ul
#define V9X_D3DPSHADECAPS_ALPHAGOURAUDBLEND 0x00004000ul
#define V9X_D3DPSHADECAPS_FOGFLAT         0x00040000ul
#define V9X_D3DPSHADECAPS_FOGGOURAUD      0x00080000ul
#define V9X_D3DPBLENDCAPS_SRCALPHA        0x00000010ul
#define V9X_D3DPBLENDCAPS_INVSRCALPHA     0x00000020ul
/* D3DCAPS.H: the source is scaled by the destination colour, per channel.
 * The software engine publishes this one; the S3D unit cannot express it. */
#define V9X_D3DPBLENDCAPS_DESTCOLOR       0x00000100ul
/* D3DCAPS.H: the other colour factors, published by the Intel engine. */
#define V9X_D3DPBLENDCAPS_SRCCOLOR        0x00000004ul
#define V9X_D3DPBLENDCAPS_INVSRCCOLOR     0x00000008ul
#define V9X_D3DPBLENDCAPS_INVDESTCOLOR    0x00000200ul
#define V9X_D3DRENDERSTATE_SRCBLEND                19ul
#define V9X_D3DRENDERSTATE_DESTBLEND               20ul
#define V9X_D3DRENDERSTATE_ALPHABLENDENABLE        27ul
#define V9X_D3DRENDERSTATE_COLORKEYENABLE          41ul
#define V9X_D3DRENDERSTATE_FOGENABLE              28ul
#define V9X_D3DRENDERSTATE_SPECULARENABLE         29ul
#define V9X_D3DRENDERSTATE_FOGCOLOR               34ul
/* d3dtypes.h: table (pixel) fog. START, END and DENSITY carry floats. */
#define V9X_D3DRENDERSTATE_FOGTABLEMODE           35ul
#define V9X_D3DRENDERSTATE_FOGTABLESTART          36ul
#define V9X_D3DRENDERSTATE_FOGTABLEEND            37ul
#define V9X_D3DRENDERSTATE_FOGTABLEDENSITY        38ul
/* d3dtypes.h: the D3DCOLOR that D3DTA_TFACTOR reads. */
#define V9X_D3DRENDERSTATE_TEXTUREFACTOR          60ul
#define V9X_D3DBLEND_ZERO                          1ul
#define V9X_D3DBLEND_ONE                            2ul
#define V9X_D3DBLEND_SRCALPHA                       5ul
#define V9X_D3DBLEND_INVSRCALPHA                    6ul
#define V9X_D3DBLEND_DESTCOLOR                      9ul
/* D3DTYPES.H: the other colour factors. */
#define V9X_D3DBLEND_SRCCOLOR                       3ul
#define V9X_D3DBLEND_INVSRCCOLOR                    4ul
#define V9X_D3DBLEND_INVDESTCOLOR                  10ul
#define V9X_D3DRENDERSTATE_TEXTUREHANDLE             1ul
#define V9X_D3DRENDERSTATE_TEXTUREPERSPECTIVE        4ul
#define V9X_D3DRENDERSTATE_WRAPU                     5ul
#define V9X_D3DRENDERSTATE_WRAPV                     6ul
#define V9X_D3DRENDERSTATE_TEXTUREMAG               17ul
/* D3DRENDERSTATE_SHADEMODE (9) and its D3DSHADEMODE values, d3dtypes.h. */
#define V9X_D3DRENDERSTATE_SHADEMODE                9ul
#define V9X_D3DSHADE_FLAT                           1ul
#define V9X_D3DSHADE_GOURAUD                        2ul
#define V9X_D3DSHADE_PHONG                          3ul
/* D3DRENDERSTATE_CULLMODE (22), d3dtypes.h. Its D3DCULL values live beside
 * the decision that uses them, in src\display32\d3d\d3d_cull.h. */
#define V9X_D3DRENDERSTATE_CULLMODE                 22ul
#define V9X_D3DRENDERSTATE_TEXTUREMIN               18ul
#define V9X_D3DRENDERSTATE_TEXTUREMAPBLEND          21ul
#define V9X_D3DRENDERSTATE_TEXTUREADDRESS            3ul
#define V9X_D3DRENDERSTATE_TEXTUREADDRESSU          44ul
#define V9X_D3DRENDERSTATE_TEXTUREADDRESSV          45ul
#define V9X_D3DTADDRESS_WRAP                         1ul
#define V9X_D3DTADDRESS_MIRROR                       2ul
#define V9X_D3DTADDRESS_CLAMP                        3ul
#define V9X_D3DRENDERSTATE_BORDERCOLOR              43ul
/*
 * A private render state, and an instrument rather than a feature.
 *
 * The S3D command word carries the alpha control in bits 19:18, and the
 * engine sets one of two encodings from the blend states
 * (v9x_d3d_virge_alpha_bits). On the Trio3D/2X neither encoding produces a
 * blend: the source's colour has no effect on the result and both encodings
 * give the same wrong answer, byte for byte
 * (docs\decisions\2026-09-04-what-the-trio3d-blend-does-with-its-operands.md).
 * What the field means on that part is therefore an open question that only
 * the card can answer, and answering it means putting all four encodings
 * through the same draw.
 *
 * This state does that without a driver build per encoding: the argument
 * V9X_D3D_ALPHAFORCE_MAGIC | n forces the two bits to n's encoding, and
 * anything else - every value any application will ever write - leaves the
 * engine's own choice alone. It applies only where the engine would have
 * blended anyway, so it cannot turn on a blend that would otherwise be
 * refused.
 *
 * The state number is a real one. A number outside Direct3D's own range does
 * not work: IDirect3DDevice2::SetRenderState validates the type before the
 * HAL is ever asked, so 0x56394146 was rejected by the runtime and the
 * instrument's first four curves came back as one flat white
 * (measured on the emulated ViRGE/DX, 2026-09-04). D3DRENDERSTATE_STIPPLEPATTERN31
 * is a legal state the runtime passes through, this driver publishes no
 * stipple capability and ignores it, and the magic in the argument is what
 * keeps an application that does set a stipple pattern from tripping the
 * instrument by accident.
 *
 * The probe carries the same two numbers in its own definitions; the pairs are
 * asserted equal by scripts\check-tree.ps1.
 */
#define V9X_D3DRENDERSTATE_V9X_ALPHAFORCE   0x0000005ful
#define V9X_D3D_ALPHAFORCE_MAGIC            0x56390000ul
#define V9X_D3D_ALPHAFORCE_MASK             0xffff0000ul
#define V9X_D3D_ALPHAFORCE_ENGINE                    0ul
#define V9X_D3D_ALPHAFORCE_NONE                      1ul
#define V9X_D3D_ALPHAFORCE_SOURCE                    2ul
#define V9X_D3D_ALPHAFORCE_ENABLE                    3ul
#define V9X_D3D_ALPHAFORCE_BOTH                      4ul
/* Depth-buffer state. Values from the Windows 98 DDK's own ViRGE driver,
 * C:\98DDK\src\display\mini\s3v\D3DSTATE.C:73/95/130. */
#define V9X_D3DRENDERSTATE_ZENABLE                   7ul
#define V9X_D3DRENDERSTATE_ZWRITEENABLE             14ul
#define V9X_D3DRENDERSTATE_ZFUNC                    23ul
/* Alpha test: enable, reference (0..255 as a D3DFIXED low byte on DX5) and
 * comparison. Values from the DDK's D3DTYPES.H:911, 920-921
 * (C:\98DDK\src\display\inc). */
#define V9X_D3DRENDERSTATE_ALPHATESTENABLE          15ul
#define V9X_D3DRENDERSTATE_ALPHAREF                 24ul
#define V9X_D3DRENDERSTATE_ALPHAFUNC                25ul
/* Stencil (d3dtypes.h, DirectX 6): enable, the three ops, the comparison,
 * the reference and the two masks. */
#define V9X_D3DRENDERSTATE_STENCILENABLE            52ul
#define V9X_D3DRENDERSTATE_STENCILFAIL              53ul
#define V9X_D3DRENDERSTATE_STENCILZFAIL             54ul
#define V9X_D3DRENDERSTATE_STENCILPASS              55ul
#define V9X_D3DRENDERSTATE_STENCILFUNC              56ul
#define V9X_D3DRENDERSTATE_STENCILREF               57ul
#define V9X_D3DRENDERSTATE_STENCILMASK              58ul
#define V9X_D3DRENDERSTATE_STENCILWRITEMASK         59ul
/* D3DCMP_*, the comparison functions D3DRENDERSTATE_ZFUNC selects between.
 * The chip's own encoding is a different order entirely; the engine maps
 * between them. */
#define V9X_D3DCMP_NEVER                             1ul
#define V9X_D3DCMP_LESS                              2ul
#define V9X_D3DCMP_EQUAL                             3ul
#define V9X_D3DCMP_LESSEQUAL                         4ul
#define V9X_D3DCMP_GREATER                           5ul
#define V9X_D3DCMP_NOTEQUAL                          6ul
#define V9X_D3DCMP_GREATEREQUAL                      7ul
#define V9X_D3DCMP_ALWAYS                            8ul
#define V9X_D3DFILTER_NEAREST                        1ul
#define V9X_D3DFILTER_LINEAR                         2ul
#define V9X_D3DFILTER_MIPNEAREST                     3ul
#define V9X_D3DFILTER_MIPLINEAR                      4ul
#define V9X_D3DFILTER_LINEARMIPNEAREST               5ul
#define V9X_D3DFILTER_LINEARMIPLINEAR                6ul
#define V9X_D3DTBLEND_DECAL                          1ul
#define V9X_D3DTBLEND_MODULATE                       2ul
#define V9X_D3DTBLEND_COPY                           7ul
#define V9X_D3DTBLEND_DECALALPHA                     3ul
#define V9X_D3DTBLEND_MODULATEALPHA                  4ul
#define V9X_D3DPTEXTURECAPS_PERSPECTIVE   0x00000001ul
#define V9X_D3DPTEXTURECAPS_POW2          0x00000002ul
#define V9X_D3DPTEXTURECAPS_ALPHA         0x00000004ul
#define V9X_D3DPTEXTURECAPS_SQUAREONLY    0x00000020ul
#define V9X_D3DPTFILTERCAPS_NEAREST       0x00000001ul
#define V9X_D3DPTFILTERCAPS_LINEAR        0x00000002ul
#define V9X_D3DPTFILTERCAPS_MIPNEAREST    0x00000004ul
#define V9X_D3DPTFILTERCAPS_MIPLINEAR     0x00000008ul
#define V9X_D3DPTFILTERCAPS_LINEARMIPNEAREST 0x00000010ul
#define V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR 0x00000020ul
#define V9X_D3DPTBLENDCAPS_DECAL          0x00000001ul
#define V9X_D3DPTBLENDCAPS_MODULATE       0x00000002ul
#define V9X_D3DPTBLENDCAPS_DECALALPHA     0x00000004ul
/* D3DPTBLENDCAPS_MODULATEALPHA, d3dcaps.h: bit 3, between DECALALPHA (4)
 * and DECALMASK (0x10). */
#define V9X_D3DPTBLENDCAPS_MODULATEALPHA  0x00000008ul
#define V9X_D3DPTBLENDCAPS_DECALMASK      0x00000010ul
#define V9X_D3DPTBLENDCAPS_MODULATEMASK   0x00000020ul
#define V9X_D3DPTBLENDCAPS_COPY           0x00000040ul
#define V9X_D3DPTBLENDCAPS_ADD            0x00000080ul
#define V9X_D3DPTADDRESSCAPS_WRAP         0x00000001ul
#define V9X_D3DPTADDRESSCAPS_MIRROR       0x00000002ul
#define V9X_D3DPTADDRESSCAPS_CLAMP        0x00000004ul
#define V9X_D3DPT_TRIANGLELIST                     4ul
/* D3DPT_TRIANGLESTRIP, from the DDK's D3DTYPES.H. Added 2026-09-20 when the
 * ViRGE guest measured every indexed refusal as this one type. */
#define V9X_D3DPT_TRIANGLESTRIP                    5ul
/* D3DPT_TRIANGLEFAN, from the DDK's D3DTYPES.H. Added 2026-09-20 when the
 * ViRGE guest measured 192,259 DrawPrimitives records refused for this one
 * type - every test Final Reality runs past its intro. */
#define V9X_D3DPT_TRIANGLEFAN                      6ul
#define V9X_D3DVT_TLVERTEX                         3ul

#define V9X_D3DHAL2_CB32_SETRENDERTARGET   0x00000001ul
#define V9X_D3DHAL2_CB32_DRAWONEPRIMITIVE  0x00000004ul
#define V9X_D3DHAL2_CB32_DRAWONEINDEXEDPRIMITIVE 0x00000008ul
#define V9X_D3DHAL2_CB32_DRAWPRIMITIVES     0x00000010ul

/*
 * The DirectX 6 driver interface (DDI 6): DrawPrimitives2 and what goes with
 * it. The Windows 98 DDK predates all of it, so these are transcribed from
 * the Windows SDK (10.0.26100.0, um), whose d3dhal.h, d3dcaps.h and
 * d3dtypes.h still carry the DirectX 7 DDK declarations. Served only when
 * the 16-bit side stamps V9X_DD_ENGINE_CAP_D3D_DP2
 * (src\display32\d3d\d3d_dp2.h says why it exists).
 */
/* d3dcaps.h: the device can take DrawPrimitives2 (DX6). The EX form is the
 * DirectX 7 DDI and is not claimed. */
#define V9X_D3DDEVCAPS_DRAWPRIMITIVES2    0x00002000ul
/* d3dhal.h: D3DHAL_CALLBACKS3.dwFlags. */
#define V9X_D3DHAL3_CB32_DRAWPRIMITIVES2  0x00000008ul
/*
 * The DirectX 7 driver interface (DDI 7, docs\plans\hardware-tnl.md step
 * 5), from the same SDK headers (docs\specifications\
 * haswell-vertex-stage-tnl.md section 3). DRAWPRIMITIVES2EX says the driver
 * takes the DX7 records and names surfaces by CreateSurfaceEx handle; it
 * comes with GUID_Miscellaneous2Callbacks' three entry points.
 */
#define V9X_D3DDEVCAPS_DRAWPRIMITIVES2EX  0x00008000ul
/*
 * Hardware T&L step 6 (dc:486, dc:495-505): the T&L device, which requires
 * DRAWPRIMITIVES2EX, and the D3DVTXPCAPS this driver claims - everything
 * but TEXGEN - with eight active lights.
 */
#define V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT 0x00010000ul
/* Driver-only DevCaps (DDK8 d3d8caps.h 1231-1232): the driver places
 * vertex and index buffers in video memory. */
#define V9X_D3DDEVCAPS_HWVERTEXBUFFER      0x02000000ul
#define V9X_D3DDEVCAPS_HWINDEXBUFFER       0x04000000ul
#define V9X_D3DVTXPCAPS_TEXGEN             0x00000001ul
#define V9X_D3DVTXPCAPS_MATERIALSOURCE7    0x00000002ul
#define V9X_D3DVTXPCAPS_VERTEXFOG          0x00000004ul
#define V9X_D3DVTXPCAPS_DIRECTIONALLIGHTS  0x00000008ul
#define V9X_D3DVTXPCAPS_POSITIONALLIGHTS   0x00000010ul
#define V9X_D3DVTXPCAPS_LOCALVIEWER        0x00000020ul
#define V9X_D3D_TNL_MAX_ACTIVE_LIGHTS      8ul
/* ddrawi.h (di:857-859): DDHAL_DDMISCELLANEOUS2CALLBACKS.dwFlags. */
#define V9X_DDHAL_MISC2CB32_CREATESURFACEEX 0x00000002ul
#define V9X_DDHAL_MISC2CB32_GETDRIVERSTATE  0x00000004ul
#define V9X_DDHAL_MISC2CB32_DESTROYDDLOCAL  0x00000008ul
/*
 * DDRAWI_DDRAWSURFACE_MORE.dwSurfaceHandle (di:1468): offset 64h in the
 * Windows 9x layout, where DISPLAYMODEINFO dmiDDrawReserved7 is absent
 * (#ifndef WIN95) - counted from the declarations, not yet read on a
 * machine (step 5's probe records what it finds there).
 */
#define V9X_DD_SURFACE_MORE_HANDLE        0x64ul
/*
 * ddsCapsEx.dwCaps2 in the same structure (di:1450), counted the same
 * way: dwSize, lpIUnknowns, lpDD_lcl, dwPageLockCount, dwBytesAllocated,
 * lpDD_int, dwMipMapCount, lpDDIClipper, lpHeapAliasInfo, dwOverlayFlags,
 * rgjunc, lpVideoPort and lpddOverlayFX before it. DDSCAPS2_* (ddraw.h):
 * a cube, its six face bits, a level below a chain's top. Logged for
 * cubes at step 5c of docs\plans\haswell-ddi8-pixel-shaders.md.
 */
#define V9X_DD_SURFACE_MORE_CAPS2         0x34ul
#define V9X_DDSCAPS2_CUBEMAP              0x00000200ul
#define V9X_DDSCAPS2_CUBEMAP_ALLFACES     0x0000fc00ul
#define V9X_DDSCAPS2_MIPMAPSUBLEVEL       0x00010000ul
/*
 * ddsCapsEx.dwCaps3, the DWORD after dwCaps2, and dwMipMapCount, the
 * seventh DWORD of the structure (the list above). A DirectX 9 runtime at
 * DDI 9 hands a full mip chain to CreateSurface as its top alone, marked
 * DDSCAPS3_LIGHTWEIGHTMIPMAP (ddraw.h, DirectX 9): the levels below have
 * no surfaces, and the driver places them where it chooses. d3d9.dll
 * decides it per texture (docs\issues\2026-12-06-ddi9-managed-texture-
 * one-level-in-vidmem.md).
 */
/*
 * A volume (slice 5f5 of docs\plans\directx9c-shader-model-3.md, measured
 * on the 4570): one CreateSurface for the whole chain, each level a
 * surface of its width and height with DDSCAPS2_VOLUME, its depth in
 * ddsCapsEx.dwCaps4 (dwVolumeDepth, the DWORD after dwCaps3). The global
 * structure's dwBlockSizeY is lSlicePitch, a slice's bytes, as DirectX 8's
 * DDK names it.
 */
#define V9X_DDSCAPS2_VOLUME               0x00200000ul
/* D3DUSAGE_DYNAMIC: a video-memory texture the program may lock. */
#define V9X_DDSCAPS2_HINTDYNAMIC          0x00000004ul
#define V9X_DD_SURFACE_MORE_CAPS4         0x3cul
#define V9X_DD_SURFACE_MORE_MIPMAPCOUNT   0x18ul
#define V9X_DD_SURFACE_MORE_CAPS3         0x38ul
#define V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP    0x00000400ul

typedef struct v9x_ddhal_createsurfaceexdata {
    DWORD dwFlags;
    void *lpDDLcl;
    struct v9x_dd_surface_lcl *lpDDSLcl;
    DWORD ddRVal;
} V9X_DDHAL_CREATESURFACEEXDATA;

typedef struct v9x_ddhal_getdriverstatedata {
    DWORD dwFlags;
    DWORD dwhContext;
    DWORD *lpdwStates;
    DWORD dwLength;
    DWORD ddRVal;
} V9X_DDHAL_GETDRIVERSTATEDATA;

typedef struct v9x_ddhal_destroyddlocaldata {
    DWORD dwFlags;
    void *pDDLcl;
    DWORD ddRVal;
} V9X_DDHAL_DESTROYDDLOCALDATA;

/* The Windows 9x DDHAL_DDMISCELLANEOUS2CALLBACKS (di:848-855), 24 bytes:
 * NT puts AlphaBlt where Reserved is. */
typedef struct v9x_ddhal_ddmiscellaneous2callbacks {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD Reserved;
    V9X_DD_CODE_PTR CreateSurfaceEx;
    V9X_DD_CODE_PTR GetDriverState;
    V9X_DD_CODE_PTR DestroyDDLocal;
} V9X_DDHAL_DDMISCELLANEOUS2CALLBACKS;

typedef char v9x_assert_misc2_size[
    sizeof(V9X_DDHAL_DDMISCELLANEOUS2CALLBACKS) == 24u ? 1 : -1];

/* d3dhal.h: D3DHAL_DRAWPRIMITIVES2DATA.dwFlags - lpVertices is a user
 * pointer rather than lpDDVertex a surface. */
#define V9X_D3DHALDP2_USERMEMVERTICES     0x00000001ul
#define V9X_D3DHALDP2_EXECUTEBUFFER       0x00000002ul
/* d3dhal.h: MAKE_DDHRESULT(3000), the driver asking the runtime to parse the
 * record at dwErrorOffset itself. */
#define V9X_D3DERR_COMMAND_UNPARSED       0x88760bb8ul
/* d3dtypes.h: D3DFVF_XYZRHW | DIFFUSE | SPECULAR | TEX1, which is what a
 * driver reporting dwFVFCaps zero ("TLVERTEX only", d3dhal.h) is sent. */
#define V9X_D3DFVF_TLVERTEX               0x000001c4ul
/* d3dhal.h: D3DHAL_MAX_RSTATES for DX6 - the length of lpdwRStates. */
#define V9X_D3DHAL_MAX_RSTATES_DX6        256ul
/* d3dhal.h: D3DTSS_TEXTUREMAP, the stage's texture handle; d3dtypes.h for
 * the rest of D3DTEXTURESTAGESTATETYPE. */
#define V9X_D3DTSS_TEXTUREMAP              0ul
#define V9X_D3DTSS_COLOROP                 1ul
#define V9X_D3DTSS_COLORARG1               2ul
#define V9X_D3DTSS_COLORARG2               3ul
#define V9X_D3DTSS_ALPHAOP                 4ul
#define V9X_D3DTSS_ALPHAARG1               5ul
#define V9X_D3DTSS_ALPHAARG2               6ul
#define V9X_D3DTSS_TEXCOORDINDEX          11ul
#define V9X_D3DTSS_ADDRESS                12ul
#define V9X_D3DTSS_ADDRESSU               13ul
#define V9X_D3DTSS_ADDRESSV               14ul
#define V9X_D3DTSS_BORDERCOLOR            15ul
#define V9X_D3DTSS_MAGFILTER              16ul
#define V9X_D3DTSS_MINFILTER              17ul
#define V9X_D3DTSS_MIPFILTER              18ul
#define V9X_D3DTSS_MIPMAPLODBIAS          19ul
#define V9X_D3DTSS_MAXANISOTROPY          21ul
/* d3d8types.h: MULTIPLYADD's and LERP's third arguments, DDI 8 on. */
#define V9X_D3DTSS_COLORARG0              26ul
#define V9X_D3DTSS_ALPHAARG0              27ul
/* D3DTFN_ANISOTROPIC (d3dtypes.h), D3DTEXF_ANISOTROPIC's value too. */
#define V9X_D3DTFN_ANISOTROPIC             3ul
/* Slice 5f3's caps (d3d9caps.h): D3DPRASTERCAPS_ANISOTROPY,
 * D3DPTFILTERCAPS_MINFANISOTROPIC, D3DPTADDRESSCAPS_BORDER,
 * INDEPENDENTUV and MIRRORONCE. */
#define V9X_D3DPRASTERCAPS_ANISOTROPY      0x00020000ul
#define V9X_D3DPTFILTERCAPS_MINFANISOTROPIC 0x00000400ul
/* DirectX 6's per-filter bits (d3dcaps.h), told beside DX5's. */
#define V9X_D3DPTFILTERCAPS_MINFPOINT       0x00000100ul
#define V9X_D3DPTFILTERCAPS_MINFLINEAR      0x00000200ul
#define V9X_D3DPTFILTERCAPS_MIPFPOINT       0x00010000ul
#define V9X_D3DPTFILTERCAPS_MIPFLINEAR      0x00020000ul
#define V9X_D3DPTFILTERCAPS_MAGFPOINT       0x01000000ul
#define V9X_D3DPTFILTERCAPS_MAGFLINEAR      0x02000000ul
#define V9X_D3DPTFILTERCAPS_MAGFANISOTROPIC 0x04000000ul
#define V9X_D3DPTADDRESSCAPS_BORDER        0x00000008ul
#define V9X_D3DPTADDRESSCAPS_INDEPENDENTUV 0x00000010ul
#define V9X_D3DPTADDRESSCAPS_MIRRORONCE    0x00000020ul
/* Slice 5f3b's (d3d9caps.h). */
#define V9X_D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE 0x00000040ul
#define V9X_D3DPTEXTURECAPS_PROJECTED      0x00000400ul
/* d3d9caps.h (DX6's d3dcaps.h has it too). G4b's: the DirectX 9 runtime
 * disables a PS 2.0 HAL whose POW2 has no NONPOW2CONDITIONAL beside it. */
#define V9X_D3DPTEXTURECAPS_NONPOW2CONDITIONAL 0x00000100ul
/* Slice 5f5's (d3d9caps.h), and D3DFORMAT_OP_VOLUMETEXTURE. */
#define V9X_D3DPTEXTURECAPS_VOLUMEMAP      0x00002000ul
#define V9X_D3DPTEXTURECAPS_MIPVOLUMEMAP   0x00008000ul
#define V9X_D3DPTEXTURECAPS_VOLUMEMAP_POW2 0x00040000ul
#define V9X_D3DFORMAT_OP_VOLUMETEXTURE     0x00000002ul
#define V9X_D3DTSS_TEXTURETRANSFORMFLAGS  24ul
/* d3dtypes.h: D3DTEXTUREOP. */
#define V9X_D3DTOP_DISABLE                 1ul
#define V9X_D3DTOP_SELECTARG1              2ul
#define V9X_D3DTOP_SELECTARG2              3ul
#define V9X_D3DTOP_MODULATE                4ul
#define V9X_D3DTOP_ADD                     7ul
#define V9X_D3DTOP_BLENDTEXTUREALPHA      13ul
/* d3dtypes.h: D3DTA_*, the argument selectors. */
#define V9X_D3DTA_SELECTMASK      0x0000000ful
#define V9X_D3DTA_DIFFUSE         0x00000000ul
#define V9X_D3DTA_CURRENT         0x00000001ul
#define V9X_D3DTA_TEXTURE         0x00000002ul
/* d3dtypes.h: D3DTEXTUREMAGFILTER, D3DTEXTUREMINFILTER and
 * D3DTEXTUREMIPFILTER. MAG and MIN share POINT 1 and LINEAR 2. */
#define V9X_D3DTFG_POINT                   1ul
#define V9X_D3DTFG_LINEAR                  2ul
#define V9X_D3DTFP_NONE                    1ul
#define V9X_D3DTFP_POINT                   2ul
#define V9X_D3DTFP_LINEAR                  3ul
/* d3dcaps.h: D3DSTENCILCAPS, one bit per D3DSTENCILOP, KEEP to DECR. */
#define V9X_D3DSTENCILCAPS_ALL8           0x000000fful
/* d3dcaps.h: D3DTEXOPCAPS for the ops above. */
#define V9X_D3DTEXOPCAPS_DISABLE          0x00000001ul
#define V9X_D3DTEXOPCAPS_SELECTARG1       0x00000002ul
#define V9X_D3DTEXOPCAPS_SELECTARG2       0x00000004ul
#define V9X_D3DTEXOPCAPS_MODULATE         0x00000008ul
#define V9X_D3DTEXOPCAPS_ADD              0x00000040ul
#define V9X_D3DTEXOPCAPS_BLENDTEXTUREALPHA 0x00001000ul
/* D3DTOP_BLENDFACTORALPHA (14) and MULTIPLYADD (25, d3d8caps.h). */
#define V9X_D3DTEXOPCAPS_BLENDFACTORALPHA 0x00002000ul
#define V9X_D3DTEXOPCAPS_MULTIPLYADD      0x01000000ul
/* D3DTOP_BUMPENVMAP (22), BUMPENVMAPLUMINANCE (23) and DOTPRODUCT3 (24). */
#define V9X_D3DTEXOPCAPS_BUMPENVMAP       0x00200000ul
#define V9X_D3DTEXOPCAPS_BUMPENVMAPLUMINANCE 0x00400000ul
#define V9X_D3DTEXOPCAPS_DOTPRODUCT3      0x00800000ul

typedef struct v9x_d3dtransformcaps {
    DWORD dwSize;
    DWORD dwCaps;
} V9X_D3DTRANSFORMCAPS;

typedef struct v9x_d3dlightingcaps {
    DWORD dwSize;
    DWORD dwCaps;
    DWORD dwLightingModel;
    DWORD dwNumLights;
} V9X_D3DLIGHTINGCAPS;

typedef struct v9x_d3dprimcaps {
    DWORD dwSize;
    DWORD dwMiscCaps;
    DWORD dwRasterCaps;
    DWORD dwZCmpCaps;
    DWORD dwSrcBlendCaps;
    DWORD dwDestBlendCaps;
    DWORD dwAlphaCmpCaps;
    DWORD dwShadeCaps;
    DWORD dwTextureCaps;
    DWORD dwTextureFilterCaps;
    DWORD dwTextureBlendCaps;
    DWORD dwTextureAddressCaps;
    DWORD dwStippleWidth;
    DWORD dwStippleHeight;
} V9X_D3DPRIMCAPS;

typedef struct v9x_d3ddevicedesc_v1 {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dcmColorModel;
    DWORD dwDevCaps;
    V9X_D3DTRANSFORMCAPS dtcTransformCaps;
    DWORD bClipping;
    V9X_D3DLIGHTINGCAPS dlcLightingCaps;
    V9X_D3DPRIMCAPS dpcLineCaps;
    V9X_D3DPRIMCAPS dpcTriCaps;
    DWORD dwDeviceRenderBitDepth;
    DWORD dwDeviceZBufferBitDepth;
    DWORD dwMaxBufferSize;
    DWORD dwMaxVertexCount;
} V9X_D3DDEVICEDESC_V1;

typedef struct v9x_d3dhal_globaldriverdata {
    DWORD dwSize;
    V9X_D3DDEVICEDESC_V1 hwCaps;
    DWORD dwNumVertices;
    DWORD dwNumClipVertices;
    DWORD dwNumTextureFormats;
    V9X_DD_VOID_PTR lpTextureFormats;
} V9X_D3DHAL_GLOBALDRIVERDATA;

typedef struct v9x_d3dhal_callbacks {
    DWORD dwSize;
    V9X_DD_CODE_PTR ContextCreate;
    V9X_DD_CODE_PTR ContextDestroy;
    V9X_DD_CODE_PTR ContextDestroyAll;
    V9X_DD_CODE_PTR SceneCapture;
    V9X_DD_CODE_PTR Execute;
    V9X_DD_CODE_PTR ExecuteClipped;
    V9X_DD_CODE_PTR RenderState;
    V9X_DD_CODE_PTR RenderPrimitive;
    DWORD dwReserved;
    V9X_DD_CODE_PTR TextureCreate;
    V9X_DD_CODE_PTR TextureDestroy;
    V9X_DD_CODE_PTR TextureSwap;
    V9X_DD_CODE_PTR TextureGetSurf;
    V9X_DD_CODE_PTR MatrixCreate;
    V9X_DD_CODE_PTR MatrixDestroy;
    V9X_DD_CODE_PTR MatrixSetData;
    V9X_DD_CODE_PTR MatrixGetData;
    V9X_DD_CODE_PTR SetViewportData;
    V9X_DD_CODE_PTR LightSet;
    V9X_DD_CODE_PTR MaterialCreate;
    V9X_DD_CODE_PTR MaterialDestroy;
    V9X_DD_CODE_PTR MaterialSetData;
    V9X_DD_CODE_PTR MaterialGetData;
    V9X_DD_CODE_PTR GetState;
    DWORD dwReserved0;
    DWORD dwReserved1;
    DWORD dwReserved2;
    DWORD dwReserved3;
    DWORD dwReserved4;
    DWORD dwReserved5;
    DWORD dwReserved6;
    DWORD dwReserved7;
    DWORD dwReserved8;
    DWORD dwReserved9;
} V9X_D3DHAL_CALLBACKS;

typedef struct v9x_d3dhal_callbacks2 {
    DWORD dwSize;
    DWORD dwFlags;
    V9X_DD_CODE_PTR SetRenderTarget;
    V9X_DD_CODE_PTR Clear;
    V9X_DD_CODE_PTR DrawOnePrimitive;
    V9X_DD_CODE_PTR DrawOneIndexedPrimitive;
    V9X_DD_CODE_PTR DrawPrimitives;
} V9X_D3DHAL_CALLBACKS2;

/*
 * D3DHAL_D3DEXTENDEDCAPS, exactly as the Windows 98 DDK declares it in
 * inc\win98\D3DHAL.H - nine DWORDs and no more.
 *
 * Transcribed from the DDK rather than from memory, because a later DDK adds
 * fields after dwMaxStippleHeight (guard band, texture-operation caps,
 * simultaneous textures) and writing those into a caller's buffer that does
 * not have them is how a driver corrupts the runtime. dwActualSize reports
 * this size and the copy is bounded by the caller's dwExpectedSize, so a
 * runtime wanting a longer form gets the prefix it understands.
 */
typedef struct v9x_d3dhal_d3dextendedcaps {
    DWORD dwSize;
    DWORD dwMinTextureWidth;
    DWORD dwMaxTextureWidth;
    DWORD dwMinTextureHeight;
    DWORD dwMaxTextureHeight;
    DWORD dwMinStippleWidth;
    DWORD dwMaxStippleWidth;
    DWORD dwMinStippleHeight;
    DWORD dwMaxStippleHeight;
} V9X_D3DHAL_D3DEXTENDEDCAPS;

/*
 * D3DHAL_D3DEXTENDEDCAPS as the SDK's d3dhal.h declares it with the DirectX 6
 * and 7 fields after the nine above. Answered only to a DDI 6 caller; the
 * copy is still bounded by the caller's dwExpectedSize, for the reason the
 * nine-DWORD form gives. The DX7 tail is all zero but dvMaxVertexW: a
 * driver with no transform engine has no lights, clip planes or blend
 * matrices to report.
 */
typedef struct v9x_d3dhal_d3dextendedcaps7 {
    V9X_D3DHAL_D3DEXTENDEDCAPS dx5;
    DWORD dwMaxTextureRepeat;
    DWORD dwMaxTextureAspectRatio;
    DWORD dwMaxAnisotropy;
    float dvGuardBandLeft;
    float dvGuardBandTop;
    float dvGuardBandRight;
    float dvGuardBandBottom;
    float dvExtentsAdjust;
    DWORD dwStencilCaps;
    DWORD dwFVFCaps;
    DWORD dwTextureOpCaps;
    WORD wMaxTextureBlendStages;
    WORD wMaxSimultaneousTextures;
    DWORD dwMaxActiveLights;
    float dvMaxVertexW;
    WORD wMaxUserClipPlanes;
    WORD wMaxVertexBlendMatrices;
    DWORD dwVertexProcessingCaps;
    DWORD dwReserved1;
    DWORD dwReserved2;
    DWORD dwReserved3;
    DWORD dwReserved4;
} V9X_D3DHAL_D3DEXTENDEDCAPS7;

typedef char v9x_assert_extended_caps7_size[
    sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS7) == 116u ? 1 : -1];

/*
 * GetDriverInfo2 (DDI 8), docs\specifications\ddi8-on-win9x.md section 2.
 * A GetDriverInfo call for GUID_DDStereoMode whose data starts with this
 * header and dwMagic D3DGDI2_MAGIC; the answer is written over the header,
 * at most dwExpectedSize bytes. DDK d3dhal.h 1366-1481.
 */
typedef struct v9x_dd_getdriverinfo2data {
    DWORD dwReserved;
    DWORD dwMagic;
    DWORD dwType;
    DWORD dwExpectedSize;
} V9X_DD_GETDRIVERINFO2DATA;

#define V9X_D3DGDI2_MAGIC               0xfffffffful
#define V9X_D3DGDI2_TYPE_GETD3DCAPS8    0x00000001ul
#define V9X_D3DGDI2_TYPE_GETFORMATCOUNT 0x00000002ul
#define V9X_D3DGDI2_TYPE_GETFORMAT      0x00000003ul
#define V9X_D3DGDI2_TYPE_DXVERSION      0x00000004ul
/* DDI 9 (docs\specifications\ddi9-on-win9x.md section 2; the Windows
 * SDK's um\d3dhal.h 2154-2164). The deferred-AGP types 18h-20h are
 * declined and not named. */
#define V9X_D3DGDI2_TYPE_GETD3DCAPS9          0x00000010ul
#define V9X_D3DGDI2_TYPE_GETEXTENDEDMODECOUNT 0x00000011ul
#define V9X_D3DGDI2_TYPE_GETEXTENDEDMODE      0x00000012ul
#define V9X_D3DGDI2_TYPE_GETADAPTERGROUP      0x00000013ul
#define V9X_D3DGDI2_TYPE_GETMULTISAMPLEQUALITYLEVELS 0x00000016ul
#define V9X_D3DGDI2_TYPE_GETD3DQUERYCOUNT     0x00000021ul
#define V9X_D3DGDI2_TYPE_GETD3DQUERY          0x00000022ul
#define V9X_D3DGDI2_TYPE_GETDDIVERSION        0x00000023ul
/* DX9_DDI_VERSION, um\d3dhal.h 2295. */
#define V9X_DX9_DDI_VERSION             4ul
/* DD_DXVERSION's dwDXVersion from a DirectX 9 runtime: 902h measured
 * (docs\decisions\2026-10-29-haswell-ddi8-step2.md); DirectX 8 sent 802h. */
#define V9X_DD_RUNTIME_VERSION_DX9      0x00000900ul
/* The answer for a type this driver does not serve (the DDK's own). */
#define V9X_DDERR_CURRENTLYNOTAVAIL     0x88760028ul

/* DD_GETFORMATCOUNTDATA, DD_GETFORMATDATA and DD_DXVERSION. */
typedef struct v9x_dd_getformatcountdata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwFormatCount;
    DWORD dwReserved;
} V9X_DD_GETFORMATCOUNTDATA;

typedef struct v9x_dd_getformatdata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwFormatIndex;
    V9X_DDPIXELFORMAT format;
} V9X_DD_GETFORMATDATA;

typedef struct v9x_dd_dxversion {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwDXVersion;
    DWORD dwReserved;
} V9X_DD_DXVERSION;

/* The DDI 9 payloads (um\d3dhal.h 2228-2293). Each answer is DWORDs after
 * the header; ULONG_PTR is four bytes here. DD_GETD3DQUERYDATA's union
 * reads an index and is overwritten by the D3DQUERYTYPE. */
typedef struct v9x_dd_getextendedmodecountdata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwModeCount;
    DWORD dwReserved;
} V9X_DD_GETEXTENDEDMODECOUNTDATA;

typedef struct v9x_dd_getadaptergroupdata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD ulUniqueAdapterGroupId;
    DWORD dwReserved1;
    DWORD dwReserved2;
} V9X_DD_GETADAPTERGROUPDATA;

typedef struct v9x_dd_getd3dquerycountdata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwNumQueries;
} V9X_DD_GETD3DQUERYCOUNTDATA;

typedef struct v9x_dd_getd3dquerydata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwQueryIndexOrType;
} V9X_DD_GETD3DQUERYDATA;

typedef struct v9x_dd_getddiversiondata {
    V9X_DD_GETDRIVERINFO2DATA gdi2;
    DWORD dwDXVersion;
    DWORD dwDDIVersion;
} V9X_DD_GETDDIVERSIONDATA;

typedef char v9x_assert_getadaptergroupdata_size[
    sizeof(V9X_DD_GETADAPTERGROUPDATA) == 28u ? 1 : -1];
typedef char v9x_assert_getddiversiondata_size[
    sizeof(V9X_DD_GETDDIVERSIONDATA) == 24u ? 1 : -1];

/*
 * A DX8 format-list entry is a DDPIXELFORMAT with DDPF_D3DFORMAT, the
 * D3DFORMAT in dwFourCC, the D3DFORMAT_OP_* bits where the red mask is
 * (offset 10h) and the multisample word where the green mask is (14h)
 * (spec section 4). The D3DFORMAT and operation values are in
 * src\display32\d3d\d3d_caps8.h, which builds the list.
 */
#define V9X_DDPF_D3DFORMAT                       0x00200000ul

/* D3DCAPS8, d3d8caps.h 222-290, pack(4): 53 four-byte fields. */
typedef struct v9x_d3dcaps8 {
    DWORD DeviceType;
    DWORD AdapterOrdinal;
    DWORD Caps;
    DWORD Caps2;
    DWORD Caps3;
    DWORD PresentationIntervals;
    DWORD CursorCaps;
    DWORD DevCaps;
    DWORD PrimitiveMiscCaps;
    DWORD RasterCaps;
    DWORD ZCmpCaps;
    DWORD SrcBlendCaps;
    DWORD DestBlendCaps;
    DWORD AlphaCmpCaps;
    DWORD ShadeCaps;
    DWORD TextureCaps;
    DWORD TextureFilterCaps;
    DWORD CubeTextureFilterCaps;
    DWORD VolumeTextureFilterCaps;
    DWORD TextureAddressCaps;
    DWORD VolumeTextureAddressCaps;
    DWORD LineCaps;
    DWORD MaxTextureWidth;
    DWORD MaxTextureHeight;
    DWORD MaxVolumeExtent;
    DWORD MaxTextureRepeat;
    DWORD MaxTextureAspectRatio;
    DWORD MaxAnisotropy;
    float MaxVertexW;
    float GuardBandLeft;
    float GuardBandTop;
    float GuardBandRight;
    float GuardBandBottom;
    float ExtentsAdjust;
    DWORD StencilCaps;
    DWORD FVFCaps;
    DWORD TextureOpCaps;
    DWORD MaxTextureBlendStages;
    DWORD MaxSimultaneousTextures;
    DWORD VertexProcessingCaps;
    DWORD MaxActiveLights;
    DWORD MaxUserClipPlanes;
    DWORD MaxVertexBlendMatrices;
    DWORD MaxVertexBlendMatrixIndex;
    float MaxPointSize;
    DWORD MaxPrimitiveCount;
    DWORD MaxVertexIndex;
    DWORD MaxStreams;
    DWORD MaxStreamStride;
    DWORD VertexShaderVersion;
    DWORD MaxVertexShaderConst;
    DWORD PixelShaderVersion;
    float MaxPixelShaderValue;
} V9X_D3DCAPS8;

typedef char v9x_assert_d3dcaps8_size[
    sizeof(V9X_D3DCAPS8) == 212u ? 1 : -1];

/* D3DVSHADERCAPS2_0 and D3DPSHADERCAPS2_0, d3d9caps.h 299-312. */
typedef struct v9x_d3dvshadercaps2_0 {
    DWORD Caps;
    DWORD DynamicFlowControlDepth;
    DWORD NumTemps;
    DWORD StaticFlowControlDepth;
} V9X_D3DVSHADERCAPS2_0;

typedef struct v9x_d3dpshadercaps2_0 {
    DWORD Caps;
    DWORD DynamicFlowControlDepth;
    DWORD NumTemps;
    DWORD StaticFlowControlDepth;
    DWORD NumInstructionSlots;
} V9X_D3DPSHADERCAPS2_0;

/*
 * D3DCAPS9, d3d9caps.h 317-406, pack(4): D3DCAPS8's 53 fields (its last
 * renamed PixelShader1xMaxValue), then the DirectX 9 tail at D4h. 304
 * bytes, from the field list (docs\specifications\ddi9-on-win9x.md
 * section 3); whether the runtime expects exactly this is step 1's
 * dwExpectedSize.
 */
typedef struct v9x_d3dcaps9 {
    V9X_D3DCAPS8 dx8;
    DWORD DevCaps2;
    float MaxNpatchTessellationLevel;
    DWORD Reserved5;
    DWORD MasterAdapterOrdinal;
    DWORD AdapterOrdinalInGroup;
    DWORD NumberOfAdaptersInGroup;
    DWORD DeclTypes;
    DWORD NumSimultaneousRTs;
    DWORD StretchRectFilterCaps;
    V9X_D3DVSHADERCAPS2_0 VS20Caps;
    V9X_D3DPSHADERCAPS2_0 PS20Caps;
    DWORD VertexTextureFilterCaps;
    DWORD MaxVShaderInstructionsExecuted;
    DWORD MaxPShaderInstructionsExecuted;
    DWORD MaxVertexShader30InstructionSlots;
    DWORD MaxPixelShader30InstructionSlots;
} V9X_D3DCAPS9;

typedef char v9x_assert_d3dcaps9_size[
    sizeof(V9X_D3DCAPS9) == 304u ? 1 : -1];

/* D3DQUERYTYPE_EVENT, d3d9types.h 308. */
#define V9X_D3DQUERYTYPE_EVENT          8ul
/* D3DRS_SCISSORTESTENABLE, d3d9types.h 1019. */
#define V9X_D3DRS_SCISSORTESTENABLE     174ul
/* D3DRS_COLORWRITEENABLE 168 and BLENDOP 171 (DirectX 8's numbers too),
 * BLENDFACTOR 193 (d3d9types.h). */
#define V9X_D3DRS_COLORWRITEENABLE      168ul
#define V9X_D3DRS_SRGBWRITEENABLE       194ul
#define V9X_D3DRS_BLENDOP               171ul
#define V9X_D3DRS_BLENDFACTOR           193ul
/* D3DRS_SLOPESCALEDEPTHBIAS 175 and DEPTHBIAS 195 (d3d9types.h), floats;
 * D3DPRASTERCAPS_MIPMAPLODBIAS, COLORPERSPECTIVE, SLOPESCALEDEPTHBIAS
 * and DEPTHBIAS (d3d9caps.h). */
#define V9X_D3DRS_SLOPESCALEDEPTHBIAS   175ul
/* D3DRS_TWOSIDEDSTENCILMODE 185, CCW_STENCILFAIL 186, CCW_STENCILZFAIL
 * 187, CCW_STENCILPASS 188, CCW_STENCILFUNC 189 (d3d9types.h);
 * D3DSTENCILCAPS_TWOSIDED (d3d9caps.h). */
#define V9X_D3DRS_TWOSIDEDSTENCILMODE   185ul
#define V9X_D3DRS_CCW_STENCILFAIL       186ul
#define V9X_D3DRS_CCW_STENCILZFAIL      187ul
#define V9X_D3DRS_CCW_STENCILPASS       188ul
#define V9X_D3DRS_CCW_STENCILFUNC       189ul
#define V9X_D3DSTENCILCAPS_TWOSIDED     0x00000100ul
#define V9X_D3DRS_DEPTHBIAS             195ul
/* Slice 5f6: D3DRS_CLIPPING 136, POINTSIZE 154, POINTSIZE_MIN 155,
 * POINTSPRITEENABLE 156, POINTSIZE_MAX 166 (d3d9types.h);
 * D3DFVFCAPS_PSIZE and D3DPMISCCAPS_CLIPTLVERTS (d3d9caps.h). */
#define V9X_D3DRS_CLIPPING              136ul
#define V9X_D3DRS_POINTSIZE             154ul
#define V9X_D3DRS_POINTSIZE_MIN         155ul
#define V9X_D3DRS_POINTSPRITEENABLE     156ul
#define V9X_D3DRS_POINTSCALEENABLE      157ul
#define V9X_D3DRS_POINTSIZE_MAX         166ul
#define V9X_D3DFVFCAPS_PSIZE            0x00100000ul
#define V9X_D3DPMISCCAPS_CLIPTLVERTS    0x00000200ul
#define V9X_D3DPRASTERCAPS_MIPMAPLODBIAS       0x00002000ul
/* DirectX 7's and 8's: D3DRENDERSTATE_ZBIAS, RANGEFOGENABLE's fog and fog
 * by w (d3dtypes.h, d3d8caps.h). */
#define V9X_D3DPRASTERCAPS_ZBIAS               0x00004000ul
#define V9X_D3DPRASTERCAPS_FOGRANGE            0x00010000ul
#define V9X_D3DPRASTERCAPS_WFOG                0x00100000ul
/* D3DPRASTERCAPS_WBUFFER (d3dtypes.h, d3d8caps.h): ZENABLE's D3DZB_USEW. */
#define V9X_D3DPRASTERCAPS_WBUFFER             0x00040000ul
#define V9X_D3DZB_USEW                         2ul
/* D3DRENDERSTATE_ZBIAS (d3dtypes.h; D3DRS_ZBIAS in d3d8types.h), an
 * integer 0-16, nearer for more; gone at DirectX 9. */
#define V9X_D3DRS_ZBIAS                        47ul
#define V9X_D3DPRASTERCAPS_COLORPERSPECTIVE    0x00400000ul
#define V9X_D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS 0x02000000ul
#define V9X_D3DPRASTERCAPS_DEPTHBIAS           0x04000000ul
/* D3DPMISCCAPS_COLORWRITEENABLE and BLENDOP (d3d9caps.h). */
#define V9X_D3DPMISCCAPS_COLORWRITEENABLE 0x00000080ul
#define V9X_D3DPMISCCAPS_BLENDOP          0x00000800ul
/* D3DPBLENDCAPS (d3d9caps.h): the DX7 eleven ZERO-SRCALPHASAT are
 * 1-400h; these follow. */
#define V9X_D3DPBLENDCAPS_DESTALPHA       0x00000040ul
#define V9X_D3DPBLENDCAPS_INVDESTALPHA    0x00000080ul
#define V9X_D3DPBLENDCAPS_SRCALPHASAT     0x00000400ul
#define V9X_D3DPBLENDCAPS_BOTHSRCALPHA    0x00000800ul
#define V9X_D3DPBLENDCAPS_BOTHINVSRCALPHA 0x00001000ul
#define V9X_D3DPBLENDCAPS_BLENDFACTOR     0x00002000ul

#define V9X_D3DDEVTYPE_HAL              1ul
/* D3DPTEXTURECAPS_CUBEMAP and MIPCUBEMAP, d3d8caps.h. */
#define V9X_D3DPTEXTURECAPS_CUBEMAP     0x00000800ul
#define V9X_D3DPTEXTURECAPS_MIPCUBEMAP  0x00010000ul
#define V9X_D3DPTEXTURECAPS_CUBEMAP_POW2 0x00020000ul
#define V9X_D3DCAPS2_CANRENDERWINDOWED  0x00080000ul
#define V9X_D3DPRESENT_INTERVAL_ONE       0x00000001ul
#define V9X_D3DPRESENT_INTERVAL_IMMEDIATE 0x80000000ul
/* D3DPS_VERSION / D3DVS_VERSION, d3d8types.h 477-478: 0.0 is "none". */
#define V9X_D3DPS_VERSION(major, minor) \
    (0xffff0000ul | ((DWORD)(major) << 8) | (DWORD)(minor))
#define V9X_D3DVS_VERSION(major, minor) \
    (0xfffe0000ul | ((DWORD)(major) << 8) | (DWORD)(minor))

/* D3DHAL_CALLBACKS3, d3dhal.h: six pointer-sized fields. */
typedef struct v9x_d3dhal_callbacks3 {
    DWORD dwSize;
    DWORD dwFlags;
    V9X_DD_CODE_PTR Clear2;
    V9X_DD_VOID_PTR lpvReserved;
    V9X_DD_CODE_PTR ValidateTextureStageState;
    V9X_DD_CODE_PTR DrawPrimitives2;
} V9X_D3DHAL_CALLBACKS3;

/*
 * One sampled frame, identified.
 *
 * The first version of this overwrote a single set of fields every time it
 * sampled, so a capture described one arbitrary frame with nothing to tie
 * it to a scene or a panel photograph. These carry the flip sequence, the
 * buffer sampled and the geometry used to read it, which is what lets a
 * record be matched against the recording and against the image file.
 */
typedef struct v9x_d3d_frame_cover {
    DWORD session;              /* which run produced this record          */
    /*
     * The flip this buffer was presented BY, stamped after the flip is
     * accepted rather than read while it is being issued. The sampler runs
     * inside v9x_set_display_start, which can still decline, and reading
     * the counter there gave every record the PREVIOUS flip's number.
      */
    DWORD sequence;
    DWORD offset;               /* the buffer read, in bytes from VRAM base */
    DWORD width;
    DWORD height;
    DWORD pitch;
    DWORD bytes_per_pixel;
    DWORD step;
    DWORD sampled;              /* grid points visited                     */
    DWORD drawn;                /* grid points differing from `reference`  */
    DWORD reference;            /* the top-left pixel, as read             */
    DWORD x0;                   /* box of the differing points, in pixels  */
    DWORD y0;
    DWORD x1;
    DWORD y1;
    /*
     * THE SAME BUFFER, READ AGAIN AT THE NEXT FLIP.
     *
     * Reading the incoming buffer at flip time cannot tell "nothing was
     * rendered" from "the read beat the engine to it", and comparing it
     * against a DIFFERENT frame cannot either - that frame could have been
     * cleared, drawn wrongly, or meant to be blank. Only the same memory at
     * two points in time speaks to timing.
     *
     * So this buffer is read once when it is flipped to, and again on the
     * very next flip - by which time it is the one being scanned out and
     * the application is drawing into the other, so nothing has reused it.
     *
     * recheck_now above recheck_then means the first read was early: the
     * engine wrote to that memory after the driver had already sampled it.
     * The two being equal is consistent with the buffer genuinely holding
     * what was read, and does not prove it - the engine could have finished
     * before both reads, or after both.
     *
     * A zero recheck_offset means the second read never happened: no
     * following flip, or a surface that could not be validated.
     */
    DWORD recheck_offset;
    DWORD recheck_then;
    DWORD recheck_now;
} V9X_D3D_FRAME_COVER;

/* Distinct render-target offsets worth remembering. A double-buffered
 * application uses two, a triple-buffered one three; more than four means
 * something this census was not built to describe, and the count says so
 * while the table stops. */
#define V9X_D3D_TARGET_SLOTS 4u

/* Four is enough to see whether a run is steady or a single odd frame, and
 * small enough to leave the shared block's headroom alone. */
#define V9X_D3D_FRAME_COVER_SLOTS 4u

/* Frame grabs, V9XGRAB0.BMP to V9XGRAB9.BMP: V9X_FRAME_GRAB_FILES in
 * frame_grab.h, which the HAL asserts equal. */
#define V9X_D3D_FRAME_GRAB_FILES 10u

/* The state census's slots (V9X_D3D_DIAGNOSTICS census_*). */
#define V9X_D3D_STATE_CENSUS_SLOTS 16u

/* The bit of the shared measurement mask (V9X_DD_SHARED hsw_flush_omit,
 * V9XTRACE -omit:) that arms the state census. Clear at every boot, so a
 * batch costs one test unless a run asks for the census. */
#define V9X_DD_MEASURE_CENSUS 0x80000000ul

/* How the one image write went. Anything but WRITTEN means V9XFRAME.PPM is
 * absent, stale or truncated, and the statistics stand alone. */
#define V9X_D3D_IMAGE_NONE        0ul   /* not attempted yet              */
#define V9X_D3D_IMAGE_WRITTEN     1ul   /* complete, and matches the ids  */
#define V9X_D3D_IMAGE_OPEN_FAILED 2ul
#define V9X_D3D_IMAGE_WRITE_FAILED 3ul  /* short or failed write          */
#define V9X_D3D_IMAGE_FORMAT      4ul   /* a pixel format with no decoder */
#define V9X_D3D_IMAGE_TOO_WIDE    5ul   /* more columns than the row buffer */
/* The new image was written whole but could not be moved over the old one,
 * so the retained identity describes a file that is no longer there. */
#define V9X_D3D_IMAGE_REPLACE_FAILED 6ul

/* Bounded retries: a failed write re-arms, so a transient failure does not
 * cost the session its only image, and a persistent one cannot spin. */
#define V9X_D3D_IMAGE_ATTEMPTS    3ul

/*
 * 32-bit-side views of the runtime structures DDRAW passes to flat
 * callbacks. Only the fields the HAL reads are laid out; access is by
 * documented offset, so trailing fields are omitted.
 */
#ifdef __386__

typedef struct v9x_ddhal_cancreatesurfacedata {
    DWORD lpDD;
    DWORD lpDDSurfaceDesc;
    DWORD bIsDifferentPixelFormat;
    DWORD ddRVal;
    DWORD CanCreateSurface;
} V9X_DDHAL_CANCREATESURFACEDATA;

typedef struct v9x_ddhal_createsurfacedata {
    DWORD lpDD;
    DWORD lpDDSurfaceDesc;
    DWORD lplpSList;
    DWORD dwSCnt;
    DWORD ddRVal;
    DWORD CreateSurface;
} V9X_DDHAL_CREATESURFACEDATA;

typedef struct v9x_ddhal_destroysurfacedata {
    DWORD lpDD;
    DWORD lpDDSurface;
    DWORD ddRVal;
    DWORD DestroySurface;
} V9X_DDHAL_DESTROYSURFACEDATA;

typedef struct v9x_ddhal_addattachedsurfacedata {
    DWORD lpDD;
    DWORD lpDDSurface;
    DWORD lpSurfAttached;
    DWORD ddRVal;
    DWORD AddAttachedSurface;
} V9X_DDHAL_ADDATTACHEDSURFACEDATA;

/*
 * DDRAWI_DDRAWSURFACE_GBL prefix: fpVidMem at +20, lPitch at +24,
 * ddpfSurface at +40.
 *
 * The DDK notes that ddpfSurface is allocated only when the surface's format
 * differs from the primary's, so it may be read only when the owning LCL has
 * DDRAWISURF_HASPIXELFORMAT set. Without that flag the surface carries the
 * primary's format and these bytes are not part of the allocation.
 */
typedef struct v9x_dd_surface_gbl {
    DWORD dwRefCnt;
    DWORD dwGlobalFlags;
    DWORD dwBlockSizeY;
    DWORD dwBlockSizeX;
    DWORD lpDD;
    DWORD fpVidMem;
    LONG lPitch;
    WORD wHeight;
    WORD wWidth;
    DWORD dwUsageCount;
    DWORD dwReserved1;
    V9X_DDPIXELFORMAT ddpfSurface;
} V9X_DD_SURFACE_GBL;

/*
 * DDRAWI_DDRAWSURFACE_LCL prefix: lpGbl at +4, ddsCaps at +32.
 *
 * The fields past ddsCaps were placed by measurement, not by reading a
 * header: on 2026-09-03 the HAL copied the sixteen DWORDs from dwFlags onward
 * of a texture the probe had given a source colour key of 0x7c1f/0x7c1f, and
 * the values landed at dwFlags+32 and +36 (docs/decisions/2026-09-03-
 * colour-key-and-blend-on-the-virge.md). The two zero DWORDs before them are
 * the destination blit key, which the probe had not set; the four before that
 * are the palette, clipper, mode and back-buffer count of the public DDRAWI
 * layout, whose order this agrees with. Only ddckCKSrcBlt is read.
 */
typedef struct v9x_dd_surface_lcl {
    DWORD lpSurfMore;
    V9X_DD_SURFACE_GBL *lpGbl;
    DWORD hDDSurface;
    DWORD lpAttachList;
    DWORD lpAttachListFrom;
    DWORD dwLocalRefCnt;
    DWORD dwProcessId;
    DWORD dwFlags;
    DWORD ddsCaps;
    DWORD lpDDPalette;
    DWORD lpDDClipper;
    DWORD dwModeCreatedIn;
    DWORD dwBackBufferCount;
    DWORD ddckCKDestBltLow;
    DWORD ddckCKDestBltHigh;
    DWORD ddckCKSrcBltLow;
    DWORD ddckCKSrcBltHigh;
} V9X_DD_SURFACE_LCL;

/*
 * dwFlags bit for "the surface carries a source blit colour key"
 * (DDRAWISURF_HASCKEYSRCBLT in DDK ddrawi.h).
 *
 * This was 00080000h, the bit measured on a keyed LCL (ea25f586) while the
 * driver claimed no colour-key caps; that is DDRAWISURF_SW_CKEYSRCBLT, the
 * key emulated in software. Once 3a66085b claimed DDCKEYCAPS_SRCBLT,
 * DirectDraw stopped setting it and every engine that keys from the record
 * saw no key: on the X1300 (M-5CAPM3, 2026-11-30) the same keyed texture's
 * dwFlags read 00080800h on 804d0a17 and 00000800h on 3a66085b, the key
 * drawn on the latter. 800h is set in both
 * (docs\issues\2026-11-30-x1300-colour-key-lost-after-srcblt-caps.md).
 */
#define V9X_DDRAWISURF_HASCKEYSRCBLT 0x00000800ul

/*
 * One node of a surface's attachment list - DDRAWI's ATTACHLIST (ddrawi.h),
 * mirrored here as an ABI shape the same way the surface structs above are.
 * lpAttachList on an LCL points at the first of these; `object` is the
 * attached surface and `next` the following node. The engines' mip-chain
 * walks and DDI 7's CreateSurfaceEx read it, `next` and `object` only.
 */
typedef struct v9x_dd_attach_node {
    /*
     * ddrawi.h's ATTACHLIST (dwFlags, lpLink, lpAttached, lpIAttached).
     * Until 2026-10-26 the first two were named next and prev, so a walk
     * that went past the first node followed the flags word: a mip chain
     * never does, its levels each having one attachment, but a flip
     * chain's primary carries DDAL_IMPLICIT there, and DDI 7's
     * CreateSurfaceEx walk faulted on it (the 4570, boot 90).
     */
    DWORD flags;
    struct v9x_dd_attach_node *next;
    V9X_DD_SURFACE_LCL *object;
    DWORD object_int;
} V9X_DD_ATTACH_NODE;

/* DDRAWI_DDRAWSURFACE_INT prefix. D3D HAL callbacks receive this wrapper. */
typedef struct v9x_dd_surface_int {
    DWORD lpVtbl;
    V9X_DD_SURFACE_LCL *lpLcl;
} V9X_DD_SURFACE_INT;

typedef struct v9x_ddhal_flipdata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpSurfCurr;
    V9X_DD_SURFACE_LCL *lpSurfTarg;
    DWORD dwFlags;
    DWORD ddRVal;
    DWORD Flip;
} V9X_DDHAL_FLIPDATA;

typedef struct v9x_ddhal_getflipstatusdata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDSurface;
    DWORD dwFlags;
    DWORD ddRVal;
    DWORD GetFlipStatus;
} V9X_DDHAL_GETFLIPSTATUSDATA;

typedef struct v9x_ddhal_lockdata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDSurface;
    DWORD bHasRect;
    LONG rArea[4];
    DWORD lpSurfData;
    DWORD ddRVal;
    DWORD Lock;
    DWORD dwFlags;
} V9X_DDHAL_LOCKDATA;

typedef struct v9x_ddhal_unlockdata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDSurface;
    DWORD ddRVal;
    DWORD Unlock;
} V9X_DDHAL_UNLOCKDATA;

/*
 * DDHAL_SETCOLORKEYDATA: {lpDD, lpDDSurface, dwFlags, ckNew, ddRVal, fn}, the
 * colour key being two DWORDs (low, high). dwFlags carries the DDCKEY_* the
 * application passed. The layout is checked by measurement rather than
 * trusted: the HAL copies the first six DWORDs of every call into
 * V9X_D3D_DIAGNOSTICS.color_key_raw, and the probe sets a key whose values it
 * knows.
 */
#define V9X_DDCKEY_COLORSPACE 0x00000001ul
#define V9X_DDCKEY_SRCBLT     0x00000008ul

typedef struct v9x_ddhal_setcolorkeydata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDSurface;
    DWORD dwFlags;
    DWORD ckLow;
    DWORD ckHigh;
    DWORD ddRVal;
    DWORD SetColorKey;
} V9X_DDHAL_SETCOLORKEYDATA;

/*
 * DDHAL_UPDATEOVERLAYDATA (DDK ddrawi.h): the destination (the primary) and
 * source (the overlay) surfaces, each with its RECTL, the DDOVER_* flags and
 * a DDOVERLAYFX (fourteen DWORDs: size, alpha fields, the destination and
 * source colour keys, DDFX and flags), then the result and the entry.
 */
#define V9X_DDOVERLAYFX_DWORDS 14

typedef struct v9x_ddhal_updateoverlaydata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDDestSurface;
    LONG rDest[4];
    V9X_DD_SURFACE_LCL *lpDDSrcSurface;
    LONG rSrc[4];
    DWORD dwFlags;
    DWORD overlayFX[V9X_DDOVERLAYFX_DWORDS];
    DWORD ddRVal;
    DWORD UpdateOverlay;
} V9X_DDHAL_UPDATEOVERLAYDATA;

/* DDHAL_SETOVERLAYPOSITIONDATA (DDK ddrawi.h): the overlay's new top left
 * on the destination, its size kept. */
typedef struct v9x_ddhal_setoverlaypositiondata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDSrcSurface;
    V9X_DD_SURFACE_LCL *lpDDDestSurface;
    LONG lXPos;
    LONG lYPos;
    DWORD ddRVal;
    DWORD SetOverlayPosition;
} V9X_DDHAL_SETOVERLAYPOSITIONDATA;

typedef struct v9x_ddhal_bltdata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDDestSurface;
    LONG rDest[4];
    V9X_DD_SURFACE_LCL *lpDDSrcSurface;
    LONG rSrc[4];
    DWORD dwFlags;
    DWORD dwROPFlags;
    V9X_DDBLTFX bltFX;
    DWORD ddRVal;
    DWORD Blt;
    /*
     * The clipped-blit tail of the Win98 DDK's DDHAL_BLTDATA
     * (C:\98DDK\inc\win98\DDRAWI.H, after Blt), appended 2026-09-26 so the
     * HAL can measure what the runtime hands it for a windowed blit through
     * a clipper (docs\plans\opengl-1.1-icd.md, Phase 0.3). The runtime owns
     * this allocation, so the HAL only reads these, and only IsClipped and
     * dwRectCnt; a runtime older than DirectX 5 would not carry them and the
     * counts would be noise, which the record beside them says.
     */
    DWORD IsClipped;
    LONG rOrigDest[4];
    LONG rOrigSrc[4];
    DWORD dwRectCnt;
    LONG *prDestRects;
} V9X_DDHAL_BLTDATA;

typedef struct v9x_ddhal_getbltstatusdata {
    DWORD lpDD;
    V9X_DD_SURFACE_LCL *lpDDSurface;
    DWORD dwFlags;
    DWORD ddRVal;
    DWORD GetBltStatus;
} V9X_DDHAL_GETBLTSTATUSDATA;

typedef struct v9x_ddhal_waitforverticalblankdata {
    DWORD lpDD;
    DWORD dwFlags;
    DWORD bIsInVB;
    DWORD hEvent;
    DWORD ddRVal;
    DWORD WaitForVerticalBlank;
} V9X_DDHAL_WAITFORVERTICALBLANKDATA;

typedef struct v9x_d3dhal_contextcreatedata {
    void *lpDDGbl;
    void *lpDDS;
    void *lpDDSZ;
    DWORD dwPID;
    DWORD dwhContext;
    DWORD ddrval;
} V9X_D3DHAL_CONTEXTCREATEDATA;

typedef struct v9x_d3dhal_contextdestroydata {
    DWORD dwhContext;
    DWORD ddrval;
} V9X_D3DHAL_CONTEXTDESTROYDATA;

typedef struct v9x_d3dhal_contextdestroyalldata {
    DWORD dwPID;
    DWORD ddrval;
} V9X_D3DHAL_CONTEXTDESTROYALLDATA;

typedef struct v9x_d3dhal_texturecreatedata {
    DWORD dwhContext;
    void *lpDDS;
    DWORD dwHandle;
    DWORD ddrval;
} V9X_D3DHAL_TEXTURECREATEDATA;

typedef struct v9x_d3dhal_texturedestroydata {
    DWORD dwhContext;
    DWORD dwHandle;
    DWORD ddrval;
} V9X_D3DHAL_TEXTUREDESTROYDATA;

typedef struct v9x_d3dhal_textureswapdata {
    DWORD dwhContext;
    DWORD dwHandle1;
    DWORD dwHandle2;
    DWORD ddrval;
} V9X_D3DHAL_TEXTURESWAPDATA;

typedef struct v9x_d3dhal_texturegetsurfdata {
    DWORD dwhContext;
    DWORD lpDDS;
    DWORD dwHandle;
    DWORD ddrval;
} V9X_D3DHAL_TEXTUREGETSURFDATA;

typedef struct v9x_d3dhal_renderstatedata {
    DWORD dwhContext;
    DWORD dwOffset;
    DWORD dwCount;
    void *lpExeBuf;
    DWORD ddrval;
} V9X_D3DHAL_RENDERSTATEDATA;

typedef struct v9x_d3dstate {
    DWORD type;
    DWORD argument;
} V9X_D3DSTATE;

typedef struct v9x_d3dinstruction {
    BYTE bOpcode;
    BYTE bSize;
    WORD wCount;
} V9X_D3DINSTRUCTION;

typedef struct v9x_d3dstatus {
    DWORD dwFlags;
    DWORD dwStatus;
    LONG drExtent[4];
} V9X_D3DSTATUS;

typedef struct v9x_d3di_executedata {
    DWORD dwSize;
    DWORD dwHandle;
    DWORD dwVertexOffset;
    DWORD dwVertexCount;
    DWORD dwInstructionOffset;
    DWORD dwInstructionLength;
    DWORD dwHVertexOffset;
    V9X_D3DSTATUS dsStatus;
} V9X_D3DI_EXECUTEDATA;

typedef struct v9x_d3dhal_executedata {
    DWORD dwhContext;
    DWORD dwOffset;
    DWORD dwFlags;
    DWORD dwStatus;
    V9X_D3DI_EXECUTEDATA deExData;
    void *lpExeBuf;
    void *lpTLBuf;
    V9X_D3DINSTRUCTION diInstruction;
    DWORD ddrval;
} V9X_D3DHAL_EXECUTEDATA;

typedef struct v9x_d3dhal_executeclippeddata {
    DWORD dwhContext;
    DWORD dwOffset;
    DWORD dwFlags;
    DWORD dwStatus;
    V9X_D3DI_EXECUTEDATA deExData;
    void *lpExeBuf;
    void *lpTLBuf;
    void *lpHBuf;
    V9X_D3DINSTRUCTION diInstruction;
    DWORD ddrval;
} V9X_D3DHAL_EXECUTECLIPPEDDATA;

typedef struct v9x_d3dhal_renderprimitivedata {
    DWORD dwhContext;
    DWORD dwOffset;
    DWORD dwStatus;
    void *lpExeBuf;
    DWORD dwTLOffset;
    void *lpTLBuf;
    V9X_D3DINSTRUCTION diInstruction;
    DWORD ddrval;
} V9X_D3DHAL_RENDERPRIMITIVEDATA;

typedef struct v9x_d3dtriangle {
    WORD v1;
    WORD v2;
    WORD v3;
    WORD wFlags;
} V9X_D3DTRIANGLE;

typedef struct v9x_ddhal_getdriverinfodata {
    DWORD dwSize;
    DWORD dwFlags;
    BYTE guidInfo[16];
    DWORD dwExpectedSize;
    void *lpvData;
    DWORD dwActualSize;
    DWORD ddRVal;
    DWORD dwContext;
} V9X_DDHAL_GETDRIVERINFODATA;

typedef struct v9x_d3dhal_setrendertargetdata {
    DWORD dwhContext;
    void *lpDDS;
    void *lpDDSZ;
    DWORD ddrval;
} V9X_D3DHAL_SETRENDERTARGETDATA;

typedef struct v9x_d3dhal_drawoneprimitivedata {
    DWORD dwhContext;
    DWORD dwFlags;
    DWORD PrimitiveType;
    DWORD VertexType;
    void *lpvVertices;
    DWORD dwNumVertices;
    DWORD dwReserved;
    DWORD ddrval;
} V9X_D3DHAL_DRAWONEPRIMITIVEDATA;

/*
 * D3DHAL_DRAWONEINDEXEDPRIMITIVEDATA, as inc\win98\D3DHAL.H declares it.
 *
 * Transcribed from the DDK. The index array is WORDs and its count is
 * separate from the vertex count, which is the whole point: the vertices are
 * a pool and the indices choose from it.
 */
typedef struct v9x_d3dhal_drawoneindexedprimitivedata {
    DWORD dwhContext;
    DWORD dwFlags;
    DWORD PrimitiveType;
    DWORD VertexType;
    void *lpvVertices;
    DWORD dwNumVertices;
    WORD *lpwIndices;
    DWORD dwNumIndices;
    DWORD ddrval;
} V9X_D3DHAL_DRAWONEINDEXEDPRIMITIVEDATA;

typedef struct v9x_d3dhal_drawprimitivesdata {
    DWORD dwhContext;
    DWORD dwFlags;
    void *lpvData;
    DWORD dwReserved;
    DWORD ddrval;
} V9X_D3DHAL_DRAWPRIMITIVESDATA;

/*
 * D3DHAL_DRAWPRIMITIVES2DATA, d3dhal.h. lpDDCommands and lpDDVertex are
 * surface LOCAL objects, not the interface wrappers the DX5 callbacks
 * receive; lpVertices replaces lpDDVertex when dwFlags carries
 * V9X_D3DHALDP2_USERMEMVERTICES. dwVertexSize in, ddrval out, share a
 * DWORD. dwErrorOffset is taken from the start of the command surface's
 * memory, so it includes dwCommandOffset: the header calls it the "offset
 * in lpDDCommands", which is how the DDK sample drivers compute it as
 * recalled, and nothing here has measured it yet.
 */
typedef struct v9x_d3dhal_drawprimitives2data {
    DWORD dwhContext;
    DWORD dwFlags;
    DWORD dwVertexType;
    void *lpDDCommands;
    DWORD dwCommandOffset;
    DWORD dwCommandLength;
    void *lpVertices;
    DWORD dwVertexOffset;
    DWORD dwVertexLength;
    DWORD dwReqVertexBufSize;
    DWORD dwReqCommandBufSize;
    DWORD *lpdwRStates;
    DWORD ddrval;
    DWORD dwErrorOffset;
} V9X_D3DHAL_DRAWPRIMITIVES2DATA;

/* D3DRECT and D3DHAL_CLEAR2DATA, d3dtypes.h and d3dhal.h: the DX6 clear,
 * which a DDI 6 driver serves through D3DHAL_CALLBACKS3.Clear2 (DX7 moved it
 * into the DrawPrimitives2 stream). The rectangles exclude x2 and y2. */
typedef struct v9x_d3drect {
    LONG x1;
    LONG y1;
    LONG x2;
    LONG y2;
} V9X_D3DRECT;

#define V9X_D3DCLEAR_TARGET      0x00000001ul
#define V9X_D3DCLEAR_ZBUFFER     0x00000002ul
#define V9X_D3DCLEAR_STENCIL     0x00000004ul
#define V9X_D3DHAL3_CB32_CLEAR2  0x00000001ul

typedef struct v9x_d3dhal_clear2data {
    DWORD dwhContext;
    DWORD dwFlags;
    DWORD dwFillColor;
    float dvFillDepth;
    DWORD dwFillStencil;
    V9X_D3DRECT *lpRects;
    DWORD dwNumRects;
    DWORD ddrval;
} V9X_D3DHAL_CLEAR2DATA;

/* D3DHAL_VALIDATETEXTURESTAGESTATEDATA, d3dhal.h. */
#define V9X_D3DHAL3_CB32_VALIDATETEXTURESTAGESTATE 0x00000004ul
typedef struct v9x_d3dhal_validatetexturestagestatedata {
    DWORD dwhContext;
    DWORD dwFlags;
    DWORD dwReserved;
    DWORD dwNumPasses;
    DWORD ddrval;
} V9X_D3DHAL_VALIDATETEXTURESTAGESTATEDATA;

/* D3DParseUnknownCommand, ddrawi.h: the runtime's parser for a
 * DrawPrimitives2 record the driver does not know, handed to the driver
 * through GUID_D3DParseUnknownCommandCallback. It returns D3D_OK and the
 * record after the one it parsed, or D3DERR_COMMAND_UNPARSED. */
typedef DWORD (__stdcall *V9X_D3D_PARSE_UNKNOWN_FN)(void *command,
                                                    void **next);

typedef struct v9x_d3dhal_drawprimcounts {
    WORD wNumStateChanges;
    WORD wPrimitiveType;
    WORD wVertexType;
    WORD wNumVertices;
} V9X_D3DHAL_DRAWPRIMCOUNTS;

typedef struct v9x_d3dtlvertex {
    float sx;
    float sy;
    float sz;
    float rhw;
    DWORD color;
    DWORD specular;
    float tu;
    float tv;
} V9X_D3DTLVERTEX;

#else /* 16-bit */

/* DDHAL_DESTROYDRIVERDATA, consumed by the 16-bit DestroyDriver callback. */
typedef struct v9x_ddhal_destroydriverdata {
    V9X_DD_VOID_PTR lpDD;
    DWORD ddRVal;
    V9X_DD_CODE_PTR DestroyDriver;
} V9X_DDHAL_DESTROYDRIVERDATA;

#endif /* __386__ */

/*
 * Cross-bitness shared block. The 16-bit driver allocates it with DPMI in
 * globally visible memory; its linear address is the dwContext handed to
 * V9XHAL.DLL's DriverInit. The 32-bit side owns all content except the
 * framebuffer descriptor, which the 16-bit side refreshes on every enable.
 */
/* Bumped for the generalized engine descriptor, again when the mode table
 * became variable-length, again for the depth-surface diagnostics below, and
 * again on 2026-09-04 for the command-word census at the end of the block.
 * A mixed old/new DRV+DLL pair fails safe: DriverInit rejects on the
 * dwSize/abi mismatch and leaves a driverinit-pending trace rather than
 * running against the wrong layout. */
/*
 * 2026092004: V9X_D3D_DIAGNOSTICS gains the D3D client identity. An append.
 *
 * 2026092003: V9X_D3D_DIAGNOSTICS gains wm_declined and the accelerated
 * blit's own pending-flip sample. An append.
 *
 * 2026092002: V9X_D3D_DIAGNOSTICS gains the sampler-filter and
 * GetDriverInfo counters. intel95 had 3DMark99 report bilinear filtering
 * unsupported against a driver that publishes it. An append.
 *
 * 2026092001: V9X_D3D_DIAGNOSTICS gains the five counters that say why a
 * draw sampled nothing. intel94 measured 3DMark99 drawing 96.5 per cent of
 * its primitives untextured with every refusal counter at zero, which means
 * the engine was never offered a texture - and nothing said whether the
 * handle was absent, unresolvable, or lost with a dropped state block. An
 * append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091918: V9X_D3D_DIAGNOSTICS gains the watermark write counters. The
 * driver now programs FW_BLC. An append; the stamp moves for the reason
 * 2026091603 gives.
 *
 * 2026091917: the watermark log gains DSPARB, the pixel rate and the
 * COMPUTED watermark, and is triggered by the pipe source changing rather
 * than by a session boundary. An append; the stamp moves for the reason
 * 2026091603 gives.
 *
 * 2026091916: the watermark reading becomes a log, one entry per mode, so
 * one ordinary run answers whether the BIOS programs them per mode. An
 * append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091915: V9X_D3D_DIAGNOSTICS gains the display watermark registers,
 * which is what an underrun is usually about. An append; the stamp moves
 * for the reason 2026091603 gives.
 *
 * 2026091914: V9X_D3D_DIAGNOSTICS gains lock_flip_pending, so Lock and Blt
 * are counted apart. An append; the stamp moves for the reason 2026091603
 * gives.
 *
 * 2026091913: the PIPESTAT reading gains a baseline and a clearing
 * boundary, without which a sticky bit set at boot or by a mode change
 * would be reported in every capture. An append; the stamp moves for the
 * reason 2026091603 gives.
 *
 * 2026091912: V9X_D3D_DIAGNOSTICS gains the PIPESTAT accumulators, whose
 * bit 31 is the display FIFO underrun. An append; the stamp moves for the
 * reason 2026091603 gives.
 *
 * 2026091911: V9X_D3D_DIAGNOSTICS gains the flip-issue delta, the
 * scanlines the write path costs between the window test and the flip
 * actually being issued. An append; the stamp moves for the reason
 * 2026091603 gives.
 *
 * 2026091910: V9X_D3D_DIAGNOSTICS gains virge_flip_idle_false, the strict
 * settle's count at the flip. An append; the stamp moves for the reason
 * 2026091603 gives.
 *
 * 2026091909: V9X_D3D_DIAGNOSTICS gains virge_idle_false_settle, the times
 * the ViRGE idle bit read set and then went clear inside a confirmation
 * window. An append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091908: V9X_D3D_DIAGNOSTICS gains blt_flip_pending, the Blt and Lock
 * exposure the D3D guard cannot see. An append; the stamp moves for the
 * reason 2026091603 gives.
 *
 * 2026091907: V9X_D3D_DIAGNOSTICS gains the flip-issue scanline, which
 * settles whether the plane base readback is the active or the pending
 * value. An append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091906: V9X_D3D_DIAGNOSTICS gains ecoskpd, the Gen3 register that
 * declares what the flip-pending bit means. An append; the stamp moves for
 * the reason 2026091603 gives.
 *
 * 2026091905: V9X_D3D_DIAGNOSTICS gains the flip-release and vblank-duty
 * counters, which test whether a flip ever waits and whether the retrace
 * source is honest. An append; the stamp moves for the reason 2026091603
 * gives.
 *
 * 2026091904: V9X_D3D_DIAGNOSTICS gains draws_into_presented, and the
 * present trace records only the first draw after each flip. A 32-record
 * ring filled 355,422 times in one Robots run and could never span a flip.
 * An append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091903: the 2026091902 target-offset counters are replaced (never
 * deployed) by the present trace and the ViRGE pending-draw counter. The
 * counters compared against one global value on every context lookup, so a
 * context switch or a lookup that never drew moved them; they could not say
 * which buffer a frame used. The stamp moves for the reason 2026091603
 * gives.
 *
 * 2026091902: V9X_D3D_DIAGNOSTICS gains target_offset_changes and
 * target_offset_prev, which say whether the flip chain ever rebinds the
 * engine to a different buffer. An append; the stamp moves for the reason
 * 2026091603 gives. Never deployed.
 *
 * 2026091901: V9X_D3D_DIAGNOSTICS gains flip_window_closed, which splits the
 * two conditions flip_still_drawing counted together. An append; the stamp
 * moves for the reason 2026091603 gives.
 *
 * 2026091717: the 2026091716 ACTHD fields are replaced by raw-transition
 * fields (never deployed), and the layout capture gains its sample's offset,
 * frame and count. The stamp moves for the reason 2026091603 gives.
 *
 * 2026091716: V9X_D3D_DIAGNOSTICS gains the ACTHD/INSTDONE readings and the
 * 24-register display layout capture. Never deployed.
 *
 * 2026091715: V9X_D3D_DIAGNOSTICS gains the completion-channel state (self
 * test, outstanding, abandoned, drain waits and stalls). An append; the
 * stamp moves for the reason 2026091603 gives.
 *
 * 2026091714: V9X_D3D_DIAGNOSTICS gains the CPU probe, the last breadcrumb
 * value and the late-arrival count. An append; the stamp moves for the
 * reason 2026091603 gives.
 *
 * 2026091713: V9X_D3D_DIAGNOSTICS gains the three HWS_PGA readings. An
 * append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091712: V9X_D3D_DIAGNOSTICS gains the breadcrumb counters. An append;
 * the stamp moves for the reason 2026091603 gives.
 *
 * 2026091711: V9X_D3D_DIAGNOSTICS gains the in-game layout fields (plane
 * stride, plane control, pipe source, target pitch and extent). An append;
 * the stamp moves for the reason 2026091603 gives.
 *
 * 2026091710: V9X_D3D_DIAGNOSTICS gains the draws-waited-for-flip counters.
 * An append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091709: V9X_D3D_DIAGNOSTICS gains the draws-to-front/back counters and
 * the last target and displayed offsets. An append; the stamp moves for the
 * reason 2026091603 gives.
 *
 * 2026091708: V9X_D3D_DIAGNOSTICS gains two ISR accumulators and the
 * frames-in-submit count. An append; the stamp moves for the reason
 * 2026091603 gives.
 *
 * 2026091707: V9X_D3D_DIAGNOSTICS gains five plane-base readback counters.
 * An append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091706: V9X_D3D_DIAGNOSTICS gains the two ring-flip counters. An
 * append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091705: V9X_D3D_DIAGNOSTICS gains the frame-tick line per pipe (four
 * DWORDs). An append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091704: V9X_D3D_DIAGNOSTICS gains five flip counters (handled, still
 * drawing, declined, forced idle, scanout unresolved). An append; the stamp
 * moves for the reason 2026091603 gives.
 *
 * 2026091703: V9X_D3D_DIAGNOSTICS gains the texture placement seen at
 * TextureCreate (two DWORDs) and the last unexpressible Z comparison. An
 * append; the stamp moves for the reason 2026091603 gives.
 *
 * 2026091702: V9X_D3D_DIAGNOSTICS gains nine scanout-watch counters (line
 * range, changes and frames elapsed per pipe, and the sample count). An
 * append at the end of that struct; the stamp moves for the reason
 * 2026091603 gives.
 *
 * 2026091701: V9X_DD_TRACE.counters[] grows by one WORD for
 * V9X_TRACE_D3D_RENDERLOOP. The marker is pushed, not counted, so the slot
 * is spare today; it is there so counters[] keeps covering every id, and
 * because the trace is the last field nothing else moves. A 32-bit side
 * with the longer array against a 16-bit side sized for the shorter one
 * would still write two bytes past the block.
 *
 * 2026091605: V9X_D3D_DIAGNOSTICS gains the surface-pointer CALL SITE and the
 * mask of sites that have rejected. Added because the fault address alone
 * cannot name the caller and a conclusion was drawn from it that it did not
 * support.
 *
 * 2026091604: V9X_D3D_DIAGNOSTICS gains the two surface-pointer counters.
 *
 * 2026091603: V9X_D3D_DIAGNOSTICS gains six Gen3 draw counters. An append
 * at the end of that struct, but the stamp moves anyway: a 32-bit HAL
 * writing fields a 16-bit side sized without them writes past the
 * allocation, and the stamp is what stops the two meeting.
 *
 * 2026091602: V9X_DD_ENGINE gains ring_linear_base and ring_bytes, and the
 * shared block grows to two DPMI pages to hold them.
 *
 * A layout change this time, not just a meaning change, and the block's own
 * allocated size moves with it - V9X_DD_SHARED_BYTES in runtime.asm. A
 * 16-bit side allocating one page and a 32-bit side reading two would read
 * whatever follows the allocation.
 *
 * 2026091601: V9X_DD_ENGINE's reserved1 becomes gtt_linear_base.
 *
 * No field moved and the struct did not grow, so this is a change of MEANING
 * rather than of layout - which is exactly why the stamp has to move. A
 * 16-bit side that still thinks the field is reserved writes zero to it, and a
 * 32-bit side that reads it as a second aperture would map address zero. An
 * address nobody set is a mapping to somewhere.
 */
/* 2026112001: V9X_DD_ENGINE gains pci_device, for Ivy Bridge GT1's
 * thread limits (docs\decisions\2026-11-20-ivybridge-gt1-hd2500.md). A
 * layout change: everything after the engine block moves, in
 * V9X_DD_SHARED and in the trace snapshot. */
/* 2026111201: the Gen3 texture pool. V9X_DD_ENGINE gains pool_offset and
 * pool_bytes, and V9X_DD_SHARED's heaps grows from one to two, for the
 * texture-only heap over the pool
 * (docs\plans\intel-gen3-system-memory-textures.md). A layout change:
 * everything after the engine block moves, in V9X_DD_SHARED and in the
 * trace snapshot. */
/* 2026102002: V9X_DD_SHARED's texture_formats grows from three to five,
 * for the HD 4600's ARGB8888 and XRGB8888 textures. A layout change:
 * everything after it moves. V9X_D3D_DIAGNOSTICS also gains
 * blt_flip_waited and blt_flip_wait_timeouts at its end, under the same
 * stamp: neither change has shipped. */
/* 2026102001: V9X_DD_ENGINE gains reserve_offset, the graphics address of
 * the Haswell engine reserve, which no longer sits at a fixed offset
 * (docs\plans\intel-haswell-heap-beyond-16-mib.md). A layout change: every
 * field after the engine block in V9X_DD_SHARED and in the trace snapshot
 * moves by one DWORD. */
/* 2026101101: V9X_D3D_DIAGNOSTICS gains the process watch (how each
 * program using the HAL ended, ddhal_watch.c). An append. */
/* 2026101001: V9X_D3D_DIAGNOSTICS gains the refused-blend table and the
 * MGA setup stages. An append. */
/* 2026100701: V9X_D3D_DIAGNOSTICS gains dp2_clear2_engine_color. An
 * append. */
/* 2026100606: V9X_D3D_DIAGNOSTICS gains dp2_clear2_engine_depth. An
 * append. */
/* 2026100605: V9X_D3D_DIAGNOSTICS gains dp2_converted_calls. An append. */
/* 2026100604: V9X_D3D_DIAGNOSTICS gains the DrawPrimitives2 settle
 * counters. An append. */
/* 2026100603: V9X_D3D_DIAGNOSTICS gains dp2_flushes_external. An append. */
/* 2026100602: V9X_D3D_DIAGNOSTICS gains the DrawPrimitives2 counters. An
 * append. */
/* 2026100601: V9X_DD_SHARED and V9X_DD_TRACE_SNAPSHOT gain the identity
 * (diag_identity.h): both builds, the block's creation clock and the process
 * table. An append, and the block grows past two pages - V9X_DD_SHARED_BYTES
 * in runtime.asm moves to three with it. */
/* 2026100409: the untextured-batch census. An append. */
/* 2026100308: flips the VSync setting overrode. An append. */
/* 2026100307: TextureCreate refusals for a full handle table. An append. */
/* 2026100306: the passive check's refusals by reason. An append. */
/* 2026100305: the Rage IIC's last refused alpha test. An append. */
/* 2026100304: the Rage IIC's texture placement outcomes. An append. */
/* 2026100303: the Rage IIC's draw work gains pixels and trapezoids. An
 * append. */
/* 2026100302: V9X_D3D_DIAGNOSTICS gains the Rage IIC's draw cost by part.
 * An append. */
/* 2026100301: V9X_D3D_DIAGNOSTICS gains the Rage IIC's skipped pieces by
 * stage and the last one's inputs. An append. */
/* 2026100106: V9X_D3D_DIAGNOSTICS gains the Gen3 ring plans refused as
 * invalid and the ring's occupancy high-water. An append. */
/* 2026100105: V9X_D3D_DIAGNOSTICS gains the texture-address values
 * applications set. An append. */
/* 2026100104: V9X_D3D_DIAGNOSTICS gains what the Mach64's address and
 * shape refusals were asked for. An append. */
/* 2026100103: V9X_D3D_DIAGNOSTICS gains the Gen3 submission make-up and
 * the render interface's draw entry timer. An append. */
/* 2026100102: V9X_D3D_DIAGNOSTICS gains the Mach64 policy refusal counts
 * by reason and the refused texture ops. An append. */
/* 2026100101: V9X_D3D_DIAGNOSTICS gains the flip-wait and flip-interval
 * timers. An append. */
/* 2026093003: V9X_D3D_DIAGNOSTICS gains the DrawPrimitives redundant-state
 * accounting. An append. */
/* 2026093002: V9X_D3D_DIAGNOSTICS gains the DrawPrimitives record-run
 * accounting. An append. */
/* 2026093001: V9X_D3D_DIAGNOSTICS gains the in-call R3D list accounting.
 * An append. */
/* 2026092902: V9X_D3D_DIAGNOSTICS gains m64_unrenderable. An append. */
/* 2026092901: V9X_D3D_DIAGNOSTICS gains the Mach64 draw and refusal
 * counters. An append.
 */
/* 2026092603: V9X_D3D_DIAGNOSTICS gains the clipped-blit counters, and
 * V9X_DDHAL_BLTDATA gains the DDK's clipped-blit tail, which the runtime
 * owns and the HAL only reads. An append.
 */
/* 2026092602: the Win16 measurement grows to nine sites and five arrays
 * (unheld and depth_max appended), after run1 showed the answer is a
 * recursion depth. The arrays are the struct's tail, so growing them is
 * still an append.
 */
/* 2026092601: V9X_D3D_DIAGNOSTICS gains the Win16 mutex measurement
 * (win16_resolved and three six-slot arrays). An append.
 */
/* 2026092505: V9X_D3D_DIAGNOSTICS gains the plain-texture placement
 * counters. An append.
 */
/* 2026092504: V9X_D3D_DIAGNOSTICS gains the padded-Z placement counters.
 * An append.
 */
/* 2026092503: V9X_D3D_DIAGNOSTICS gains the head wait by batch shape. An
 * append.
 */
/* 2026092502: V9X_D3D_DIAGNOSTICS gains the HAL timing buckets. An append.
 */
/* 2026092501: V9X_D3D_DIAGNOSTICS gains the Gen3 mip-tree counters. An
 * append.
 */
/* 2026092301: V9X_D3D_DIAGNOSTICS gains the alpha-test counters. An append.
 */
/* 2026092020: V9X_D3D_DIAGNOSTICS gains the render-target census. An append.
 */
/* 2026092019: the coverage record re-reads ITS OWN buffer at the next flip
 * instead of sampling a different one, which is the only comparison that
 * speaks to timing. The 2026092018 fields never populated - the branch
 * tested a value the caller had already overwritten.
 */
/* 2026092018: each coverage record also samples the buffer the flip retires,
 * which has been scanned out and is therefore finished. An append.
 */
/* 2026092017: the coverage capture separates scheduling from results - a
 * session number, a retained image identity, and an explicit request from
 * the diagnostics tool. A layout change.
 */
/* 2026092016: the coverage readback becomes a bounded set of identified
 * records with an image status, replacing the eight loose fields of
 * 2026092015. A LAYOUT CHANGE, not an append - and 2026092015 was reused for
 * it once already, which is the mistake this entry exists to not repeat.
 */
/* 2026092015: V9X_D3D_DIAGNOSTICS gains the back-buffer coverage readback.
 * An append.
 */
/* 2026092014: V9X_D3D_DIAGNOSTICS gains batches_engine_refused. An append.
 */
/* 2026092013: V9X_D3D_DIAGNOSTICS gains triangles_declined. An append.
 */
/* 2026092012: V9X_D3D_DIAGNOSTICS gains the DrawPrimitives record refusal
 * breakdown. An append.
 */
/* 2026092011: V9X_D3D_DIAGNOSTICS gains oneprim_triangles. An append.
 */
/* 2026092010: V9X_D3D_DIAGNOSTICS gains the per-reason refusal split and the
 * primitive-type masks for both single-primitive paths. An append.
 */
/* 2026092009: V9X_D3D_DIAGNOSTICS gains the indexed-primitive counters, and
 * the header the DDK's DRAWONEINDEXEDPRIMITIVEDATA. An append.
 */
/* 2026092008: V9X_D3D_DIAGNOSTICS gains the mip-chain refusal breakdown. An
 * append.
 */
/* 2026092007: V9X_DD_SHARED gains d3d_extended_caps, and the diagnostics the
 * distinct GUID table. The shared block GROWS, so the 16-bit driver and the
 * 32-bit HAL must be deployed together - which the 2026-09-20 ViRGE run
 * showed is already true of any stamp change, since the guard rejected a
 * half-updated guest outright.
 */
/* 2026092006: append the long-state-block and uptime counters, and set
 * DDHALINFO_GETDRIVERINFOSET so DirectDraw calls the GetDriverInfo entry
 * point this driver has published unannounced since it existed. An append.
 */
/* 2026092005: append correlated blit/state rejection records and MIN
 * submission count; MAG now counts successful submissions. */
#define V9X_DD_SHARED_ABI   2026112001ul
/*
 * Capacity of modes[], not the number of modes in use - that is mode_count,
 * which the 16-bit side sets from the family table. The two were the same
 * number while the table was a fixed seven rows duplicated on both sides.
 *
 * 32 is a cap on what DirectDraw is told about rather than on what the display
 * driver offers: once modes are discovered from the video BIOS a card can list
 * more than this, and dd16.c takes a subset. At 36 bytes per entry this costs
 * 1152 bytes of the 4096-byte DPMI block the whole structure has to fit in
 * (V9X_DD_SHARED_BYTES in src\display16\runtime.asm), which measured at 3096
 * bytes total - so raising it further is possible but not free.
 */
#define V9X_DD_MODE_COUNT           32u

/* fb.flags */
#define V9X_DD_FB_VALID          0x00000001ul
/* Windows runs with SSE on (V9X_MTRR_CPU_OSFXSR, mtrr.h). Which SSE the CPU
 * has is the HAL's own CPUID. */
#define V9X_DD_FB_OS_SSE         0x00000002ul

typedef struct v9x_dd_framebuffer {
    DWORD linear_base;      /* flat address of the mapped LFB           */
    DWORD physical_base;    /* PCI aperture physical address            */
    DWORD vram_bytes;       /* mapped aperture size (4 MiB)             */
    DWORD visible_bytes;    /* pitch * height of the active mode        */
    DWORD pitch;
    DWORD width;
    DWORD height;
    DWORD bits_per_pixel;
    DWORD flags;            /* V9X_DD_FB_*                              */
    /* Diagnostics for the DIBENG fault investigation. The 16-bit selector
     * that addresses the framebuffer is freed by Disable and reallocated by
     * the next Enable, so a cached copy held elsewhere would dangle; the
     * counts say whether a real Disable happened at all. See
     * docs/issues/2026-08-14-hellbender-dibeng-gpf.md. */
    DWORD screen_selector;
    DWORD enable_count;
    DWORD disable_count;
} V9X_DD_FRAMEBUFFER;

/* The active S3 mapping spans the full 64-MiB linear aperture. Only the
 * first vram_bytes are allocatable VRAM; the register window is addressed
 * through control_linear_base and must never be exposed as a heap. */
#define V9X_DD_ENGINE_VALID          0x00000001ul
/*
 * 0x00000002 and 0x00000004 were V9X_DD_ENGINE_S3_VIRGE_DX and
 * V9X_DD_ENGINE_S3_TRIO64, one identity bit per chip. Retired 2026-08-16:
 * chip identity is engine_type below, so adding a chip is a new enum value
 * rather than a new bit and a new branch at every reader. Left unassigned
 * rather than immediately reused, so a stale diagnostic reading this field
 * reports nothing rather than reporting a wrong chip.
 *
 * This field is now runtime state only.
 */
/* Distinct from the identity bits that used to live here. It once aliased
 * the Trio64 bit, so validating the ViRGE engine status made
 * v9x_trio_engine_ready() true on a ViRGE and would have routed its blits
 * through the Trio64 port-I/O command sequence. */
#define V9X_DD_ENGINE_STATUS_VALIDATED 0x00000008ul
/*
 * Engine identity and capability, as data rather than as flag bits.
 *
 * engine_type is the sole statement of which chip this is; a new chip is a new
 * value here and a caps mask, not another flag bit. engine_caps says what that
 * engine will do, so a chip can carry an engine with only part of its family's
 * capability set.
 */

typedef struct v9x_dd_engine {
    /* Field offsets are unchanged since ABI 2026081601. Phase 7 changed only
     * which of them the 32-bit HAL reads, not where any of them sit. */
    DWORD control_linear_base;
    DWORD mapped_aperture_bytes;
    DWORD flags;
    DWORD fifo_timeouts;
    DWORD idle_timeouts;
    DWORD reset_count;
    /* Appended in ABI 2026081601. */
    DWORD engine_type;
    DWORD engine_caps;
    /* Port-I/O base and CRTC index port for engines addressed that way; the
     * Trio64's 8514/A command set needs both, the ViRGE's MMIO does not. */
    DWORD io_base;
    DWORD crtc_index_port;
    /* Engine fault injector, armed by V9X_DDFAULTINJECT. Non-zero means the
     * next N bounded waits report a timeout instead of completing: each one
     * decrements this, counts itself in fifo_timeouts/idle_timeouts, flushes
     * the fault trace and runs the engine's recovery, exactly as a real
     * timeout would. It exists because the timeout and reset paths are
     * otherwise unreachable on healthy hardware, so any gate that asserts
     * "recovery still works" would pass vacuously. Zero (the default, and
     * what every normal boot leaves it at) disables it entirely; it occupies
     * what was reserved0 through ABI 2026081601, so the layout is unchanged.
     */
    DWORD fault_inject;
    /*
     * A SECOND aperture, from ABI 2026091601.
     *
     * Every engine before this one derives what it needs from
     * control_linear_base: the ViRGE's control aperture is
     * framebuffer_linear_base + 0x01000000, a fixed offset from one base. Gen3
     * cannot be expressed that way. Its registers are in BAR0 and its page
     * table is in BAR3, two independent PCI regions whose addresses this
     * project has measured to differ between DOS and Windows on the same
     * machine - so neither can be derived from the other or cached across a
     * boot.
     *
     * It occupies what was reserved1, so NO FIELD MOVED and the struct did not
     * grow. That matters here rather than being a nicety: V9X_DD_SHARED is
     * DPMI-allocated at 4096 bytes and the assertion at the end of this header
     * bounds it. Appending a second DWORD for the mapped SIZE overflowed that
     * bound, which is why the size is not a field - see
     * V9X_DD_ENGINE_GTT_BYTES below.
     *
     * Zero means "this engine has no second aperture", which is every engine
     * but Gen3.
     */
    DWORD gtt_linear_base;
    /*
     * The command ring, for an engine whose HAL submits its own work.
     *
     * Published by the 16-bit side, which asks the mini-VDD for it, because
     * the 32-bit side cannot work it out and must not try. It derived this
     * address once from fb.vram_bytes - which has already had the reserve
     * taken off it - and landed a megabyte low, inside the DirectDraw heap,
     * where command dwords would have overwritten application surfaces.
     *
     * Zero means this engine has no ring the HAL may write, which is every
     * engine but Gen3.
     */
    DWORD ring_linear_base;
    DWORD ring_bytes;
    /*
     * The graphics (aperture) address of the engine reserve that
     * ring_linear_base maps, for an engine whose HAL builds GPU addresses
     * into it. Haswell's moved from a fixed 1800000h to the top of usable
     * stolen memory in ABI 2026102001, decided once a boot by the 16-bit
     * side. Zero for every other engine.
     */
    DWORD reserve_offset;
    /*
     * The Gen3 texture pool: system RAM the mini-VDD mapped through the GTT
     * above the stolen run, as a graphics (aperture) offset and a size. The
     * CPU reaches it at fb.linear_base + pool_offset, inside the aperture
     * mapping; DirectDraw sees it as heap 1, textures only. Both zero when
     * there is no pool, which is every engine but Gen3 on the gated device
     * (docs\decisions\2026-11-12-intel-gen3-texture-pool-decisions.md).
     */
    DWORD pool_offset;
    DWORD pool_bytes;
    /*
     * The display device's PCI device id, as the 16-bit side matched it
     * (V9X_HW16_DEVICE.device_id); zero with no matched device. For a HAL
     * whose limits follow the part within one engine identity: Ivy Bridge
     * GT1 (HD 2500, 0x0152) has 36 VS and 48 PS threads where the HD
     * 4000's GT2 has 128 and 172 (Mesa intel_device_info.c), and every
     * engine cap bit is taken.
     */
    DWORD pci_device;
} V9X_DD_ENGINE;

typedef struct v9x_dd_cb32 {
    DWORD Flip;             /* flat function pointers filled by the DLL */
    DWORD GetFlipStatus;
    DWORD Lock;
    DWORD Unlock;
    DWORD WaitForVerticalBlank;
    DWORD flags;            /* extra DDHALINFO.dwFlags bits             */
} V9X_DD_CB32;

/*
 * Why the last depth surface offered to v9x_d3d_set_target was refused.
 *
 * These exist because "the runtime never passed a depth surface" and "the
 * driver rejected the one it passed" are the same observation from outside:
 * both leave the context depth-less and both let ContextCreate return
 * DD_OK. Each guest round trip is expensive enough that the discriminating
 * detail has to be recorded the first time rather than narrowed by
 * re-running.
 *
 * NONE is the initial value and means no depth surface has been offered
 * since the driver loaded, which is itself the finding when the count of
 * offers is zero.
 */
#define V9X_D3D_ZREJECT_NONE          0ul
#define V9X_D3D_ZREJECT_ACCEPTED      1ul
/*
 * A non-null lpDDSZ whose wrapper carries no lpLcl. This one is not a
 * rejection: the driver treats it as no depth surface at all and creates the
 * context anyway, so it is the one arm where a title gets depth-less
 * rendering with every HRESULT still reporting success. It is recorded
 * rather than refused because refusing is a behaviour change, not
 * instrumentation.
 */
#define V9X_D3D_ZREJECT_NO_LCL        2ul
#define V9X_D3D_ZREJECT_NO_GBL        3ul  /* no global surface record     */
#define V9X_D3D_ZREJECT_NOT_ZBUFFER   4ul  /* DDSCAPS_ZBUFFER absent       */
#define V9X_D3D_ZREJECT_SYSTEM_MEMORY 5ul  /* allocated in system memory   */
#define V9X_D3D_ZREJECT_DIMENSIONS    6ul  /* smaller than the target      */
#define V9X_D3D_ZREJECT_UNALIGNED     7ul  /* offset not 8-byte aligned    */
#define V9X_D3D_ZREJECT_OVERLAPS_FB   8ul  /* would write the visible page */
#define V9X_D3D_ZREJECT_PITCH         9ul  /* disagrees with DDK stride    */
#define V9X_D3D_ZREJECT_BOUNDS       10ul  /* falls outside VRAM           */
#define V9X_D3D_ZREJECT_FORMAT       11ul  /* a depth size the engine lacks */

/* Records in the present trace at the end of V9X_D3D_DIAGNOSTICS. Short
 * because the pattern repeats every frame: the last few frames answer the
 * question, and a longer ring costs shared-block bytes for nothing. */
#define V9X_D3D_PRESENT_TRACE 32u
/* Slots for V9X_D3D_INDEXED_DECLINE_* (defined after the diagnostics). */
#define V9X_D3D_INDEXED_DECLINE_REASONS 8u
/* Slots for V9X_D3D_LOCK_KIND_* (defined after the diagnostics). */
#define V9X_D3D_LOCK_KINDS 6u

/* Watermark log entries: one per mode within a boot. A run passes through
 * the desktop mode, the game's, and back, so four is room to spare. */
#define V9X_D3D_WM_LOG 4u
#define V9X_D3D_BLT_FLIP_LOG 16u
/* RenderState rejection reasons (first failed precondition). */
#define V9X_D3D_STATE_DROP_CONTEXT 1ul
#define V9X_D3D_STATE_DROP_SURFACE 2ul
#define V9X_D3D_STATE_DROP_GLOBAL  3ul
#define V9X_D3D_STATE_DROP_MEMORY  4ul
/* Retired 2026-09-20: a long block is clamped now, never discarded. The
 * number is not reused so an intel96-era capture still reads. */
#define V9X_D3D_STATE_DROP_COUNT   5ul
/* Engine-blit operation; outcome uses V9X_BLT_DONE/BUSY/DECLINED (0/1/2). */
#define V9X_D3D_BLT_COPY  1ul
#define V9X_D3D_BLT_COLOR 2ul
#define V9X_D3D_BLT_DEPTH 3ul
typedef struct v9x_d3d_blt_flip_record {
    DWORD sequence;
    DWORD operation;
    DWORD outcome;
    DWORD destination;
    DWORD source;
    DWORD retiring;
    DWORD pending;
} V9X_D3D_BLT_FLIP_RECORD;

/* Where d3d_diagnostics.win16_* was sampled: one slot per HAL entry point
 * that the OpenGL plan's render interface will share a lock with. */
#define V9X_WIN16_SITE_BLT            0u
#define V9X_WIN16_SITE_LOCK           1u
#define V9X_WIN16_SITE_CREATESURFACE  2u
#define V9X_WIN16_SITE_D3D_DRAWPRIMS  3u  /* DrawPrimitives                 */
#define V9X_WIN16_SITE_FLIP           4u
#define V9X_WIN16_SITE_DESTROYSURFACE 5u
/* The other three Direct3D draw entries, split out after the first run
 * counted 5 of 591 draws as something other than depth 1 and could not say
 * which entry or what depth. */
#define V9X_WIN16_SITE_D3D_DRAWONE    6u  /* DrawOnePrimitive               */
#define V9X_WIN16_SITE_D3D_DRAWINDEX  7u  /* DrawOneIndexedPrimitive        */
#define V9X_WIN16_SITE_D3D_RENDERPRIM 8u  /* RenderPrimitive                */
#define V9X_WIN16_SITE_COUNT          9u

/* V9X_D3D_DIAGNOSTICS's refused-blend table and MGA setup stages. */
#define V9X_D3D_BLEND_REFUSED_SLOTS 8
#define V9X_D3D_BLEND_KEY_TEXTURED  0x00000001ul
#define V9X_D3D_MGA_SETUP_STAGES    4
#define V9X_D3D_MGA_SETUP_VERTEX    0
#define V9X_D3D_MGA_SETUP_RHW       1
#define V9X_D3D_MGA_SETUP_SPLIT     2
#define V9X_D3D_MGA_SETUP_BUILD     3
/* Why the MGA-2164W engine would not sample a bound texture surface
 * (v9x_d3d_mga_resolve_texture). */
#define V9X_D3D_MGA_TEXREF_REASONS  5
#define V9X_D3D_MGA_TEXREF_SURFACE  0  /* not a video-memory texture  */
#define V9X_D3D_MGA_TEXREF_FORMAT   1  /* not 565 or 1555             */
#define V9X_D3D_MGA_TEXREF_PLACE    2  /* no offset, or off 32 bytes  */
#define V9X_D3D_MGA_TEXREF_SIZE     3  /* not a power of two, 1-256   */
#define V9X_D3D_MGA_TEXREF_PITCH    4  /* a row tpitch cannot state   */

/*
 * How each program that loads the HAL ended (src\display32\ddhal_watch.c).
 *
 * The Carmageddon II reports of 2026-10-11 ended with the driver's counters
 * clean and nothing to say whether the game quit, crashed, or showed a
 * message first, nor what memory it was told it had. The HAL replaces the
 * program's import slots for ExitProcess, TerminateProcess, MessageBoxA and
 * SetUnhandledExceptionFilter when it attaches, and records here.
 *
 * Processes take the next of V9X_WATCH_PROCESS_SLOTS in turn, so the game
 * survives a launcher before it and DDHELP after it. Each record's pid ties
 * it to a slot.
 */
#define V9X_WATCH_PROCESS_SLOTS 4
#define V9X_WATCH_NAME_BYTES    16
#define V9X_WATCH_CAPTION_BYTES 32
#define V9X_WATCH_TEXT_BYTES    96

/* hooks: which imports had a slot replaced in the program's image. The
 * high bits say why a watch did not start. */
#define V9X_WATCH_HOOK_EXIT_PROCESS   0x0001ul
#define V9X_WATCH_HOOK_TERMINATE      0x0002ul
#define V9X_WATCH_HOOK_MESSAGE_BOX    0x0004ul
#define V9X_WATCH_HOOK_FILTER         0x0008ul
#define V9X_WATCH_FILTER_INSTALLED    0x0100ul /* the HAL's fault filter is set */
#define V9X_WATCH_FAILED_HEADERS      0x1000ul /* image unreadable or not PE32  */
#define V9X_WATCH_FAILED_WALK         0x2000ul /* the import walk stopped early */
#define V9X_WATCH_FAILED_PROTECT      0x4000ul /* VirtualProtect refused a slot */

/* ended */
#define V9X_WATCH_ENDED_RUNNING       0ul
#define V9X_WATCH_ENDED_UNLOADED      1ul /* FreeLibrary; the program went on */
#define V9X_WATCH_ENDED_TERMINATED    2ul /* detach during process exit       */

/* exit_via */
#define V9X_WATCH_EXIT_PROCESS        1ul
#define V9X_WATCH_EXIT_TERMINATE      2ul

typedef struct v9x_watch_process {
    DWORD pid;
    DWORD image;            /* the program's module base                 */
    DWORD hooks;            /* V9X_WATCH_HOOK_* and V9X_WATCH_FAILED_*   */
    DWORD attach_tick;
    DWORD ended;            /* V9X_WATCH_ENDED_*                         */
    DWORD ended_tick;
    /* GlobalMemoryStatus at attach: what the program will be told. */
    DWORD memory_load;
    DWORD total_phys;
    DWORD avail_phys;
    DWORD total_page_file;
    DWORD avail_page_file;
    DWORD total_virtual;
    DWORD avail_virtual;
    char name[V9X_WATCH_NAME_BYTES]; /* the program's file name          */
} V9X_WATCH_PROCESS;

typedef struct v9x_watch {
    DWORD next_slot;
    V9X_WATCH_PROCESS processes[V9X_WATCH_PROCESS_SLOTS];
    /* The latest ExitProcess, or TerminateProcess of the caller itself. The
     * caller is the return address; caller_module is the base of the module
     * it lies in, so caller - caller_module is an offset to disassemble. */
    DWORD exit_via;         /* V9X_WATCH_EXIT_*                          */
    DWORD exit_pid;
    DWORD exit_code;
    DWORD exit_caller;
    DWORD exit_caller_module;
    DWORD exit_tick;
    /* The latest MessageBoxA, recorded before it is shown. */
    DWORD message_count;
    DWORD message_pid;
    DWORD message_type;     /* uType                                     */
    DWORD message_caller;
    DWORD message_caller_module;
    DWORD message_tick;
    char message_caption[V9X_WATCH_CAPTION_BYTES];
    char message_text[V9X_WATCH_TEXT_BYTES];
    /* SetUnhandledExceptionFilter calls the HAL kept its filter through:
     * the program's filter is called after the HAL's records the fault. */
    DWORD filter_count;
    DWORD filter_pid;
    DWORD filter_last;      /* the program's filter                      */
    DWORD filter_caller;
    /* The latest fault the HAL's filter saw, by process. */
    DWORD fault_pid;
    DWORD fault_code;
    DWORD fault_address;
    DWORD fault_module;
    DWORD fault_tick;
} V9X_WATCH;

typedef struct v9x_d3d_diagnostics {
    DWORD context_creates;
    DWORD context_destroys;
    DWORD context_destroy_alls;
    DWORD context_rejects;
    DWORD render_state_calls;
    DWORD render_primitive_calls;
    DWORD execute_calls;
    DWORD texture_creates;
    DWORD texture_destroys;
    DWORD texture_swaps;
    DWORD texture_get_surfs;
    /*
     * Appended 2026-08-30, and append-only from here. This struct is copied
     * wholesale into V9X_DD_TRACE_SNAPSHOT and read back by a separately
     * built tool, so a field inserted above an existing one reassigns every
     * field after it with nothing to say so - the same failure that moved
     * the clipper's guard band to sixteen pixels on this branch.
     */
    DWORD depth_offered;    /* set_target calls carrying a depth surface   */
    DWORD depth_accepted;   /* ... of which the surface passed validation  */
    DWORD depth_reject;     /* V9X_D3D_ZREJECT_* of the most recent offer  */
    DWORD depth_caps;       /* ddsCaps of that surface                     */
    DWORD depth_offset;     /* its VRAM offset, or 0 if it had no lpGbl    */
    DWORD depth_pitch;      /* its lPitch as DirectDraw reported it        */
    /*
     * Appended 2026-09-03. The S3D engine has one TEX_BASE and reads every
     * mip level at a fixed offset from it - largest level first, each level
     * following the last - while DirectDraw allocates each level as its own
     * surface and promises nothing about where. Every mipmapped draw checks
     * the chain; a chain with a gap is drawn from level 0 alone rather than
     * fetched from whatever lies past the top level.
     */
    DWORD mip_chain_checks; /* mipmapped textures examined at draw time    */
    DWORD mip_chain_gaps;   /* ... of which were not laid out contiguously */
    /*
     * Appended the same day, because gaps=0 turned out to say nothing on its
     * own: a walk that finds no attached level returns "contiguous" having
     * verified nothing. These say how far the last walk actually got and what
     * it saw, so a zero in gaps can be told apart from a walk that never
     * started.
     */
    DWORD mip_chain_levels; /* levels below the top verified by the last walk */
    DWORD mip_chain_delta;  /* last walk: level-1 offset minus level-0 offset,
                               or 0xffffffff when no level 1 was found        */
    /*
     * Appended 2026-09-03, after 3DMark 99. Three questions its picture
     * raised that the block could not answer: were textures refused, and
     * why; which blend pairs did the application ask for that the engine
     * cannot express; and did colour keys reach the driver at all.
     */
    DWORD texture_refused_format; /* draws whose texture had a format the
                                     sampler lacks (not 1555/4444, or no
                                     format of its own)                      */
    DWORD texture_refused_shape;  /* ... or a shape it lacks: not square,
                                     not a power of two, out of range, pitch */
    DWORD texture_refused_last;   /* format: (bitcount<<24)|dwRBitMask, or
                                     0xffffffff for no format of its own;
                                     shape: (width<<16)|(pitch&0xffff)       */
    DWORD blend_skipped;          /* triangles not drawn because the blend
                                     pair has no S3D expression              */
    DWORD blend_last_pair;        /* (src<<16)|dest of the last such pair    */
    DWORD color_key_sets;         /* HAL SetColorKey calls                   */
    DWORD color_key_raw[6];       /* the last call's data block, verbatim    */
    DWORD color_key_draws;        /* textured draws with a source key applied*/
    DWORD color_key_rewrites;     /* texel-alpha rewrite passes over textures*/
    /*
     * Appended 2026-09-03, later the same day. DirectDraw did not call the
     * SetColorKey callback for a texture key (measured: color_key_sets stayed
     * 0 across a probe that set one), so the key has to be read from the
     * surface's own record, whose layout past ddsCaps this ABI does not
     * mirror. This is the instrument for finding it: the sixteen DWORDs of
     * the bound texture's LCL from dwFlags onward, copied at the first
     * textured draw with COLORKEYENABLE set, so a key the probe chose can be
     * located by its value.
     */
    DWORD lcl_tail_raw[16];
    DWORD lcl_tail_captures;
    /*
     * Appended 2026-09-03, after 3DMark 99 again. Its walls drew in the
     * probe's own texture-fill green and its ground in what looked like a
     * stretched copy of an old frame - texture memory nobody had written -
     * while texture_refused_* read zero. Two gaps: three of the sampler's
     * refusals were not counted (system memory, no TEXTURE cap, outside
     * VRAM), and nothing said what the sampler was actually reading. So:
     * the refusals, and two texels of every bound texture at draw time.
     */
    DWORD texture_refused_other;  /* sysmem, no TEXTURE cap, or out of VRAM */
    DWORD texture_last_offset;    /* the last sampled texture: VRAM offset  */
    DWORD texture_last_size;      /* ... edge in texels                     */
    DWORD texture_last_caps;      /* ... ddsCaps                            */
    DWORD texture_last_texels;    /* ... texel (0,0) low, (mid,mid) high    */
    DWORD texture_green_draws;    /* draws whose both sampled texels were
                                     0x83e0, the probe's fill               */
    DWORD texture_alpha_draws;    /* draws blended by texel alpha           */
    /*
     * Appended 2026-09-03, once texture_refused_other had read 14,005 for a
     * 3DMark 99 run and could not say which of its three reasons fired. It
     * still counts the sum; these split it, and the last refused surface's
     * caps say what kind of surface it was.
     */
    DWORD texture_refused_sysmem;  /* DDSCAPS_SYSTEMMEMORY set               */
    DWORD texture_refused_nocap;   /* DDSCAPS_TEXTURE absent                 */
    DWORD texture_refused_bounds;  /* offset unresolved or outside VRAM      */
    DWORD texture_refused_caps;    /* ddsCaps of the last surface so refused */
    DWORD texture_refused_vidmem;  /* its fpVidMem                           */
    /*
     * Appended 2026-09-03, for the 3D-done wait. done_seen counts idle waits
     * that found the 3D-done bit set after a launch; done_missing counts
     * idle waits that saw the engine idle for the whole spin and never the
     * done bit, and gave up - without a reset, because an engine that says
     * idle is not one to reset. If done_missing is ever non-zero the bit is
     * not doing what the wait assumes, on that chip or that emulator.
     */
    DWORD done_seen;
    DWORD done_missing;
    /*
     * Appended 2026-09-04, once the S3 Trio3D/2X had written done_missing for
     * every one of 117 probe cells: the wait now gives up asking a part that
     * has answered none of a long run of waits, and done_skipped counts the
     * waits taken after that decision, which spun for the bit not at all. A
     * run with done_skipped rising and done_seen at zero is a part without the
     * bit; done_skipped non-zero on a part whose done_seen is also non-zero
     * would be the rule firing when it should not.
     */
    DWORD done_skipped;
    /*
     * Appended 2026-09-05. The render target as the engine last programmed it:
     * the offset that goes into DEST_BASE and the pitch that goes into the
     * high half of DEST_SRC_STRIDE, refreshed per draw by
     * v9x_d3d_refresh_target so a flipping chain's page change is followed.
     *
     * A blend onto the primary chain's back buffer draws nothing on the
     * emulated ViRGE/DX while an opaque draw onto the same surface lands
     * (docs\decisions\2026-09-05-a-blend-onto-the-primary-chain-draws-nothing.md).
     * The depth surface has been published this way since the depth work and
     * the render target never was, so there was no way to ask whether the
     * engine was pointed where the application thought. Now there is: compare
     * these against the surface's own address and pitch.
     */
    DWORD target_offset;
    DWORD target_pitch;
    DWORD target_width;
    DWORD target_height;
    /*
     * Nothing is appended here for the render-target switch, and that is a
     * measured constraint rather than a choice: two more DWORDs took
     * V9X_DD_SHARED past the 4096 bytes the 16-bit side DPMI-allocates, and
     * the assert at the bottom of this header caught it. The question - was
     * V9xD3dSetRenderTarget entered at all - is answered by
     * trace.counters[V9X_TRACE_D3D_SETRENDERTARGET], which this block
     * already carries, so the probe's compact view reads it from there
     * (docs\issues\2026-09-05-setrendertarget-is-accepted-and-ignored.md).
     */
    /*
     * Appended 2026-09-16, for the Gen3 engine, because intel52 could not be
     * read: 404 RenderPrimitive calls produced about eighty submissions and
     * nothing anywhere said what happened to the rest. A draw that returns
     * zero is an error the application sees and a frame nobody can explain.
     *
     * i9xx_refuse_last carries the reason code of the last refusal - one of
     * the V9X_I9XX_REFUSE_* values in d3d_i9xx.c - so a capture names the
     * check rather than leaving the count to be guessed at.
     */
    DWORD i9xx_draws_submitted;
    DWORD i9xx_draws_refused;
    DWORD i9xx_refuse_last;
    DWORD i9xx_texture_draws;   /* draws that sampled a map                  */
    DWORD i9xx_depth_draws;     /* draws that tested depth                   */
    /*
     * Depth asked for and not delivered: the application enabled Z with a
     * comparison this engine's S6 does not carry, or a surface the footprint
     * check refused. The draw still goes, un-Z'd, which is the ViRGE's
     * behaviour for a blend it cannot express - and like that one it is a
     * wrong picture rather than a missing one, so it has to be counted or it
     * is invisible.
     */
    DWORD i9xx_depth_skipped;
    /*
     * Appended 2026-09-16, after the same instruction faulted in two boots.
     *
     * v9x_d3d_surface_lcl is handed a surface pointer by the runtime and
     * dereferences it. Final Reality's first RenderPrimitive passed one that
     * was non-null and not a surface, and the HAL died taking the application
     * with it - twice, at module offset 0x851 both times, which is the
     * `mov eax,[eax+4]` that reads lpLcl.
     *
     * surface_int_rejected counts the pointers the guard refused and
     * surface_int_last carries the last such value, because "a pointer was
     * bad" and "THIS pointer was bad" are different amounts of evidence and
     * only the second one leads anywhere.
     */
    DWORD surface_int_rejected;
    DWORD surface_int_last;
    /*
     * WHICH CALLER handed over the bad pointer, because the fault address
     * cannot say and I concluded from it anyway.
     *
     * v9x_d3d_surface_lcl has ten call sites. Two are RenderPrimitive's
     * execute and TL buffers; one is the texture-teardown scan that
     * DestroySurface runs over every stored texture pointer; the rest are
     * the render target, the depth surface, the colour-key pair and two more
     * primitive entry points. A fault inside that helper is consistent with
     * all of them, and the intel54 capture's last enter was DestroySurface -
     * which if anything favours the teardown scan over the reading I
     * published.
     *
     * surface_int_site is the last rejecting site and surface_int_sites is a
     * bitmask of every site that has ever rejected, because "which one this
     * time" and "which ones at all" are different questions and a capture
     * that answers only the first can still be read wrongly.
     */
    DWORD surface_int_site;
    DWORD surface_int_sites;
    /*
     * The scanout, watched once per boot from the draw path, per pipe.
     *
     * A Gen3 flip needs a vblank source, and the only one this driver has
     * is the VGA status port the ViRGE path reads - unmeasured on a 945GSE
     * driving an LVDS panel through pipe B. The pipe's display-line register
     * and frame counter are the native source. After the first submitted
     * draw the HAL reads both pipes' registers a few thousand times and
     * keeps the line range, the number of readings that changed, and the
     * frames elapsed. Many changes on the live pipe and none on the dead one
     * is the answer; a constant on both means the registers are not what
     * intel_gma.h says they are on this part.
     *
     * Raw counts, not a verdict: the summary is pure C in i9xx_scanline.c
     * with a host test, and the reading of it belongs in the record.
     */
    DWORD scan_samples;
    DWORD scan_a_line_min;
    DWORD scan_a_line_max;
    DWORD scan_a_line_changes;
    DWORD scan_a_frames;
    DWORD scan_b_line_min;
    DWORD scan_b_line_max;
    DWORD scan_b_line_changes;
    DWORD scan_b_frames;
    /*
     * Where the runtime PUT each texture, seen at TextureCreate.
     *
     * intel59 refused 1,118,317 draws for a system-memory texture while
     * every format was accepted, and the bind-time counters could not say
     * whether the surface was created there or moved there by Load. These
     * two can: a create whose surface already carries DDSCAPS_SYSTEMMEMORY
     * is counted, and the last create's caps are kept.
     */
    DWORD texture_create_sysmem;
    DWORD texture_create_last_caps;
    /*
     * The last Z comparison an application asked for that this engine could
     * not express. intel59 skipped the depth test on 663,556 draws; S6
     * carries LESS alone, and this says what was wanted instead.
     */
    DWORD i9xx_depth_last_func;
    /*
     * What Flip answered, and why. intel63 had 54,688 Flips and the ring
     * showed only WASSTILLDRAWING; the per-callback count could not say how
     * many were HANDLED, declined to DirectDraw's copy, or refused because
     * a pending flip's retrace never came. flip_forced_idle counts the
     * pending flips the bound in v9x_flip_done gave up on, and
     * scanout_unresolved the Intel vblank/base reads that found no single
     * live pipe and plane to act on.
     *
     * From 2026091901 flip_still_drawing is the previous flip not yet
     * taken alone; the window test has its own counter at the end of this
     * structure.
     */
    DWORD flip_handled;
    DWORD flip_still_drawing;
    DWORD flip_declined;
    DWORD flip_forced_idle;
    DWORD scanout_unresolved;
    /*
     * From the scanout watch: the display line at which the frame counter
     * was first seen to tick, per pipe, and whether a tick was seen. The
     * flip path treats DSL >= vactive as the blank; intel65 tore in the
     * lower half with the base written after that test, and intel66 tore
     * worse with it written inside it. Where the counter ticks says what
     * DSL's numbers mean on this part, which nothing has measured.
     */
    DWORD scan_a_tick_line;
    DWORD scan_a_tick_seen;
    DWORD scan_b_tick_line;
    DWORD scan_b_tick_seen;
    /* The ring flip: streams the parser was given, and flips refused before
     * one was - a stream the builder or decoder would not pass, or a ring
     * that would not take it. */
    DWORD flip_ring_issued;
    DWORD flip_ring_refused;
    /*
     * What the plane base register READ BACK, at two moments, per flip.
     *
     * intel71: the flip through MI_DISPLAY_FLIP tore like the register
     * write did, and the ISR pending bit was never seen set across 795
     * flips. Whether either mechanism applies the base at once or at the
     * retrace has been inferred from pictures three times and never read.
     * So: right after the flip is issued, does the base register already
     * hold the new offset (immediate) or the old one (deferred)? When the
     * state machine declares the flip done, does it hold the new offset
     * (taken) or not? And was the ISR pending bit set on the read made
     * directly after the ring submit, before any poll?
     */
    DWORD flip_base_immediate;
    DWORD flip_base_deferred;
    DWORD flip_taken_at_done;
    DWORD flip_not_taken_at_done;
    DWORD flip_ring_pending_seen;
    /*
     * Finding the pending bit empirically, and whether the streamer stalls.
     *
     * intel72: with i915's bits 11 and 10, ISR never showed a pending flip
     * on the read after the submit, the base read new at once, and the
     * picture still tore. So: the OR of ISR read directly after every flip
     * is issued, and the OR of ISR read directly before - a bit in the
     * first and not the second is the pending bit on this part, wherever
     * v4.4 puts it. And the number of flips across whose ring submit the
     * frame counter advanced: near all says the streamer stalled on
     * MI_DISPLAY_FLIP until the retrace, near none says it did not.
     */
    DWORD isr_after_flip_or;
    DWORD isr_before_flip_or;
    DWORD flip_frames_in_submit;
    /*
     * Where each draw landed relative to what the display was showing.
     *
     * intel74: with the flip issued in the blank and released at the tick,
     * the flicker got FASTER, not smaller. A flicker that speeds up as
     * flips become regular is the shape of frames being drawn into the
     * buffer on screen - every flip then shows a half-drawn frame. So each
     * batch compares its render-target offset with the plane base register
     * as it reads at that moment: draws_to_front is the batch landing in
     * the displayed buffer, draws_to_back the hidden one. Near-zero front
     * says the buffers are right and the cause is elsewhere; a large front
     * count is the fault, wherever it comes from. Since 2026-11-01 Gen3
     * reads the plane base again only after a flip, on a new session and
     * every 256 draws, not on every draw (d3d_i9xx.c).
     */
    DWORD draws_to_front;
    DWORD draws_to_back;
    DWORD draws_target_last;
    DWORD draws_displayed_last;
    /*
     * Batches that arrived while a flip was still pending, and how many of
     * those waits ran out.
     *
     * intel78: with the base written in active video the flip completes at
     * the tick that follows the latch, and the panel still shows the buffer
     * under construction. Flip returns as soon as the base is written;
     * DirectDraw gates Lock and Blt on GetFlipStatus but Direct3D draws go
     * straight to RenderPrimitive, so the game's first batches of a frame
     * land in the buffer the panel is still fetching. The engine now waits
     * for the pending flip before the first batch; this counts how often
     * that wait was needed, which is the measurement of the exposure.
     */
    DWORD draws_flip_waited;
    DWORD draws_flip_wait_timeouts;
    /*
     * The scanout layout during the game, not the desktop: the plane stride
     * register, plane control and pipe source size as read when a flip is
     * issued, and the render target's pitch and width<<16|height as the
     * draws see them. Equal base addresses are not the only way a batch
     * lands on screen - a plane stride wider than the target's pitch fetches
     * 480 rows into the next buffer - and DrawsToFront cannot see that.
     */
    DWORD flip_stride_last;
    DWORD flip_dspcntr_last;
    DWORD flip_pipesrc_last;
    DWORD draws_pitch_last;
    DWORD draws_extent_last;
    /*
     * The breadcrumb: how far behind the ring head the drawing actually is.
     *
     * intel80's /reuse probe presented the right buffer at every delay and
     * the fetch stride was right, while the game still shows a frame filling
     * in AFTER its flip. The one model left is that the flip presents a
     * frame the GPU has not finished: head == tail says the parser consumed
     * the batch, not that the pixels landed. Every batch now ends with an
     * MI_STORE_DWORD_IMM of a sequence number behind the MI_FLUSH, and the
     * submit waits for it after the head. lag_polls_max / lag_polls_total
     * are the polls spent between head == tail and the value arriving:
     * zero means the head was already the truth and this model is dead
     * too; large means the rendering was still running when every
     * previous build called the batch done.
     */
    DWORD breadcrumb_submits;
    DWORD breadcrumb_lag_polls_max;
    DWORD breadcrumb_lag_polls_total;
    DWORD breadcrumb_timeouts;
    /*
     * The status page, from intel82 on: HWS_PGA as read before this driver
     * wrote it (the BIOS value, 0x1FFFF000 on the netbook), the physical
     * page address written - the GTT's own entry for the reserve's status
     * page, read through BAR3, so the physical address is the hardware's
     * word and not arithmetic on BSM - and HWS_PGA read back afterwards.
     * A readback that differs from the write is the register refusing it.
     */
    DWORD hws_pga_before;
    DWORD hws_pga_written;
    DWORD hws_pga_after;
    /*
     * intel83: HWS_PGA took the page and MI_STORE_DWORD_INDEX into it still
     * never landed inside the wait - the same result as the IMM form. Two
     * stores by two mechanisms that both "never land" points at the wait or
     * the read, not the store. Three readings to separate them:
     *   hws_cpu_probe    1 if a CPU write to the page's second dword reads
     *                    back through the same mapping (the mapping is real
     *                    and writable), 2 if it did not read back.
     *   hws_value_last   the breadcrumb dword as read at the last timeout:
     *                    zero says nothing was ever stored, an older sequence
     *                    says the store works and lands LATE.
     *   breadcrumb_late  batches whose predecessor's breadcrumb had arrived
     *                    by the time the next batch was built: the store
     *                    works, and the drawing takes longer than the wait.
     */
    DWORD hws_cpu_probe;
    DWORD hws_value_last;
    /* From 2026091715 this counts a TIMED-OUT sequence later observed, once
     * per sequence (review R2); before, it counted any batch whose
     * predecessor's value was still in memory, which is every batch. */
    DWORD breadcrumb_late;
    /*
     * The completion channel as a state machine (review R1-R3).
     *   hws_selftest        0 not run; 1 the store-only round trip landed;
     *                       2 setup or the round trip failed - no batch
     *                       carries a breadcrumb after a 2.
     *   hws_selftest_polls  polls the round trip took to land.
     *   breadcrumb_outstanding  the sequence issued and not yet observed,
     *                       0 when none: a completion the driver still owes.
     *   breadcrumb_abandoned  channels given up: an outstanding sequence
     *                       unseen for the abandon bound, after which
     *                       breadcrumbs stop and the fact is recorded.
     *   render_drain_waits  Flip, Lock or Blt found rendering outstanding
     *                       and waited; render_drain_stalls the times that
     *                       wait ran out and WASSTILLDRAWING went back.
     */
    DWORD hws_selftest;
    DWORD hws_selftest_polls;
    DWORD breadcrumb_outstanding;
    DWORD breadcrumb_abandoned;
    DWORD render_drain_waits;
    DWORD render_drain_stalls;
    /*
     * Gen3 asynchronous submission. These ten DWORDs replace the retired
     * ACTHD/INSTDONE experiment in place, so the shared block does not grow.
     * async_enabled is the descriptor switch seen by the HAL. An async
     * submit returns after its tail write; a sync submit retains the old
     * head/breadcrumb waits. Ring-space counters cover only the bounded wait
     * before a tail write, when failure can still refuse the batch safely.
     */
    DWORD async_enabled;
    DWORD async_submits;
    DWORD ring_space_waits;
    DWORD ring_space_polls_total;
    DWORD ring_space_polls_max;
    DWORD ring_space_timeouts;
    DWORD sync_submits;
    DWORD breadcrumb_observed_last;
    DWORD breadcrumb_issued_last;
    DWORD tail_last;
    /*
     * The display layout as read at an APPLICATION flip during the game
     * (review H4): register offsets and their values, in pairs, so the
     * panel's actual fetch can be reconciled with the buffers. Taken only
     * when the flip target is not offset zero, which the desktop
     * restoration (FlipToGDISurface, exclusive-mode exit) always is - so
     * the sample survives leaving the game (review of 2347f59). The
     * target offset and frame counter of the sample are kept with it.
     */
    DWORD scan_reg_offset[24];
    DWORD scan_reg_value[24];
    DWORD scan_sample_offset;
    DWORD scan_sample_frame;
    DWORD scan_layout_samples;
    /*
     * Flips refused because the issue window was shut, split out of
     * flip_still_drawing (intel86: 52,608 of 53,193 Flips were refused and
     * the counter could not say by which of the two tests, so the thing
     * throttling presents to 585 could not be named). From here
     * flip_still_drawing is the previous flip not yet taken, and this is
     * the beam being outside v9x_scanout_flip_window_open.
     */
    DWORD flip_window_closed;
    /*
     * The present trace: which buffer each frame actually used, in order.
     *
     * An aggregate counter cannot answer this. The 2026091902 attempt
     * compared each render target against one global value on every
     * context lookup, so switching contexts or looking one up without
     * drawing moved it, and it could not say whether a given frame drew
     * into the buffer that had just been presented. What distinguishes a
     * stale binding from premature reuse is the ORDER of three things, so
     * the three are recorded together:
     *
     *   kind  1 flip accepted - offset is what was handed to
     *           set_display_start, seq the accepted-flip number.
     *         2 flip observed taken by the scanout, same seq.
     *         3 draw batch submitted - offset is the destination the
     *           engine was actually given, context the context index.
     *   context  the context index for a draw, 0xFFFFFFFF otherwise.
     *   offset   the buffer offset that record is about.
     *   seq      accepted flips so far, so a draw can be placed between
     *            the flip it follows and the completion it precedes.
     *
     * The ring is short on purpose: the pattern repeats every frame, and
     * the last few frames answer the question. present_trace_count is
     * records written in total, so wrap and loss are visible.
     */
    DWORD present_trace_kind[V9X_D3D_PRESENT_TRACE];
    DWORD present_trace_context[V9X_D3D_PRESENT_TRACE];
    DWORD present_trace_offset[V9X_D3D_PRESENT_TRACE];
    DWORD present_trace_seq[V9X_D3D_PRESENT_TRACE];
    DWORD present_trace_count;
    /*
     * Draw batches the ViRGE path began while a flip was still pending.
     *
     * The Intel path waits for the flip before its first batch (intel78,
     * draws_flip_waited); d3d_virge.c has no such guard - v9x_flip_wait_done
     * is called from d3d_i9xx.c alone. So the two backends are not in the
     * same state with respect to this hazard, and a flicker that looks the
     * same on both may reach the panel by two different routes. This
     * counts the exposure without changing it; the build that waits comes
     * after, so the two can be compared.
     */
    DWORD virge_draws_flip_pending;
    /*
     * Draw batches aimed at the buffer the most recently accepted flip
     * named - the one the panel was last told to show. Counted for every
     * batch rather than traced, so it is independent of the ring's length.
     * Zero across a run says the engine was never aimed at the presented
     * buffer; a large count is the fault the flicker would need, and the
     * present trace says whether it is premature reuse or a stale binding.
     */
    DWORD draws_into_presented;
    /*
     * Does a flip ever actually wait, and is the retrace source telling the
     * truth?
     *
     * On the S3 path a flip is armed WAIT_BLANK or WAIT_UNBLANK and is
     * declared taken the first time v9x_in_vblank agrees. If that source
     * answers yes when the beam is not in a retrace, every flip completes
     * on its first poll, the buffer is released before the CRTC start has
     * latched, and the application draws into memory the panel is still
     * fetching - which is what the Trio3D recording of 2026-09-19 shows,
     * and what draws_into_presented cannot see because it compares against
     * the driver's own record rather than the scanout.
     *
     *   flip_done_first_poll  flips declared taken on the first poll after
     *                         arming. Near the flip count means no flip
     *                         ever waited for anything.
     *   flip_armed_in_blank   flips armed while the source said blank.
     *   vblank_samples /      the source sampled once per draw batch. A
     *   vblank_in_blank       real retrace is a few per cent of a frame;
     *                         a ratio near 1 is a source stuck at yes, and
     *                         near 0 one stuck at no.
     */
    DWORD flip_done_first_poll;
    DWORD flip_armed_in_blank;
    DWORD vblank_samples;
    DWORD vblank_in_blank;
    /*
     * ECOSKPD as read once the engine is up, raw. Bit 0 is ECO_FLIP_DONE:
     * set, and this part's flip-pending bit means the flip is DONE; clear,
     * and it means queued with completion at the vblank. Gen3 is the only
     * generation that declares this, and three of this project's
     * investigations into a flip-pending bit that never sets were run
     * without ever asking. Raw, and interpreted nowhere but in the report.
     */
    DWORD ecoskpd;
    /*
     * The DSL line at which the plane base was read back after a flip was
     * issued, last, min and max, with the pipe's active height beside them.
     *
     * A base register holding the ACTIVE value cannot report a new offset
     * mid-frame, because the latch has not happened. Lines scattered
     * through active video with flip_base_immediate at 100% therefore say
     * the readback is the PENDING value, and i915's stall check - which
     * treats that readback as proof of completion - does not transfer to
     * this part. Lines clustered at or past vactive say the opposite.
     */
    DWORD flip_issue_line_last;
    DWORD flip_issue_line_min;
    DWORD flip_issue_line_max;
    DWORD flip_issue_vactive;
    /*
     * Blt and Lock calls that arrived with a flip still pending.
     *
     * The D3D draw guard measures zero on both backends because the
     * runtime holds the application behind GetFlipStatus, so a batch never
     * races a pending flip. The clear does not go that way: it is a Blt,
     * and the Blt and Lock paths wait on the ENGINE and never ask about
     * the flip. The panel shows a cleared buffer, so this is where to
     * look. Counted, not guarded - the guard comes after the count says
     * there is something to guard.
     */
    DWORD blt_flip_pending;
    /*
     * Settles where the ViRGE idle bit read SET and then went clear inside
     * the confirmation window - the engine was working after all.
     *
     * Non-zero is direct proof that idle alone is not a completion signal
     * on this part, which is the one thing the 3D-done bit would have said
     * and which this card has never once reported. Zero across a run says
     * idle is honest and the frame was complete when it was presented,
     * which would leave nothing in the driver's presentation path
     * unmeasured.
     */
    DWORD virge_idle_false_settle;
    /*
     * The same lie, caught at the flip with a window long enough to
     * matter: 8,192 reads against the ordinary settle's 32, affordable
     * because there are a few hundred flips rather than a quarter of a
     * million settles. Counted per broken confirmation, and the flip does
     * not proceed until the engine settles or the bound runs out.
     */
    DWORD virge_flip_idle_false;
    /*
     * Scanlines between entering the display-start write path and the flip
     * being issued - the cost the latch guard has to cover and did not.
     * intel89 inferred up to ninety-odd from the two ends; this measures
     * it, and the guard should be sized from its distribution.
     */
    DWORD flip_issue_delta_last;
    DWORD flip_issue_delta_max;
    /*
     * PIPESTAT for both pipes, ORed across every flip. Bit 31 is the
     * display FIFO underrun status and it is sticky, so a single set bit
     * anywhere in the run says the scanout starved at least once.
     *
     * An underrun shows a frame whose top is right and whose remainder is
     * not, depends on memory bandwidth rather than on presentation, and has
     * no interrupt on GMCH parts - which together would explain a fault
     * that concentrates in heavy parts of a scene and that no instrument in
     * the flip path can see. Untested; this is the first read.
     */
    DWORD pipestat_a_or;
    DWORD pipestat_b_or;
    /*
     * PIPESTAT as it read on the first flip of the session, BEFORE the
     * underrun status was cleared, and whether that clear happened.
     *
     * The accumulators above are sticky, so without a boundary they report
     * "an underrun happened at some point since power-on" - which a mode
     * change alone would satisfy, and this driver changes mode before the
     * game. With the baseline kept and the status cleared once, bit 31 in
     * pipestat_*_or is a FRESH underrun and bit 31 in pipestat_*_first is
     * the pre-existing one, which is reported separately rather than
     * conflated with it.
     *
     * pipestat_cleared 0 means no boundary was established and the
     * accumulators are inconclusive for new events.
     */
    DWORD pipestat_a_first;
    DWORD pipestat_b_first;
    DWORD pipestat_cleared;
    /*
     * Lock calls that arrived with a flip pending, apart from the Blts.
     * blt_flip_pending covered only Blt until 2026-09-19 because Lock does
     * not go through v9x_blt_drain; with Lock sampled it read 1,104 against
     * 1,124 Blts and 62,138 Locks, which one counter cannot attribute.
     */
    DWORD lock_flip_pending;
    /*
     * FW_BLC, FW_BLC2 and FW_BLC_SELF as they read at the session boundary
     * - the display watermarks, raw.
     *
     * intel90 measured the scanout underrunning on the live pipe, and an
     * underrun is usually a FIFO given too little margin rather than a
     * fault in the flip path. This driver has never programmed these: it
     * sets modes through the VBE BIOS, so they are whatever the BIOS left
     * for the mode the game ended up in. i915 computes them from the mode,
     * which is what to compare against. Bit 15 of FW_BLC_SELF is the
     * 945-only self-refresh enable.
     */
    DWORD fw_blc;
    DWORD fw_blc2;
    DWORD fw_blc_self;
    /*
     * The same three, once per MODE rather than once per session, with the
     * pipe source size beside them so each entry says which mode it
     * describes.
     *
     * The question intel91 left open is whether the VBE BIOS programs the
     * watermarks for the mode at all. If it does not, the game's 640x480
     * runs on whatever the previous mode left, which is a defect whatever
     * the fields mean and needs no register spec to see - the chipset
     * datasheets do not document this space, only the BAR that contains it.
     *
     * A session boundary IS a mode change, so an ordinary run - desktop,
     * into the game, back out - fills several entries by itself and the
     * comparison needs no procedure from the operator, who has to carry
     * this machine's results on a USB stick as it has no network.
     *
     * Appended, never reset within a boot: the point is to see the modes
     * side by side. wm_log_count is entries written and saturates at the
     * array size.
     */
    DWORD wm_log_pipesrc[V9X_D3D_WM_LOG];
    DWORD wm_log_fw_blc[V9X_D3D_WM_LOG];
    DWORD wm_log_fw_blc2[V9X_D3D_WM_LOG];
    DWORD wm_log_fw_blc_self[V9X_D3D_WM_LOG];
    DWORD wm_log_count;
    /*
     * DSPARB, the pixel rate, and what the watermark SHOULD be, beside
     * what it is.
     *
     * DSPARB partitions the FIFO between the planes and is the one input
     * the arithmetic needs that intel92 did not capture. wm_log_computed
     * is v9x_i9xx_wm_fw_blc over v9x_i9xx_wm_plane for both planes, so a
     * capture can be read straight across - programmed against computed -
     * rather than worked out by hand afterwards. Zero there means the
     * DSPARB partition was not one to compute against.
     *
     * The formula is host-tested in tests\host\test_i9xx_wm.c against
     * this machine's own timing, because the machine has no network and
     * every trial on it costs a walk.
     */
    DWORD wm_log_dsparb[V9X_D3D_WM_LOG];
    DWORD wm_log_computed[V9X_D3D_WM_LOG];
    DWORD wm_log_rate_khz[V9X_D3D_WM_LOG];
    /*
     * The watermark writes this driver has made, and what FW_BLC read back
     * after the last one.
     *
     * From 2026-09-20 the driver programs FW_BLC when the mode changes,
     * because intel93 measured the live plane's watermark at 6 where the
     * arithmetic i915 uses gives 20, on a pipe intel90 and intel91 both
     * measured underrunning. Zero writes with a non-zero wm_log_computed
     * means the computed value already matched.
     *
     * UNCONFIRMED as a fix. The underrun and the shortfall are measured;
     * that the underrun is the flicker is not.
     */
    DWORD wm_writes;
    DWORD wm_written;
    /*
     * Why a draw sampled nothing.
     *
     * intel94 ran 3DMark99 with textures missing from the picture and
     * reported 8,868 textured draws out of 252,084, with every
     * texture_refused_* counter at zero. A refusal counter at zero and a
     * draw that samples nothing means the engine was never offered a
     * surface to refuse: v9x_d3d_context_texture_surface returned nothing,
     * and it has two ways to do that which no counter told apart.
     *
     * So they are told apart here. draws_no_handle is the context carrying
     * no texture handle at the draw; draws_handle_unresolved is a handle
     * that did not name a live texture of this context, which is a
     * different defect with a different fix.
     *
     * render_state_dropped is the third candidate and sits upstream of
     * both: V9xD3dRenderState applies nothing at all unless the context and
     * the execute buffer both resolve, and it had no counter for the times
     * they did not. A block dropped whole is a texture handle never seen.
     */
    DWORD draws_no_handle;
    DWORD draws_handle_unresolved;
    DWORD render_state_dropped;
    DWORD texture_handle_sets;  /* TEXTUREHANDLE seen in a state block     */
    DWORD texture_handle_last;  /* the value it was last set to            */
    /*
     * What the application asked of the sampler, and what it asked of the
     * driver's caps.
     *
     * intel95 ran 3DMark99 with 97 per cent of draws textured - the missing
     * textures of intel94 did not repeat - and the application reported
     * bilinear filtering unsupported. The driver publishes
     * D3DPTFILTERCAPS_LINEAR on dpcTriCaps with D3DDD_TRICAPS set, so either
     * the application reads a capability the driver does not fill, or it
     * asked for a linear filter and did not get one. Nothing measured which.
     *
     * filter_mag_seen and filter_min_seen are one bit per D3DFILTER value
     * the application actually set, so they say whether LINEAR was ever
     * asked for at all. A bitmask rather than a count because the question
     * is which values appear, not how often.
     *
     * The driver_info fields say what the runtime asked GetDriverInfo for.
     * It answers GUID_D3DCallbacks2 alone and declines everything else,
     * including GUID_D3DExtendedCaps, which a DirectX 6 application's caps
     * are partly built from. Whether 3DMark99's filter line comes from there
     * is exactly what is not known.
     */
    DWORD filter_mag_seen;      /* bit per D3DFILTER value set for MAG     */
    DWORD filter_min_seen;      /* bit per D3DFILTER value set for MIN     */
    /*
     * Textured submissions whose sampler state named a linear filter -
     * NOT a count of pixels filtered bilinearly.
     *
     * These say what this driver sent, which is all a driver-side counter
     * can say; which filter produced a pixel is a property of the part and
     * has never been measured in this project. Two 2026-09-20 records read
     * them as proof the driver "sampled bilinear" and that claim is
     * withdrawn in both.
     */
    DWORD draws_mag_linear;
    DWORD driver_info_calls;
    DWORD driver_info_declined;
    DWORD driver_info_last;     /* first four bytes of the last GUID asked */
    /*
     * Watermark calculations abandoned because DSPCNTR named a pixel format
     * this driver cannot turn into bytes per pixel. A refusal rather than a
     * guess: intel95 programmed the live plane down to 12 from a depth the
     * hardware was not in, and a number that cannot be derived is worse
     * than none.
     */
    DWORD wm_declined;
    /*
     * The clear that races a pending flip, sampled where the accelerated
     * paths can see it.
     *
     * blt_flip_pending is sampled in v9x_blt_drain, which a successful
     * engine fill, depth fill or copy returns before reaching (review of
     * 05d47b5) - so its zero on the ViRGE covered CPU blits alone. These
     * are sampled before the engine is dispatched and record what the
     * operation was aimed at, because a pending flip during a clear only
     * matters if the clear lands on the buffer being scanned out.
     */
    DWORD blt_engine_flip_pending;
    DWORD blt_engine_flip_last_dest;
    /*
     * Which applications used Direct3D in this DLL's lifetime.
     *
     * The counters here are cumulative from the boot and nothing in a
     * snapshot named the application that ran, so two captures could not be
     * attributed: intel95's two snapshots agree to within 0.8 per cent on
     * texture creates and 1.1 per cent on render states while their draw
     * counts differ fourteenfold, and which game produced which could not
     * be settled from the files at all.
     *
     * A PID does not name a program, but it distinguishes one: two captures
     * with the same last PID saw the same process, and a distinct count of
     * one says the numbers belong to a single application rather than
     * several added together.
     */
    DWORD d3d_pid_first;
    DWORD d3d_pid_last;
    DWORD d3d_pid_distinct;
    DWORD draws_min_linear;     /* successful submissions with MIN linear  */
    DWORD state_drop_reason;
    DWORD state_drop_context;   /* raw handle, including invalid handles   */
    DWORD state_drop_count;
    DWORD state_drop_offset;
    DWORD state_drop_handle;    /* driver's retained texture handle        */
    /* Ring of engine attempts made while a flip was pending. Written after
     * dispatch with its result, using the identity captured before dispatch.
     * Retiring/pending are requested flip-chain offsets, NOT a scanout read.
     * BUSY/DECLINED records must not be read as executed clears. */
    DWORD blt_flip_log_count;
    V9X_D3D_BLT_FLIP_RECORD blt_flip_log[V9X_D3D_BLT_FLIP_LOG];
    /*
     * Long render-state blocks, which used to be discarded whole.
     *
     * intel96 measured 3DMark99 sending 276 states in one block and Final
     * Reality 81, against a cap of 64 that threw away every state in them.
     * state_max_count is the longest block seen, state_clamped counts the
     * blocks not applied in full, and state_exe_bytes_last is the execute
     * buffer's reported dwBlockSizeX.
     *
     * That last one is a measurement, not a fact yet: the field's meaning on
     * this path has never been established, so the code uses it only to make
     * its bound tighter and records it here so a capture can settle what it
     * holds. A value that tracks the block sizes confirms it; a zero says
     * the backstop is doing the work alone.
     */
    DWORD state_max_count;
    DWORD state_clamped;
    DWORD state_clamped_count;
    DWORD state_exe_bytes_last;
    /*
     * Milliseconds of uptime at three points, to bracket the slow start.
     *
     * 3DMark99 is reported slow to open and nothing has ever measured a
     * duration. Against the dump's own DumpUptimeMs these bound the
     * intervals without timing anything directly: driver ready, first
     * Direct3D context, first flip.
     */
    DWORD uptime_driver_init;
    DWORD uptime_first_d3d;
    DWORD uptime_first_flip;
    /*
     * WHY a mip chain was refused, and the largest one ever accepted.
     *
     * mip_chain_levels and mip_chain_delta are reset at the top of every
     * check, so after the 64,827 checks of 2026-09-20 they described one
     * arbitrary check and not the run. These accumulate.
     *
     * The reasons are the three places the walk breaks: a level whose
     * dimensions are not half the one above, a level that does not begin
     * exactly where the previous one ended, and a level that would run past
     * the end of video memory. mip_gap_expected and mip_gap_actual carry the
     * two offsets from the last mismatch, which is the pair that says whether
     * the layout is padded, reordered, or somewhere else entirely.
     */
    DWORD mip_gap_shape;
    DWORD mip_gap_offset;
    DWORD mip_gap_bounds;
    DWORD mip_gap_expected;
    DWORD mip_gap_actual;
    DWORD mip_levels_max;
    /*
     * Indexed primitives, which this driver advertised and declined.
     *
     * intel97 measured 64,251 DrawOneIndexedPrimitive calls on the netbook -
     * more than DrawPrimitives and DrawOnePrimitive together - against a stub
     * that returned NOTHANDLED to every one while
     * D3DHAL2_CB32_DRAWONEINDEXEDPRIMITIVE was published. indexed_calls is
     * every call, indexed_drawn the ones served, and indexed_refused_index
     * counts an index pointing outside the vertex pool, which is a malformed
     * batch and not a shape this driver declines to draw.
     */
    DWORD indexed_calls;
    DWORD indexed_drawn;
    DWORD indexed_refused_shape;
    DWORD indexed_refused_index;
    DWORD indexed_triangles;
    /*
     * WHICH shape, on both single-primitive paths.
     *
     * indexed_refused_shape counted 44,952 of 49,316 calls on the ViRGE and
     * could not say why: the test behind it checks the primitive type, the
     * vertex type, the pointers and the index count all at once. These split
     * it, and the two _seen masks name what was actually asked for - one bit
     * per D3DPRIMITIVETYPE and per D3DVERTEXTYPE, so a capture says whether
     * an application wants strips, fans, lines or something else, which is
     * the datum that decides what is worth implementing.
     *
     * DrawOnePrimitive is counted the same way. It is advertised in the
     * callbacks table and serves only a TRIANGLELIST of exactly three
     * vertices; everything else sets an error and draws nothing, and until
     * now that happened uncounted.
     */
    DWORD indexed_primtype_seen;
    DWORD indexed_vertextype_seen;
    DWORD indexed_refused_primtype;
    DWORD indexed_refused_vertextype;
    DWORD indexed_refused_count;
    DWORD indexed_refused_null;
    DWORD oneprim_calls;
    DWORD oneprim_drawn;
    DWORD oneprim_primtype_seen;
    DWORD oneprim_vertextype_seen;
    DWORD oneprim_refused_primtype;
    DWORD oneprim_refused_vertextype;
    DWORD oneprim_refused_count;
    DWORD oneprim_count_last;
    /* Triangles drawn through DrawOnePrimitive, which served none at all
     * until it stopped requiring a list to be exactly one triangle. */
    DWORD oneprim_triangles;
    /*
     * Why a DrawPrimitives RECORD was refused, and what it asked for.
     *
     * Final Reality quits with "DrawPrimitive DDERR_INVALIDPARAMS" on this
     * driver while a native S3 driver renders the same scene beside it, and
     * 0x80070057 is set in three places. The two single-primitive paths were
     * corrected to decline rather than fail and the error persisted, so it
     * comes from here - which predates that work and is not a regression
     * from it.
     *
     * dp_primtype_seen names the record types the application sends, the
     * three counters say which test rejected one, and dp_drawn_before_refusal
     * says whether anything had already been drawn out of the same buffer
     * when it happened. That last one decides the fix: a buffer that has
     * drawn nothing can be handed back for the runtime to do, and one that
     * has drawn something cannot, because the runtime would draw it twice.
     */
    DWORD dp_primtype_seen;
    DWORD dp_verttype_seen;
    DWORD dp_refused_primtype;
    DWORD dp_refused_verttype;
    DWORD dp_refused_count;
    DWORD dp_refused_vertices_last;
    DWORD dp_drawn_before_refusal;
    /* Triangles the engine declined and the batch skipped rather than
     * failing over. A degenerate triangle in a stitched strip is the
     * ordinary case; a large count against a small drawn count is not. */
    DWORD triangles_declined;
    /*
     * Batches the ENGINE refused, which are reported to the application as
     * DD_OK and counted here rather than as a parameter error.
     *
     * The three reasons are different and only one of them is the
     * application's business. A shape this driver does not serve is
     * declined with DRIVER_NOTHANDLED so the runtime does the work. An index
     * outside the vertex pool is a malformed call and keeps
     * DDERR_INVALIDPARAMS, which is what that error means. An engine that
     * refused the batch - out of ring capacity, rejected by the decoder,
     * failed to submit - is this driver's problem and not a description of
     * the call, and telling an application its parameters are wrong made
     * Final Reality quit on the ViRGE guest.
     *
     * So a refused batch loses its geometry and says so here. A hole in the
     * frame is what the rest of this driver already chooses over an abort;
     * an uncounted hole is what it does not.
     *
     * The Intel path makes this matter more than the ViRGE did: it builds
     * one ring packet for a whole batch, so it has no partial success to
     * fall back on, and intel97 measured 28 refused draws in a single run.
     */
    DWORD batches_engine_refused;
    /*
     * COLOUR-DIFFERENCE STATISTICS read back out of the presented surface.
     *
     * Every other counter in this structure is upstream of the framebuffer:
     * they say what was handed to the ring. intel99 submitted 3,170
     * triangles a frame across 2,796 frames with 31 refusals in the whole
     * run, and one object appeared on the panel, so "submitted" was
     * established and "drawn" was not.
     *
     * WHAT THESE ARE NOT. They are not proof of fragment rejection, of an
     * overwrite, or of nothing reaching memory, and an earlier version of
     * this comment claimed all three. The reference is the pixel at the
     * surface's top-left corner, which is the clear colour only if the
     * application cleared to a flat colour: a background gradient makes
     * almost every pixel differ and the box fill the frame while every
     * object is missing, and geometry drawn in the reference colour differs
     * from it nowhere at all. A low count is a reason to look at the image;
     * it is not a diagnosis.
     *
     * The image is what settles it, and one frame per session is written to
     * V9X_DIAG_FRAME_PPM for that reason.
     *
     * `sampled` is the grid size, not the frame size, so the fraction is
     * drawn over sampled and never over width times height. The box is in
     * PIXEL coordinates but quantised to the step, so it is approximate by
     * that step and no better.
     */
    DWORD frame_cover_frames;
    DWORD frame_cover_records;
    V9X_D3D_FRAME_COVER frame_cover[V9X_D3D_FRAME_COVER_SLOTS];
    /*
     * The image write, which is the thing that actually answers the
     * question the statistics only point at.
     *
     * V9X_D3D_IMAGE_* below. The status is recorded because the writer used
     * to mark itself done before opening the file and ignore every result
     * after that, so a failed or truncated write left a stale V9XFRAME.PPM
     * on disk and consumed the one capture the session had.
     */
    DWORD frame_cover_image_status;
    DWORD frame_cover_image_sequence;
    DWORD frame_cover_image_offset;
    DWORD frame_cover_image_attempts;
    /*
     * Which session produced the retained image, and what went wrong with
     * the last attempt to replace it.
     *
     * The status and identity survive until a NEW image is written, so a
     * benchmark's capture is not invalidated by the desktop flip that
     * follows it or by the next DriverInit. The session number is what tells
     * a reader the image is from an earlier run than the counters beside it.
     */
    DWORD frame_cover_image_session;
    DWORD frame_cover_image_last_error;
    DWORD frame_cover_session;
    /*
     * Incremented by the V9X_DDARMFRAME escape. The mode-change trigger
     * cannot aim at a later scene when a benchmark runs every test at one
     * resolution; this can.
     */
    DWORD frame_cover_request;
    /*
     * WHERE the draws went, as a set rather than a last value.
     *
     * draws_target_last and d3d_target_offset both read 0x00000000 in
     * intel101 while the flip chain alternated 0x00120000 and 0x00240000 -
     * which would mean every draw landed somewhere nothing is ever
     * presented from, and would explain buffers that stay black. But both
     * are LAST values, sampled after the benchmark exited and the desktop
     * context took over, and intel99 read 0x00120000 from the same field.
     * A last value cannot tell a run's behaviour from its teardown.
     *
     * So the distinct offsets are collected as they are drawn to, with a
     * count of how many draws went to each. Two offsets matching the flip
     * chain is an application double-buffering correctly. One offset that
     * is never flipped to is the whole answer.
     */
    DWORD draw_target_count;
    DWORD draw_target_offset[V9X_D3D_TARGET_SLOTS];
    DWORD draw_target_draws[V9X_D3D_TARGET_SLOTS];
    DWORD draw_target_other;
    /*
     * Every distinct GUID the runtime has asked GetDriverInfo for, by its
     * Data1 - the first four bytes, which tell the DDK's own GUIDs apart
     * from one another without storing sixteen bytes each.
     *
     * driver_info_last held only the most recent, and the trace ring is
     * bounded, so the 2026-09-20 run could name three of eighteen calls and
     * lost the rest. Sixteen slots is more than the runtime is known to ask
     * for; past that the count keeps rising and the table stops.
     */
    DWORD driver_info_guids[16];
    DWORD driver_info_guid_count;
    /*
     * Alpha test, which the S3D unit does not have and this driver does not
     * draw. Counted so that a capture says whether an application asks for
     * it at all: alpha_test_sets counts ALPHATESTENABLE set non-zero, the
     * func mask is one bit per D3DCMP value seen, ref_last the last
     * reference, and alpha_test_unexpressed the triangles drawn with a test
     * on that was not ALWAYS. 3DMark 99 set none, with or without alpha
     * comparison caps published (A8U4I5, 2026-09-23).
     */
    DWORD alpha_test_sets;
    DWORD alpha_test_func_seen;
    DWORD alpha_test_ref_last;
    DWORD alpha_test_unexpressed;
    /*
     * Gen3 mip trees, from 2026-09-25: chains the HAL laid out itself at
     * CreateSurface so the sampler finds every level where its fixed layout
     * says. allocs and frees count trees placed and released; declined
     * counts mip chains left to DirectDraw's heap, with the reason of the
     * last in declined_last (V9X_D3D_I9XX_MIPTREE_* in d3d_i9xx.c).
     * last_offset is the last tree's graphics offset and last_shape its
     * (pitch << 16) | rows. mip_draws counts textured submissions whose map
     * carried levels - the bind-time chain check itself uses the mip_chain_*
     * and mip_gap_* counters above, which the ViRGE introduced.
     */
    DWORD mip_tree_allocs;
    DWORD mip_tree_frees;
    DWORD mip_tree_declined;
    DWORD mip_tree_declined_last;
    DWORD mip_tree_last_offset;
    DWORD mip_tree_last_shape;
    DWORD mip_draws;
    /*
     * Where the HAL's time goes, from 2026-09-25: TSC cycles spent in each
     * V9X_TIME_* bucket (ddhal_internal.h) as a lo/hi pair, and how many
     * times each was entered. Gen3 only - the timer is rdtsc, and the 486s
     * this HAL also serves have none. time_tsc_first/_last and
     * time_tick_first/_last are TSC and GetTickCount readings at the first
     * and latest flip, from which a reader derives cycles per millisecond;
     * nothing here converts, so nothing here assumes a clock rate.
     */
    DWORD time_cycles[12 * 2];
    DWORD time_calls[12];
    DWORD time_tsc_first[2];
    DWORD time_tick_first;
    DWORD time_tsc_last[2];
    DWORD time_tick_last;
    /*
     * The Gen3 head wait per batch, by the batch's shape (2026-09-25): six
     * triangle-count classes (1, 2-3, 4-7, 8-15, 16-31, 32+) by six
     * screen-area classes (under 1K, 1K-10K, 10K-50K, 50K-200K, 200K-1M,
     * 1M+ pixels, summed over the batch's triangles), each cell three
     * DWORDs: cycles lo, cycles hi, batches. Index
     * ((count_class * 6) + area_class) * 3. A fixed per-batch cost shows
     * as a floor in the smallest cells; per-triangle and per-pixel costs as
     * growth along each axis.
     */
    DWORD batch_cells[6 * 6 * 3];
    /*
     * Gen3 Z buffers the HAL placed itself with a padded pitch (2026-09-25),
     * and the pitch of the last: a power-of-two row, 2048 bytes at
     * 1024x576, gets 64 bytes more, to test whether colour and depth rows
     * aliasing is what makes each pixel ten times dearer in that mode.
     */
    DWORD z_placed;
    DWORD z_placed_pitch;
    /*
     * Plain Gen3 textures the HAL placed itself at the tree layout's pitch
     * (2026-09-25) instead of DirectDraw's 4 KiB one, and the bytes those
     * placements took. Frees count in mip_tree_frees with the trees and the
     * padded Z buffers.
     */
    DWORD texture_placed;
    DWORD texture_placed_bytes;
    /*
     * The Win16 mutex as seen from inside the callbacks (2026-09-26, OpenGL
     * plan Phase 0.2). win16_resolved is the bit mask src\display32\
     * win16lock.c leaves after DriverInit resolved KERNEL32's ordinals by
     * walking its export table; the three arrays are indexed by
     * V9X_WIN16_SITE_* and count calls to _ConfirmWin16Lock at that entry
     * point, how many answered non-zero (the calling thread holds it), how
     * many answered zero, the deepest answer seen and the last raw answer.
     * The answer is the recursion depth, not a boolean: the first run
     * (2026-09-26, run1) saw 2 inside every Lock callback and counted it as
     * "not held" under an == 1 test. The tree has assumed "held" since the
     * first engine; this is the first measurement.
     */
    DWORD win16_resolved;
    DWORD win16_calls[V9X_WIN16_SITE_COUNT];
    DWORD win16_held[V9X_WIN16_SITE_COUNT];
    DWORD win16_last[V9X_WIN16_SITE_COUNT];
    DWORD win16_unheld[V9X_WIN16_SITE_COUNT];
    DWORD win16_depth_max[V9X_WIN16_SITE_COUNT];
    /*
     * Clipped blits (2026-09-26, OpenGL plan Phase 0.3): how many Blt
     * callbacks arrived with IsClipped set, the largest and the latest
     * dwRectCnt among them, and the destination offset of the latest. The
     * HAL has never read IsClipped; this says whether the runtime sends one
     * call carrying a rect list, one call per rectangle, or none.
     */
    DWORD blt_clipped;
    DWORD blt_clipped_rects_max;
    DWORD blt_clipped_rects_last;
    DWORD blt_clipped_last_dest;
    /*
     * The Mach64 Direct3D engine's accounting (2026-09-29), until now
     * statics in d3d_mach64.c that no tool could read. The plan's gate is
     * that hardware counters rise before any application result counts,
     * and the Gateway probe runs passed on pixels alone.
     *
     * m64_draws counts batches that reached the FIFO, or had only
     * zero-area triangles; m64_triangles the setup packets emitted. The
     * feature counts are over emitted batches, so a feature the caps
     * advertise can be shown to have run on the engine. m64_refuse_last
     * is a V9X_D3D_MACH64_REFUSE_* reason; m64_policy_last is the
     * V9X_M64_REFUSE_* reason of the last policy refusal, which names
     * the check. m64_unrenderable counts textured triangles skipped
     * alone for a non-finite W, S or T, or a W not above zero.
     */
    DWORD m64_draws;
    DWORD m64_triangles;
    DWORD m64_degenerate;
    DWORD m64_refused;
    DWORD m64_refuse_last;
    DWORD m64_policy_last;
    DWORD m64_texture_draws;
    DWORD m64_depth_draws;
    DWORD m64_blend_draws;
    DWORD m64_fog_draws;
    DWORD m64_unrenderable;
    /* Triangle-list builder accounting (2026-09-30). These count one
     * Direct3D list invocation, its source triangles, the two reasons a
     * source triangle broke the no-copy window, and actual sink calls. */
    DWORD r3d_list_calls;
    DWORD r3d_list_triangles_in;
    DWORD r3d_list_culled;
    DWORD r3d_list_clipped;
    DWORD r3d_list_sink_batches;
    /* DrawPrimitives record runs (2026-09-30): records drawn, their
     * triangles, the batches a merge of consecutive state-free records
     * would build (r3d_runs.h), and how many of those batches a state
     * change started rather than the capacity bound. Counted only; nothing
     * is merged. */
    DWORD dp_records;
    DWORD dp_record_triangles;
    DWORD dp_record_runs;
    DWORD dp_record_state_breaks;
    /* DrawPrimitives redundant state (2026-09-30): drawn records carrying
     * state pairs, those whose pairs left the context unchanged, those
     * that changed the texture handle, and the runs the merge above would
     * leave if unchanged-context records did not break a run. Counted
     * only; nothing is merged. */
    DWORD dp_state_records;
    DWORD dp_state_records_noop;
    DWORD dp_state_records_texture;
    DWORD dp_record_runs_noop_joined;
    /* Presentation timing (2026-10-01), Gen3 only like time_cycles. The
     * cycles a draw spent in v9x_flip_wait_done with a flip pending, as
     * low and high dwords, and how many such waits; and the TSC interval
     * between consecutive accepted flips - the frame period - with its
     * count and the largest single interval. An interval over
     * V9X_FLIP_INTERVAL_MAX_CYCLES is a pause, not a frame, and is not
     * counted. */
    DWORD flip_wait_cycles[2];
    DWORD flip_wait_calls;
    DWORD flip_interval_cycles[2];
    DWORD flip_interval_count;
    DWORD flip_interval_max;
    /* Mach64 policy refusals by V9X_M64_REFUSE_* reason (2026-10-01):
     * m64_policy_last names only the last, which hid a Half-Life run's
     * mix. And the texture ops a TEXTURE_OP refusal named, one bit per
     * Direct3D TEXTUREMAPBLEND value. */
    DWORD m64_policy_counts[20];
    DWORD m64_texop_refused_mask;
    /* What a Gen3 draw submission is made of (2026-10-01): dwords of
     * state (the read flush, the state block and the fragment program)
     * and of primitive, as lo/hi pairs; how many state blocks were
     * compared with the previous submission's, how many were identical,
     * and how many dwords differed in total among those of equal length.
     * Every submission reloads its whole state; these say how much of
     * that reload repeats the one before. */
    DWORD i9xx_state_dwords[2];
    DWORD i9xx_prim_dwords[2];
    DWORD i9xx_state_compared;
    DWORD i9xx_state_repeats;
    DWORD i9xx_state_changed_dwords;
    /* The render interface's draw entry, whole - Win16 mutex, validation
     * and the engine draw - in TSC cycles, Gen3 only like the
     * V9X_TIME_* buckets. The ICD's draws, which TIME_D3D_CALLS
     * does not see. */
    DWORD r3d_draw_cycles[2];
    DWORD r3d_draw_calls;
    /* What the Mach64's TEXTURE_ADDRESS and TEXTURE_SHAPE refusals were
     * asked for (2026-10-01), because a refused Direct3D batch is drawn
     * by nobody. The address mask ORs 1 << D3DTADDRESS_* (bits 0-7)
     * with WRAPU (bit 8), WRAPV (bit 9) and the ViRGE-shaped either
     * bit (bit 10) as the draw carried them; the last address and
     * shape refusals' texture sizes are width | height << 16. */
    DWORD m64_address_refused_mask;
    DWORD m64_address_refused_last_size;
    DWORD m64_shape_refused_last_size;
    /* One bit per value set for D3DRENDERSTATE_TEXTUREADDRESS, ADDRESSU
     * and ADDRESSV, in that order (2026-10-01); a value over 30 sets
     * bit 31. Like filter_min_seen. */
    DWORD address_seen[3];
    /* Gen3 submissions whose ring plan was refused as invalid rather
     * than full (2026-10-01) - the draw is then refused and dropped -
     * with the last such head and tail as read; and the most bytes
     * found occupied between tail and head at any plan. A synchronous
     * submit always finds the ring empty. */
    DWORD ring_plan_invalid;
    DWORD ring_plan_invalid_head;
    DWORD ring_plan_invalid_tail;
    DWORD ring_occupied_max;
    /* Rage IIC pieces the per-triangle builder skipped (2026-10-03), by
     * V9X_R2_PIECE_STAGE_* (index 0: a split_triangle failure), and the
     * last skipped piece's inputs: stage, status, then per vertex x and y
     * (sixteenths, x | y << 16), z, and the float bits of q, tu and tv.
     * Quake 2 under the ICD skipped most of its pieces with nothing to say
     * which check refused them. */
    DWORD r2_piece_skipped[9];
    DWORD r2_piece_last[17];
    /* Rage IIC draw cost (2026-10-03), V9X_R2_COST_*: TSC cycles (low,
     * high) in each part of an accepted draw, and the batches, pieces,
     * register writes, FIFO status reads, pixels and trapezoids they
     * made. Quake 2 spent 8 s
     * of every 10 s inside the draw with nothing to say where. The Rage
     * Pro class's Mach64 engine charges the same fields since 2026-10-07
     * (d3d_mach64.c v9x_d3d_mach64_charge), SPLIT there being the state's
     * emission; pixels and trapezoids stay zero. */
    DWORD r2_cycles[4 * 2];
    DWORD r2_work[6];
    /* Rage IIC texture creation (2026-10-03), V9X_R2_SURFACE_*: what
     * v9x_d3d_rage2_create_surface placed and declined, and why. Half-Life
     * mip-mapped 7,731 of 302,324 batches with 8,076 chains in a layout
     * the sampler cannot read, and nothing said whose. */
    DWORD r2_surface[8];
    /* Rage IIC alpha tests (2026-10-03), V9X_R2_ALPHA_*: the last refused
     * one's request, how many refusals drew without blending, and the 4444
     * textures rewritten for the mask. Half-Life's 10,371 refusals a run
     * had nothing to say what they asked. */
    DWORD r2_alpha[6];
    /* Render-interface draws the engine's passive check refused, by
     * V9X_M64_REFUSE_* reason (2026-10-03): the ICD's "r4" counts with no
     * reason behind them. Quake 2 had 7,584 on the Rage XL and the draw
     * path's own counters never moved. */
    DWORD m64_accept_policy[20];
    /* TextureCreate refused because every handle was live (2026-10-04).
     * The runtime binds handle 0 for that texture and the application's
     * draws go untextured; 3DMark 99's Game 2 drew black that way. */
    DWORD texture_table_full;
    /* Accepted flips whose vsync the [Velocity9x] VSync setting changed
     * from what the application asked (docs\plans\vsync-off-setting.md). */
    DWORD flip_vsync_overridden;
    /*
     * What an untextured batch is (TEXTUREHANDLE 0), counted per batch in
     * v9x_d3d_dispatch_draw: the blend it asked for, whether its first
     * triangle carries texture coordinates that vary, and whether that
     * triangle is white. A modulating pass with varying coordinates is a
     * lightmap that lost its texture, the Rage XL's 2026-10-04 defect;
     * opaque geometry with constant coordinates was meant untextured. The
     * netbook's 3DMark Game 1 draws 39 per cent of its batches untextured
     * against the Rage XL's 0.8 (docs\plans\intel-3dmark99-missing-
     * textures.md). last_state packs src | dest << 8 | alphablend << 16 |
     * texture_blend << 24, each clamped to a byte.
     */
    DWORD no_handle_blend_off;
    DWORD no_handle_blend_modulate;
    DWORD no_handle_blend_other;
    DWORD no_handle_with_uv;
    DWORD no_handle_white;
    DWORD no_handle_last_state;
    DWORD no_handle_last_color;
    /*
     * DrawPrimitives2, the DDI 6 entry (2026-10-06; src\display32\d3d\
     * d3d_dp2.h). Calls, and what the walker made of them: records,
     * triangles, states and stage states handed on, records consumed but
     * not drawn (points, lines, palettes), and one bit per opcode seen.
     * Then the two ways a walk stops early - an opcode handed back to the
     * runtime and a record outside its buffers - each with the last
     * opcode, a vertex format other than TLVERTEX, and a call whose
     * buffers did not resolve. flags_seen ORs dwFlags. The served counts
     * say how often the runtime fetched the DDI 6 answers at all.
     */
    DWORD dp2_calls;
    DWORD dp2_records;
    DWORD dp2_triangles;
    DWORD dp2_states;
    DWORD dp2_stage_states;
    DWORD dp2_undrawn;
    DWORD dp2_ops_seen[2];
    DWORD dp2_unparsed;
    DWORD dp2_unparsed_op_last;
    DWORD dp2_malformed;
    DWORD dp2_malformed_op_last;
    DWORD dp2_refused_fvf;
    DWORD dp2_fvf_last;
    DWORD dp2_refused_buffers;
    DWORD dp2_flags_seen;
    /* Stage 0 combines the DX5 blend modes cannot say, drawn as MODULATE,
     * and stage-1 states, which one texture unit ignores. */
    DWORD dp2_stage0_approximated;
    DWORD dp2_stage1_states;
    DWORD dp2_callbacks3_served;
    DWORD dp2_zformats_served;
    /* Clear2 calls, and those refused or not fully cleared. */
    DWORD dp2_clear2_calls;
    DWORD dp2_clear2_refused;
    /* Records the runtime's parser took (GUID_D3DParseUnknownCommandCallback). */
    DWORD dp2_parsed_by_runtime;
    /* Pending DrawPrimitives2 runs drawn because another entry point
     * needed the engine or a surface (v9x_d3d_dp2_flush_pending). */
    DWORD dp2_flushes_external;
    /* Runs drawn early because a state change altered the context, and
     * which states did it: render states 0..63 one bit each, then texture
     * stage states 0..31 (stage 0). */
    DWORD dp2_settle_flushes;
    DWORD dp2_settle_rs_mask[2];
    DWORD dp2_settle_tss_mask;
    /* Calls whose vertices were another flexible format than D3DTLVERTEX
     * and were converted (v9x_dp2_fvf_convert); dp2_fvf_last names the
     * latest of them or of the refused ones. */
    DWORD dp2_converted_calls;
    /* Clear2 calls whose Z part the DDBLT_DEPTHFILL path did. */
    DWORD dp2_clear2_engine_depth;
    /* Clear2 calls whose colour part the DDBLT_COLORFILL path did. */
    DWORD dp2_clear2_engine_color;
    /*
     * Draws refused for their blend, by pair: blend_last_pair names only
     * the latest, which could not say which pass Half-Life's unlit world
     * was (A8U4I5 boot 390, 38,217 refusals). Each key is
     * (src << 16) | (dst << 8) | V9X_D3D_BLEND_KEY_TEXTURED; the first
     * eight distinct keys take a slot, later ones count in
     * blend_refused_overflow. Filled by the MGA-2164W engine.
     */
    DWORD blend_refused_key[V9X_D3D_BLEND_REFUSED_SLOTS];
    DWORD blend_refused_count[V9X_D3D_BLEND_REFUSED_SLOTS];
    DWORD blend_refused_overflow;
    /* Triangles the MGA-2164W engine declined after mapping, by stage:
     * a vertex outside the setup's range, a 1/w not positive under a
     * texture, the trapezoid setup, the register builder. */
    DWORD mga_setup_refused[V9X_D3D_MGA_SETUP_STAGES];
    /* How each program using the HAL ended (V9X_WATCH above). */
    V9X_WATCH watch;
    /* Table fog (2026-10-14): batches drawn with the per-vertex table
     * factor (d3d_fog.h), and the D3DFOGMODE of the last. */
    DWORD fog_table_batches;
    DWORD fog_table_last_mode;
    /* Mach64-class draws that asked for fog and blending, drawn blended
     * without the fog (mach64_policy.c). */
    DWORD m64_fog_dropped;
    /* The last table-fog batch's FOGTABLESTART, END and DENSITY, as the
     * floats' bits (d3d_fog.h): which units a title gives them in. */
    DWORD fog_table_last_start;
    DWORD fog_table_last_end;
    DWORD fog_table_last_density;
    /* Mach64-class fogged multiply blends fogged in the texture stage
     * (mach64_policy.c fog_as_decal). */
    DWORD m64_fog_decal;
    /*
     * Bound texture surfaces the MGA-2164W engine would not sample, by
     * reason (V9X_D3D_MGA_TEXREF_*), and the last one's shape: Half-Life
     * OpenGL's surface textures were 60 % of its refused batches on
     * A8U4I5 (2026-10-18) and nothing said why. The last one: its pixel
     * format's dwRGBBitCount and alpha mask, width | height << 16, and
     * lPitch. Appended 2026-10-18.
     */
    DWORD mga_texture_refused[V9X_D3D_MGA_TEXREF_REASONS];
    DWORD mga_texture_refused_last_bits;
    DWORD mga_texture_refused_last_alpha;
    DWORD mga_texture_refused_last_size;
    DWORD mga_texture_refused_last_pitch;
    /*
     * And the last refused one's fpVidMem, its local dwFlags and its
     * global dwGlobalFlags, raw: whether a texture refused for placement
     * after Half-Life's Multiplayer menu (A8U4I5 boot 499, 909 of them)
     * was lost - DDRAWISURF_INVALID 10000000h, "invalidated by mode set",
     * or DDRAWISURFGBL_MEMFREE 1, "video memory has been freed" (Win98
     * DDK DDRAWI.H) - or misplaced. Appended 2026-10-18.
     */
    DWORD mga_texture_refused_last_vidmem;
    DWORD mga_texture_refused_last_flags;
    DWORD mga_texture_refused_last_global;
    /*
     * Engine fills and copies aimed at the buffer the last flip released
     * while that flip was still pending, which waited for it, and those
     * whose wait ran out (and drew anyway). blt_engine_flip_pending only
     * counted them, and the 4570's boot 54 log showed 3DMark 2001 SE's
     * clears landing there. Appended 2026-10-20 within ABI 2026102002.
     */
    DWORD blt_flip_waited;
    DWORD blt_flip_wait_timeouts;
    /*
     * DrawOneIndexedPrimitive calls an engine drew whole through its
     * draw_indexed entry, and those it declined back to the triangle-list
     * path (docs\plans\d3d-core-throughput.md). Appended 2026-10-24 within
     * ABI 2026102002.
     */
    DWORD indexed_engine_calls;
    DWORD indexed_engine_declined;
    /*
     * Why: V9X_D3D_INDEXED_DECLINE_* counts, and the largest vertex range
     * a call declined for its range named, and the most vertices a call
     * drawn whole used. Appended 2026-10-24 within ABI 2026102002.
     */
    DWORD indexed_decline[V9X_D3D_INDEXED_DECLINE_REASONS];
    DWORD indexed_decline_range_max;
    DWORD indexed_drawn_range_max;
    /*
     * Locks by the kind of surface locked (V9X_D3D_LOCK_KIND_*): each one
     * drains the engine, and in 3DMark 2000's game tests those drains held
     * 40-60% of the CPU once the ring stopped filling. Appended 2026-10-24
     * within ABI 2026102002.
     */
    DWORD lock_kind[V9X_D3D_LOCK_KINDS];
    /*
     * Two texture stages in one pass (docs\plans\d3d-two-stage-
     * multitexture.md): DrawPrimitives2 batches drawn on two units; those
     * whose stages mapped but whose engine or textures declined, drawn as
     * stage 0 alone; and ValidateTextureStageState answers that refused a
     * stage pair. Appended 2026-10-24 within ABI 2026102002.
     */
    DWORD two_unit_batches;
    DWORD two_unit_declined;
    DWORD two_unit_validate_refused;
    /*
     * Frame grabs (frame_grab.h). The V9X_DDGRABFRAMES escape sets the
     * interval, the countdown to it and the grabs remaining, and zeroes the
     * rest; the core's flip path counts down, writes, and records per file
     * the flip sequence and offset it grabbed and the V9X_D3D_IMAGE_*
     * result. Appended 2026-10-27 within ABI 2026102002.
     */
    DWORD frame_grab_interval;
    DWORD frame_grab_countdown;
    DWORD frame_grab_remaining;
    DWORD frame_grab_written;
    DWORD frame_grab_status;
    DWORD frame_grab_sequence[V9X_D3D_FRAME_GRAB_FILES];
    DWORD frame_grab_offset[V9X_D3D_FRAME_GRAB_FILES];
    /*
     * Pixel shaders (docs\plans\haswell-ddi8-pixel-shaders.md, step 5b):
     * PS 1.1 kernels built into the engine's cache and refused by the
     * translator or for size; triangles under a shader dropped for the
     * guard band; and shader draws made with fog on, which the kernel fogs
     * after the shader. Appended 2026-10-30 within ABI 2026102002.
     */
    DWORD ps11_kernels_built;
    DWORD ps11_kernels_refused;
    DWORD ps11_triangles_dropped;
    DWORD ps11_fogged;
    /*
     * Direct3D draws whose MODULATE or DECAL took the vertex's alpha over
     * the alpha of a texture that has one, because stage 0's alpha selects
     * the vertex's (r3d.h texture.alpha_diffuse), counted by the engines
     * that honour it: draws the DX5 blend alone would have drawn with the
     * texel's alpha. Appended 2026-11-07 within ABI 2026102002.
     */
    DWORD alpha_diffuse_draws;
    /*
     * The state census, while V9X_DD_MEASURE_CENSUS is set (V9XTRACE
     * -omit:2147483648; zero cost otherwise): the first
     * V9X_D3D_STATE_CENSUS_SLOTS distinct Direct3D draw states the engine
     * was handed, each as the packed key
     * of v9x_d3d_state_census_key (d3d_state.h), with how many batches
     * carried it and, from the last of them, the fog colour, the first
     * vertex's diffuse and specular (fog factor in its alpha), and the
     * texture's red and alpha masks (0 untextured or for the display's
     * format). Batches whose state found no free slot count in
     * census_overflow. Added for the RS690's salmon terrain in 3DMark
     * 2000 (2026-11-07). Appended within ABI 2026102002.
     */
    DWORD census_key[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_count[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_fog_color[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_diffuse[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_specular[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_texture_rmask[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_texture_amask[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_overflow;
    /*
     * And per slot: every vertex's specular ORed over all its batches;
     * from the last batch, the first vertex's tu and tv (IEEE bits), the
     * texture's width | height << 16, and the 16-bit texel at the first
     * vertex's coordinates clamped into the texture (0 for other depths).
     */
    DWORD census_specular_or[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_tu[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_tv[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_texture_size[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_texel[V9X_D3D_STATE_CENSUS_SLOTS];
    /* Per slot over all its batches: each specular channel's largest
     * value (00RRGGBBh), and the whole specular of the vertex with the
     * largest red. */
    DWORD census_specular_max[V9X_D3D_STATE_CENSUS_SLOTS];
    DWORD census_specular_reddest[V9X_D3D_STATE_CENSUS_SLOTS];
    /*
     * Gen3 batches refused for a vertex (V9X_I9XX_REFUSE_VERTICES), split by
     * the first check the batch's first bad vertex fails: x or y off the
     * target, z outside [0, 1], rhw not positive and finite, a texture
     * coordinate not finite. The last such vertex's x, y, z and rhw as bit
     * patterns, and the check (1-4). Classified only when a batch is
     * refused. docs\issues\2026-11-01-gma950-3dmark2001se-flicker-refused-
     * vertices.md. Appended 2026-11-01 within ABI 2026102002.
     */
    DWORD i9xx_vertex_refused_xy;
    DWORD i9xx_vertex_refused_z;
    DWORD i9xx_vertex_refused_rhw;
    DWORD i9xx_vertex_refused_uv;
    DWORD i9xx_vertex_refused_check_last;
    DWORD i9xx_vertex_refused_last[4];
    /*
     * Gen3 texture coordinates that were infinite or NaN, drawn as 0.0
     * rather than refusing the batch (3DMark 2001 SE sends them; the same
     * issue record). Appended 2026-11-01 within ABI 2026102002.
     */
    DWORD i9xx_uv_zeroed;
    /*
     * Gen3's guard-band classifier (v9x_d3d_i9xx_draw, step 3 of
     * docs\plans\intel-gen3-guard-band.md): triangles with a vertex past
     * the band, cut to the target by the core's clipper and drawn as a
     * fan, and triangles dropped - refused by the clipper (not finite, or
     * past V9X_R3D_CLIP_REACH), or a two-unit triangle past the band, which
     * the clipper cannot carry. Appended 2026-11-04 within ABI 2026102002.
     */
    DWORD i9xx_guard_cut;
    DWORD i9xx_guard_dropped;
    /*
     * Gen3 vertex depths a rounding step (up to 2^-16) outside [0, 1],
     * drawn at the edge instead of refusing the batch
     * (v9x_i9xx_float_depth_edge; docs\decisions\2026-11-07-gen3-guard-
     * band-merge.md). Appended 2026-11-07 within ABI 2026102002.
     */
    DWORD i9xx_z_edged;
    /*
     * Unsynced flips (DDFLIP_NOVSYNC, or VSync=2) the core kept pending
     * because the scanout takes the base only at the blank
     * (v9x_vsync_flip_stays_pending), counted at acceptance. Appended
     * 2026-11-07 within ABI 2026102002.
     */
    DWORD flip_unsynced_held;
    /*
     * Locks of the buffer the last flip released, while that flip was
     * pending, that waited for it as a Blt does (v9x_lock_flip_guard;
     * docs\issues\2026-11-21-haswell-lock-does-not-wait-for-pending-
     * flip.md), and the waits that ran out. Appended 2026-11-23 within
     * ABI 2026112001.
     */
    DWORD lock_flip_waited;
    DWORD lock_flip_wait_timeouts;

    /*
     * Pending DrawPrimitives2 runs discarded because a process other than
     * the one that queued them asked for the flush: their state names that
     * process's surfaces, which no other process can read
     * (docs\issues\2026-11-23-ddhelp-destroysurface-runs-another-process-
     * draw.md). Appended 2026-11-23 within ABI 2026112001.
     */
    DWORD dp2_foreign_dropped;

    /*
     * The GT218's texture pool (d3d_nv50.c, the tiled copies of mipmapped
     * and DXT textures): its usable bytes, the bytes its records hold now
     * and at most since the pool was last laid out, and the textures that
     * got no copy (no room, or every record taken) - a mipmapped one then
     * samples level 0, a DXT one is not drawn. Appended 2026-11-25 within
     * ABI 2026112001.
     */
    DWORD nv50_pool_size;
    DWORD nv50_pool_used;
    DWORD nv50_pool_peak;
    DWORD nv50_pool_refused;

    /*
     * Direct3D triangles the core's clipper refused and did not draw, on
     * every engine the core clips for: a vertex not finite, or past the
     * clipper's reach (V9X_R3D_CLIP_REACH; until 2026-12-23, past the
     * engine's coordinate_limit). The vertex of the last one farthest from
     * the target, as float bits. For System Shock 2's and Final Reality's
     * top of screen on the X1300, whose 2048 limit was never measured
     * (2026-12-05). Appended 2026-12-05 within ABI 2026112001.
     */
    DWORD clip_guard_dropped;
    DWORD clip_guard_last_x;
    DWORD clip_guard_last_y;

    /*
     * Flip addresses written to a second Evergreen display controller
     * that scanned D1's surface - a cloned monitor (eg_scanout.c; issue
     * 21's HD 5770, 2026-12-05). Appended 2026-12-05 within ABI
     * 2026112001.
     */
    DWORD flip_clone_moves;

    /*
     * Gen3 render-target textures in the texture pool
     * (docs\plans\gen3-render-targets-in-the-pool.md): placed there because
     * stolen memory had no room; refused because neither had; and render
     * targets the core accepted there. Appended 2026-12-22 within ABI
     * 2026112001; the driver set deploys together.
     */
    DWORD target_pool_placed;
    DWORD target_pool_refused;
    DWORD target_pool_bound;
} V9X_D3D_DIAGNOSTICS;

#define V9X_D3D_LOCK_KIND_PRIMARY  0u  /* the primary surface            */
#define V9X_D3D_LOCK_KIND_BACK     1u  /* a flipping back buffer         */
#define V9X_D3D_LOCK_KIND_TEXTURE  2u  /* a texture in video memory      */
#define V9X_D3D_LOCK_KIND_DEPTH    3u  /* a depth buffer                 */
#define V9X_D3D_LOCK_KIND_VIDEO    4u  /* any other video-memory surface */
#define V9X_D3D_LOCK_KIND_SYSTEM   5u  /* system memory                  */

/* Why an indexed call went to the triangle expansion instead of the
 * engine's draw_indexed (docs\plans\d3d-core-throughput.md). */
#define V9X_D3D_INDEXED_DECLINE_SHAPE   0u  /* list count, not ready  */
#define V9X_D3D_INDEXED_DECLINE_INDEX   1u  /* an index past the pool */
#define V9X_D3D_INDEXED_DECLINE_RANGE   2u  /* too many vertices      */
#define V9X_D3D_INDEXED_DECLINE_STATE   3u  /* the state is refused   */
#define V9X_D3D_INDEXED_DECLINE_VERTEX  4u  /* not finite, or rhw <= 0 */
#define V9X_D3D_INDEXED_DECLINE_SPACE   5u  /* no vertex space        */
#define V9X_D3D_INDEXED_DECLINE_FOG     6u  /* table fog (the core)   */
#define V9X_D3D_INDEXED_DECLINE_GUARD   7u  /* past the guard band    */

/* func | ref << 8 | texture format << 16 | texture op << 24 */
#define V9X_R2_ALPHA_LAST_TEST       0u
/* blend enable | src << 8 | dst << 16 | fog << 24 */
#define V9X_R2_ALPHA_LAST_BLEND      1u
/* mag | min << 8 | depth write << 16 | depth enable << 24 */
#define V9X_R2_ALPHA_LAST_FILTER     2u
#define V9X_R2_ALPHA_REFUSED_UNBLENDED 3u
#define V9X_R2_ALPHA_REWRITES        4u   /* surfaces rewritten          */
#define V9X_R2_ALPHA_REWRITE_FAILED  5u   /* table full, idle, offset    */

#define V9X_R2_COST_PREPARE  0u   /* policy, state, vertex conversion */
#define V9X_R2_COST_SPLIT    1u   /* the perspective split decision   */
#define V9X_R2_COST_BUILD    2u   /* trapezoids and their registers   */
#define V9X_R2_COST_EMIT     3u   /* register writes and FIFO waits   */
#define V9X_R2_WORK_BATCHES  0u
#define V9X_R2_WORK_PIECES   1u
#define V9X_R2_WORK_WRITES   2u
#define V9X_R2_WORK_FIFO_READS 3u
#define V9X_R2_WORK_PIXELS   4u   /* the pieces' area, whole pixels */
#define V9X_R2_WORK_TRAPS    5u
#define V9X_R2_SURFACE_CALLS          0u  /* textures offered        */
#define V9X_R2_SURFACE_SINGLE         1u  /* placed, one surface     */
#define V9X_R2_SURFACE_CHAIN          2u  /* placed, a mip chain     */
#define V9X_R2_SURFACE_NO_SHAPE       3u  /* edge or format refused  */
#define V9X_R2_SURFACE_NO_LEVEL       4u  /* a chain level not ours  */
#define V9X_R2_SURFACE_NO_PLACE       5u  /* the heap had no room    */
#define V9X_R2_SURFACE_MIP_ALONE      6u  /* one surface with MIPMAP */
#define V9X_R2_SURFACE_LAST_REFUSED   7u  /* width << 16 | height    */

/*
 * Bounded HAL callback trace (Hellbender plan H1). Both sides append
 * fixed-size records to a ring inside the shared block, so the last
 * callbacks before a fault survive the faulting process and can be read
 * back with the V9X_DDGETTRACE escape. All writers are allocation-free.
 */
#define V9X_DD_TRACE_RING_COUNT     56u
/*
 * One past the highest trace id, because v9x_trace_count indexes counters[]
 * with the id itself. At 50 the highest id of the day, V9X_TRACE_D3D_PRIMREJECT,
 * fell outside the array and was silently never counted - the ring still
 * showed it, but the ring is 56 deep and any real workload overwrites it.
 * A primitive rejected during a depth run would have read as zero rejects.
 */
#define V9X_DD_TRACE_ID_COUNT       52u
#define V9X_DD_TRACE_EXIT_FLAG   0x8000u

/* Trace event ids. Gaps group the sources: 16-bit escapes, DirectDraw
 * HAL callbacks, Direct3D HAL callbacks. */
#define V9X_TRACE_DRIVERINIT           1u
#define V9X_TRACE_DD16_CREATEOBJECT    2u
#define V9X_TRACE_DD16_DESTROYDRIVER   3u
#define V9X_TRACE_DD16_NEWCALLBACKFNS  4u
#define V9X_TRACE_DD16_GET32BITNAME    5u
/* OpenGL discovery (2026-09-26): the QUERYESCSUPPORT for OPENGL_GETINFO,
 * detail 1 when answered yes; and OPENGL_GETINFO itself, detail the first
 * DWORD found in the caller's buffer before the driver wrote it, or
 * 0xFFFFFFFF for no buffer. 60 and 61: 50 and 51 are D3D ids, and dd16.c also emits raw ids 6-9
 * for the SetInfo fields. */
#define V9X_TRACE_DD16_OPENGL_QUERY   60u
#define V9X_TRACE_DD16_OPENGL_GETINFO 61u
#define V9X_TRACE_FLIP                10u
#define V9X_TRACE_GETFLIPSTATUS       11u
#define V9X_TRACE_LOCK                12u
#define V9X_TRACE_UNLOCK              13u
#define V9X_TRACE_BLT                 14u
#define V9X_TRACE_GETBLTSTATUS        15u
#define V9X_TRACE_WAITFORVBLANK       16u
#define V9X_TRACE_SETEXCLUSIVE        17u
#define V9X_TRACE_FLIPTOGDI           18u
#define V9X_TRACE_GETDRIVERINFO       19u
#define V9X_TRACE_CANCREATESURFACE    20u
#define V9X_TRACE_CREATESURFACE       21u
#define V9X_TRACE_DESTROYSURFACE      22u
#define V9X_TRACE_ADDATTACHEDSURFACE  23u
/* Counted only when the driver itself executed the blit (the Blt callback
 * returned DDHAL_DRIVER_HANDLED). Separating this from V9X_TRACE_BLT is what
 * distinguishes engine execution from a HEL fallback, which produces the same
 * pixels and the same ddRVal. */
#define V9X_TRACE_BLT_ENGINE          24u
#define V9X_TRACE_D3D_CTXCREATE       30u
#define V9X_TRACE_D3D_CTXDESTROY      31u
#define V9X_TRACE_D3D_CTXDESTROYALL   32u
#define V9X_TRACE_D3D_RENDERSTATE     33u
#define V9X_TRACE_D3D_RENDERPRIM      34u
#define V9X_TRACE_D3D_SETRENDERTARGET 35u
#define V9X_TRACE_D3D_DRAWONEPRIM     36u
#define V9X_TRACE_D3D_DRAWPRIMS       37u
#define V9X_TRACE_D3D_DRAWONEINDEXED  38u
#define V9X_TRACE_D3D_TARGET_LAYOUT   39u
#define V9X_TRACE_D3D_EXECUTE         40u
#define V9X_TRACE_EXEBUF_CANCREATE    41u
#define V9X_TRACE_EXEBUF_CREATE       42u
#define V9X_TRACE_EXEBUF_DESTROY      43u
#define V9X_TRACE_EXEBUF_LOCK         44u
#define V9X_TRACE_EXEBUF_UNLOCK       45u
#define V9X_TRACE_D3D_TEXTURECREATE   46u
#define V9X_TRACE_D3D_TEXTUREDESTROY  47u
#define V9X_TRACE_D3D_TEXTURESWAP     48u
#define V9X_TRACE_D3D_TEXTUREGETSURF  49u
#define V9X_TRACE_D3D_PRIMREJECT      50u
/*
 * Pushed once per RenderPrimitive, after the first triangle's vertices have
 * been read out of the execute and TL buffers and before they are clipped
 * and drawn. intel53-55 each show one RenderPrimitive enter with no exit
 * and no reject; this marker splits "died reading the buffers" from "died
 * in the clipper or the engine", which the enter event alone cannot.
 */
#define V9X_TRACE_D3D_RENDERLOOP      51u

/* id bits 6-14 count further occurrences of a folded repeat; 0 for an
 * event seen once. The HAL writer folds, the 16-bit one does not; the rule
 * and encoding are in velocity9x/trace_fold.h. */
typedef struct v9x_dd_trace_entry {
    WORD id;            /* trace id, V9X_DD_TRACE_EXIT_FLAG on exit    */
    WORD seq;           /* low word of the event sequence              */
    DWORD detail;       /* enter: callback argument; exit: result code */
} V9X_DD_TRACE_ENTRY;

typedef struct v9x_dd_trace {
    DWORD seq;          /* total events recorded                       */
    DWORD head;         /* next ring slot                              */
    DWORD last_enter_id;
    DWORD last_enter_detail;
    DWORD last_exit_id;
    DWORD last_exit_result;
    WORD counters[V9X_DD_TRACE_ID_COUNT]; /* per-id enter counts       */
    V9X_DD_TRACE_ENTRY ring[V9X_DD_TRACE_RING_COUNT];
} V9X_DD_TRACE;

/*
 * A census of the S3D command words a run used.
 *
 * The counters say how many triangles were drawn and the ring says which
 * callbacks ran, but neither says what state a wrong-looking draw was made
 * with - and 3DMark 99 on the Trio3D/2X has two defects left whose draws are
 * indistinguishable, by every counter, from the draws beside them that are
 * right (docs\issues\2026-09-03-3dmark99-on-the-trio3d-after-the-stride-fix.md).
 * A ring of the last N draws does not help either: 58,619 of them go by and
 * the interesting ones are in the middle.
 *
 * So this counts distinct command words instead. A run uses few - the word is
 * assembled from a handful of render states - so a small table holds the
 * whole set, in any order, without aiming at anything. The texture-size field
 * (bits 11:8) is masked out of the key and accumulated separately, because it
 * is the one field that varies per texture and would otherwise split every
 * word into a dozen.
 *
 * It is an instrument, not a counter: read it beside a picture, and the bits
 * of a word say what produced the picture.
 */
#define V9X_D3D_CENSUS_SLOTS 32u

typedef struct v9x_d3d_census_entry {
    DWORD command;      /* the word, texture-size field cleared           */
    DWORD draws;        /* triangles launched with it                     */
    DWORD size_mask;    /* bit n: texture_size_log n was used with it     */
    DWORD tex_offset;   /* the last texture bound under it                */
    DWORD tex_caps;     /* that surface's ddsCaps                         */
} V9X_D3D_CENSUS_ENTRY;

typedef struct v9x_d3d_draw_census {
    DWORD slots_used;
    DWORD overflow;     /* draws whose word found no free slot            */
    V9X_D3D_CENSUS_ENTRY entries[V9X_D3D_CENSUS_SLOTS];
} V9X_D3D_DRAW_CENSUS;

/* OPENGL_GETINFO output, 9x layout: see V9X_OPENGL_GETINFO above. Named
 * _DATA because V9X_OPENGL_GETINFO is the escape code. */
typedef struct v9x_opengl_getinfo {
    DWORD version;          /* V9X_OPENGL_INFO_VERSION                  */
    DWORD driver_version;   /* V9X_OPENGL_DRIVER_VERSION                */
    char dll[V9X_OPENGL_NAME_BYTES]; /* ANSI, NUL-terminated registry value name */
} V9X_OPENGL_GETINFO_DATA;

/* V9X_DDGETTRACE output. Field-for-field copy of the live shared state;
 * dwSize/abi let the reader reject a mismatched driver build. */
typedef struct v9x_dd_trace_snapshot {
    DWORD dwSize;
    DWORD abi;
    DWORD driver_init_done;
    V9X_DD_FRAMEBUFFER fb;
    V9X_DD_ENGINE engine;
    V9X_D3D_DIAGNOSTICS d3d;
    V9X_DD_TRACE trace;
    V9X_D3D_DRAW_CENSUS census;
    struct v9x_diag_identity identity;
} V9X_DD_TRACE_SNAPSHOT;

/*
 * V9X_GDIGETSTATS output: everything the /accel harness needs to decide
 * whether an accelerated primitive actually ran.
 *
 * The `advertised` and `enabled` pair is the whole point. A build that
 * compiles a primitive advertises it; a build (or a SYSTEM.INI key) that turns
 * it on enables it. The harness fails when a primitive is advertised and
 * enabled and its counter is nonetheless zero - which is the anti-vacuous-pass
 * check, and the check the ati package would have needed
 * (docs\issues\2026-08-26-ati-package-cannot-enable.md).
 *
 * decline_* is not decoration: when the zero-counter check fires, the decline
 * tallies are what say which gate ate every operation.
 */
#define V9X_GDI_PRIM_FILL           0x00000001ul
#define V9X_GDI_PRIM_COPY           0x00000002ul
#define V9X_GDI_PRIM_OVERLAP        0x00000004ul
/*
 * Monochrome CPU-source expansion (build 004). Colour upload is deliberately
 * not a primitive - see docs/decisions/2026-08-27-gdi-accel-004-design.md.
 *
 * 0x10 and NOT 0x08, which is the value the sequence would otherwise take.
 * Testing bit 3 of this mask in the shared 16-bit layer compiles to
 * `test al,8`, and that is the ViRGE's CR53[3] new-MMIO signature - a required
 * instruction in that chip's object and therefore a forbidden one in every
 * other family's image. Build 004 tripped exactly that: the ati image was
 * refused for "foreign-family instruction test al,8" the first time this
 * primitive was compiled in.
 *
 * The s3 family manifest already warns about this class of collision for
 * unanchored patterns. Do not tidy this back to 0x08.
 */
#define V9X_GDI_PRIM_UPLOAD         0x00000010ul
/*
 * Text (build 005): ordinal 14 routes a screen ExtTextOut through
 * DIB_ExtTextOutExt with two driver callbacks, and the engine expands the
 * monochrome string bitmap the DIB Engine hands back. Trio64 only in this
 * build - see docs/decisions/2026-09-06-gdi-accel-005-text.md.
 */
#define V9X_GDI_PRIM_TEXT           0x00000020ul
#define V9X_GDI_PRIM_ICON           0x00000080ul
#define V9X_GDI_PRIM_INVERT         0x00000040ul

typedef struct v9x_gdi_stats {
    DWORD dwSize;
    DWORD abi;
    /* Primitives this binary contains code for. */
    DWORD advertised;
    /* Of those, the ones the compile-time defaults and SYSTEM.INI left on. */
    DWORD enabled;
    DWORD engine_type;          /* V9X_DD_ENGINE_TYPE_*, 0 = no engine  */
    DWORD threshold;            /* minimum accelerated pixel count      */
    DWORD calls;                /* BitBlt entries                       */
    DWORD declines;             /* forwarded to DIB_BitBlt              */
    DWORD fills;                /* solid fills issued to the engine     */
    DWORD copies;               /* screen-to-screen copies issued       */
    DWORD idle_timeouts;
    DWORD fifo_timeouts;
    DWORD resets;
    DWORD poisoned;             /* 1 once the session-long latch is set */
    DWORD fault_inject;         /* armed injections still unconsumed    */
    DWORD drains;               /* BeginAccess slow-path engine drains   */
    /* Decline tallies, in gate order. */
    DWORD decline_disabled;
    DWORD decline_poisoned;
    DWORD decline_not_screen;
    DWORD decline_busy;
    DWORD decline_palette_xlat;
    DWORD decline_depth;
    DWORD decline_rop;
    DWORD decline_geometry;
    /* Overlapping same-surface copies, declined until build 003 turns overlap
     * on. Separate from decline_geometry because it is the one decline a build
     * can be asked to prove it is still making: at 002 the harness issues
     * overlapping copies deliberately and checks that this advanced. */
    DWORD decline_overlap;
    DWORD decline_threshold;
    DWORD decline_engine;
    /* Memory-source blits declined for not being a monochrome expansion - a
     * colour upload, which build 004's design establishes is not worth
     * accelerating. Counted so the harness can prove they decline rather than
     * assume it. */
    DWORD decline_upload;
    DWORD uploads;
    /*
     * Why memory-source blits were refused. A **bitmask**, one bit per reason,
     * accumulated over the run - not a last-one-wins scalar, because a mixed
     * run declines for several reasons at once and the first attempt at this
     * reported only whichever operation happened to come last.
     *   bit 1 not enabled  2 no source   3 source is VRAM  4 source not 1bpp
     *   bit 5 no drawmode  6 zero stride 7 bit offset > destination x
     *   bit 8 source would leave its selector      9 source out of bounds
     * bit 0 is set when an upload was accepted.
     *
     * The detail carries the numbers behind the *geometry* reasons only (6-9),
     * since those are the ones a bit alone does not explain, and is left alone
     * by the earlier reasons so a later colour operation cannot overwrite it.
     */
    DWORD upload_reject_mask;
    DWORD upload_reject_detail;
    /*
     * The destination surface's base offset and pitch, as the last accepted
     * operation saw them. Reported because the Trio64 fill folds the base into
     * the y coordinate - `y = base / pitch + destination_y` - so a non-zero
     * base displaces every rectangle by that many scan lines, and every
     * emulated guest reports zero. Real silicon corrupted the screen and this
     * is the input that differs between the two.
     */
    DWORD last_base;
    DWORD last_pitch;
    /*
     * The Trio64 engine's raw status word, sampled at three points around the
     * last fill: on entry, immediately after the command is written, and after
     * a short settle. Recorded because the probe measured a fill that the
     * driver counted and the framebuffer never received, which leaves only one
     * question worth asking - whether the engine is executing at all.
     *
     * A status that never shows busy means the command is not being accepted,
     * which points at enhanced-mode state the 16-bit path never establishes
     * rather than at anything in the fill itself. 0xffff means the port is
     * reading back floating, i.e. nothing is decoding it.
     */
    DWORD last_status_entry;
    DWORD last_status_issued;
    /*
     * Was last_status_settled. It read the status a few instructions after the
     * command with an empty delay loop the compiler was free to delete, so
     * "still busy" meant nothing - a busy engine immediately after a command is
     * normal. Replaced rather than kept, because a diagnostic that cannot fail
     * informatively is worse than none.
     *
     * These are the S3 CRTC registers that decide where the engine's memory
     * origin is, sampled at fill time: CR6A is the current 64 KiB bank, CR35
     * the older bank register, CR51 carries display-start high bits, CR31 the
     * memory-configuration bits. GDI moves the bank for its own framebuffer
     * access; the 32-bit HAL uses the linear aperture and never does. If the
     * engine origin follows the bank, a non-zero bank displaces every fill -
     * potentially into the ~1.1 MiB of BARRY's 2 MiB that 800x600x16 does not
     * display, which is exactly what "the engine ran and nothing appeared"
     * looks like.
     */
    /*
     * CR50 is the one that matters, and it is the one the first pass at this
     * failed to read. The Trio32/Trio64 databook (DB014-B, "Extended System
     * Cont 1") gives it two fields the Graphics Engine uses and the CRTC does
     * not:
     *
     *   bits 7-6 plus bit 0  GE-SCR-W, "Graphics Engine Command Screen Pixel
     *                        Width" - bit 0 is the field's MSB:
     *                        000=1024 001=640 010=800 011=1280 100=1152 110=1600
     *   bits 5-4             PXL-LNGH, pixel length for Enhanced mode command
     *                        execution: 00=1 byte 01=2 bytes 11=4 bytes
     *
     * So the engine has its own screen width and its own pixel length, neither
     * of which is the display pitch this driver hands it. Nothing in this
     * driver programs CR50.
     */
    DWORD last_cr50;
    DWORD last_cr6a;
    DWORD last_cr51;
    DWORD last_cr31;
    /*
     * The last operation the dispatcher accepted, for diagnosing a wrong-pixel
     * failure without a second guest round trip.
     *
     * Added because the first GdiAccelFill=1 run needed exactly this and did
     * not have it: the harness could say "the engine painted white where the
     * DIB Engine painted yellow" but not what colour the driver had decided on,
     * so it could not separate a misread brush from a misclassified ROP from a
     * register the engine wants in a different format.
     */
    DWORD last_rop256;
    DWORD last_color;
    DWORD last_brush_flags;
    DWORD last_brush_bpp;
    DWORD last_brush_style;
    DWORD last_bpp;
    /*
     * ADVFUNC_CNTL (4AE8H) as the last Trio64 operation's prepare read it,
     * and how many times the prepare had to set bit 0 (ENB EHFC) back. Bit 0
     * clearing under the driver was the 2026-08-27 hardware defect: the
     * engine executes with it clear and writes nothing, DOS-box activity
     * clears it on real silicon, and no other readable state changes. A
     * non-zero restore count on a healthy desktop means the environment is
     * actively flipping it and the per-operation guard is earning its keep.
     */
    DWORD last_advfunc;
    DWORD advfunc_restores;
    /*
     * Text, build 005. Ordinal 14 is a dispatcher of its own, with its own
     * call and decline tallies, because a text call that never reaches it
     * looks exactly like one it declined: the pixels are right either way.
     *
     * text_accepted counts calls routed through DIB_ExtTextOutExt with the
     * driver's callbacks attached; text_bitmaps and text_orects count what
     * those callbacks then put on the engine. text_fallbacks counts strings a
     * callback could not draw - the dispatcher notices and has DIB_ExtTextOut
     * redraw the whole string in software, so the pixels stay correct and the
     * count says how often the engine path gave up.
     *
     * text_reject_mask is a bitmask of reasons, accumulated over the run, in
     * the shape upload_reject_mask established:
     *   bit 1 not enabled   2 extent call (count < 0)   3 ETO_LEVEL_MODE
     *   bit 4 not the screen   5 busy or palette translate   6 depth
     *   bit 7 surface base not on a scan line   8 not a Trio64
     *   bit 9 callback device is not the screen   10 bitmap crosses 64 KiB
     *   bit 11 empty bitmap   12 coordinate out of the engine's range
     *   bit 13 a bounded wait expired
     * bit 0 is set when a string bitmap was expanded by the engine.
     * text_last_shape is WidthBytes << 16 | Height of the last bitmap seen.
     */
    DWORD text_calls;
    DWORD text_declines;
    DWORD text_accepted;
    DWORD text_bitmaps;
    DWORD text_orects;
    DWORD text_fallbacks;
    DWORD text_reject_mask;
    DWORD text_last_shape;
    /* GdiAccelSync as configured, and bounded idle waits that expired while
     * finishing an operation synchronously. */
    DWORD sync;
    DWORD sync_timeouts;
} V9X_GDI_STATS;

/*
 * V9X_GDITEXTDUMP output. Everything the DIB Engine passed to the last
 * string-bitmap callback, verbatim, plus the leading bytes of the bitmap it
 * pointed at. A diagnostic, kept because the first guest run of build 005
 * drew the left part of every string as garbage and the right part correctly,
 * and no counter could say which of the callback's inputs was misread.
 */
#define V9X_GDI_TEXT_DUMP_BYTES  256u

typedef struct v9x_gdi_text_dump {
    DWORD dwSize;
    DWORD sequence;          /* callbacks seen; 0 means the dump is empty */
    DWORD buffer;            /* the far pointer, selector:offset          */
    DWORD flags;
    DWORD background;
    DWORD foreground;
    DWORD x;                 /* as passed, sign-extended                  */
    DWORD y;
    DWORD width_bytes;
    DWORD height;
    DWORD clip_left;         /* as passed, sign-extended; clip_present 0 = NULL */
    DWORD clip_top;
    DWORD clip_right;
    DWORD clip_bottom;
    DWORD clip_present;
    DWORD device_width;      /* deWidth / deWidthBytes / deBitsPixel     */
    DWORD device_width_bytes;
    DWORD device_bpp;
    DWORD copied;            /* bytes of bitmap actually copied below     */
    BYTE bits[V9X_GDI_TEXT_DUMP_BYTES];
} V9X_GDI_TEXT_DUMP;

typedef struct v9x_dd_shared {
    DWORD dwSize;           /* sizeof(V9X_DD_SHARED)                    */
    DWORD abi;              /* V9X_DD_SHARED_ABI                        */
    DWORD driver_init_done; /* set by DriverInit after content build    */
    V9X_DD_FRAMEBUFFER fb;
    V9X_DD_ENGINE engine;
    V9X_DD_CB32 cb32;
    DWORD hInstance;        /* 32-bit DLL module handle                 */
    V9X_DDHALINFO info;
    V9X_DDHAL_DDCALLBACKS dd_callbacks;
    V9X_DDHAL_DDSURFACECALLBACKS surface_callbacks;
    V9X_DDHAL_DDPALETTECALLBACKS palette_callbacks;
    V9X_DDHAL_DDEXEBUFCALLBACKS execute_buffer_callbacks;
    V9X_D3DHAL_GLOBALDRIVERDATA d3d_global;
    /*
     * Three, because the software rasterizer publishes RGB565 alongside
     * ARGB1555 and ARGB4444 while the ViRGE publishes only the latter two -
     * the S3D texture unit selects its texel format from command bits 7:5 and
     * has no RGB565 mode (build\reference-vid_s3_virge.c:4564-4577), so the
     * two engines legitimately publish different lists into the same array.
     *
     * Five since ABI 2026102002: the HD 4600 adds ARGB8888 and XRGB8888 to
     * its three (docs\STATUS.md, HD 4600 32-bit textures). Every other engine
     * still publishes two or three, and dwNumTextureFormats says how many.
     *
     * Widening this moves every member after it, so the 16-bit driver and the
     * 32-bit HAL must be built and deployed together. dwSize is stamped from
     * sizeof(V9X_DD_SHARED) and the block is allocated at
     * V9X_DD_SHARED_BYTES, which the assertion at the end of this header
     * still holds.
     */
    V9X_DDSURFACEDESC texture_formats[5];
    V9X_D3DHAL_CALLBACKS d3d_callbacks;
    V9X_D3D_DIAGNOSTICS d3d_diagnostics;
    /* Heap 0 is stolen memory past the visible surface; heap 1, when the
     * engine has a pool (engine.pool_bytes), is the pool, textures only.
     * Two since ABI 2026111201. */
    V9X_VIDMEM heaps[2];
    /* How many of modes[] the 16-bit side filled in. Written before DriverInit
     * runs, which validates it and publishes it as info.dwNumModes. */
    DWORD mode_count;
    V9X_DDHALMODEINFO modes[V9X_DD_MODE_COUNT];
    V9X_DD_TRACE trace;
    V9X_D3D_DRAW_CENSUS census;
    /*
     * What GUID_D3DExtendedCaps answers, filled by the engine that published
     * the caps above it.
     *
     * It lives in the shared block rather than in the GetDriverInfo handler
     * because the limits are the ENGINE's - the ViRGE takes 4 to 512 and the
     * Gen3 sampler 8 to 256 - and the handler is engine-neutral core code
     * that runs before v9x_d3d_engine() can resolve anything.
     *
     * The 86Box ViRGE guest measured the runtime asking for this GUID and
     * being declined (2026-09-20), which is where a DirectX 6 application's
     * texture-size limits come from. Declining meant the runtime invented
     * them.
     */
    V9X_D3DHAL_D3DEXTENDEDCAPS d3d_extended_caps;
    /* Which builds wrote all of the above, since when, for which programs.
     * The 16-bit side stamps its half when it creates the block, the HAL
     * the rest; the trace snapshot copies it whole. */
    struct v9x_diag_identity identity;
    /* The HD 4600 batch builder's omit mask, set by V9X_DDFLUSHVARIANT;
     * zero at every boot. Measurement only. The RS690 engine reads it as
     * the classes of draw to drop (d3d_rs690.c, v9x_d3d_rs690_omitted),
     * and V9X_DD_MEASURE_CENSUS in it arms the state census. After identity, outside the
     * trace snapshot, so the snapshot a reader size-checks is unchanged.
     * Appended 2026-10-28 within ABI 2026102002. The Gen3 draw path reads
     * it too, for its guard-band override (d3d_i9xx.c, 2026-11-04). */
    DWORD hsw_flush_omit;
    /*
     * The vbe screen shadow (src\display16\shadow16.c,
     * docs\plans\vbe-shadow-framebuffer.md): the linear address of the copy
     * of the desktop GDI draws into, laid out exactly as the primary (fb
     * pitch, width, height, depth). 0 when GDI draws to the frame buffer: on
     * every other family, with NOSHADOW.TXT, and while fb is not valid.
     *
     * The HAL keeps it current where something other than GDI writes the
     * primary - option B of the plan: a CPU blit to the primary writes the
     * shadow too, and an Unlock of the primary copies the locked rectangle
     * from the frame buffer into it. Appended 2026-11-11 within ABI
     * 2026102002, after everything a reader size-checks.
     */
    DWORD shadow_linear;
    /*
     * The screen rectangles an engine copy wrote while the shadow has not
     * caught up (v9x_shadow_stale_take, include\velocity9x\shadow.h): the
     * frame buffer is the truth there. The HAL adds to it, the 16-bit side
     * reads back the part a GDI access or the cursor touches and clears it
     * once an access covers it. Cleared when the shadow is enabled and when
     * a mode restore copies the whole shadow out. Twelve bytes, all 16-bit
     * fields. Appended 2026-11-12 within ABI 2026102002, after everything a
     * reader size-checks (docs\decisions\2026-11-12-ati-screen-shadow.md).
     */
    struct v9x_shadow_dirty shadow_stale;
    /*
     * The screen shadow's event log: the last V9X_SHADOW_LOG_EVENTS
     * brackets, read-backs, copies out and stale marks, written by
     * shadow16.c and the HAL, read by V9XFBCMP. Event n is at
     * shadow_log[n % V9X_SHADOW_LOG_EVENTS]; shadow_log_count is the
     * number written. Diagnostic only, with no lock: two writers at once
     * can lose an event. Appended 2026-11-12 within ABI 2026102002
     * (docs\decisions\2026-11-12-ati-screen-shadow.md).
     */
    DWORD shadow_log_count;
    struct v9x_shadow_event shadow_log[V9X_SHADOW_LOG_EVENTS];
    /* Calls into the shadow's entry points (shadow16.c) that arrived with
     * the direction flag set, which they clear for their own code and put
     * back: by the DIB Engine (access, Output) and the mouse interrupt
     * (cursor). Diagnostic, read by V9XFBCMP. Appended 2026-11-12. */
    DWORD shadow_direction_set;
    /*
     * Nonzero while a process holds exclusive mode and has not flipped
     * back to the GDI surface: GDI is off the screen, and the HAL no longer
     * keeps the shadow in step with what applications write to the
     * primary (v9x_present_gdi_may_draw in src\display32\ddhal_core.c).
     * Written by the HAL, read by shadow16.c at interrupt time, which then
     * reads the cursor's rectangle back from the frame buffer before the
     * DIB Engine saves under or draws the cursor, so the cursor drawn over
     * a full-screen game carries the game's pixels and not a square of the
     * stale desktop (docs\decisions\2026-11-25-1.0-b6-oland-cursor-square.md).
     * Appended 2026-11-25 within ABI 2026112001.
     */
    DWORD shadow_hold;
    /*
     * GDI's cursor as the 16-bit driver last set and moved it, for the HAL
     * to draw into each page a full-screen program flips on screen while it
     * holds exclusive mode (velocity9x\flip_cursor.h, docs\plans\
     * pointer-over-flipped-games.md). Written by the cursor thunks, at
     * interrupt time for a move, under the structure's own serial; read by
     * the HAL at Flip. Appended 2026-12-01 within ABI 2026112001.
     */
    struct v9x_flip_cursor flip_cursor;
    /*
     * Engine firmware loaded once a Windows session, V9X_DD_FIRMWARE_*:
     * written by the HAL, never by the 16-bit side, which zeroes the block
     * once when it allocates it. The HAL's own statics are not enough: the
     * DLL may be unloaded and loaded again within a session, and a second
     * PSP load in one boot is unmeasured
     * (docs\plans\ati-cezanne-engine-integration.md). Appended 2026-12-07
     * within ABI 2026112001.
     */
    DWORD engine_firmware;
    /*
     * The page a program holding exclusive mode last flipped on screen
     * (0 for the GDI page, and whenever no program holds it), and a count
     * of its flips: written by the HAL at each flip, FlipToGDISurface and
     * exclusive-mode change; read by shadow16.c when GDI draws, so that GDI
     * drawing on under a program that has stopped flipping is copied to
     * the page on screen (velocity9x\shadow.h, v9x_shadow_redirect_draw).
     * Appended 2026-12-20 within ABI 2026112001.
     */
    DWORD present_front_offset;
    DWORD present_flip_serial;
    /*
     * A converted 16 bpp mode (velocity9x\convert16.h): the 32 bpp screen's
     * linear address and pitch, 0 in every other mode. fb then describes a
     * 5:6:5 frame buffer in system memory, and the HAL converts what
     * changes on the page being shown. Appended 2026-12-27 within ABI
     * 2026112001.
     */
    DWORD convert_screen;
    DWORD convert_pitch;
    /* The screen's bits a pixel then: 32 for a converted 16 bpp mode, and
     * fb's own for a copied one, whose fb is in system memory only so
     * that a flip can be shown. Appended 2026-12-27 as above. */
    DWORD convert_bits;
    /*
     * Engine capabilities the 16-bit side stamped and this machine cannot
     * use: the RTX 3080's Direct3D without NVIDIA's files. Written by the
     * HAL at DriverInit, taken out of engine_caps by both sides, so that
     * DDRAW is told of nothing that would not draw. Appended 2026-12-28
     * within ABI 2026112001.
     */
    DWORD caps_withheld;
    /*
     * What the cursors the HAL drew into the page a flip shows and the page
     * it takes off the screen cover (velocity9x\flip_cursor.h,
     * v9x_flip_cursor_retire): put back by the HAL once the page has left
     * the screen, or by shadow16.c before the DIB Engine moves the pointer
     * in that page, whichever is first. Appended 2026-12-30 within ABI
     * 2026112001.
     */
    struct v9x_flip_cursor_under flip_cursor_under[V9X_FLIP_CURSOR_PAGES];
    /*
     * Which of the two is the page shown last, and whether the HAL draws the
     * pointer into the pages the program now flips: written by the HAL, read
     * by shadow16.c, which then leaves them alone (velocity9x\shadow.h,
     * v9x_shadow_cursor_rests) and keeps in the first what it draws over
     * itself. Appended 2026-12-30 within ABI 2026112001.
     */
    DWORD flip_cursor_newest;
    DWORD flip_cursor_draws;
} V9X_DD_SHARED;

/* engine_firmware: 0 not tried this session. */
#define V9X_DD_FIRMWARE_LOADED       0x00000001ul  /* every image status 0 */
#define V9X_DD_FIRMWARE_FAILED       0x00000002ul  /* tried; not again     */
/* The graphics CP's ring test, once a session after the load: tried, and
 * whether the scratch write landed (Cezanne, eng_soc15.c). */
#define V9X_DD_FIRMWARE_CP_TRIED     0x00000004ul
#define V9X_DD_FIRMWARE_CP_RAN       0x00000008ul

#pragma pack(pop)

/* One-byte-per-check size guards; both compilers must agree. */
typedef char v9x_dd_assert_pixelformat[
    sizeof(V9X_DDPIXELFORMAT) == 32 ? 1 : -1];
typedef char v9x_dd_assert_surfacedesc[
    sizeof(V9X_DDSURFACEDESC) == 108 ? 1 : -1];
typedef char v9x_dd_assert_vidmem[sizeof(V9X_VIDMEM) == 24 ? 1 : -1];
typedef char v9x_dd_assert_bltfx[sizeof(V9X_DDBLTFX) == 100 ? 1 : -1];
typedef char v9x_dd_assert_vidmeminfo[sizeof(V9X_VIDMEMINFO) == 80 ? 1 : -1];
typedef char v9x_dd_assert_modeinfo[
    sizeof(V9X_DDHALMODEINFO) == 36 ? 1 : -1];
typedef char v9x_dd_assert_corecaps[
    sizeof(V9X_DDCORECAPS) == 316 ? 1 : -1];
typedef char v9x_dd_assert_halinfo[
    sizeof(V9X_DDHALINFO) == V9X_DDHALINFO_SIZE ? 1 : -1];
typedef char v9x_dd_assert_d3dprimcaps[
    sizeof(V9X_D3DPRIMCAPS) == 56 ? 1 : -1];
typedef char v9x_dd_assert_d3ddevdesc[
    sizeof(V9X_D3DDEVICEDESC_V1) == 172 ? 1 : -1];
typedef char v9x_dd_assert_d3dglobal[
    sizeof(V9X_D3DHAL_GLOBALDRIVERDATA) == 192 ? 1 : -1];
typedef char v9x_dd_assert_d3dcallbacks[
    sizeof(V9X_D3DHAL_CALLBACKS) == 140 ? 1 : -1];
typedef char v9x_dd_assert_exebufcallbacks[
    sizeof(V9X_DDHAL_DDEXEBUFCALLBACKS) == 28 ? 1 : -1];
#ifdef __386__
typedef char v9x_dd_assert_d3dstatus[
    sizeof(V9X_D3DSTATUS) == 24 ? 1 : -1];
typedef char v9x_dd_assert_d3dexecutedata[
    sizeof(V9X_D3DI_EXECUTEDATA) == 52 ? 1 : -1];
typedef char v9x_dd_assert_d3dhalexecute[
    sizeof(V9X_D3DHAL_EXECUTEDATA) == 84 ? 1 : -1];
typedef char v9x_dd_assert_d3dhalexecuteclipped[
    sizeof(V9X_D3DHAL_EXECUTECLIPPEDDATA) == 88 ? 1 : -1];
typedef char v9x_dd_assert_d3dhaltexturecreate[
    sizeof(V9X_D3DHAL_TEXTURECREATEDATA) == 16 ? 1 : -1];
typedef char v9x_dd_assert_d3dhaltexturedestroy[
    sizeof(V9X_D3DHAL_TEXTUREDESTROYDATA) == 12 ? 1 : -1];
typedef char v9x_dd_assert_d3dhaltextureswap[
    sizeof(V9X_D3DHAL_TEXTURESWAPDATA) == 16 ? 1 : -1];
typedef char v9x_dd_assert_d3dhaltexturegetsurf[
    sizeof(V9X_D3DHAL_TEXTUREGETSURFDATA) == 16 ? 1 : -1];
#endif
typedef char v9x_dd_assert_dcicmd[sizeof(V9X_DCICMD) == 20 ? 1 : -1];
typedef char v9x_dd_assert_dd32data[
    sizeof(V9X_DD32BITDRIVERDATA) == 328 ? 1 : -1];
#ifdef __386__
typedef char v9x_dd_assert_surface_gbl[
    sizeof(V9X_DD_SURFACE_GBL) == 72 ? 1 : -1];
/* 160 to Blt, plus the DDK's 44-byte clipped-blit tail appended 2026-09-26. */
typedef char v9x_dd_assert_bltdata[
    sizeof(V9X_DDHAL_BLTDATA) == 204 ? 1 : -1];
#endif
typedef char v9x_dd_assert_trace_entry[
    sizeof(V9X_DD_TRACE_ENTRY) == 8 ? 1 : -1];
/* The GDI stats block crosses the 16-bit/32-bit boundary through ExtEscape,
 * so both compilers have to lay it out the same way. */
typedef char v9x_dd_assert_gdi_stats[
    sizeof(V9X_GDI_STATS) == 228 ? 1 : -1];
typedef char v9x_dd_assert_gdi_text_dump[
    sizeof(V9X_GDI_TEXT_DUMP) == 76 + 256 ? 1 : -1];
/* 576: counters[] is one WORD per trace id, and grows by two bytes with each
 * id added (574 when PRIMREJECT landed inside it, 576 for RENDERLOOP). The
 * whole header is pack(1), so that is the entire difference - there is no
 * padding to absorb it. The trace is the last field of the shared block, so
 * nothing after it moves; the snapshot's dwSize rejects a stale reader. */
typedef char v9x_dd_assert_trace[
    sizeof(V9X_DD_TRACE) == 576 ? 1 : -1];
/* Two longs and 262 name bytes; OPENGL32's output buffer is 532 bytes. */
typedef char v9x_dd_assert_opengl_getinfo[
    sizeof(V9X_OPENGL_GETINFO_DATA) == 270 ? 1 : -1];
/* Must match V9X_DD_SHARED_BYTES in src/display16/runtime.asm, which is the
 * size the 16-bit side DPMI-allocates and the limit it sets on the selector. */
typedef char v9x_dd_assert_shared_fits_dpmi_block[
    sizeof(V9X_DD_SHARED) <= 28672 ? 1 : -1];

/*
 * How much of Gen3's second aperture the driver maps, in bytes.
 *
 * A constant rather than a field in V9X_DD_ENGINE, and not by preference: the
 * assertion above is a hard 4096-byte bound on the shared block, and appending
 * a DWORD for this overflowed it. The number is a property of the hardware
 * rather than of a boot - the Gen3 GTT is 256 KiB and the Phase 2 inventory
 * read all 65536 of its PTEs twice to establish that - so carrying it per-boot
 * would have been a second place for a constant to live.
 *
 * docs\decisions\2026-09-12-intel-phase2-gtt-inventory.md
 */
#define V9X_DD_ENGINE_GTT_BYTES 0x00040000ul

#endif /* VELOCITY9X_WIN9X_DDRAW_ABI_H */
