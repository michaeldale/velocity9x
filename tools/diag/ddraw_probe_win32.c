/*
 * DirectDraw presentation probe for the Velocity9x bring-up guest.
 *
 * Reproduces the exact presentation path used by fullscreen DirectDraw
 * applications (SetDisplayMode, flip-chain primary, Flip with DDFLIP_WAIT)
 * and records every HRESULT and timing to C:\V9XDIAG\V9XDD.INI so a host can
 * distinguish a mode-switch refusal, a vertical-blank wait, and raw
 * framebuffer write cost. ddraw.dll is loaded dynamically; the module keeps
 * the diagnostic-suite rule of runtime-free static imports.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/probe_counts.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RESULT_PATH V9X_DIAG_DD_INI
#define V9X_SECTION     "Velocity9xDDraw"

#define V9X_DDSD_CAPS               0x00000001ul
#define V9X_DDSD_HEIGHT             0x00000002ul
#define V9X_DDSD_WIDTH              0x00000004ul
#define V9X_DDSD_BACKBUFFERCOUNT    0x00000020ul
#define V9X_DDSD_MIPMAPCOUNT        0x00020000ul
#define V9X_DDSD_PIXELFORMAT        0x00001000ul
/* Depth-surface creation on the DirectDraw 1 interface this probe uses: the
 * bit depth travels in DDSURFACEDESC's union slot, not in a pixel format.
 * DDPF_ZBUFFER is the later spelling and is not what CreateSurface wants
 * here. */
#define V9X_DDSD_ZBUFFERBITDEPTH    0x00000040ul
#define V9X_DDSCAPS_BACKBUFFER      0x00000004ul
#define V9X_DDSCAPS_COMPLEX         0x00000008ul
#define V9X_DDSCAPS_FLIP            0x00000010ul
#define V9X_DDSCAPS_OFFSCREENPLAIN  0x00000040ul
#define V9X_DDSCAPS_PRIMARYSURFACE  0x00000200ul
#define V9X_DDSCAPS_SYSTEMMEMORY    0x00000800ul
#define V9X_DDSCAPS_TEXTURE         0x00001000ul
#define V9X_DDSCAPS_3DDEVICE        0x00002000ul
#define V9X_DDSCAPS_VIDEOMEMORY     0x00004000ul
#define V9X_DDSCAPS_MIPMAP          0x00400000ul
#define V9X_DDSCAPS_ZBUFFER         0x00020000ul
#define V9X_DDSCL_FULLSCREEN        0x00000001ul
#define V9X_DDSCL_NORMAL            0x00000008ul
#define V9X_DDSCL_EXCLUSIVE         0x00000010ul
/* Without this, DirectDraw hides every mode below 480 lines - including
 * 640x400 - from EnumDisplayModes and rejects SetDisplayMode for them. */
#define V9X_DDSCL_ALLOWMODEX        0x00000040ul
#define V9X_DDFLIP_WAIT             0x00000001ul
#define V9X_DDGFS_ISFLIPDONE        0x00000002ul
#define V9X_DDBLT_COLORFILL          0x00000400ul
#define V9X_DDBLT_KEYSRC             0x00008000ul
/* DDRAW.H:2799, and not where its neighbours suggest. */
#define V9X_DDBLT_DEPTHFILL          0x02000000ul
#define V9X_DDCKEY_SRCBLT            0x00000008ul
#define V9X_DDBLT_WAIT               0x01000000ul
#define V9X_DDGBS_CANBLT              0x00000001ul
#define V9X_DDGBS_ISBLTDONE          0x00000002ul
/* How long the fill test asks CANBLT again while it answers busy: far
 * longer than any fill the driver queues, and still bounded. */
#define V9X_CANBLT_RETRY_MS         100ul
#define V9X_DDWAITVB_BLOCKBEGIN     0x00000001ul
#define V9X_DDLOCK_WAIT             0x00000001ul
#define V9X_DDPCAPS_8BIT            0x00000004ul
#define V9X_DDPCAPS_ALLOW256        0x00000040ul
#define V9X_DDERR_WASSTILLDRAWING   0x8876021cul
#define V9X_DDERR_UNSUPPORTED       0x88760231ul
#define V9X_D3DPT_TRIANGLELIST               4ul
#define V9X_D3DVT_TLVERTEX                   3ul

typedef struct v9x_ddscaps {
    DWORD dwCaps;
} V9X_DDSCAPS;

typedef struct v9x_ddcolorkey {
    DWORD dwColorSpaceLowValue;
    DWORD dwColorSpaceHighValue;
} V9X_DDCOLORKEY;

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
    DWORD dwFillColor;
    V9X_DDCOLORKEY ddckDestColorkey;
    V9X_DDCOLORKEY ddckSrcColorkey;
} V9X_DDBLTFX;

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
    LPVOID lpSurface;
    V9X_DDCOLORKEY ddckCKDestOverlay;
    V9X_DDCOLORKEY ddckCKDestBlt;
    V9X_DDCOLORKEY ddckCKSrcOverlay;
    V9X_DDCOLORKEY ddckCKSrcBlt;
    V9X_DDPIXELFORMAT ddpfPixelFormat;
    V9X_DDSCAPS ddsCaps;
} V9X_DDSURFACEDESC;

struct v9x_dd;
struct v9x_dds;
struct v9x_d3d2;
struct v9x_d3d_device2;
struct v9x_d3d_texture2;
struct v9x_d3d_viewport2;

typedef struct v9x_d3d_transform_caps {
    DWORD dwSize;
    DWORD dwCaps;
} V9X_D3D_TRANSFORM_CAPS;

typedef struct v9x_d3d_lighting_caps {
    DWORD dwSize;
    DWORD dwCaps;
    DWORD dwLightingModel;
    DWORD dwNumLights;
} V9X_D3D_LIGHTING_CAPS;

typedef struct v9x_d3d_prim_caps {
    DWORD values[14];
} V9X_D3D_PRIM_CAPS;

typedef struct v9x_d3d_device_desc {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dcmColorModel;
    DWORD dwDevCaps;
    V9X_D3D_TRANSFORM_CAPS dtcTransformCaps;
    DWORD bClipping;
    V9X_D3D_LIGHTING_CAPS dlcLightingCaps;
    V9X_D3D_PRIM_CAPS dpcLineCaps;
    V9X_D3D_PRIM_CAPS dpcTriCaps;
    DWORD dwDeviceRenderBitDepth;
    DWORD dwDeviceZBufferBitDepth;
    DWORD dwMaxBufferSize;
    DWORD dwMaxVertexCount;
    DWORD dx5Caps[8];
} V9X_D3D_DEVICE_DESC;

typedef HRESULT (__stdcall *V9X_D3D_ENUM_CALLBACK)(
    GUID *, char *, char *, V9X_D3D_DEVICE_DESC *,
    V9X_D3D_DEVICE_DESC *, void *);

typedef struct v9x_d3d2_vtbl {
    HRESULT (__stdcall *QueryInterface)(struct v9x_d3d2 *, const void *,
                                        void **);
    ULONG (__stdcall *AddRef)(struct v9x_d3d2 *);
    ULONG (__stdcall *Release)(struct v9x_d3d2 *);
    HRESULT (__stdcall *EnumDevices)(struct v9x_d3d2 *,
                                     V9X_D3D_ENUM_CALLBACK, void *);
    HRESULT (__stdcall *CreateLight)(struct v9x_d3d2 *, void **, void *);
    HRESULT (__stdcall *CreateMaterial)(struct v9x_d3d2 *, void **, void *);
    HRESULT (__stdcall *CreateViewport)(struct v9x_d3d2 *, void **, void *);
    HRESULT (__stdcall *FindDevice)(struct v9x_d3d2 *, void *, void *);
    HRESULT (__stdcall *CreateDevice)(struct v9x_d3d2 *, const GUID *,
                                      struct v9x_dds *,
                                      struct v9x_d3d_device2 **);
} V9X_D3D2_VTBL;

typedef struct v9x_d3d_device2_vtbl {
    HRESULT (__stdcall *QueryInterface)(struct v9x_d3d_device2 *,
                                        const void *, void **);
    ULONG (__stdcall *AddRef)(struct v9x_d3d_device2 *);
    ULONG (__stdcall *Release)(struct v9x_d3d_device2 *);
    /* Declared rather than left as void *: CreateDevice returning S_OK does
     * not establish that it returned the device that was asked for. This is
     * the only way to ask the object which half of itself is populated. */
    HRESULT (__stdcall *GetCaps)(struct v9x_d3d_device2 *,
                                 V9X_D3D_DEVICE_DESC *,
                                 V9X_D3D_DEVICE_DESC *);
    HRESULT (__stdcall *SwapTextureHandles)(struct v9x_d3d_device2 *,
                                             struct v9x_d3d_texture2 *,
                                             struct v9x_d3d_texture2 *);
    void *GetStats;
    HRESULT (__stdcall *AddViewport)(struct v9x_d3d_device2 *,
                                     struct v9x_d3d_viewport2 *);
    HRESULT (__stdcall *DeleteViewport)(struct v9x_d3d_device2 *,
                                        struct v9x_d3d_viewport2 *);
    void *NextViewport;
    HRESULT (__stdcall *EnumTextureFormats)(struct v9x_d3d_device2 *,
                                             HRESULT (__stdcall *)(
                                                 V9X_DDSURFACEDESC *,
                                                 void *), void *);
    HRESULT (__stdcall *BeginScene)(struct v9x_d3d_device2 *);
    HRESULT (__stdcall *EndScene)(struct v9x_d3d_device2 *);
    void *GetDirect3D;
    HRESULT (__stdcall *SetCurrentViewport)(struct v9x_d3d_device2 *,
                                            struct v9x_d3d_viewport2 *);
    void *GetCurrentViewport;
    /* Declared rather than left as void *: this is how a depth buffer is
     * bound to an existing device. Attaching the surface and re-driving the
     * render target makes the runtime hand the driver lpDDSZ, which is what
     * the Windows 98 DDK's own ViRGE driver relies on (D3DCB2.C:45-68). */
    HRESULT (__stdcall *SetRenderTarget)(struct v9x_d3d_device2 *,
                                         struct v9x_dds *, DWORD);
    void *GetRenderTarget;
    void *Begin;
    void *BeginIndexed;
    void *Vertex;
    void *Index;
    void *End;
    void *GetRenderState;
    HRESULT (__stdcall *SetRenderState)(struct v9x_d3d_device2 *, DWORD,
                                        DWORD);
    void *GetLightState;
    void *SetLightState;
    void *SetTransform;
    void *GetTransform;
    void *MultiplyTransform;
    HRESULT (__stdcall *DrawPrimitive)(struct v9x_d3d_device2 *, DWORD,
                                       DWORD, void *, DWORD, DWORD);
    void *DrawIndexedPrimitive;
    void *SetClipStatus;
    void *GetClipStatus;
} V9X_D3D_DEVICE2_VTBL;

typedef struct v9x_d3d_texture2_vtbl {
    HRESULT (__stdcall *QueryInterface)(struct v9x_d3d_texture2 *,
                                        const void *, void **);
    ULONG (__stdcall *AddRef)(struct v9x_d3d_texture2 *);
    ULONG (__stdcall *Release)(struct v9x_d3d_texture2 *);
    HRESULT (__stdcall *GetHandle)(struct v9x_d3d_texture2 *,
                                   struct v9x_d3d_device2 *, DWORD *);
    HRESULT (__stdcall *PaletteChanged)(struct v9x_d3d_texture2 *,
                                        DWORD, DWORD);
    HRESULT (__stdcall *Load)(struct v9x_d3d_texture2 *,
                              struct v9x_d3d_texture2 *);
} V9X_D3D_TEXTURE2_VTBL;

typedef struct v9x_d3d_viewport2_vtbl {
    void *QueryInterface;
    void *AddRef;
    ULONG (__stdcall *Release)(struct v9x_d3d_viewport2 *);
    void *Initialize;
    void *GetViewport;
    void *SetViewport;
    void *TransformVertices;
    void *LightElements;
    void *SetBackground;
    void *GetBackground;
    void *SetBackgroundDepth;
    void *GetBackgroundDepth;
    void *Clear;
    void *AddLight;
    void *DeleteLight;
    void *NextLight;
    void *GetViewport2;
    HRESULT (__stdcall *SetViewport2)(struct v9x_d3d_viewport2 *, void *);
} V9X_D3D_VIEWPORT2_VTBL;

struct v9x_d3d_viewport2 {
    const V9X_D3D_VIEWPORT2_VTBL *vtbl;
};

typedef struct v9x_d3d_viewport_desc2 {
    DWORD dwSize;
    DWORD dwX;
    DWORD dwY;
    DWORD dwWidth;
    DWORD dwHeight;
    float dvClipX;
    float dvClipY;
    float dvClipWidth;
    float dvClipHeight;
    float dvMinZ;
    float dvMaxZ;
} V9X_D3D_VIEWPORT_DESC2;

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

#define V9X_D3DRENDERSTATE_TEXTUREHANDLE      1ul
#define V9X_D3DRENDERSTATE_CULLMODE          22ul
#define V9X_D3DCULL_NONE                      1ul
#define V9X_D3DCULL_CCW                       3ul
#define V9X_D3DRENDERSTATE_TEXTUREMAG        17ul
#define V9X_D3DRENDERSTATE_TEXTUREMIN        18ul
#define V9X_D3DRENDERSTATE_SRCBLEND          19ul
#define V9X_D3DRENDERSTATE_DESTBLEND        20ul
#define V9X_D3DRENDERSTATE_TEXTUREMAPBLEND   21ul
#define V9X_D3DRENDERSTATE_ALPHABLENDENABLE 27ul
#define V9X_D3DRENDERSTATE_FOGENABLE        28ul
#define V9X_D3DRENDERSTATE_SPECULARENABLE   29ul
#define V9X_D3DRENDERSTATE_FOGCOLOR         34ul
#define V9X_D3DRENDERSTATE_FOGTABLEMODE     35ul
#define V9X_D3DRENDERSTATE_FOGTABLESTART    36ul
#define V9X_D3DRENDERSTATE_FOGTABLEEND      37ul
#define V9X_D3DRENDERSTATE_FOGTABLEDENSITY  38ul
#define V9X_D3DRENDERSTATE_ZENABLE            7ul
#define V9X_D3DRENDERSTATE_ZWRITEENABLE      14ul
#define V9X_D3DRENDERSTATE_ZFUNC             23ul
#define V9X_D3DCMP_LESS                       2ul
#define V9X_D3DCMP_ALWAYS                     8ul
#define V9X_D3DBLEND_SRCALPHA                5ul
#define V9X_D3DBLEND_INVSRCALPHA             6ul
#define V9X_D3DBLEND_ZERO_F                  1ul
#define V9X_D3DBLEND_ONE_F                   2ul
#define V9X_D3DBLEND_DESTCOLOR               9ul
#define V9X_D3DRENDERSTATE_COLORKEYENABLE    41ul
#define V9X_D3DFILTER_NEAREST                 1ul
#define V9X_D3DFILTER_LINEAR                  2ul
#define V9X_D3DFILTER_MIPNEAREST              3ul
#define V9X_D3DFILTER_MIPLINEAR               4ul
#define V9X_D3DRENDERSTATE_TEXTUREADDRESS    3ul
#define V9X_D3DRENDERSTATE_COLORKEYENABLE_R  41ul
#define V9X_D3DTADDRESS_WRAP_R                1ul
#define V9X_D3DFILTER_LINEARMIPLINEAR         6ul
#define V9X_D3DTBLEND_COPY                    7ul
#define V9X_D3DTBLEND_MODULATE                2ul
#define V9X_D3DTBLEND_DECAL                   1ul
#define V9X_D3DTBLEND_DECALALPHA              3ul
#define V9X_D3DTADDRESS_CLAMP_R               3ul
/*
 * Velocity9x's private render state for forcing the S3D command word's alpha
 * encoding - an instrument, described at V9X_D3DRENDERSTATE_V9X_ALPHAFORCE in
 * include\velocity9x\win9x_ddraw_abi.h. This file cannot include that header,
 * so the number is repeated here and scripts\check-tree.ps1 asserts the two
 * agree. Any other driver ignores the state, and the rung that uses it says so
 * in its own results rather than assuming it took.
 */
#define V9X_PROBE_RS_ALPHAFORCE      0x0000005ful
#define V9X_PROBE_ALPHAFORCE_MAGIC   0x56390000ul

struct v9x_d3d2 {
    const V9X_D3D2_VTBL *vtbl;
};

struct v9x_d3d_device2 {
    const V9X_D3D_DEVICE2_VTBL *vtbl;
};

struct v9x_d3d_texture2 {
    const V9X_D3D_TEXTURE2_VTBL *vtbl;
};

static const GUID v9x_iid_d3d2 = {
    0x6aae1ec1ul, 0x662a, 0x11d0,
    { 0x88, 0x9d, 0x00, 0xaa, 0x00, 0xbb, 0xb7, 0x6a }
};

/* DirectX 2/3-era Direct3D. A title of that vintage - Hellbender is one -
 * carries only this interface and creates its device by asking the render
 * target for the enumerated device GUID, not through IDirect3D2::CreateDevice. */
static const GUID v9x_iid_d3d = {
    0x3bba0080ul, 0x2421, 0x11cf,
    { 0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56 }
};

static const GUID v9x_iid_d3d_hal = {
    0x84e63de0ul, 0x46aa, 0x11cf,
    { 0x81, 0x6f, 0x00, 0x00, 0xc0, 0x20, 0x15, 0x6e }
};

static const GUID v9x_iid_d3d_texture2 = {
    0x93281502ul, 0x8cf8, 0x11d0,
    { 0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 }
};

typedef struct v9x_d3d_enum_result {
    DWORD hal_found;
    DWORD flags;
    DWORD render_depth;
    DWORD count;
    GUID guid[8];
    char description[8][64];
    char name[8][64];
    V9X_D3D_DEVICE_DESC hardware[8];
    V9X_D3D_DEVICE_DESC software[8];
} V9X_D3D_ENUM_RESULT;

#define V9X_TEXTURE_ENUM_MAX 8

typedef struct v9x_texture_enum_result {
    DWORD count;
    DWORD rgb565;
    DWORD argb1555;
    DWORD argb4444;
    /* Every enumerated format, so a driver offering more than the ones this
     * probe recognises can still be compared against field by field. */
    DWORD bits[V9X_TEXTURE_ENUM_MAX];
    DWORD flags[V9X_TEXTURE_ENUM_MAX];
    DWORD red[V9X_TEXTURE_ENUM_MAX];
    DWORD green[V9X_TEXTURE_ENUM_MAX];
    DWORD blue[V9X_TEXTURE_ENUM_MAX];
    DWORD alpha[V9X_TEXTURE_ENUM_MAX];
} V9X_TEXTURE_ENUM_RESULT;

/* IDirectDraw version 1 method table, in vtable order. */
typedef struct v9x_dd_vtbl {
    HRESULT (__stdcall *QueryInterface)(struct v9x_dd *, const void *,
                                        void **);
    ULONG (__stdcall *AddRef)(struct v9x_dd *);
    ULONG (__stdcall *Release)(struct v9x_dd *);
    HRESULT (__stdcall *Compact)(struct v9x_dd *);
    HRESULT (__stdcall *CreateClipper)(struct v9x_dd *, DWORD, void **,
                                       void *);
    HRESULT (__stdcall *CreatePalette)(struct v9x_dd *, DWORD, void *,
                                       void **, void *);
    HRESULT (__stdcall *CreateSurface)(struct v9x_dd *,
                                       V9X_DDSURFACEDESC *,
                                       struct v9x_dds **, void *);
    HRESULT (__stdcall *DuplicateSurface)(struct v9x_dd *, struct v9x_dds *,
                                          struct v9x_dds **);
    HRESULT (__stdcall *EnumDisplayModes)(struct v9x_dd *, DWORD,
                                          V9X_DDSURFACEDESC *, void *,
                                          void *);
    HRESULT (__stdcall *EnumSurfaces)(struct v9x_dd *, DWORD,
                                      V9X_DDSURFACEDESC *, void *, void *);
    HRESULT (__stdcall *FlipToGDISurface)(struct v9x_dd *);
    HRESULT (__stdcall *GetCaps)(struct v9x_dd *, void *, void *);
    HRESULT (__stdcall *GetDisplayMode)(struct v9x_dd *,
                                        V9X_DDSURFACEDESC *);
    HRESULT (__stdcall *GetFourCCCodes)(struct v9x_dd *, DWORD *, DWORD *);
    HRESULT (__stdcall *GetGDISurface)(struct v9x_dd *, struct v9x_dds **);
    HRESULT (__stdcall *GetMonitorFrequency)(struct v9x_dd *, DWORD *);
    HRESULT (__stdcall *GetScanLine)(struct v9x_dd *, DWORD *);
    HRESULT (__stdcall *GetVerticalBlankStatus)(struct v9x_dd *, BOOL *);
    HRESULT (__stdcall *Initialize)(struct v9x_dd *, void *);
    HRESULT (__stdcall *RestoreDisplayMode)(struct v9x_dd *);
    HRESULT (__stdcall *SetCooperativeLevel)(struct v9x_dd *, HWND, DWORD);
    HRESULT (__stdcall *SetDisplayMode)(struct v9x_dd *, DWORD, DWORD,
                                        DWORD);
    HRESULT (__stdcall *WaitForVerticalBlank)(struct v9x_dd *, DWORD,
                                              HANDLE);
} V9X_DD_VTBL;

/* IDirectDrawPalette method table, in vtable order. */
typedef struct v9x_ddpal_vtbl {
    HRESULT (__stdcall *QueryInterface)(struct v9x_ddpal *, const void *,
                                        void **);
    ULONG (__stdcall *AddRef)(struct v9x_ddpal *);
    ULONG (__stdcall *Release)(struct v9x_ddpal *);
    HRESULT (__stdcall *GetCaps)(struct v9x_ddpal *, DWORD *);
    HRESULT (__stdcall *GetEntries)(struct v9x_ddpal *, DWORD, DWORD, DWORD,
                                    PALETTEENTRY *);
    HRESULT (__stdcall *Initialize)(struct v9x_ddpal *, struct v9x_dd *,
                                    DWORD, PALETTEENTRY *);
    HRESULT (__stdcall *SetEntries)(struct v9x_ddpal *, DWORD, DWORD, DWORD,
                                    PALETTEENTRY *);
} V9X_DDPAL_VTBL;

typedef struct v9x_ddpal {
    V9X_DDPAL_VTBL *vtbl;
} V9X_DDPAL;

/* IDirectDrawSurface version 1 method table, in vtable order. */
typedef struct v9x_dds_vtbl {
    HRESULT (__stdcall *QueryInterface)(struct v9x_dds *, const void *,
                                        void **);
    ULONG (__stdcall *AddRef)(struct v9x_dds *);
    ULONG (__stdcall *Release)(struct v9x_dds *);
    HRESULT (__stdcall *AddAttachedSurface)(struct v9x_dds *,
                                            struct v9x_dds *);
    HRESULT (__stdcall *AddOverlayDirtyRect)(struct v9x_dds *, RECT *);
    HRESULT (__stdcall *Blt)(struct v9x_dds *, RECT *, struct v9x_dds *,
                             RECT *, DWORD, void *);
    HRESULT (__stdcall *BltBatch)(struct v9x_dds *, void *, DWORD, DWORD);
    HRESULT (__stdcall *BltFast)(struct v9x_dds *, DWORD, DWORD,
                                 struct v9x_dds *, RECT *, DWORD);
    HRESULT (__stdcall *DeleteAttachedSurface)(struct v9x_dds *, DWORD,
                                               struct v9x_dds *);
    HRESULT (__stdcall *EnumAttachedSurfaces)(struct v9x_dds *, void *,
                                              void *);
    HRESULT (__stdcall *EnumOverlayZOrders)(struct v9x_dds *, DWORD, void *,
                                            void *);
    HRESULT (__stdcall *Flip)(struct v9x_dds *, struct v9x_dds *, DWORD);
    HRESULT (__stdcall *GetAttachedSurface)(struct v9x_dds *, V9X_DDSCAPS *,
                                            struct v9x_dds **);
    HRESULT (__stdcall *GetBltStatus)(struct v9x_dds *, DWORD);
    HRESULT (__stdcall *GetCaps)(struct v9x_dds *, V9X_DDSCAPS *);
    HRESULT (__stdcall *GetClipper)(struct v9x_dds *, void **);
    HRESULT (__stdcall *GetColorKey)(struct v9x_dds *, DWORD,
                                     V9X_DDCOLORKEY *);
    HRESULT (__stdcall *GetDC)(struct v9x_dds *, HDC *);
    HRESULT (__stdcall *GetFlipStatus)(struct v9x_dds *, DWORD);
    HRESULT (__stdcall *GetOverlayPosition)(struct v9x_dds *, LONG *,
                                            LONG *);
    HRESULT (__stdcall *GetPalette)(struct v9x_dds *, void **);
    HRESULT (__stdcall *GetPixelFormat)(struct v9x_dds *,
                                        V9X_DDPIXELFORMAT *);
    HRESULT (__stdcall *GetSurfaceDesc)(struct v9x_dds *,
                                        V9X_DDSURFACEDESC *);
    HRESULT (__stdcall *Initialize)(struct v9x_dds *, struct v9x_dd *,
                                    V9X_DDSURFACEDESC *);
    HRESULT (__stdcall *IsLost)(struct v9x_dds *);
    HRESULT (__stdcall *Lock)(struct v9x_dds *, RECT *,
                              V9X_DDSURFACEDESC *, DWORD, HANDLE);
    HRESULT (__stdcall *ReleaseDC)(struct v9x_dds *, HDC);
    HRESULT (__stdcall *Restore)(struct v9x_dds *);
    HRESULT (__stdcall *SetClipper)(struct v9x_dds *, void *);
    HRESULT (__stdcall *SetColorKey)(struct v9x_dds *, DWORD,
                                     V9X_DDCOLORKEY *);
    HRESULT (__stdcall *SetOverlayPosition)(struct v9x_dds *, LONG, LONG);
    HRESULT (__stdcall *SetPalette)(struct v9x_dds *, void *);
    HRESULT (__stdcall *Unlock)(struct v9x_dds *, void *);
    HRESULT (__stdcall *UpdateOverlay)(struct v9x_dds *, RECT *,
                                       struct v9x_dds *, RECT *, DWORD,
                                       void *);
    HRESULT (__stdcall *UpdateOverlayDisplay)(struct v9x_dds *, DWORD);
    HRESULT (__stdcall *UpdateOverlayZOrder)(struct v9x_dds *, DWORD,
                                             struct v9x_dds *);
} V9X_DDS_VTBL;

struct v9x_dd {
    const V9X_DD_VTBL *vtbl;
};

struct v9x_dds {
    const V9X_DDS_VTBL *vtbl;
};

typedef HRESULT (__stdcall *V9X_DDCREATE)(void *, struct v9x_dd **, void *);
typedef DWORD (__stdcall *V9X_TIMEGETTIME)(void);

static V9X_TIMEGETTIME v9x_time;

static int v9x_guid_equal(const GUID *left, const GUID *right)
{
    const BYTE *a = (const BYTE *)left;
    const BYTE *b = (const BYTE *)right;
    unsigned index;

    for (index = 0u; index < sizeof(GUID); ++index) {
        if (a[index] != b[index]) {
            return 0;
        }
    }
    return 1;
}

static HRESULT __stdcall v9x_enum_d3d_device(
    GUID *guid, char *description, char *name,
    V9X_D3D_DEVICE_DESC *hardware, V9X_D3D_DEVICE_DESC *software,
    void *context)
{
    V9X_D3D_ENUM_RESULT *result = (V9X_D3D_ENUM_RESULT *)context;
    DWORD index = result->count;

    if (index < 8ul) {
        if (guid != 0) {
            result->guid[index] = *guid;
        }
        if (description != 0) {
            lstrcpynA(result->description[index], description, 64);
        }
        if (name != 0) {
            lstrcpynA(result->name[index], name, 64);
        }
        if (hardware != 0) {
            result->hardware[index] = *hardware;
        }
        if (software != 0) {
            result->software[index] = *software;
        }
    }
    ++result->count;
    if (guid != 0 && hardware != 0 &&
        v9x_guid_equal(guid, &v9x_iid_d3d_hal)) {
        result->hal_found = 1ul;
        result->flags = hardware->dwFlags;
        result->render_depth = hardware->dwDeviceRenderBitDepth;
    }
    return 1l;
}

static HRESULT __stdcall v9x_enum_texture_format(
    V9X_DDSURFACEDESC *desc, void *context)
{
    V9X_TEXTURE_ENUM_RESULT *result = (V9X_TEXTURE_ENUM_RESULT *)context;

    if (desc != 0) {
        if (result->count < V9X_TEXTURE_ENUM_MAX) {
            DWORD i = result->count;

            result->bits[i] = desc->ddpfPixelFormat.dwRGBBitCount;
            result->flags[i] = desc->ddpfPixelFormat.dwFlags;
            result->red[i] = desc->ddpfPixelFormat.dwRBitMask;
            result->green[i] = desc->ddpfPixelFormat.dwGBitMask;
            result->blue[i] = desc->ddpfPixelFormat.dwBBitMask;
            result->alpha[i] = desc->ddpfPixelFormat.dwRGBAlphaBitMask;
        }
        ++result->count;
        if ((desc->ddpfPixelFormat.dwFlags & 0x00000041ul) ==
                0x00000041ul &&
            desc->ddpfPixelFormat.dwRGBBitCount == 16ul &&
            desc->ddpfPixelFormat.dwRBitMask == 0x00000f00ul &&
            desc->ddpfPixelFormat.dwGBitMask == 0x000000f0ul &&
            desc->ddpfPixelFormat.dwBBitMask == 0x0000000ful &&
            desc->ddpfPixelFormat.dwRGBAlphaBitMask == 0x0000f000ul) {
            result->argb4444 = 1ul;
        }
        if ((desc->ddpfPixelFormat.dwFlags & 0x00000040ul) != 0ul &&
            desc->ddpfPixelFormat.dwRGBBitCount == 16ul &&
            desc->ddpfPixelFormat.dwRBitMask == 0x0000f800ul &&
            desc->ddpfPixelFormat.dwGBitMask == 0x000007e0ul &&
            desc->ddpfPixelFormat.dwBBitMask == 0x0000001ful) {
            result->rgb565 = 1ul;
        }
        if ((desc->ddpfPixelFormat.dwFlags & 0x00000041ul) ==
                0x00000041ul &&
            desc->ddpfPixelFormat.dwRGBBitCount == 16ul &&
            desc->ddpfPixelFormat.dwRBitMask == 0x00007c00ul &&
            desc->ddpfPixelFormat.dwGBitMask == 0x000003e0ul &&
            desc->ddpfPixelFormat.dwBBitMask == 0x0000001ful &&
            desc->ddpfPixelFormat.dwRGBAlphaBitMask == 0x00008000ul) {
            result->argb1555 = 1ul;
        }
    }
    return 1l;
}

static int v9x_has_switch(const char *option)
{
    const char *command_line = GetCommandLineA();
    unsigned offset;
    unsigned index;

    for (offset = 0u; command_line[offset] != '\0'; ++offset) {
        for (index = 0u; option[index] != '\0'; ++index) {
            char left = command_line[offset + index];
            char right = option[index];

            if (left >= 'A' && left <= 'Z') {
                left = (char)(left + ('a' - 'A'));
            }
            if (left != right) {
                break;
            }
        }
        if (option[index] == '\0') {
            return 1;
        }
    }
    return 0;
}

static void v9x_zero(void *block, unsigned length)
{
    unsigned char *bytes = (unsigned char *)block;

    while (length-- != 0u) {
        *bytes++ = 0u;
    }
}

static void v9x_uint_text(char *text, DWORD value)
{
    char reverse[12];
    int count = 0;
    int index;

    do {
        reverse[count++] = (char)('0' + (value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    for (index = 0; index < count; ++index) {
        text[index] = reverse[count - index - 1];
    }
    text[count] = '\0';
}

static void v9x_hex_text(char *text, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    int index;

    text[0] = '0';
    text[1] = 'x';
    for (index = 0; index < 8; ++index) {
        text[2 + index] = digits[(value >> ((7 - index) * 4)) & 0xful];
    }
    text[10] = '\0';
}

/*
 * THE PROFILE FILE IS SPLIT BEFORE KRNL386 CANNOT COPY IT.
 *
 * Measured on the netbook 2026-09-17, photographed: V9XDDP died with a
 * general protection fault in KRNL386.EXE at 0002:000064AA, whose bytes at
 * CS:EIP are `f3 a4` - a `rep movsb` - with ECX=0x84E4 and EDI=0xFFFF. 0x84E4
 * is 34020, which is exactly the size C:\V9XDIAG\V9XDD.INI had reached, and
 * EDI at 0xFFFF is the top of a 64 KiB segment. Windows 9x's profile writer
 * copies the WHOLE FILE through one 16-bit segment on every key it writes,
 * so a file that grows past what that segment holds takes the caller down.
 *
 * intel52's file was 29,778 bytes and the probe completed; intel53's was
 * 34,020 and every run after it crashed. The limit sits between, and the
 * texture sweep this probe gained is what crossed it - 554 keys and 17 KiB,
 * half the file.
 *
 * So the writer rolls over to V9XDD2.INI, V9XDD3.INI and so on, well below
 * the boundary rather than at it, because the exact limit is not measured and
 * the cost of being wrong is the diagnostic that was supposed to explain the
 * problem. The first file records how many there are, so a reader knows to
 * look rather than concluding the probe stopped early.
 */
#define V9X_RESULT_ROLLOVER  24000ul
#define V9X_RESULT_MAX_FILES 8u

static char v9x_result_path[] = V9X_DIAG_DIR "\\V9XDD0.INI";
/* The digit's position in the buffer above, so the name is built by writing
 * one character rather than by formatting a path a second time. */
#define V9X_RESULT_DIGIT (sizeof(v9x_result_path) - 6u)

static DWORD v9x_result_bytes;
static unsigned v9x_result_file;

/* The file currently being written: V9XDD.INI for the first, then numbered. */
static const char *v9x_result_target(void)
{
    if (v9x_result_file == 0u) {
        return V9X_RESULT_PATH;
    }
    v9x_result_path[V9X_RESULT_DIGIT] = (char)('0' + v9x_result_file + 1u);
    return v9x_result_path;
}

static void v9x_write_text(const char *key, const char *value)
{
    DWORD cost = 0ul;
    const char *at;

    for (at = key; *at != '\0'; ++at) { ++cost; }
    for (at = value; *at != '\0'; ++at) { ++cost; }
    cost += 3ul;   /* the equals sign and the line ending */

    if (v9x_result_bytes + cost > V9X_RESULT_ROLLOVER &&
        v9x_result_file + 1u < V9X_RESULT_MAX_FILES) {
        /* Flush the file being left: an unflushed tail is lost, and the tail
         * is where the rollover happens. */
        WritePrivateProfileStringA(0, 0, 0, v9x_result_target());
        ++v9x_result_file;
        v9x_result_bytes = 0ul;
        /* A fresh section in the new file, on the same terms as the first. */
        WritePrivateProfileStringA(V9X_SECTION, 0, 0, v9x_result_target());
        WritePrivateProfileStringA(V9X_SECTION, "Continues", "1",
                                   v9x_result_target());
        v9x_result_bytes += 16ul;
    }
    WritePrivateProfileStringA(V9X_SECTION, key, value, v9x_result_target());
    v9x_result_bytes += cost;
}

/*
 * A write-through step log, C:\V9XDIAG\V9XDDT.TXT, for a machine that hard
 * locks: WritePrivateProfileString caches, so V9XDD.INI can trail a lock by
 * many keys, while each line here is on disk before the step it names runs.
 * Only the texture matrix uses it; it names the cell and the operation.
 */
static HANDLE v9x_step_file = INVALID_HANDLE_VALUE;

static void v9x_step(const char *cell, const char *what, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char line[160];
    int at = 0;
    int index;
    DWORD written;

    if (v9x_step_file == INVALID_HANDLE_VALUE) {
        v9x_step_file = CreateFileA("C:\\V9XDIAG\\V9XDDT.TXT", GENERIC_WRITE,
                                    FILE_SHARE_READ, 0, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL |
                                    FILE_FLAG_WRITE_THROUGH, 0);
        if (v9x_step_file == INVALID_HANDLE_VALUE) {
            return;
        }
    }
    while (*cell != '\0' && at < 100) {
        line[at++] = *cell++;
    }
    line[at++] = ' ';
    while (*what != '\0' && at < 140) {
        line[at++] = *what++;
    }
    line[at++] = ' ';
    for (index = 0; index < 8; ++index) {
        line[at++] = digits[(value >> ((7 - index) * 4)) & 15u];
    }
    line[at++] = '\r';
    line[at++] = '\n';
    WriteFile(v9x_step_file, line, (DWORD)at, &written, 0);
    FlushFileBuffers(v9x_step_file);
}

static void v9x_write_uint(const char *key, DWORD value)
{
    char text[12];

    v9x_step("key", key, value);
    v9x_uint_text(text, value);
    v9x_write_text(key, text);
}

static void v9x_write_hresult(const char *key, HRESULT value)
{
    char text[11];

    v9x_step("key", key, (DWORD)value);
    v9x_hex_text(text, (DWORD)value);
    v9x_write_text(key, text);
}

/*
 * The verdict, always in the FIRST file.
 *
 * Result is written early as INCOMPLETE and overwritten at the end. Through
 * v9x_write_text the overwrite lands in whichever file is current, and after
 * a rollover that is not the one holding INCOMPLETE - intel56's V9XDD.INI
 * said INCOMPLETE while V9XDD2.INI said COMPLETE. A reader of the first file
 * alone, which is every reader so far, concluded the probe stopped early.
 * Written raw so it is never appended to a later file.
 */
static void v9x_write_result(const char *text)
{
    WritePrivateProfileStringA(V9X_SECTION, "Result", text, V9X_RESULT_PATH);
}

/*
 * Windows caches .INI writes, and a display mode change immediately before
 * process exit discards the cached tail. Flush explicitly before exiting.
 */
static void v9x_flush_results(void)
{
    unsigned index;

    /* The count first, into the FIRST file, so a reader of V9XDD.INI knows
     * how many there are. Written through the raw call rather than
     * v9x_write_text, which would append it to whichever file is current. */
    {
        char text[12];

        v9x_uint_text(text, (DWORD)(v9x_result_file + 1u));
        WritePrivateProfileStringA(V9X_SECTION, "ResultFiles", text,
                                   V9X_RESULT_PATH);
    }
    /* Every file, not only the current one: Windows caches profile writes and
     * a mode change at exit discards the cached tail of any of them. */
    WritePrivateProfileStringA(0, 0, 0, V9X_RESULT_PATH);
    for (index = 1u; index <= v9x_result_file; ++index) {
        v9x_result_path[V9X_RESULT_DIGIT] = (char)('0' + index + 1u);
        WritePrivateProfileStringA(0, 0, 0, v9x_result_path);
    }
}

/*
 * A stage marker that survives the process dying on the next instruction.
 *
 * Ordinary keys are cached by Windows and a crash loses the cached tail, which
 * is why the run that killed the probe on the primary chain named
 * `ChainDeviceHr` as its last key without that being where it died
 * (docs\issues\2026-09-04-a-second-d3d-device-on-the-primary-chain-kills-the-caller.md).
 * This writes one key and flushes it, so the value in the file is the last
 * stage actually reached and not the last one that happened to be flushed.
 * One key, overwritten, because the highest value is the whole answer.
 */
static void v9x_write_stage(const char *key, DWORD stage)
{
    v9x_write_uint(key, stage);
    v9x_flush_results();
}

static void v9x_write_d3d_devices(const V9X_D3D_ENUM_RESULT *result)
{
    char key[64];
    DWORD count = result->count < 8ul ? result->count : 8ul;
    DWORD index;

    v9x_write_uint("D3DDeviceCount", result->count);
    for (index = 0ul; index < count; ++index) {
        const V9X_D3D_DEVICE_DESC *hw = &result->hardware[index];
        const V9X_D3D_DEVICE_DESC *sw = &result->software[index];
        const DWORD *tri = hw->dpcTriCaps.values;

        wsprintfA(key, "D3DDevice%luDescription", index);
        v9x_write_text(key, result->description[index]);
        wsprintfA(key, "D3DDevice%luName", index);
        v9x_write_text(key, result->name[index]);
        wsprintfA(key, "D3DDevice%luGuidData1", index);
        v9x_write_uint(key, result->guid[index].Data1);
        wsprintfA(key, "D3DDevice%luHwFlags", index);
        v9x_write_uint(key, hw->dwFlags);
        wsprintfA(key, "D3DDevice%luHwColorModel", index);
        v9x_write_uint(key, hw->dcmColorModel);
        wsprintfA(key, "D3DDevice%luHwDevCaps", index);
        v9x_write_uint(key, hw->dwDevCaps);
        wsprintfA(key, "D3DDevice%luHwClipping", index);
        v9x_write_uint(key, hw->bClipping);
        wsprintfA(key, "D3DDevice%luHwTriMisc", index);
        v9x_write_uint(key, tri[1]);
        wsprintfA(key, "D3DDevice%luHwTriRaster", index);
        v9x_write_uint(key, tri[2]);
        wsprintfA(key, "D3DDevice%luHwTriZCmp", index);
        v9x_write_uint(key, tri[3]);
        wsprintfA(key, "D3DDevice%luHwTriSrcBlend", index);
        v9x_write_uint(key, tri[4]);
        wsprintfA(key, "D3DDevice%luHwTriDestBlend", index);
        v9x_write_uint(key, tri[5]);
        wsprintfA(key, "D3DDevice%luHwTriAlphaCmp", index);
        v9x_write_uint(key, tri[6]);
        wsprintfA(key, "D3DDevice%luHwTriShade", index);
        v9x_write_uint(key, tri[7]);
        wsprintfA(key, "D3DDevice%luHwTriTexture", index);
        v9x_write_uint(key, tri[8]);
        wsprintfA(key, "D3DDevice%luHwTriFilter", index);
        v9x_write_uint(key, tri[9]);
        wsprintfA(key, "D3DDevice%luHwTriBlend", index);
        v9x_write_uint(key, tri[10]);
        wsprintfA(key, "D3DDevice%luHwTriAddress", index);
        v9x_write_uint(key, tri[11]);
        wsprintfA(key, "D3DDevice%luHwRenderDepth", index);
        v9x_write_uint(key, hw->dwDeviceRenderBitDepth);
        wsprintfA(key, "D3DDevice%luHwZDepth", index);
        v9x_write_uint(key, hw->dwDeviceZBufferBitDepth);
        wsprintfA(key, "D3DDevice%luHwMaxBuffer", index);
        v9x_write_uint(key, hw->dwMaxBufferSize);
        wsprintfA(key, "D3DDevice%luHwMaxVertices", index);
        v9x_write_uint(key, hw->dwMaxVertexCount);
        wsprintfA(key, "D3DDevice%luSwFlags", index);
        v9x_write_uint(key, sw->dwFlags);
    }
}

/*
 * DirectDraw runtime-internals dump.
 *
 * An IDirectDraw interface pointer is a DDRAWI_DIRECTDRAW_INT whose second
 * field is the DDRAWI_DIRECTDRAW_LCL, whose second field is the shared
 * DDRAWI_DIRECTDRAW_GBL. Both layouts are published in the Windows 98 DDK
 * (DDRAWI.H) with byte offsets, so the fields DDHAL_SetInfo is supposed to
 * populate can be read back directly. This distinguishes "the runtime never
 * recorded the HAL" from "the runtime recorded it and then disabled it".
 */
#define V9X_GBL_FLAGS            0x004u
#define V9X_GBL_CAPS_SIZE        0x00cu
#define V9X_GBL_CAPS             0x010u
#define V9X_GBL_CAPS_VIDMEMTOTAL 0x048u
#define V9X_GBL_CAPS_ROPS7       0x08cu
#define V9X_GBL_CAPS_DDSCAPS     0x090u
#define V9X_GBL_DDCBTMP          0x170u
#define V9X_GBL_MONITORFREQ      0x18cu
#define V9X_GBL_HELCAPS          0x194u
#define V9X_GBL_VMI_PRIMARY      0x3a4u
#define V9X_GBL_VMI_WIDTH        0x3acu
#define V9X_GBL_VMI_HEIGHT       0x3b0u
#define V9X_GBL_VMI_PITCH        0x3b4u
#define V9X_GBL_VMI_NUMHEAPS     0x3ecu
#define V9X_GBL_VMI_PVMLIST      0x3f0u
#define V9X_GBL_DRIVERHANDLE     0x3f4u
#define V9X_GBL_MODEINDEX        0x3fcu
#define V9X_GBL_NUMMODES         0x40cu
#define V9X_GBL_MODEINFO         0x410u
#define V9X_GBL_DRIVERNAME       0x438u
#define V9X_GBL_PDEVICE          0x460u
#define V9X_GBL_HINSTANCE        0x46cu
#define V9X_GBL_D3DGLOBAL        0x478u
#define V9X_GBL_BOTHCAPS         0x484u
#define V9X_GBL_SIZE             0x608u

/* DDHAL_CALLBACKS: the driver-supplied tables first, then the resolved HAL
 * tables, then the HEL tables. dwFlags is the second DWORD of each. */
#define V9X_CB_DRV_DD_FLAGS      0x004u
#define V9X_CB_DRV_SURF_FLAGS    0x034u
#define V9X_CB_HAL_DD_FLAGS      0x088u
#define V9X_CB_HAL_SURF_FLAGS    0x0b8u
#define V9X_CB_HEL_DD_FLAGS      0x10cu
#define V9X_CB_SIZE              0x140u

#define V9X_DDRAWI_NOHARDWARE    0x00000100ul
#define V9X_DDRAWI_DISPLAYDRV    0x00000020ul

static DWORD v9x_peek(const BYTE *base, unsigned offset)
{
    return *(const DWORD *)(base + offset);
}

static void v9x_write_field(const char *key, const BYTE *base,
                            unsigned offset)
{
    char text[11];

    v9x_hex_text(text, v9x_peek(base, offset));
    v9x_write_text(key, text);
}

/* One INI line per 8 DWORDs so an unexpected runtime layout can still be
 * decoded on the host without another guest round. */
static void v9x_write_raw(const char *prefix, const BYTE *base,
                          unsigned offset, unsigned dwords)
{
    char key[32];
    char line[128];
    char cell[11];
    unsigned index;
    unsigned column;
    unsigned length;
    unsigned copy;

    for (index = 0u; index < dwords; index += 8u) {
        wsprintfA(key, "%s%04X", prefix, offset + index * 4u);
        length = 0u;
        for (column = 0u; column < 8u && index + column < dwords; ++column) {
            v9x_hex_text(cell, v9x_peek(base, offset + (index + column) * 4u));
            if (length != 0u) {
                line[length++] = ' ';
            }
            for (copy = 2u; cell[copy] != '\0'; ++copy) {
                line[length++] = cell[copy];
            }
        }
        line[length] = '\0';
        v9x_write_text(key, line);
    }
}

/* Compose "<prefix><suffix>" into an INI key. Defined below; used by the
 * globals dump above it. */
static void v9x_compose_key(char *key, const char *prefix,
                            const char *suffix);

static void v9x_write_ddraw_globals(struct v9x_dd *ddraw)
{
    const BYTE *object = (const BYTE *)ddraw;
    const BYTE *lcl;
    const BYTE *gbl;
    const BYTE *callbacks;
    char name[16];
    unsigned index;

    if (ddraw == 0 || IsBadReadPtr(object, 8u)) {
        v9x_write_text("GblState", "no-object");
        return;
    }
    lcl = (const BYTE *)v9x_peek(object, 4u);
    if (lcl == 0 || IsBadReadPtr(lcl, 8u)) {
        v9x_write_text("GblState", "no-local");
        return;
    }
    gbl = (const BYTE *)v9x_peek(lcl, 4u);
    if (gbl == 0 || IsBadReadPtr(gbl, V9X_GBL_SIZE)) {
        v9x_write_text("GblState", "no-global");
        return;
    }
    v9x_write_text("GblState", "ok");

    v9x_write_field("GblFlags", gbl, V9X_GBL_FLAGS);
    v9x_write_uint("GblNoHardware",
                   (v9x_peek(gbl, V9X_GBL_FLAGS) & V9X_DDRAWI_NOHARDWARE)
                       != 0ul ? 1ul : 0ul);
    v9x_write_uint("GblDisplayDrv",
                   (v9x_peek(gbl, V9X_GBL_FLAGS) & V9X_DDRAWI_DISPLAYDRV)
                       != 0ul ? 1ul : 0ul);
    v9x_write_field("GblCapsSize", gbl, V9X_GBL_CAPS_SIZE);
    v9x_write_field("GblHalCaps", gbl, V9X_GBL_CAPS);
    v9x_write_field("GblHalDdsCaps", gbl, V9X_GBL_CAPS_DDSCAPS);
    v9x_write_field("GblHalRops7", gbl, V9X_GBL_CAPS_ROPS7);
    v9x_write_field("GblHalVidMemTotal", gbl, V9X_GBL_CAPS_VIDMEMTOTAL);
    v9x_write_field("GblHelCaps", gbl, V9X_GBL_HELCAPS);
    v9x_write_field("GblBothCaps", gbl, V9X_GBL_BOTHCAPS);
    v9x_write_field("GblMonitorFreq", gbl, V9X_GBL_MONITORFREQ);
    v9x_write_field("GblPrimary", gbl, V9X_GBL_VMI_PRIMARY);
    v9x_write_field("GblDisplayWidth", gbl, V9X_GBL_VMI_WIDTH);
    v9x_write_field("GblDisplayHeight", gbl, V9X_GBL_VMI_HEIGHT);
    v9x_write_field("GblDisplayPitch", gbl, V9X_GBL_VMI_PITCH);
    v9x_write_field("GblNumHeaps", gbl, V9X_GBL_VMI_NUMHEAPS);
    v9x_write_field("GblPvmList", gbl, V9X_GBL_VMI_PVMLIST);
    v9x_write_field("GblDriverHandle", gbl, V9X_GBL_DRIVERHANDLE);
    v9x_write_field("GblModeIndex", gbl, V9X_GBL_MODEINDEX);
    v9x_write_field("GblNumModes", gbl, V9X_GBL_NUMMODES);
    v9x_write_field("GblModeInfo", gbl, V9X_GBL_MODEINFO);
    /*
     * Dump the mode table DirectDraw actually holds. The driver publishes its
     * list through DDHALINFO, but EnumDisplayModes reports fewer entries than
     * the driver offers, so it matters whether a missing mode never reached
     * DirectDraw or reached it and was filtered afterwards.
     */
    {
        const BYTE *modes = (const BYTE *)v9x_peek(gbl, V9X_GBL_MODEINFO);
        DWORD count = v9x_peek(gbl, V9X_GBL_NUMMODES);
        DWORD index;

        if (count > 24ul) {
            count = 24ul;
        }
        for (index = 0ul; modes != 0 && index < count; ++index) {
            const BYTE *entry = modes + index * 36ul;
            char key[32];
            char index_text[12];
            char base[32];
            int end;

            if (IsBadReadPtr(entry, 36u)) {
                break;
            }
            v9x_uint_text(index_text, index);
            v9x_compose_key(base, "GblMode", index_text);
            for (end = 0; base[end] != '\0'; ++end) {
                key[end] = base[end];
            }
            key[end + 1] = '\0';
            key[end] = 'W';
            v9x_write_uint(key, *(const DWORD *)(entry + 0));
            key[end] = 'H';
            v9x_write_uint(key, *(const DWORD *)(entry + 4));
            key[end] = 'B';
            v9x_write_uint(key, *(const DWORD *)(entry + 12));
        }
    }
    v9x_write_field("GblPDevice", gbl, V9X_GBL_PDEVICE);
    v9x_write_field("GblHInstance", gbl, V9X_GBL_HINSTANCE);
    v9x_write_field("GblD3DGlobal", gbl, V9X_GBL_D3DGLOBAL);

    for (index = 0u; index < sizeof(name) - 1u; ++index) {
        name[index] = (char)gbl[V9X_GBL_DRIVERNAME + index];
        if (name[index] == '\0') {
            break;
        }
    }
    name[sizeof(name) - 1u] = '\0';
    v9x_write_text("GblDriverName", name);

    callbacks = (const BYTE *)v9x_peek(gbl, V9X_GBL_DDCBTMP);
    v9x_write_field("GblDDCBtmp", gbl, V9X_GBL_DDCBTMP);
    if (callbacks == 0 || IsBadReadPtr(callbacks, V9X_CB_SIZE)) {
        v9x_write_text("GblCallbackState", "unreadable");
        return;
    }
    v9x_write_text("GblCallbackState", "ok");
    v9x_write_field("CbDrvDdFlags", callbacks, V9X_CB_DRV_DD_FLAGS);
    v9x_write_field("CbDrvSurfFlags", callbacks, V9X_CB_DRV_SURF_FLAGS);
    v9x_write_field("CbHalDdFlags", callbacks, V9X_CB_HAL_DD_FLAGS);
    v9x_write_field("CbHalSurfFlags", callbacks, V9X_CB_HAL_SURF_FLAGS);
    v9x_write_field("CbHelDdFlags", callbacks, V9X_CB_HEL_DD_FLAGS);

    /* Raw windows so a layout surprise is still decodable on the host. */
    v9x_write_raw("GblRaw", gbl, 0x000u, 8u);
    v9x_write_raw("GblRaw", gbl, 0x140u, 24u);
    v9x_write_raw("GblRaw", gbl, 0x3a0u, 32u);
    v9x_write_raw("GblRaw", gbl, 0x440u, 24u);
    v9x_write_raw("CbRaw", callbacks, 0x000u, 8u);
    v9x_write_raw("CbRaw", callbacks, 0x080u, 16u);
}

/*
 * Palettized presentation at one resolution, the path Doom95 uses.
 *
 * Doom asks DirectDraw for a low-resolution palettized mode, attaches a
 * 256-entry palette and writes one index byte per pixel. If the driver hands
 * back a 16-bpp primary instead, those index bytes are read as half as many
 * RGB565 pixels: the picture ends up half as wide with garbage colours,
 * which is what the guest showed. Recording the depth and pitch actually
 * delivered, plus a known index read back through both the surface and the
 * GDI screen DC, separates a depth failure from a palette failure and shows
 * which resolutions survive the round trip.
 */
static void v9x_pal8_mode_test(struct v9x_dd *ddraw, const char *prefix,
                               DWORD width, DWORD height);

/* Dump every mode DirectDraw enumerates, so a resolution the driver never
 * published can be told apart from one it published and mis-programmed. */
static void v9x_enum_modes(struct v9x_dd *ddraw);


/* Compose "<prefix><suffix>" into an INI key. */
static void v9x_compose_key(char *key, const char *prefix, const char *suffix)
{
    int offset = 0;
    int index;

    for (index = 0; prefix[index] != '\0'; ++index) {
        key[offset++] = prefix[index];
    }
    for (index = 0; suffix[index] != '\0'; ++index) {
        key[offset++] = suffix[index];
    }
    key[offset] = '\0';
}

static void v9x_write_mode(const char *prefix,
                           const V9X_DDSURFACEDESC *desc)
{
    char key[32];
    int offset = 0;
    int index;

    for (index = 0; prefix[index] != '\0'; ++index) {
        key[offset++] = prefix[index];
    }
    key[offset] = 'W';
    key[offset + 1] = '\0';
    v9x_write_uint(key, desc->dwWidth);
    key[offset] = 'H';
    v9x_write_uint(key, desc->dwHeight);
    key[offset] = 'B';
    key[offset + 1] = 'p';
    key[offset + 2] = 'p';
    key[offset + 3] = '\0';
    v9x_write_uint(key, desc->ddpfPixelFormat.dwRGBBitCount);
}

static DWORD v9x_enum_mode_count;

static HRESULT __stdcall v9x_enum_mode_callback(V9X_DDSURFACEDESC *desc,
                                                void *context)
{
    char key[32];
    char index_text[12];

    (void)context;
    if (v9x_enum_mode_count < 32ul) {
        v9x_uint_text(index_text, v9x_enum_mode_count);
        v9x_compose_key(key, "EnumMode", index_text);
        v9x_write_mode(key, desc);
    }
    ++v9x_enum_mode_count;
    return 1l;
}

static void v9x_enum_modes(struct v9x_dd *ddraw)
{
    DEVMODEA device_mode;
    DWORD index;
    DWORD written = 0ul;

    v9x_enum_mode_count = 0ul;
    ddraw->vtbl->EnumDisplayModes(ddraw, 0ul, 0,
                                  0, (void *)v9x_enum_mode_callback);
    v9x_write_uint("EnumModeCount", v9x_enum_mode_count);

    /*
     * GDI's own list, for comparison. DirectDraw builds its mode list from
     * the driver's DDHALINFO, but only publishes the entries GDI will also
     * accept, so a mode present here and missing above is being filtered by
     * DirectDraw rather than never offered by the driver.
     */
    for (index = 0ul; index < 64ul; ++index) {
        char key[32];
        char index_text[12];

        v9x_zero(&device_mode, sizeof(device_mode));
        device_mode.dmSize = sizeof(device_mode);
        if (!EnumDisplaySettingsA(0, index, &device_mode)) {
            break;
        }
        if (written < 32ul) {
            char base[32];
            int end;

            v9x_uint_text(index_text, written);
            v9x_compose_key(base, "GdiMode", index_text);
            for (end = 0; base[end] != '\0'; ++end) {
                key[end] = base[end];
            }
            key[end + 1] = '\0';
            key[end] = 'W';
            v9x_write_uint(key, device_mode.dmPelsWidth);
            key[end] = 'H';
            v9x_write_uint(key, device_mode.dmPelsHeight);
            key[end] = 'B';
            v9x_write_uint(key, device_mode.dmBitsPerPel);
        }
        ++written;
    }
    v9x_write_uint("GdiModeCount", written);
}

static void v9x_pal8_mode_test(struct v9x_dd *ddraw, const char *prefix,
                               DWORD width, DWORD height)
{
    V9X_DDSURFACEDESC desc;
    struct v9x_dds *primary = 0;
    V9X_DDPAL *palette = 0;
    PALETTEENTRY entries[256];
    char key[40];
    HRESULT hr;
    unsigned index;
    unsigned probe_x = (unsigned)(width / 4ul);
    unsigned probe_y = (unsigned)(height / 4ul);

    v9x_compose_key(key, prefix, "SetModeHr");
    hr = ddraw->vtbl->SetDisplayMode(ddraw, width, height, 8ul);
    v9x_write_hresult(key, hr);
    if (hr != 0) {
        return;
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (ddraw->vtbl->GetDisplayMode(ddraw, &desc) == 0) {
        v9x_compose_key(key, prefix, "Mode");
        v9x_write_mode(key, &desc);
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_PRIMARYSURFACE;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &primary, 0);
    v9x_compose_key(key, prefix, "PrimaryHr");
    v9x_write_hresult(key, hr);
    if (hr != 0) {
        return;
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (primary->vtbl->GetSurfaceDesc(primary, &desc) == 0) {
        v9x_compose_key(key, prefix, "Primary");
        v9x_write_mode(key, &desc);
        v9x_compose_key(key, prefix, "PrimaryPitch");
        v9x_write_uint(key, (DWORD)desc.lPitch);
    }

    /* A ramp with a distinctive entry at index 40: pure blue. */
    for (index = 0u; index < 256u; ++index) {
        entries[index].peRed = (BYTE)index;
        entries[index].peGreen = (BYTE)(255u - index);
        entries[index].peBlue = (BYTE)((index * 3u) & 0xFFu);
        entries[index].peFlags = 0u;
    }
    entries[40].peRed = 0u;
    entries[40].peGreen = 0u;
    entries[40].peBlue = 255u;

    hr = ddraw->vtbl->CreatePalette(ddraw,
                                    V9X_DDPCAPS_8BIT | V9X_DDPCAPS_ALLOW256,
                                    entries, (void **)&palette, 0);
    v9x_compose_key(key, prefix, "CreatePaletteHr");
    v9x_write_hresult(key, hr);
    if (hr == 0) {
        hr = primary->vtbl->SetPalette(primary, palette);
        v9x_compose_key(key, prefix, "SetPaletteHr");
        v9x_write_hresult(key, hr);
    }

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = primary->vtbl->Lock(primary, 0, &desc, V9X_DDLOCK_WAIT, 0);
    v9x_compose_key(key, prefix, "LockHr");
    v9x_write_hresult(key, hr);
    if (hr == 0 && desc.lpSurface != 0) {
        BYTE FAR *base = (BYTE FAR *)desc.lpSurface;
        unsigned y;

        for (y = probe_y; y < probe_y + 40u; ++y) {
            BYTE FAR *row = base + y * (DWORD)desc.lPitch;
            unsigned x;

            for (x = probe_x; x < probe_x + 40u; ++x) {
                row[x] = 40u;
            }
        }
        primary->vtbl->Unlock(primary, desc.lpSurface);

        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        if (primary->vtbl->Lock(primary, 0, &desc, V9X_DDLOCK_WAIT, 0) == 0) {
            BYTE FAR *row = (BYTE FAR *)desc.lpSurface +
                            (DWORD)(probe_y + 10u) * (DWORD)desc.lPitch;

            v9x_compose_key(key, prefix, "ReadIndex");
            v9x_write_uint(key, (DWORD)row[probe_x + 10u]);
            primary->vtbl->Unlock(primary, desc.lpSurface);
        }
    }

    {
        HDC screen = GetDC(0);

        v9x_compose_key(key, prefix, "ScreenBpp");
        v9x_write_uint(key, (DWORD)GetDeviceCaps(screen, BITSPIXEL));
        v9x_compose_key(key, prefix, "ScreenW");
        v9x_write_uint(key, (DWORD)GetDeviceCaps(screen, HORZRES));
        v9x_compose_key(key, prefix, "ScreenH");
        v9x_write_uint(key, (DWORD)GetDeviceCaps(screen, VERTRES));
        v9x_compose_key(key, prefix, "ScreenPixel");
        v9x_write_uint(key, (DWORD)GetPixel(screen, (int)(probe_x + 10u),
                                            (int)(probe_y + 10u)));
        ReleaseDC(0, screen);
    }

    if (palette != 0) {
        palette->vtbl->Release(palette);
    }
    primary->vtbl->Release(primary);

    /*
     * A flip chain in the same mode, and the back buffer's pitch: it is
     * scanned out after a flip, so it must be the primary's. SpongeBob
     * (Operation Krabby Patty) on the GeForce 9500 GT wrote its frames at
     * a 768-byte pitch into 640x480x8 pages scanned at 640
     * (docs\issues\2026-12-01-g96-spongebob-768-pitch.md).
     */
    {
        struct v9x_dds *chain = 0;
        struct v9x_dds *back = 0;
        V9X_DDSCAPS caps;

        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_BACKBUFFERCOUNT;
        desc.ddsCaps.dwCaps = V9X_DDSCAPS_PRIMARYSURFACE | V9X_DDSCAPS_FLIP |
                              V9X_DDSCAPS_COMPLEX;
        desc.dwBackBufferCount = 1ul;
        hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &chain, 0);
        v9x_compose_key(key, prefix, "ChainHr");
        v9x_write_hresult(key, hr);
        if (hr != 0) {
            return;
        }
        caps.dwCaps = V9X_DDSCAPS_BACKBUFFER;
        if (chain->vtbl->GetAttachedSurface(chain, &caps, &back) == 0) {
            v9x_zero(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            if (back->vtbl->GetSurfaceDesc(back, &desc) == 0) {
                v9x_compose_key(key, prefix, "BackPitch");
                v9x_write_uint(key, (DWORD)desc.lPitch);
            }
            v9x_zero(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            if (back->vtbl->Lock(back, 0, &desc, V9X_DDLOCK_WAIT, 0) == 0) {
                v9x_compose_key(key, prefix, "BackLockPitch");
                v9x_write_uint(key, (DWORD)desc.lPitch);
                back->vtbl->Unlock(back, desc.lpSurface);
            }
            back->vtbl->Release(back);
        }
        chain->vtbl->Release(chain);
    }
}

/*
 * A solid fill with a white row every 32nd row, for the /reuse probe: a
 * plane stride that differs from the surface pitch turns those rows into
 * a slant or changes their spacing, which a solid colour cannot show.
 */
static HRESULT v9x_fill_surface_marked(struct v9x_dds *surface, DWORD pattern)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;
    DWORD y;
    DWORD x;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return hr;
    }
    row = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        DWORD FAR *pixels = (DWORD FAR *)row;
        DWORD value = (y % 32ul) == 0ul ? 0xfffffffful : pattern;

        for (x = 0ul; x < (DWORD)desc.lPitch / 4ul; ++x) {
            pixels[x] = value;
        }
        row += desc.lPitch;
    }
    return surface->vtbl->Unlock(surface, 0);
}

/* A solid fill that reports its Lock result and, through first_write_ms,
 * the time at which the first pixel was written - the moment the /reuse
 * probe actually touches the retired buffer, Lock latency included. */
static HRESULT v9x_fill_surface_timed(struct v9x_dds *surface, DWORD pattern,
                                      DWORD *first_write_ms)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    DWORD FAR *pixels;
    DWORD count;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return hr;
    }
    *first_write_ms = v9x_time();
    pixels = (DWORD FAR *)desc.lpSurface;
    count = ((DWORD)desc.lPitch * desc.dwHeight) / 4ul;
    while (count-- != 0ul) {
        *pixels++ = pattern;
    }
    return surface->vtbl->Unlock(surface, 0);
}

/* The surface's linear address, pitch and height, so the reuse probe's
 * result says how far apart the two buffers are and whether pitch x height
 * reaches the other one. */
static void v9x_write_reuse_surface(const char *prefix, struct v9x_dds *surface)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    char key[40];

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        v9x_compose_key(key, prefix, "LockHr");
        v9x_write_hresult(key, hr);
        return;
    }
    v9x_compose_key(key, prefix, "Address");
    v9x_write_uint(key, (DWORD)desc.lpSurface);
    v9x_compose_key(key, prefix, "Pitch");
    v9x_write_uint(key, (DWORD)desc.lPitch);
    v9x_compose_key(key, prefix, "Height");
    v9x_write_uint(key, desc.dwHeight);
    surface->vtbl->Unlock(surface, 0);
}

static void v9x_fill_surface(struct v9x_dds *surface, DWORD pattern)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    DWORD FAR *pixels;
    DWORD count;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return;
    }
    pixels = (DWORD *)desc.lpSurface;
    count = ((DWORD)desc.lPitch * desc.dwHeight) / 4ul;
    while (count-- != 0ul) {
        *pixels++ = pattern;
    }
    surface->vtbl->Unlock(surface, 0);
}

/*
 * One 16-bit texel over the surface's own width, row by row.
 *
 * v9x_fill_surface writes lPitch * height bytes in one run, which is the
 * surface's memory on a heap surface and NOT on a Gen3 mip level: there the
 * levels share one pitch, level 2 sits beside level 1, and a run through
 * level 2's row padding lands in level 1. The netbook's first ladder read
 * level 1 as blue for exactly that reason (2026-09-25). A chain level is
 * filled with this.
 */
static void v9x_fill_surface_rows(struct v9x_dds *surface, WORD texel_value)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;
    DWORD y;
    DWORD x;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return;
    }
    row = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        WORD FAR *texel = (WORD FAR *)row;

        for (x = 0ul; x < desc.dwWidth; ++x) {
            texel[x] = texel_value;
        }
        row += desc.lPitch;
    }
    surface->vtbl->Unlock(surface, 0);
}

/*
 * Left half of every row one 16-bit texel, right half another. A solid fill
 * cannot tell a sampler that reads the right texture from one that reads it
 * with the wrong stride, size or level - every texel is the same - and that
 * is exactly what the large-texture rungs need to tell apart.
 */
static void v9x_fill_surface_halves(struct v9x_dds *surface, WORD left,
                                    WORD right)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;
    DWORD y;
    DWORD x;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return;
    }
    row = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        WORD FAR *texel = (WORD FAR *)row;

        for (x = 0ul; x < desc.dwWidth; ++x) {
            texel[x] = x < desc.dwWidth / 2ul ? left : right;
        }
        row += desc.lPitch;
    }
    surface->vtbl->Unlock(surface, 0);
}

/* The same halves at 32 bits a texel, for the ARGB8888 and XRGB8888
 * textures the HD 4600 takes since 2026-10-20. */
static void v9x_fill_surface_halves32(struct v9x_dds *surface, DWORD left,
                                      DWORD right)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;
    DWORD y;
    DWORD x;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return;
    }
    row = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        DWORD FAR *texel = (DWORD FAR *)row;

        for (x = 0ul; x < desc.dwWidth; ++x) {
            texel[x] = x < desc.dwWidth / 2ul ? left : right;
        }
        row += desc.lPitch;
    }
    surface->vtbl->Unlock(surface, 0);
}

/*
 * An ARGB4444 texture of one colour whose alpha ramps across it, 0 at the left
 * edge and 15 at the right.
 *
 * This is what a sprite is, and it is the one thing the alpha rungs have never
 * built: they all hold alpha constant over a draw and vary it between draws.
 * A ramp puts every alpha value inside one triangle, interpolated by the
 * sampler rather than set by a render state.
 */
static void v9x_fill_surface_alpha_ramp(struct v9x_dds *surface, WORD colour)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;
    DWORD y;
    DWORD x;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return;
    }
    row = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        WORD FAR *texel = (WORD FAR *)row;

        for (x = 0ul; x < desc.dwWidth; ++x) {
            DWORD alpha = desc.dwWidth > 1ul
                ? (x * 15ul) / (desc.dwWidth - 1ul)
                : 15ul;

            texel[x] = (WORD)(((alpha & 0x0ful) << 12) | colour);
        }
        row += desc.lPitch;
    }
    surface->vtbl->Unlock(surface, 0);
}

/*
 * Every render state a rung may leave behind, put back to what Direct3D
 * starts a device with. Called at the start of each rung group and of each
 * matrix cell, so a key means one draw under one known state. Before this
 * existed, the first probe run after a reboot twice read rungs as undrawn
 * that the next run read correctly - a texture handle or a blend left on by
 * the previous rung, landing on whichever rung followed. Depth state is
 * left alone: the depth ladders own it and reset it themselves.
 */
static void v9x_probe_reset_state(struct v9x_d3d_device2 *device,
                                  V9X_D3DTLVERTEX *triangle)
{
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_TEXTUREMAPBLEND, V9X_D3DTBLEND_MODULATE);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_SRCBLEND, V9X_D3DBLEND_ONE_F);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_DESTBLEND, V9X_D3DBLEND_ZERO_F);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_TEXTUREMIN, V9X_D3DFILTER_NEAREST);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_TEXTUREMAG, V9X_D3DFILTER_NEAREST);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_TEXTUREADDRESS, V9X_D3DTADDRESS_WRAP_R);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_COLORKEYENABLE_R, 0ul);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_FOGENABLE, 0ul);
    (void)device->vtbl->SetRenderState(device,
        V9X_D3DRENDERSTATE_CULLMODE, V9X_D3DCULL_CCW);
    triangle[0].color = 0xffffffff; triangle[0].specular = 0ul;
    triangle[1].color = 0xffffffff; triangle[1].specular = 0ul;
    triangle[2].color = 0xffffffff; triangle[2].specular = 0ul;
    triangle[0].tu = 0.125f; triangle[0].tv = 0.125f;
    triangle[1].tu = 0.875f; triangle[1].tv = 0.125f;
    triangle[2].tu = 0.125f; triangle[2].tv = 0.875f;
}

/* Key names for the matrix are assembled, not listed: there are many. */
static void v9x_probe_cat(char *dest, const char *src)
{
    while (*dest != 0) ++dest;
    while (*src != 0) *dest++ = *src++;
    *dest = 0;
}

/*
 * The driver's counters, through the display driver's DCI escape - the same
 * route V9XTRACE uses, with a compact struct (probe_counts.h) instead of the
 * full snapshot. Returns 0, with the struct zeroed, on any driver that does
 * not answer: a vendor driver, or ours before the escape existed. The probe
 * then still runs; it just cannot say what the driver did during a cell.
 */
#define V9X_PROBE_QUERYESCSUPPORT 8u
#define V9X_PROBE_DCICOMMAND      3075u
#define V9X_PROBE_DD_VERSION      0x00000200ul

typedef struct v9x_probe_dcicmd {
    DWORD dwCommand;
    DWORD dwParam1;
    DWORD dwParam2;
    DWORD dwVersion;
    DWORD dwReserved;
} V9X_PROBE_DCICMD;

static int v9x_probe_counts(V9X_PROBE_COUNTS *counts)
{
    HDC screen;
    V9X_PROBE_DCICMD command;
    int result;

    v9x_zero(counts, sizeof(*counts));
    screen = GetDC(0);
    if (screen == 0) {
        return 0;
    }
    command.dwCommand = V9X_DDGETCOUNTS;
    command.dwParam1 = 0ul;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_PROBE_DD_VERSION;
    command.dwReserved = 0ul;
    result = ExtEscape(screen, V9X_PROBE_DCICOMMAND, sizeof(command),
                       (LPCSTR)&command, sizeof(*counts), (LPSTR)counts);
    ReleaseDC(0, screen);
    if (result <= 0 || counts->dwSize == 0ul) {
        v9x_zero(counts, sizeof(*counts));
        return 0;
    }
    return 1;
}

/*
 * What the driver did between two counter reads, written beside a cell only
 * when something happened: a key that is absent means "nothing", which keeps
 * the result file readable across hundreds of cells.
 */
static void v9x_probe_write_deltas(const char *prefix,
                                   const V9X_PROBE_COUNTS *before,
                                   const V9X_PROBE_COUNTS *after)
{
    char key[80];

    if (after->texture_refused != before->texture_refused) {
        key[0] = 0; v9x_probe_cat(key, prefix); v9x_probe_cat(key, "_Dref");
        v9x_write_uint(key, after->texture_refused - before->texture_refused);
    }
    if (after->blend_skipped != before->blend_skipped) {
        key[0] = 0; v9x_probe_cat(key, prefix); v9x_probe_cat(key, "_Dskip");
        v9x_write_uint(key, after->blend_skipped - before->blend_skipped);
    }
    if (after->engine_resets != before->engine_resets ||
        after->engine_idle_timeouts != before->engine_idle_timeouts ||
        after->engine_fifo_timeouts != before->engine_fifo_timeouts) {
        key[0] = 0; v9x_probe_cat(key, prefix); v9x_probe_cat(key, "_Dfault");
        v9x_write_uint(key,
            (after->engine_resets - before->engine_resets) +
            (after->engine_idle_timeouts - before->engine_idle_timeouts) +
            (after->engine_fifo_timeouts - before->engine_fifo_timeouts));
    }
    if (after->done_missing != before->done_missing) {
        key[0] = 0; v9x_probe_cat(key, prefix); v9x_probe_cat(key, "_Dmiss");
        v9x_write_uint(key, after->done_missing - before->done_missing);
    }
}


static DWORD v9x_time_surface_fill(struct v9x_dds *surface)
{
    DWORD started;

    v9x_fill_surface(surface, 0x18e318e3ul);
    started = v9x_time();
    v9x_fill_surface(surface, 0x07e007e0ul);
    return v9x_time() - started;
}

static HRESULT v9x_hardware_fill(struct v9x_dds *surface, DWORD color,
                                 DWORD *elapsed, HRESULT *done_result)
{
    V9X_DDBLTFX fx;
    HRESULT hr;
    DWORD started;

    v9x_zero(&fx, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = color;
    started = v9x_time();
    hr = surface->vtbl->Blt(surface, 0, 0, 0,
                            V9X_DDBLT_COLORFILL | V9X_DDBLT_WAIT, &fx);
    if (hr == 0) {
        do {
            *done_result = surface->vtbl->GetBltStatus(
                surface, V9X_DDGBS_ISBLTDONE);
        } while (*done_result == (HRESULT)V9X_DDERR_WASSTILLDRAWING &&
                 v9x_time() - started < 2000ul);
    } else {
        *done_result = hr;
    }
    *elapsed = v9x_time() - started;
    return hr;
}

/*
 * Read one 16-bit word out of a depth surface.
 *
 * Not v9x_surface_pixel16_equals, which gates on
 * ddpfPixelFormat.dwRGBBitCount == 16: a Z buffer's format is a depth format
 * and carries no RGB bit count, so that check refuses every depth surface and
 * the test would report a failure that is really a wrong reader.
 *
 * Returns non-zero when the word was read, and writes it to value_out.
 */
static int v9x_depth_word_at(struct v9x_dds *surface, DWORD x, DWORD y,
                             WORD *value_out)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return 0;
    }
    if (desc.lpSurface == 0 || desc.lPitch <= 0l ||
        x >= desc.dwWidth || y >= desc.dwHeight) {
        surface->vtbl->Unlock(surface, 0);
        return 0;
    }
    row = (BYTE FAR *)desc.lpSurface + y * (DWORD)desc.lPitch;
    *value_out = *(WORD FAR *)(row + x * 2ul);
    surface->vtbl->Unlock(surface, 0);
    return 1;
}

/*
 * Store one 16-bit word through the application's DirectDraw mapping.
 *
 * Lock is deliberately part of this helper.  It is the public transition
 * which makes the HAL drain whichever render engine last owned the surface;
 * writing through a pointer saved by an earlier Lock would skip the very
 * ordering contract the mixed-engine rung is meant to measure.
 */
static HRESULT v9x_surface_store16(struct v9x_dds *surface,
                                   DWORD x, DWORD y, WORD value)
{
    V9X_DDSURFACEDESC desc;
    HRESULT hr;
    BYTE FAR *row;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return hr;
    }
    if (desc.lpSurface == 0 || desc.lPitch <= 0l ||
        x >= desc.dwWidth || y >= desc.dwHeight) {
        surface->vtbl->Unlock(surface, 0);
        return (HRESULT)0x80004005ul;
    }
    row = (BYTE FAR *)desc.lpSurface + y * (DWORD)desc.lPitch;
    ((WORD FAR *)row)[x] = value;
    return surface->vtbl->Unlock(surface, 0);
}

/*
 * DDBLT_DEPTHFILL, verified by reading the depth words back.
 *
 * Two different values, in sequence, and both are checked. One fill cannot
 * distinguish "the driver wrote the value" from "the surface already held it"
 * - freshly allocated video memory is whatever the last owner left, and a
 * single-value test passes by accident often enough to be worthless. The
 * second fill has to change what the first one wrote.
 *
 * Two positions, because a fill that writes only the first word or only the
 * first row is a real failure mode of a rectangle blit with the wrong pitch
 * or the wrong height, and reading (0,0) alone cannot see it.
 */
static void v9x_probe_depth_fill(struct v9x_dds *z_surface)
{
    static const WORD first = 0x1234u;
    static const WORD second = 0xabcdu;
    V9X_DDBLTFX fx;
    HRESULT hr;
    WORD origin = 0u;
    WORD corner = 0u;
    int read_ok;
    int ok = 0;

    v9x_zero(&fx, sizeof(fx));
    fx.dwSize = sizeof(fx);
    /* The union DDBLTFX shares between dwFillColor, dwFillDepth and
     * dwFillPixel; this member is the depth one here. */
    fx.dwFillColor = (DWORD)first;
    hr = z_surface->vtbl->Blt(z_surface, 0, 0, 0,
                              V9X_DDBLT_DEPTHFILL | V9X_DDBLT_WAIT, &fx);
    v9x_write_hresult("ZDepthFillHr", hr);
    if (hr == 0) {
        read_ok = v9x_depth_word_at(z_surface, 0ul, 0ul, &origin);
        v9x_write_uint("ZDepthFillRaw", read_ok ? (DWORD)origin : 0xfffful);

        if (read_ok && origin == first) {
            fx.dwFillColor = (DWORD)second;
            hr = z_surface->vtbl->Blt(z_surface, 0, 0, 0,
                                      V9X_DDBLT_DEPTHFILL | V9X_DDBLT_WAIT,
                                      &fx);
            v9x_write_hresult("ZDepthFill2Hr", hr);
            if (hr == 0 &&
                v9x_depth_word_at(z_surface, 0ul, 0ul, &origin) &&
                v9x_depth_word_at(z_surface, 63ul, 63ul, &corner)) {
                v9x_write_uint("ZDepthFill2Raw", (DWORD)origin);
                v9x_write_uint("ZDepthFillCornerRaw", (DWORD)corner);
                ok = origin == second && corner == second;
            }
        }
    }
    v9x_write_uint("ZDepthFillOk", ok ? 1ul : 0ul);
}

/*
 * Clear a depth surface, the way an application does.
 *
 * Through DDBLT_DEPTHFILL, which this driver serves and advertises with
 * DDCAPS_BLTDEPTHFILL (docs\decisions\2026-08-30-ddblt-depthfill.md), so the
 * clear is one engine fill rather than a CPU pass over the aperture - and,
 * far more important to this file, so that a rung measuring a draw is not
 * measuring an uncleared depth buffer instead.
 *
 * That is not hypothetical. Three rungs attached a Z surface, cleared
 * nothing, and sent sz = 0 on every vertex; attaching a Z is what turns
 * testing on, at D3DCMP_LESS with writing on, so the first draw lost against
 * whatever the last owner of that video memory had left and every later one
 * lost against the zero the first had written. Two records called the result
 * a driver defect
 * (docs\decisions\2026-09-10-the-render-target-switch-and-the-uncleared-depth-buffer.md).
 *
 * 0xFFFF is the far plane: every fragment a LESS test can carry passes
 * against it.
 */
#define V9X_PROBE_DEPTH_FAR 0xfffful

static HRESULT v9x_probe_clear_depth(struct v9x_dds *z_surface)
{
    V9X_DDBLTFX fx;

    if (z_surface == 0) {
        return (HRESULT)0x80004005ul;
    }
    v9x_zero(&fx, sizeof(fx));
    fx.dwSize = sizeof(fx);
    /* The member DDBLTFX unions between dwFillColor, dwFillDepth and
     * dwFillPixel; it is the depth one under DDBLT_DEPTHFILL. */
    fx.dwFillColor = V9X_PROBE_DEPTH_FAR;
    return z_surface->vtbl->Blt(z_surface, 0, 0, 0,
                                V9X_DDBLT_DEPTHFILL | V9X_DDBLT_WAIT, &fx);
}

/*
 * Where a rung's two draws sit in depth: the wall halfway into the range and
 * the sprite in front of it.
 *
 * Both were 0.0 - the near plane - which made every rung's second draw fail
 * the test its first draw had just written, and made the first fail too on a
 * buffer that happened to hold zeros. A wall behind and a sprite in front is
 * what an application does, and it exercises the test rather than degenerating
 * it: the sprite has to pass LESS against a value the wall put there.
 */
#define V9X_PROBE_SZ_WALL   0.5f
#define V9X_PROBE_SZ_SPRITE 0.25f

static int v9x_surface_pixel16_equals(struct v9x_dds *surface,
                                      DWORD x, DWORD y, WORD expected)
{
    V9X_DDSURFACEDESC desc;
    BYTE FAR *row;
    WORD value;
    HRESULT hr;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0);
    if (hr != 0) {
        return 0;
    }
    if (desc.lpSurface == 0 ||
        desc.ddpfPixelFormat.dwRGBBitCount != 16ul ||
        x >= desc.dwWidth || y >= desc.dwHeight) {
        surface->vtbl->Unlock(surface, 0);
        return 0;
    }
    row = (BYTE FAR *)desc.lpSurface + y * (DWORD)desc.lPitch;
    value = *(WORD FAR *)(row + x * 2ul);
    surface->vtbl->Unlock(surface, 0);
    return value == expected;
}

/*
 * The render target's real channel layout, and the colours to expect from it.
 *
 * Every "did it draw the right colour" key in this probe used to compare
 * against a literal - 0x7C00 for red, 0x03E0 for green, 0x7FFF for white.
 * Those are ZRGB1555, and the render target is RGB565: the constants were
 * written to match what the ViRGE's triangle engine writes rather than what
 * the surface says it is, and the driver already records that mismatch as an
 * unresolved defect.
 *
 * That was harmless while one engine existed. It is not now. A second engine
 * writing the format the surface declares fails those comparisons while being
 * correct, and on 2026-09-01 it did so on three keys at once - the flat
 * triangle, the depth ladder and the write mask - each of which had to be read
 * back out of its raw value by hand. Every capability added after that would
 * have joined them.
 *
 * So the expectations are derived from the surface. The literals move to being
 * the fallback for a surface that will not describe itself, which keeps a
 * failed query looking like the old behaviour rather than like a black screen.
 */
typedef struct v9x_pixel_layout {
    DWORD red_mask;
    DWORD green_mask;
    DWORD blue_mask;
    DWORD valid;
} V9X_PIXEL_LAYOUT;

static DWORD v9x_mask_shift(DWORD mask)
{
    DWORD shift = 0ul;

    if (mask == 0ul) {
        return 0ul;
    }
    while ((mask & 1ul) == 0ul) {
        mask >>= 1;
        ++shift;
    }
    return shift;
}

/* A channel of a pixel, expanded to 0..255 so a comparison can be written
 * once and mean the same thing in 1555 and in 565, where the same colour is a
 * different number and green has an extra bit. */
static DWORD v9x_layout_channel(const V9X_PIXEL_LAYOUT *layout, DWORD pixel,
                                DWORD mask)
{
    DWORD shift;
    DWORD range;

    if (layout->valid == 0ul || mask == 0ul) {
        return 0ul;
    }
    shift = v9x_mask_shift(mask);
    range = mask >> shift;
    return (((pixel & mask) >> shift) * 255ul + range / 2ul) / range;
}

static DWORD v9x_layout_red(const V9X_PIXEL_LAYOUT *layout, DWORD pixel)
{
    return v9x_layout_channel(layout, pixel, layout->red_mask);
}

static DWORD v9x_layout_green(const V9X_PIXEL_LAYOUT *layout, DWORD pixel)
{
    return v9x_layout_channel(layout, pixel, layout->green_mask);
}

static DWORD v9x_layout_blue(const V9X_PIXEL_LAYOUT *layout, DWORD pixel)
{
    return v9x_layout_channel(layout, pixel, layout->blue_mask);
}

/*
 * The same three by index, for a rung that walks the channels rather than
 * naming one: 0 red, 1 green, 2 blue.
 */
#define V9X_PROBE_CHANNEL_RED   0ul
#define V9X_PROBE_CHANNEL_GREEN 1ul
#define V9X_PROBE_CHANNEL_BLUE  2ul

static DWORD v9x_layout_rgb(const V9X_PIXEL_LAYOUT *layout, DWORD pixel,
                            DWORD channel)
{
    if (channel == V9X_PROBE_CHANNEL_RED) {
        return v9x_layout_red(layout, pixel);
    }
    if (channel == V9X_PROBE_CHANNEL_GREEN) {
        return v9x_layout_green(layout, pixel);
    }
    return v9x_layout_blue(layout, pixel);
}

/* Which of the matrix's colours a target pixel is, on 0..255 channels. */
#define V9X_PROBE_HUE_OTHER   0ul
#define V9X_PROBE_HUE_GREEN   1ul
#define V9X_PROBE_HUE_BLUE    2ul
#define V9X_PROBE_HUE_MAGENTA 3ul
#define V9X_PROBE_HUE_CYAN    4ul
#define V9X_PROBE_HUE_BLACK   5ul

static DWORD v9x_probe_hue(const V9X_PIXEL_LAYOUT *layout, WORD raw)
{
    DWORD r;
    DWORD g;
    DWORD b;

    if (layout->valid == 0ul) {
        return V9X_PROBE_HUE_OTHER;
    }
    if (raw == 0u) {
        return V9X_PROBE_HUE_BLACK;
    }
    r = v9x_layout_red(layout, raw);
    g = v9x_layout_green(layout, raw);
    b = v9x_layout_blue(layout, raw);
    if (g >= 197ul && r <= 33ul && b <= 33ul) return V9X_PROBE_HUE_GREEN;
    if (b >= 197ul && r <= 33ul && g <= 33ul) return V9X_PROBE_HUE_BLUE;
    if (r >= 197ul && b >= 197ul && g <= 33ul) return V9X_PROBE_HUE_MAGENTA;
    if (g >= 197ul && b >= 197ul && r <= 33ul) return V9X_PROBE_HUE_CYAN;
    return V9X_PROBE_HUE_OTHER;
}

/*
 * Is this pixel exactly the mip ladder's level n - red, green, blue, magenta
 * for 0..3? Red has no name in the hue classifier, so it is the one checked
 * by channel. It tells a trilinear result that is a genuine mix of two levels
 * from one that is a single level, which is what a part whose engine cannot
 * blend correctly degrades to.
 */
static int v9x_probe_is_level(const V9X_PIXEL_LAYOUT *layout, WORD raw,
                              DWORD level)
{
    static const DWORD level_hue[4] = {
        V9X_PROBE_HUE_OTHER, V9X_PROBE_HUE_GREEN,
        V9X_PROBE_HUE_BLUE, V9X_PROBE_HUE_MAGENTA };

    if (level > 3ul) {
        return 0;
    }
    if (level == 0ul) {
        return v9x_layout_red(layout, raw) >= 197ul &&
               v9x_layout_green(layout, raw) <= 33ul &&
               v9x_layout_blue(layout, raw) <= 33ul;
    }
    return v9x_probe_hue(layout, raw) == level_hue[level] ? 1 : 0;
}

/* Three 0..255 channels as the surface would store them. Rounding is
 * to nearest so 255 lands on the full field rather than one short of it. */
static WORD v9x_layout_pack(const V9X_PIXEL_LAYOUT *layout,
                            DWORD red, DWORD green, DWORD blue)
{
    DWORD value = 0ul;
    DWORD shift;
    DWORD range;

    if (layout->valid == 0ul) {
        return 0u;
    }
    shift = v9x_mask_shift(layout->red_mask);
    range = layout->red_mask >> shift;
    value |= ((red * range + 127ul) / 255ul) << shift;
    shift = v9x_mask_shift(layout->green_mask);
    range = layout->green_mask >> shift;
    value |= ((green * range + 127ul) / 255ul) << shift;
    shift = v9x_mask_shift(layout->blue_mask);
    range = layout->blue_mask >> shift;
    value |= ((blue * range + 127ul) / 255ul) << shift;
    return (WORD)value;
}

static void v9x_surface_layout(struct v9x_dds *surface,
                               V9X_PIXEL_LAYOUT *layout)
{
    V9X_DDSURFACEDESC desc;

    layout->red_mask = 0ul;
    layout->green_mask = 0ul;
    layout->blue_mask = 0ul;
    layout->valid = 0ul;
    if (surface == 0) {
        return;
    }
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->vtbl->GetSurfaceDesc(surface, &desc) != 0) {
        return;
    }
    if (desc.ddpfPixelFormat.dwRGBBitCount != 16ul ||
        desc.ddpfPixelFormat.dwRBitMask == 0ul ||
        desc.ddpfPixelFormat.dwGBitMask == 0ul ||
        desc.ddpfPixelFormat.dwBBitMask == 0ul) {
        return;
    }
    layout->red_mask = desc.ddpfPixelFormat.dwRBitMask;
    layout->green_mask = desc.ddpfPixelFormat.dwGBitMask;
    layout->blue_mask = desc.ddpfPixelFormat.dwBBitMask;
    layout->valid = 1ul;
}

static WORD v9x_surface_pixel16(struct v9x_dds *surface, DWORD x, DWORD y)
{
    V9X_DDSURFACEDESC desc;
    BYTE FAR *row;
    WORD value = 0xffffu;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0) == 0) {
        if (desc.lpSurface != 0 && desc.ddpfPixelFormat.dwRGBBitCount == 16ul &&
            x < desc.dwWidth && y < desc.dwHeight) {
            row = (BYTE FAR *)desc.lpSurface + y * (DWORD)desc.lPitch;
            value = ((WORD FAR *)row)[x];
        }
        surface->vtbl->Unlock(surface, 0);
    }
    return value;
}

static WORD v9x_m64_permutation_reference[64u * 64u];

static DWORD v9x_surface_capture16(struct v9x_dds *surface, WORD *pixels)
{
    V9X_DDSURFACEDESC desc;
    BYTE FAR *row;
    DWORD x;
    DWORD y;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0) != 0) {
        return 0ul;
    }
    if (desc.lpSurface == 0 || desc.ddpfPixelFormat.dwRGBBitCount != 16ul ||
        desc.dwWidth < 64ul || desc.dwHeight < 64ul) {
        surface->vtbl->Unlock(surface, 0);
        return 0ul;
    }
    for (y = 0ul; y < 64ul; ++y) {
        row = (BYTE FAR *)desc.lpSurface + y * (DWORD)desc.lPitch;
        for (x = 0ul; x < 64ul; ++x) {
            pixels[y * 64ul + x] = ((WORD FAR *)row)[x];
        }
    }
    surface->vtbl->Unlock(surface, 0);
    return 1ul;
}

static DWORD v9x_surface_compare16(struct v9x_dds *surface,
                                   const WORD *pixels)
{
    V9X_DDSURFACEDESC desc;
    BYTE FAR *row;
    DWORD mismatches = 0ul;
    DWORD x;
    DWORD y;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0) != 0) {
        return 0xfffffffful;
    }
    if (desc.lpSurface == 0 || desc.ddpfPixelFormat.dwRGBBitCount != 16ul ||
        desc.dwWidth < 64ul || desc.dwHeight < 64ul) {
        surface->vtbl->Unlock(surface, 0);
        return 0xfffffffful;
    }
    for (y = 0ul; y < 64ul; ++y) {
        row = (BYTE FAR *)desc.lpSurface + y * (DWORD)desc.lPitch;
        for (x = 0ul; x < 64ul; ++x) {
            if (((WORD FAR *)row)[x] != pixels[y * 64ul + x]) {
                ++mismatches;
            }
        }
    }
    surface->vtbl->Unlock(surface, 0);
    return mismatches;
}

/*
 * One rung of a depth ladder: set the comparison and write mask, draw the
 * triangle at a given depth and colour, and read back the pixel.
 *
 * Returns non-zero only when every call succeeded. That matters more than it
 * looks: several rungs below expect the pixel to be *unchanged*, and a failed
 * SetRenderState or DrawPrimitive also leaves it unchanged. Without folding
 * the HRESULTs in, a driver that refused every depth call would pass the
 * rejection tests for entirely the wrong reason.
 *
 * The caller still compares the pixel itself, because what counts as correct
 * differs per rung.
 */
static int v9x_z_step(struct v9x_d3d_device2 *device,
                      V9X_D3DTLVERTEX *triangle, float depth, DWORD color,
                      DWORD compare, DWORD write_enable,
                      struct v9x_dds *target, DWORD *raw_out,
                      HRESULT *state_out, HRESULT *draw_out)
{
    HRESULT state_hr;
    HRESULT begin_hr;
    HRESULT draw_hr;
    HRESULT end_hr;

    triangle[0].sz = depth;
    triangle[1].sz = depth;
    triangle[2].sz = depth;
    triangle[0].color = color;
    triangle[1].color = color;
    triangle[2].color = color;

    /* The Gateway locked inside the ladder once (boot 20) with no key
     * between device creation and D3DZStateHr; these name the call. */
    v9x_step("z", "state", color);
    state_hr = device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_ZENABLE, 1ul);
    if (state_hr == 0) {
        state_hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_ZFUNC, compare);
    }
    if (state_hr == 0) {
        state_hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_ZWRITEENABLE, write_enable);
    }
    v9x_step("z", "begin", (DWORD)state_hr);
    begin_hr = state_hr == 0 ? device->vtbl->BeginScene(device) : state_hr;
    if (begin_hr == 0) {
        v9x_step("z", "draw", 0ul);
        draw_hr = device->vtbl->DrawPrimitive(
            device, V9X_D3DPT_TRIANGLELIST, V9X_D3DVT_TLVERTEX,
            triangle, 3ul, 0ul);
        v9x_step("z", "end", (DWORD)draw_hr);
        end_hr = device->vtbl->EndScene(device);
    } else {
        draw_hr = begin_hr;
        end_hr = begin_hr;
    }
    v9x_step("z", "read", (DWORD)end_hr);
    *raw_out = v9x_surface_pixel16(target, 16ul, 16ul);
    v9x_step("z", "done", *raw_out);
    /* Reported, not just folded into the result. A rung that renders nothing
     * because a state call was refused and one that renders nothing because
     * the depth test rejected it look identical in the pixel alone. */
    if (state_out != 0) {
        *state_out = state_hr;
    }
    if (draw_out != 0) {
        *draw_out = draw_hr;
    }
    return state_hr == 0 && draw_hr == 0 && end_hr == 0;
}

/*
 * An 8x8 texture for v9x_probe_tex8_draw: its pixel format and the texel
 * values of its left and right halves.
 */
typedef struct v9x_probe_tex8 {
    DWORD flags;
    DWORD red_mask;
    DWORD green_mask;
    DWORD blue_mask;
    DWORD alpha_mask;
    WORD left;
    WORD right;
} V9X_PROBE_TEX8;

/* ARGB1555, opaque green left and opaque blue right. */
static const V9X_PROBE_TEX8 v9x_probe_tex8_1555 = {
    0x41ul, 0x7c00ul, 0x03e0ul, 0x001ful, 0x8000ul, 0x83e0u, 0x801fu };

/*
 * One draw from an 8x8 texture, with the blend, filter, address mode,
 * vertex colour and a constant texture coordinate given; the target pixel
 * at (16,16) comes back.
 *
 * For the Mach64's single-state scenes, which each differ from the halves
 * test in one state. 8x8 is the only size that engine samples, so each
 * draw here is one M64TextureDraws. A constant coordinate keeps the
 * sampled texel the same across the triangle, so one pixel is the whole
 * answer. Returns the draw's HRESULT, or the first failure before it.
 */
/* Where v9x_probe_tex_draw reads its pixel: (16,16) unless a scene moves
 * it, and puts it back. */
static DWORD v9x_probe_sample_x = 16ul;
static DWORD v9x_probe_sample_y = 16ul;
static int v9x_probe_keep_target = 0;
/* Non-zero: v9x_probe_tex_draw gives its texture this source colour key
 * (DDCKEY_SRCBLT, low and high equal) and draws with COLORKEYENABLE. */
static int v9x_probe_color_key_on = 0;
static DWORD v9x_probe_color_key = 0ul;

static HRESULT v9x_probe_tex_draw(struct v9x_dd *ddraw,
                                  struct v9x_d3d_device2 *device,
                                  struct v9x_dds *target,
                                  V9X_D3DTLVERTEX *triangle,
                                  const V9X_PROBE_TEX8 *format, DWORD edge,
                                  DWORD blend, DWORD filter, DWORD address,
                                  DWORD color, float u, float v, float span,
                                  WORD *raw_out);

static HRESULT v9x_probe_tex8_draw(struct v9x_dd *ddraw,
                                   struct v9x_d3d_device2 *device,
                                   struct v9x_dds *target,
                                   V9X_D3DTLVERTEX *triangle,
                                   const V9X_PROBE_TEX8 *format,
                                   DWORD blend, DWORD filter, DWORD address,
                                   DWORD color, float u, float v,
                                   WORD *raw_out)
{
    return v9x_probe_tex_draw(ddraw, device, target, triangle, format, 8ul,
                              blend, filter, address, color, u, v, 0.0f,
                              raw_out);
}

/*
 * The general form: an edge x edge texture, and a triangle whose texture
 * coordinates run from (u, v) at vertex 0 to u + span at vertex 1 and
 * v + span at vertex 2. A zero span is a constant coordinate. The target
 * triangle is about 47 pixels on a side, so span * edge above 47 texels
 * minifies and below it magnifies.
 */
static HRESULT v9x_probe_tex_draw(struct v9x_dd *ddraw,
                                  struct v9x_d3d_device2 *device,
                                  struct v9x_dds *target,
                                  V9X_D3DTLVERTEX *triangle,
                                  const V9X_PROBE_TEX8 *format, DWORD edge,
                                  DWORD blend, DWORD filter, DWORD address,
                                  DWORD color, float u, float v, float span,
                                  WORD *raw_out)
{
    V9X_DDSURFACEDESC desc;
    struct v9x_dds *surface = 0;
    struct v9x_d3d_texture2 *texture = 0;
    DWORD handle = 0ul;
    HRESULT hr;
    HRESULT end_hr;
    DWORD corner;

    *raw_out = 0u;
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT |
                   V9X_DDSD_PIXELFORMAT;
    desc.dwWidth = edge;
    desc.dwHeight = edge;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
    desc.ddpfPixelFormat.dwFlags = format->flags;
    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
    desc.ddpfPixelFormat.dwRBitMask = format->red_mask;
    desc.ddpfPixelFormat.dwGBitMask = format->green_mask;
    desc.ddpfPixelFormat.dwBBitMask = format->blue_mask;
    desc.ddpfPixelFormat.dwRGBAlphaBitMask = format->alpha_mask;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &surface, 0);
    if (hr == 0 && surface != 0) {
        v9x_fill_surface_halves(surface, format->left, format->right);
        if (v9x_probe_color_key_on) {
            V9X_DDCOLORKEY key;

            key.dwColorSpaceLowValue = v9x_probe_color_key;
            key.dwColorSpaceHighValue = v9x_probe_color_key;
            hr = surface->vtbl->SetColorKey(surface, V9X_DDCKEY_SRCBLT,
                                            &key);
        }
    }
    if (hr == 0 && surface != 0) {
        hr = surface->vtbl->QueryInterface(surface, &v9x_iid_d3d_texture2,
                                           (void **)&texture);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_COLORKEYENABLE,
            v9x_probe_color_key_on ? 1ul : 0ul);
    }
    if (hr == 0 && texture != 0) {
        hr = texture->vtbl->GetHandle(texture, device, &handle);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, handle);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND, blend);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMIN, filter);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMAG, filter);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREADDRESS, address);
    }
    if (hr == 0) {
        /* A negative span keeps the caller's coordinates and colours, and
         * v9x_probe_keep_target the target's contents: a second pass. */
        if (span >= 0.0f) {
            for (corner = 0ul; corner < 3ul; ++corner) {
                triangle[corner].color = color;
                triangle[corner].tu = u;
                triangle[corner].tv = v;
            }
            triangle[1].tu = u + span;
            triangle[2].tv = v + span;
        }
        if (!v9x_probe_keep_target) {
            v9x_fill_surface(target, 0ul);
        }
        hr = device->vtbl->BeginScene(device);
        if (hr == 0) {
            v9x_step("tex8", "draw", blend);
            hr = device->vtbl->DrawPrimitive(
                device, V9X_D3DPT_TRIANGLELIST, V9X_D3DVT_TLVERTEX,
                triangle, 3ul, 0ul);
            end_hr = device->vtbl->EndScene(device);
            if (hr == 0) {
                hr = end_hr;
            }
        }
        v9x_step("tex8", "read", (DWORD)hr);
        *raw_out = v9x_surface_pixel16(target, v9x_probe_sample_x,
                                       v9x_probe_sample_y);
    }
    (void)device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    (void)device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_TEXTUREADDRESS, V9X_D3DTADDRESS_WRAP_R);
    if (texture != 0) {
        texture->vtbl->Release(texture);
    }
    if (surface != 0) {
        surface->vtbl->Release(surface);
    }
    return hr;
}

/*
 * Which texel each pixel of a 1:1 point-sampled draw reads (2026-10-13).
 *
 * Half-Life's console font lost single-pixel strokes on the Voodoo4 engine
 * with no mip chain in play (A8U4I5 boot 438) where 3dfx's driver drew it
 * crisp: a texel-phase question the one-sample Tex8 test cannot answer.
 * A 16x16 ARGB1555 texture, the format every engine samples (the ViRGE's
 * S3D takes no 565), whose opaque texel (x, y) carries 2x in red, 2y in
 * blue and full green as a marker is drawn as a 16x16 quad at (40, 40), u and v
 * 0 to 1, nearest, offset by `offset` pixels in x and y. The pixels are
 * read through the target's own layout, 565 or 555 (the Hellbender
 * guest's desktop is 555). Row 48 and column
 * 48 are read back: out_cols[i] is the column pixel (40 + i, 48) sampled,
 * out_rows[i] the row pixel (48, 40 + i) sampled, as a hex digit, '.'
 * where the pixel holds no texel. An exact copy reads 0123456789ABCDEF in
 * both.
 */
static HRESULT v9x_probe_texel_phase(struct v9x_dd *ddraw,
                                     struct v9x_d3d_device2 *device,
                                     struct v9x_dds *target,
                                     const V9X_PIXEL_LAYOUT *layout,
                                     float offset,
                                     char *out_cols, char *out_rows)
{
    static const char digits[] = "0123456789ABCDEF";
    V9X_DDSURFACEDESC desc;
    V9X_D3DTLVERTEX quad[6];
    struct v9x_dds *surface = 0;
    struct v9x_d3d_texture2 *texture = 0;
    DWORD handle = 0ul;
    HRESULT hr;
    HRESULT end_hr;
    DWORD index;

    for (index = 0ul; index < 16ul; ++index) {
        out_cols[index] = '?';
        out_rows[index] = '?';
    }
    out_cols[16] = '\0';
    out_rows[16] = '\0';

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT |
                   V9X_DDSD_PIXELFORMAT;
    desc.dwWidth = 16ul;
    desc.dwHeight = 16ul;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
    desc.ddpfPixelFormat.dwFlags = 0x41ul;  /* DDPF_RGB | ALPHAPIXELS */
    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
    desc.ddpfPixelFormat.dwRBitMask = 0x7c00ul;
    desc.ddpfPixelFormat.dwGBitMask = 0x03e0ul;
    desc.ddpfPixelFormat.dwBBitMask = 0x001ful;
    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x8000ul;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &surface, 0);
    if (hr == 0 && surface != 0) {
        V9X_DDSURFACEDESC lock;

        v9x_zero(&lock, sizeof(lock));
        lock.dwSize = sizeof(lock);
        hr = surface->vtbl->Lock(surface, 0, &lock, V9X_DDLOCK_WAIT, 0);
        if (hr == 0) {
            BYTE FAR *row = (BYTE FAR *)lock.lpSurface;
            DWORD y;
            DWORD x;

            for (y = 0ul; y < 16ul; ++y) {
                WORD FAR *texel = (WORD FAR *)row;

                for (x = 0ul; x < 16ul; ++x) {
                    texel[x] = (WORD)(0x8000ul | ((x * 2ul) << 10) |
                                      0x03e0ul | (y * 2ul));
                }
                row += lock.lPitch;
            }
            surface->vtbl->Unlock(surface, 0);
        }
    }
    if (hr == 0 && surface != 0) {
        hr = surface->vtbl->QueryInterface(surface, &v9x_iid_d3d_texture2,
                                           (void **)&texture);
    }
    if (hr == 0 && texture != 0) {
        hr = texture->vtbl->GetHandle(texture, device, &handle);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, handle);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND, V9X_D3DTBLEND_COPY);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMIN, V9X_D3DFILTER_NEAREST);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMAG, V9X_D3DFILTER_NEAREST);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREADDRESS,
            V9X_D3DTADDRESS_CLAMP_R);
    }
    if (hr == 0) {
        v9x_zero(quad, sizeof(quad));
        for (index = 0ul; index < 6ul; ++index) {
            quad[index].sz = 0.5f;
            quad[index].rhw = 1.0f;
            quad[index].color = 0xfffffffful;
        }
        /* Two triangles: (0,0) (1,0) (0,1), then (1,0) (1,1) (0,1). */
        quad[0].sx = 40.0f; quad[0].sy = 40.0f;
        quad[1].sx = 56.0f; quad[1].sy = 40.0f; quad[1].tu = 1.0f;
        quad[2].sx = 40.0f; quad[2].sy = 56.0f; quad[2].tv = 1.0f;
        quad[3] = quad[1];
        quad[4].sx = 56.0f; quad[4].sy = 56.0f;
        quad[4].tu = 1.0f; quad[4].tv = 1.0f;
        quad[5] = quad[2];
        for (index = 0ul; index < 6ul; ++index) {
            quad[index].sx += offset;
            quad[index].sy += offset;
        }
        v9x_fill_surface(target, 0ul);
        hr = device->vtbl->BeginScene(device);
        if (hr == 0) {
            hr = device->vtbl->DrawPrimitive(
                device, V9X_D3DPT_TRIANGLELIST, V9X_D3DVT_TLVERTEX,
                quad, 6ul, 0ul);
            end_hr = device->vtbl->EndScene(device);
            if (hr == 0) {
                hr = end_hr;
            }
        }
        for (index = 0ul; index < 16ul; ++index) {
            WORD col = v9x_surface_pixel16(target, 40ul + index, 48ul);
            WORD row = v9x_surface_pixel16(target, 48ul, 40ul + index);

            /* 2x in five bits is about 16.45x out of 255. */
            out_cols[index] = v9x_layout_green(layout, col) >= 0xc0ul
                ? digits[((v9x_layout_red(layout, col) + 8ul) / 16ul) & 0xful]
                : '.';
            out_rows[index] = v9x_layout_green(layout, row) >= 0xc0ul
                ? digits[((v9x_layout_blue(layout, row) + 8ul) / 16ul) & 0xful]
                : '.';
        }
    }
    (void)device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    (void)device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_TEXTUREADDRESS, V9X_D3DTADDRESS_WRAP_R);
    if (texture != 0) {
        texture->vtbl->Release(texture);
    }
    if (surface != 0) {
        surface->vtbl->Release(surface);
    }
    return hr;
}

/* Top half one texel value, bottom half another: a pattern a wrong row
 * stride reads differently, where left/right halves read the same. */
static void v9x_fill_surface_top_bottom(struct v9x_dds *surface, WORD top,
                                  WORD bottom)
{
    V9X_DDSURFACEDESC desc;
    BYTE FAR *row;
    DWORD y;
    DWORD x;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0) != 0) {
        return;
    }
    row = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        WORD FAR *texel = (WORD FAR *)row;

        for (x = 0ul; x < desc.dwWidth; ++x) {
            texel[x] = y < desc.dwHeight / 2ul ? top : bottom;
        }
        row += desc.lPitch;
    }
    surface->vtbl->Unlock(surface, 0);
}

/* The chain draws' TEXTUREMIN; one scene sets MIPLINEAR and puts it back. */
static DWORD v9x_probe_chain_min = V9X_D3DFILTER_MIPNEAREST;

/*
 * One MIPNEAREST draw from an ARGB1555 chain of `levels` levels, `edge` on
 * top, created in one CreateSurface. Level 0 is red, level 1 green (or, with
 * rows set, green on its top half and blue on its bottom), level 2 blue and
 * every smaller level magenta. The triangle's u and v run 0 to `span`, over
 * the probe's 47.5-pixel triangle, so the ratio is span * edge / 47.5.
 * Returns the draw's HRESULT; the pixel at (16,16) comes back.
 */
static HRESULT v9x_probe_chain_draw(struct v9x_dd *ddraw,
                                    struct v9x_d3d_device2 *device,
                                    struct v9x_dds *target,
                                    V9X_D3DTLVERTEX *triangle,
                                    DWORD edge, DWORD levels, int rows,
                                    DWORD mag, float span, WORD *raw_out)
{
    static const WORD fill[4] = { 0xfc00u, 0x83e0u, 0x801fu, 0xfc1fu };
    V9X_DDSURFACEDESC desc;
    V9X_DDSCAPS caps;
    struct v9x_dds *top = 0;
    struct v9x_dds *level = 0;
    struct v9x_d3d_texture2 *texture = 0;
    DWORD handle = 0ul;
    DWORD index;
    HRESULT hr;
    HRESULT end_hr;

    *raw_out = 0u;
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT |
                   V9X_DDSD_PIXELFORMAT | V9X_DDSD_MIPMAPCOUNT;
    desc.dwWidth = edge;
    desc.dwHeight = edge;
    desc.dwMipMapCount = levels;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_COMPLEX |
                          V9X_DDSCAPS_MIPMAP | V9X_DDSCAPS_VIDEOMEMORY;
    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
    desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
    desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
    desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
    desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &top, 0);
    if (hr != 0 || top == 0) {
        return hr != 0 ? hr : (HRESULT)V9X_DDERR_UNSUPPORTED;
    }

    /* Down the chain, filling each level; each GetAttachedSurface adds a
     * reference, released once the next level is in hand. */
    level = top;
    level->vtbl->AddRef(level);
    for (index = 0ul; index < levels && level != 0; ++index) {
        struct v9x_dds *next = 0;

        if (index == 1ul && rows) {
            v9x_fill_surface_top_bottom(level, 0x83e0u, 0x801fu);
        } else {
            DWORD value = fill[index < 3ul ? index : 3ul];

            v9x_fill_surface(level, value | (value << 16));
        }
        caps.dwCaps = V9X_DDSCAPS_MIPMAP;
        if (index + 1ul < levels &&
            level->vtbl->GetAttachedSurface(level, &caps, &next) != 0) {
            next = 0;
        }
        level->vtbl->Release(level);
        level = next;
    }
    if (level != 0) {
        level->vtbl->Release(level);
    }

    hr = top->vtbl->QueryInterface(top, &v9x_iid_d3d_texture2,
                                   (void **)&texture);
    if (hr == 0 && texture != 0) {
        hr = texture->vtbl->GetHandle(texture, device, &handle);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, handle);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND, V9X_D3DTBLEND_COPY);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMIN, v9x_probe_chain_min);
    }
    if (hr == 0) {
        hr = device->vtbl->SetRenderState(
            device, V9X_D3DRENDERSTATE_TEXTUREMAG, mag);
    }
    if (hr == 0) {
        /* A negative span keeps the caller's coordinates and colours. */
        if (span >= 0.0f) {
            for (index = 0ul; index < 3ul; ++index) {
                triangle[index].color = 0xfffffffful;
                triangle[index].tu = 0.0f;
                triangle[index].tv = 0.0f;
            }
            triangle[1].tu = span;
            triangle[2].tv = span;
        }
        v9x_fill_surface(target, 0ul);
        hr = device->vtbl->BeginScene(device);
        if (hr == 0) {
            v9x_step("chain", "draw", edge * 256ul + levels);
            hr = device->vtbl->DrawPrimitive(
                device, V9X_D3DPT_TRIANGLELIST, V9X_D3DVT_TLVERTEX,
                triangle, 3ul, 0ul);
            end_hr = device->vtbl->EndScene(device);
            if (hr == 0) {
                hr = end_hr;
            }
        }
        /* With rows, (12,22): v of about 0.36 of level 1, row 11.6 of 32
         * at the right stride and row 23, the blue half, at twice it. */
        *raw_out = rows ? v9x_surface_pixel16(target, 12ul, 22ul)
                        : v9x_surface_pixel16(target, 16ul, 16ul);
    }
    (void)device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    (void)device->vtbl->SetRenderState(
        device, V9X_D3DRENDERSTATE_TEXTUREMIN, V9X_D3DFILTER_NEAREST);
    if (texture != 0) {
        texture->vtbl->Release(texture);
    }
    top->vtbl->Release(top);
    return hr;
}

/*
 * Which device did CreateDevice actually return.
 *
 * S_OK from CreateDevice for IID_IDirect3DHALDevice was taken as proof that
 * the object was the HAL. It is not: a device that answered every call with
 * S_OK while the driver's own counters never moved is what stalled this work
 * for two probe designs, and nothing in the report could tell a HAL device
 * from a software one.
 *
 * D3DDEVICEDESC is returned in two halves and exactly one of them is filled
 * in. dcmColorModel is zero in the unused half, so a hardware device has a
 * non-zero dcmColorModel in the HW desc; an RGB or ramp emulation device has
 * it in the HEL desc instead. dwDeviceZBufferBitDepth comes from the same
 * half, which makes it the device's own answer about depth support rather
 * than the enumeration's.
 */
static void v9x_report_device(const char *prefix,
                              struct v9x_d3d_device2 *device)
{
    V9X_D3D_DEVICE_DESC hw;
    V9X_D3D_DEVICE_DESC hel;
    char key[48];
    HRESULT hr;

    v9x_zero(&hw, sizeof(hw));
    v9x_zero(&hel, sizeof(hel));
    hw.dwSize = sizeof(hw);
    hel.dwSize = sizeof(hel);
    hr = device->vtbl->GetCaps(device, &hw, &hel);
    wsprintfA(key, "%sCapsHr", prefix);
    v9x_write_hresult(key, hr);
    if (hr != 0) {
        return;
    }
    wsprintfA(key, "%sHwColorModel", prefix);
    v9x_write_uint(key, hw.dcmColorModel);
    wsprintfA(key, "%sHelColorModel", prefix);
    v9x_write_uint(key, hel.dcmColorModel);
    wsprintfA(key, "%sHwRenderDepth", prefix);
    v9x_write_uint(key, hw.dwDeviceRenderBitDepth);
    wsprintfA(key, "%sHwZDepth", prefix);
    v9x_write_uint(key, hw.dwDeviceZBufferBitDepth);
    wsprintfA(key, "%sHelZDepth", prefix);
    v9x_write_uint(key, hel.dwDeviceZBufferBitDepth);
    wsprintfA(key, "%sIsHardware", prefix);
    v9x_write_uint(key, hw.dcmColorModel != 0ul ? 1ul : 0ul);
}

/*
 * Paint a ramp so every row (or every column) of a surface carries a distinct
 * 16-bit value. An overlapping copy that runs in the wrong direction repeats
 * a band of the ramp instead of shifting it, which a flat fill could not
 * reveal.
 */
static int v9x_paint_ramp(struct v9x_dds *surface, DWORD extent,
                          int by_row)
{
    V9X_DDSURFACEDESC desc;
    BYTE FAR *base;
    DWORD x;
    DWORD y;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->vtbl->Lock(surface, 0, &desc, V9X_DDLOCK_WAIT, 0) != 0) {
        return 0;
    }
    if (desc.lpSurface == 0 || desc.ddpfPixelFormat.dwRGBBitCount != 16ul ||
        desc.dwWidth < extent || desc.dwHeight < extent) {
        surface->vtbl->Unlock(surface, 0);
        return 0;
    }
    base = (BYTE FAR *)desc.lpSurface;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        WORD FAR *row = (WORD FAR *)(base + y * (DWORD)desc.lPitch);

        for (x = 0ul; x < desc.dwWidth; ++x) {
            row[x] = (WORD)((by_row ? y : x) + 1ul);
        }
    }
    surface->vtbl->Unlock(surface, 0);
    return 1;
}

/*
 * Overlapping same-surface copy. This is the case the driver's copy-direction
 * handling exists for - a window scroll or a sprite moved a short distance -
 * and it cannot be reached by copying between two distinct surfaces.
 */
static void v9x_check_overlap(struct v9x_dds *surface, const char *prefix)
{
    RECT source_rect;
    RECT destination_rect;
    char key[40];
    HRESULT hr;

    /* Shift a 64x64 block down by 16 rows. Copying top-down would re-read
     * rows it had already overwritten and repeat the first 16 values. */
    source_rect.left = 0;
    source_rect.top = 0;
    source_rect.right = 64;
    source_rect.bottom = 64;
    destination_rect.left = 0;
    destination_rect.top = 16;
    destination_rect.right = 64;
    destination_rect.bottom = 80;
    if (v9x_paint_ramp(surface, 128ul, 1)) {
        hr = surface->vtbl->Blt(surface, &destination_rect, surface,
                                &source_rect, V9X_DDBLT_WAIT, 0);
        wsprintfA(key, "%sDownHr", prefix);
        v9x_write_hresult(key, hr);
        wsprintfA(key, "%sDownPixelOk", prefix);
        v9x_write_uint(key,
                       hr == 0 &&
                       v9x_surface_pixel16_equals(surface, 10ul, 16ul, 1u) &&
                       v9x_surface_pixel16_equals(surface, 10ul, 47ul, 32u) &&
                       v9x_surface_pixel16_equals(surface, 10ul, 79ul, 64u)
                           ? 1ul : 0ul);
        wsprintfA(key, "%sDownSeen", prefix);
        v9x_write_uint(key,
                       v9x_surface_pixel16(surface, 10ul, 79ul));
    }

    /* Shift a 64x64 block right by 16 columns, which exercises the
     * within-row reverse copy rather than the row order. */
    destination_rect.left = 16;
    destination_rect.top = 0;
    destination_rect.right = 80;
    destination_rect.bottom = 64;
    if (v9x_paint_ramp(surface, 128ul, 0)) {
        hr = surface->vtbl->Blt(surface, &destination_rect, surface,
                                &source_rect, V9X_DDBLT_WAIT, 0);
        wsprintfA(key, "%sRightHr", prefix);
        v9x_write_hresult(key, hr);
        wsprintfA(key, "%sRightPixelOk", prefix);
        v9x_write_uint(key,
                       hr == 0 &&
                       v9x_surface_pixel16_equals(surface, 16ul, 10ul, 1u) &&
                       v9x_surface_pixel16_equals(surface, 47ul, 10ul, 32u) &&
                       v9x_surface_pixel16_equals(surface, 79ul, 10ul, 64u)
                           ? 1ul : 0ul);
        wsprintfA(key, "%sRightSeen", prefix);
        v9x_write_uint(key,
                       v9x_surface_pixel16(surface, 79ul, 10ul));
        /* The other two judged pixels, so a failure says which end of the
         * row went wrong. */
        wsprintfA(key, "%sRightSeen16", prefix);
        v9x_write_uint(key,
                       v9x_surface_pixel16(surface, 16ul, 10ul));
        wsprintfA(key, "%sRightSeen47", prefix);
        v9x_write_uint(key,
                       v9x_surface_pixel16(surface, 47ul, 10ul));
    }

}

/*
 * Run the overlap checks twice. An offscreen surface has its own pitch, which
 * only an engine with per-surface base and stride registers can address; a
 * display-pitch surface is additionally reachable by an engine that walks
 * display memory as one surface, so both engine paths get pixel-verified
 * coverage of the copy-direction handling.
 */
static void v9x_test_overlap(struct v9x_dd *ddraw, struct v9x_dds *display)
{
    V9X_DDSURFACEDESC desc;
    struct v9x_dds *surface = 0;
    HRESULT hr;

    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
    desc.dwWidth = 128ul;
    desc.dwHeight = 128ul;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_OFFSCREENPLAIN |
                          V9X_DDSCAPS_VIDEOMEMORY;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &surface, 0);
    v9x_write_hresult("OverlapSurfaceHr", hr);
    if (hr == 0 && surface != 0) {
        v9x_check_overlap(surface, "Overlap");
        surface->vtbl->Release(surface);
    }
    if (display != 0) {
        v9x_check_overlap(display, "OverlapPitch");
    }
}

static LRESULT CALLBACK v9x_window_proc(HWND window, UINT message,
                                        WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

void __stdcall V9xDdrawProbeEntry(void)
{
    WNDCLASSA window_class;
    HWND window;
    HMODULE winmm;
    HMODULE ddraw_module;
    V9X_DDCREATE create;
    struct v9x_dd *ddraw = 0;
    struct v9x_dds *primary = 0;
    struct v9x_dds *backbuffer = 0;
    struct v9x_dds *stage = 0;
    struct v9x_dds *d3d_target = 0;
    struct v9x_dds *texture_surface = 0;
    struct v9x_dds *texture_surface2 = 0;
    struct v9x_dds *texture_mip_level = 0;
    struct v9x_d3d2 *d3d = 0;
    struct v9x_d3d_device2 *d3d_device = 0;
    struct v9x_d3d_texture2 *texture = 0;
    struct v9x_d3d_texture2 *texture2 = 0;
    struct v9x_d3d_viewport2 *d3d_viewport = 0;
    V9X_D3D_ENUM_RESULT d3d_result;
    DWORD caps_buffer[79]; /* DDCAPS_DX3, 0x13c bytes. */
    V9X_PIXEL_LAYOUT target_layout;
    /* The ZRGB1555 literals, as the fallback for a surface that will not
     * describe itself. Overwritten from the target below. */
    WORD expect_red = 0x7c00u;
    WORD expect_green = 0x03e0u;
    WORD expect_blue = 0x001fu;
    WORD expect_white = 0x7fffu;
    BOOL in_vblank = FALSE;
    V9X_TEXTURE_ENUM_RESULT texture_result;
    V9X_DDSURFACEDESC desc;
    V9X_DDSCAPS caps;
    HRESULT hr;
    DWORD frequency = 0ul;
    DWORD started;
    DWORD elapsed;
    DWORD flip_total = 0ul;
    DWORD flip_max = 0ul;
    V9X_D3DTLVERTEX triangle[3];
    int index;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    WritePrivateProfileStringA(V9X_SECTION, 0, 0, V9X_RESULT_PATH);
    v9x_write_text("Build", V9X_BUILD_ID);
    v9x_write_result("INCOMPLETE");
    v9x_write_uint("TexFormatCount", 0ul);
    v9x_write_uint("TexFormat565", 0ul);
    v9x_write_uint("TexFormat1555", 0ul);
    /* Seeds for a driver whose D3D branch never runs. DDERR_UNSUPPORTED, not
     * E_FAIL: a tier with no texture support is answering honestly, and E_FAIL
     * reads as "something broke" in every log that quotes it. A driver that
     * does run the branch overwrites these with the real HRESULTs. */
    v9x_write_hresult("TexSurfaceHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("TexHandleHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("TexSwapHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    /*
     * Depth-buffer seeds, same reasoning. Seeded rather than left absent so a
     * driver whose Z branch never runs still produces the keys: a baseline
     * diff then shows values that changed rather than keys that appeared, and
     * "not attempted" is distinguishable from "attempted and returned zero".
     * The raw pixels seed to 65535, which is not a colour any test expects.
     */
    v9x_write_hresult("D3DZSurfaceHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZStateHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZDrawHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZAttachHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZDeviceHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_uint("D3DZSurfacePitch", 0ul);
    v9x_write_uint("D3DZSurfaceCaps", 0ul);
    v9x_write_uint("D3DZInitRaw", 65535ul);
    v9x_write_uint("D3DZRejectRaw", 65535ul);
    v9x_write_uint("D3DZAcceptRaw", 65535ul);
    v9x_write_uint("D3DZUpdateRaw", 65535ul);
    v9x_write_uint("D3DZNoWriteRaw", 65535ul);
    v9x_write_uint("D3DZMaskRaw", 65535ul);
    v9x_write_uint("D3DZCompareOk", 0ul);
    v9x_write_uint("D3DZWriteMaskOk", 0ul);
    /*
     * The private-device design's own keys, seeded for the same reason. The
     * two designs write disjoint key sets so a result file can never leave it
     * ambiguous which one produced a given pixel; D3DZPrivateRun says which
     * ran, and stays 0 on a default run.
     */
    v9x_write_uint("D3DZPrivateRun", 0ul);
    v9x_write_hresult("D3DZPTargetHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZPSurfaceHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZPAttachHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZPDeviceHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZPViewportHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZPStateHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("D3DZPDrawHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_uint("D3DZPSurfacePitch", 0ul);
    v9x_write_uint("D3DZPSurfaceCaps", 0ul);
    v9x_write_uint("D3DZPInitRaw", 65535ul);
    v9x_write_uint("D3DZPRejectRaw", 65535ul);
    v9x_write_uint("D3DZPAcceptRaw", 65535ul);
    v9x_write_uint("D3DZPUpdateRaw", 65535ul);
    v9x_write_uint("D3DZPNoWriteRaw", 65535ul);
    v9x_write_uint("D3DZPMaskRaw", 65535ul);
    v9x_write_uint("D3DZPCompareOk", 0ul);
    v9x_write_uint("D3DZPWriteMaskOk", 0ul);
    /*
     * Device identity, for both devices. Zero means GetCaps was never asked,
     * which is distinct from a device that answered and reported no hardware
     * colour model - the second is a software device, the first is a device
     * that was never created.
     */
    v9x_write_hresult("D3DMainCapsHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_uint("D3DMainIsHardware", 0ul);
    v9x_write_hresult("D3DZPCapsHr", (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_uint("D3DZPIsHardware", 0ul);
    /* Depth gradients are deliberately NOT exercised: every vertex in the
     * ladders below carries the same sz. See the block itself for why. */
    v9x_write_uint("D3DZGradientTested", 0ul);
    /* Phase 0.5 mixed-engine probe.  The values stay seeded on ordinary
     * runs; /mixed overwrites them after a HAL -> CPU -> HAL sequence. */
    v9x_write_uint("MixedRun", 0ul);
    v9x_write_hresult("MixedFirstDrawHr",
                      (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("MixedColorStoreHr",
                      (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("MixedDepthStoreHr",
                      (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_hresult("MixedSecondDrawHr",
                      (HRESULT)V9X_DDERR_UNSUPPORTED);
    v9x_write_uint("MixedFirstColorRaw", 65535ul);
    v9x_write_uint("MixedFirstDepthRaw", 65535ul);
    v9x_write_uint("MixedCpuColorRaw", 65535ul);
    v9x_write_uint("MixedCpuDepthRaw", 65535ul);
    v9x_write_uint("MixedRejectColorRaw", 65535ul);
    v9x_write_uint("MixedRejectDepthRaw", 65535ul);
    v9x_write_uint("MixedAcceptColorRaw", 65535ul);
    v9x_write_uint("MixedAcceptDepthRaw", 65535ul);
    v9x_write_uint("MixedOrderingOk", 0ul);
    v9x_write_uint("MixedColorEncodingOk", 0ul);
    v9x_write_uint("MixedDepthEncodingOk", 0ul);
    v9x_write_uint("MixedOk", 0ul);

    winmm = LoadLibraryA("WINMM.DLL");
    v9x_time = winmm != 0
        ? (V9X_TIMEGETTIME)GetProcAddress(winmm, "timeGetTime") : 0;
    ddraw_module = LoadLibraryA("DDRAW.DLL");
    create = ddraw_module != 0
        ? (V9X_DDCREATE)GetProcAddress(ddraw_module, "DirectDrawCreate")
        : 0;
    if (v9x_time == 0 || create == 0) {
        v9x_write_result("FAIL-LOAD");
        ExitProcess(1u);
    }

    v9x_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = v9x_window_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "Velocity9xDdrawProbeWindow";
    RegisterClassA(&window_class);
    window = CreateWindowExA(0ul, window_class.lpszClassName,
                             "Velocity9x DirectDraw probe", WS_POPUP,
                             0, 0, 64, 64, 0, 0, window_class.hInstance, 0);
    if (window == 0) {
        v9x_write_result("FAIL-WINDOW");
        ExitProcess(1u);
    }
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);

    hr = create(0, &ddraw, 0);
    v9x_write_hresult("CreateHr", hr);
    if (hr != 0) {
        v9x_write_result("FAIL-CREATE");
        ExitProcess(1u);
    }

    v9x_zero(caps_buffer, sizeof(caps_buffer));
    caps_buffer[0] = sizeof(caps_buffer);
    hr = ddraw->vtbl->GetCaps(ddraw, caps_buffer, 0);
    v9x_write_hresult("GetCapsHr", hr);
    v9x_write_uint("ReportedCaps", caps_buffer[1]);
    v9x_write_ddraw_globals(ddraw);
    hr = ddraw->vtbl->GetVerticalBlankStatus(ddraw, &in_vblank);
    v9x_write_hresult("VBlankStatusHr", hr);
    v9x_write_uint("VBlankStatus", in_vblank ? 1ul : 0ul);

    v9x_zero(&d3d_result, sizeof(d3d_result));
    hr = ddraw->vtbl->QueryInterface(ddraw, &v9x_iid_d3d2,
                                     (void **)&d3d);
    v9x_write_hresult("D3DQueryHr", hr);
    if (hr == 0 && d3d != 0) {
        hr = d3d->vtbl->EnumDevices(d3d, v9x_enum_d3d_device,
                                    &d3d_result);
        v9x_write_hresult("D3DEnumHr", hr);
        v9x_write_uint("D3DHalFound", d3d_result.hal_found);
        v9x_write_uint("D3DHalFlags", d3d_result.flags);
        v9x_write_uint("D3DHalRenderDepth", d3d_result.render_depth);
        v9x_write_d3d_devices(&d3d_result);
    }

    /* Desktop mode and monitor frequency before any mode request. */
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (ddraw->vtbl->GetDisplayMode(ddraw, &desc) == 0) {
        v9x_write_mode("Desktop", &desc);
    }
    hr = ddraw->vtbl->GetMonitorFrequency(ddraw, &frequency);
    v9x_write_hresult("MonitorFreqHr", hr);
    v9x_write_uint("MonitorFreq", hr == 0 ? frequency : 0ul);

    /* Vertical-blank period from the desktop, no mode change involved. */
    hr = ddraw->vtbl->SetCooperativeLevel(ddraw, window, V9X_DDSCL_NORMAL);
    v9x_write_hresult("CoopNormalHr", hr);
    hr = ddraw->vtbl->WaitForVerticalBlank(ddraw, V9X_DDWAITVB_BLOCKBEGIN,
                                           0);
    v9x_write_hresult("VBlankHr", hr);
    if (hr == 0) {
        started = v9x_time();
        for (index = 0; index < 10; ++index) {
            ddraw->vtbl->WaitForVerticalBlank(ddraw,
                                              V9X_DDWAITVB_BLOCKBEGIN, 0);
        }
        v9x_write_uint("VBlank10Ms", v9x_time() - started);
    }

    /* The exact sequence a fullscreen game performs. */
    hr = ddraw->vtbl->SetCooperativeLevel(ddraw, window,
                                          V9X_DDSCL_EXCLUSIVE |
                                          V9X_DDSCL_FULLSCREEN |
                                          V9X_DDSCL_ALLOWMODEX);
    v9x_write_hresult("CoopExclusiveHr", hr);
    hr = ddraw->vtbl->WaitForVerticalBlank(ddraw, V9X_DDWAITVB_BLOCKBEGIN,
                                           0);
    v9x_write_hresult("ExclusiveVBlankHr", hr);
    /*
     * Palettized 8-bpp presentation, the path Doom95 uses.
     *
     * Doom asks DirectDraw for a 640x480x8 mode, attaches a 256-entry
     * palette and writes one index byte per pixel. If the driver hands back
     * a 16-bpp primary instead, those index bytes are read as half as many
     * RGB565 pixels: the picture ends up 320 columns wide with garbage
     * colours, which is exactly what the guest showed. This block records
     * the depth actually delivered and reads one known index back through
     * both the surface and the GDI screen DC, so a depth failure and a
     * palette failure can be told apart.
     */
    if (v9x_has_switch("/pal8")) {
        v9x_enum_modes(ddraw);
        v9x_pal8_mode_test(ddraw, "Pal8_640_480_", 640ul, 480ul);
        v9x_pal8_mode_test(ddraw, "Pal8_640_400_", 640ul, 400ul);
        v9x_pal8_mode_test(ddraw, "Pal8_320_240_", 320ul, 240ul);
        v9x_pal8_mode_test(ddraw, "Pal8_320_200_", 320ul, 200ul);
        v9x_write_result("PAL8");
        v9x_flush_results();
        ddraw->vtbl->RestoreDisplayMode(ddraw);
        ddraw->vtbl->SetCooperativeLevel(ddraw, window, V9X_DDSCL_NORMAL);
        ddraw->vtbl->Release(ddraw);
        DestroyWindow(window);
        ExitProcess(0u);
    }

    /* Persist the boundary before a mode switch: a hard lock must not make
     * a later operation look like the last successfully completed step. */
    if (v9x_has_switch("/modestress")) {
        v9x_write_uint("ModeCycle", 1ul);
    }
    v9x_write_result("BEFORE-SETMODE");
    v9x_flush_results();
    /* /800x600: the flip chain at 800x600x16, whose back buffer starts
     * 960000 bytes in - not on a 4 KB page, unlike every 640x480 depth - so
     * a plane that pans by a sub-page offset (Ivy Bridge's PRI_LINOFF) is
     * exercised. The rest of the probe is unchanged. */
    if (v9x_has_switch("/800x600")) {
        hr = ddraw->vtbl->SetDisplayMode(ddraw, 800ul, 600ul, 16ul);
    } else {
        hr = ddraw->vtbl->SetDisplayMode(ddraw, 640ul, 480ul, 16ul);
    }
    v9x_write_hresult("SetModeHr", hr);
    v9x_write_result("AFTER-SETMODE");
    v9x_flush_results();
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (ddraw->vtbl->GetDisplayMode(ddraw, &desc) == 0) {
        v9x_write_mode("AfterMode", &desc);
    }

    if (v9x_has_switch("/modeonly") || v9x_has_switch("/modestress")) {
        HRESULT first_mode_hr = hr;
        v9x_write_result("BEFORE-RESTOREMODE");
        v9x_flush_results();
        hr = ddraw->vtbl->RestoreDisplayMode(ddraw);
        v9x_write_hresult("RestoreModeHr", hr);
        v9x_write_result("AFTER-RESTOREMODE");
        v9x_flush_results();
        if (first_mode_hr != 0) { hr = first_mode_hr; }
        if (v9x_has_switch("/modestress") && hr == 0) {
            /* Repeated transitions without any 3D draws isolate mode
             * lifecycle failures from record submission. Include the first
             * switch above in the total of 32 complete round trips. */
            for (index = 1ul; index < 32ul; ++index) {
                v9x_write_stage("ModeCycle", index + 1ul);
                v9x_write_result("BEFORE-SETMODE");
                v9x_flush_results();
                hr = ddraw->vtbl->SetDisplayMode(ddraw, 640ul, 480ul, 16ul);
                v9x_write_hresult("SetModeHr", hr);
                v9x_write_result("AFTER-SETMODE");
                v9x_flush_results();
                if (hr != 0) { break; }
                v9x_write_result("BEFORE-RESTOREMODE");
                v9x_flush_results();
                hr = ddraw->vtbl->RestoreDisplayMode(ddraw);
                v9x_write_hresult("RestoreModeHr", hr);
                v9x_write_result("AFTER-RESTOREMODE");
                v9x_flush_results();
                if (hr != 0) { break; }
            }
        }
        ddraw->vtbl->SetCooperativeLevel(ddraw, window, V9X_DDSCL_NORMAL);
        ddraw->vtbl->Release(ddraw);
        DestroyWindow(window);
        v9x_write_result(hr != 0 ? "FAIL-MODE" :
            (v9x_has_switch("/modestress") ? "MODESTRESS" : "MODEONLY"));
        v9x_flush_results();
        ExitProcess(hr != 0 ? 1u : 0u);
    }

    /*
     * The flipping chain, asked for as a 3D-capable one first.
     *
     * A game in exclusive mode renders onto the back buffer of this chain, and
     * Direct3D will only point a device at a surface created with
     * DDSCAPS_3DDEVICE - without it, SetRenderTarget refuses the back buffer
     * (measured on the emulated ViRGE/DX: 0x88760064). Every render target
     * this probe used before was an offscreen surface, so the cap was never
     * needed and never asked for, and the whole of what an application
     * actually draws onto went unmeasured.
     *
     * The fall-back matters as much as the request. A driver that refuses a
     * 3D-capable primary chain must not take the rest of the probe down with
     * it, so the plain chain is created instead and PrimaryChain3dHr says
     * which one this run got. The Chain_* rung is skipped on the fall-back
     * rather than reporting a failure it did not measure.
     */
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_BACKBUFFERCOUNT;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_PRIMARYSURFACE | V9X_DDSCAPS_FLIP |
                          V9X_DDSCAPS_COMPLEX | V9X_DDSCAPS_3DDEVICE;
    desc.dwBackBufferCount = 1ul;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &primary, 0);
    v9x_write_hresult("PrimaryChain3dHr", hr);
    if (hr != 0) {
        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_BACKBUFFERCOUNT;
        desc.ddsCaps.dwCaps = V9X_DDSCAPS_PRIMARYSURFACE | V9X_DDSCAPS_FLIP |
                              V9X_DDSCAPS_COMPLEX;
        desc.dwBackBufferCount = 1ul;
        hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &primary, 0);
    }
    v9x_write_hresult("PrimaryHr", hr);
    if (hr == 0) {
        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        if (primary->vtbl->GetSurfaceDesc(primary, &desc) == 0) {
            v9x_write_mode("Primary", &desc);
            v9x_write_uint("PrimaryPitch", (DWORD)desc.lPitch);
        }
        caps.dwCaps = V9X_DDSCAPS_BACKBUFFER;
        hr = primary->vtbl->GetAttachedSurface(primary, &caps, &backbuffer);
        v9x_write_hresult("BackbufferHr", hr);
    }

    /*
     * Legacy device creation, on its own render target.
     *
     * The rest of this probe creates its Direct3D device through
     * IDirect3D2::CreateDevice. A DirectX 2/3-era application cannot: it
     * holds only IID_IDirect3D and creates the device by calling
     * QueryInterface for the enumerated device GUID on the render-target
     * surface. Both routes reach the same HAL, but only one of them was
     * covered, so a failure specific to the legacy route would have been
     * invisible. It passes today; keep it covered. A separate surface keeps
     * the attempt from disturbing the IDirect3D2 device below.
     */
    if (d3d_result.hal_found != 0ul) {
        struct v9x_dds *legacy_target = 0;
        void *legacy_d3d = 0;
        void *legacy_device = 0;

        hr = ddraw->vtbl->QueryInterface(ddraw, &v9x_iid_d3d, &legacy_d3d);
        v9x_write_hresult("D3DV1InterfaceHr", hr);

        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
        desc.dwWidth = 64ul;
        desc.dwHeight = 64ul;
        desc.ddsCaps.dwCaps = V9X_DDSCAPS_3DDEVICE |
                              V9X_DDSCAPS_OFFSCREENPLAIN |
                              V9X_DDSCAPS_VIDEOMEMORY;
        hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &legacy_target, 0);
        v9x_write_hresult("D3DV1TargetHr", hr);
        if (hr == 0 && legacy_target != 0) {
            hr = legacy_target->vtbl->QueryInterface(
                legacy_target, &v9x_iid_d3d_hal, &legacy_device);
            v9x_write_hresult("D3DV1DeviceHr", hr);
            v9x_write_uint("D3DV1DeviceOk",
                           hr == 0 && legacy_device != 0 ? 1ul : 0ul);
            if (legacy_device != 0) {
                struct v9x_dds *unknown = (struct v9x_dds *)legacy_device;

                unknown->vtbl->Release(unknown);
            }
            legacy_target->vtbl->Release(legacy_target);
        }
        if (legacy_d3d != 0) {
            struct v9x_dds *unknown = (struct v9x_dds *)legacy_d3d;

            unknown->vtbl->Release(unknown);
        }
    }

    if (d3d != 0 && d3d_result.hal_found != 0ul) {
        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
        desc.dwWidth = 64ul;
        desc.dwHeight = 64ul;
        desc.ddsCaps.dwCaps = V9X_DDSCAPS_3DDEVICE |
                              V9X_DDSCAPS_OFFSCREENPLAIN |
                              V9X_DDSCAPS_VIDEOMEMORY;
        hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &d3d_target, 0);
        v9x_write_hresult("D3DTargetHr", hr);
        v9x_surface_layout(d3d_target, &target_layout);
        if (target_layout.valid != 0ul) {
            expect_red = v9x_layout_pack(&target_layout, 255ul, 0ul, 0ul);
            expect_green = v9x_layout_pack(&target_layout, 0ul, 255ul, 0ul);
            expect_blue = v9x_layout_pack(&target_layout, 0ul, 0ul, 255ul);
            expect_white = v9x_layout_pack(&target_layout, 255ul, 255ul,
                                           255ul);
        }
        /* Recorded so a result file says which constants its Ok keys used.
         * Without these, a key that flipped between two runs looks like a
         * driver change when it may be a surface-format change. */
        v9x_write_uint("D3DTargetFormatValid", target_layout.valid);
        v9x_write_uint("D3DTargetRMask", target_layout.red_mask);
        v9x_write_uint("D3DTargetGMask", target_layout.green_mask);
        v9x_write_uint("D3DTargetBMask", target_layout.blue_mask);
        v9x_write_uint("D3DExpectRed", expect_red);
        v9x_write_uint("D3DExpectGreen", expect_green);
        v9x_write_uint("D3DExpectBlue", expect_blue);
        v9x_write_uint("D3DExpectWhite", expect_white);
        if (hr == 0 && d3d_target != 0) {
            hr = d3d->vtbl->CreateDevice(d3d, &v9x_iid_d3d_hal,
                                         d3d_target, &d3d_device);
            v9x_write_hresult("D3DCreateDeviceHr", hr);
            if (hr == 0 && d3d_device != 0) {
                HRESULT begin_hr;
                HRESULT draw_hr;
                HRESULT end_hr;
                HRESULT viewport_hr;
                HRESULT texture_hr;
                HRESULT texture2_hr;
                HRESULT swap_hr;
                HRESULT state_hr;
                DWORD texture_handle = 0ul;
                DWORD texture_handle2 = 0ul;
                DWORD trilinear_raw;
                V9X_D3D_VIEWPORT_DESC2 viewport_desc;

                /* Before anything is asked of it. Every pixel result below is
                 * only about this driver if this device is the HAL. */
                v9x_report_device("D3DMain", d3d_device);

                v9x_zero(&texture_result, sizeof(texture_result));
                texture_hr = d3d_device->vtbl->EnumTextureFormats(
                    d3d_device, v9x_enum_texture_format, &texture_result);
                v9x_write_hresult("TexEnumHr", texture_hr);
                v9x_write_uint("TexFormatCount", texture_result.count);
                v9x_write_uint("TexFormat565", texture_result.rgb565);
                v9x_write_uint("TexFormat1555", texture_result.argb1555);
                v9x_write_uint("TexFormat4444", texture_result.argb4444);
                {
                    DWORD i;
                    char key[32];

                    for (i = 0ul; i < texture_result.count &&
                                  i < V9X_TEXTURE_ENUM_MAX; ++i) {
                        wsprintfA(key, "TexFmt%luBits", i);
                        v9x_write_uint(key, texture_result.bits[i]);
                        wsprintfA(key, "TexFmt%luFlags", i);
                        v9x_write_hresult(key, (HRESULT)texture_result.flags[i]);
                        wsprintfA(key, "TexFmt%luR", i);
                        v9x_write_hresult(key, (HRESULT)texture_result.red[i]);
                        wsprintfA(key, "TexFmt%luG", i);
                        v9x_write_hresult(key, (HRESULT)texture_result.green[i]);
                        wsprintfA(key, "TexFmt%luB", i);
                        v9x_write_hresult(key, (HRESULT)texture_result.blue[i]);
                        wsprintfA(key, "TexFmt%luA", i);
                        v9x_write_hresult(key, (HRESULT)texture_result.alpha[i]);
                    }
                }

                v9x_zero(&desc, sizeof(desc));
                desc.dwSize = sizeof(desc);
                desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                               V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                desc.dwWidth = 64ul;
                desc.dwHeight = 64ul;
                desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                texture_hr = ddraw->vtbl->CreateSurface(
                    ddraw, &desc, &texture_surface, 0);
                v9x_write_hresult("TexSurfaceHr", texture_hr);
                v9x_zero(&desc, sizeof(desc));
                desc.dwSize = sizeof(desc);
                desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                               V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT |
                               V9X_DDSD_MIPMAPCOUNT;
                desc.dwWidth = 64ul;
                desc.dwHeight = 64ul;
                desc.dwMipMapCount = 2ul;
                desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE |
                                      V9X_DDSCAPS_COMPLEX |
                                      V9X_DDSCAPS_MIPMAP |
                                      V9X_DDSCAPS_VIDEOMEMORY;
                desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                texture2_hr = ddraw->vtbl->CreateSurface(
                    ddraw, &desc, &texture_surface2, 0);
                v9x_write_hresult("TexSurface2Hr", texture2_hr);
                if (texture_hr == 0 && texture_surface != 0) {
                    /* Both 16-bit halves of the DWORD pattern: a pattern of 0x83e0 alone
                     * filled every other texel black, and every texture rung
                     * that sampled an odd column read the fill, not the
                     * engine. Caught 2026-09-03. */
                    v9x_fill_surface(texture_surface, 0x83e083e0ul);
                }
                if (texture2_hr == 0 && texture_surface2 != 0) {
                    V9X_DDSURFACEDESC mip_desc;

                    v9x_zero(&mip_desc, sizeof(mip_desc));
                    mip_desc.dwSize = sizeof(mip_desc);
                    if (texture_surface2->vtbl->GetSurfaceDesc(
                            texture_surface2, &mip_desc) == 0) {
                        v9x_write_uint("TexMipTopW", mip_desc.dwWidth);
                        v9x_write_uint("TexMipTopH", mip_desc.dwHeight);
                        v9x_write_uint("TexMipTopPitch", (DWORD)mip_desc.lPitch);
                        v9x_write_uint("TexMipTopAddress", (DWORD)mip_desc.lpSurface);
                        v9x_write_uint("TexMipTopCaps",
                                       mip_desc.ddsCaps.dwCaps);
                    }
                    v9x_fill_surface(texture_surface2, 0x83e083e0ul);
                    caps.dwCaps = V9X_DDSCAPS_MIPMAP;
                    texture2_hr = texture_surface2->vtbl->GetAttachedSurface(
                        texture_surface2, &caps, &texture_mip_level);
                    v9x_write_hresult("TexMipLevelHr", texture2_hr);
                    if (texture2_hr == 0 && texture_mip_level != 0) {
                        v9x_zero(&mip_desc, sizeof(mip_desc));
                        mip_desc.dwSize = sizeof(mip_desc);
                        if (texture_mip_level->vtbl->GetSurfaceDesc(
                                texture_mip_level, &mip_desc) == 0) {
                            v9x_write_uint("TexMipLevelW", mip_desc.dwWidth);
                            v9x_write_uint("TexMipLevelH", mip_desc.dwHeight);
                            v9x_write_uint("TexMipLevelPitch",
                                           (DWORD)mip_desc.lPitch);
                            v9x_write_uint("TexMipLevelAddress",
                                           (DWORD)mip_desc.lpSurface);
                            v9x_write_uint("TexMipLevelCaps",
                                           mip_desc.ddsCaps.dwCaps);
                        }
                        v9x_fill_surface(texture_mip_level, 0x801f801ful);
                    }
                    /* Where the two levels are, by Lock (GetSurfaceDesc
                     * leaves lpSurface 0): the Mach64 samples level 1 only
                     * at a 4 KiB boundary. 2026-09-29. */
                    if (texture2_hr == 0 && texture_mip_level != 0) {
                        v9x_zero(&mip_desc, sizeof(mip_desc));
                        mip_desc.dwSize = sizeof(mip_desc);
                        if (texture_surface2->vtbl->Lock(texture_surface2, 0,
                                &mip_desc, V9X_DDLOCK_WAIT, 0) == 0) {
                            v9x_write_uint("TexMipTopLock",
                                           (DWORD)mip_desc.lpSurface);
                            texture_surface2->vtbl->Unlock(texture_surface2,
                                                           0);
                        }
                        v9x_zero(&mip_desc, sizeof(mip_desc));
                        mip_desc.dwSize = sizeof(mip_desc);
                        if (texture_mip_level->vtbl->Lock(texture_mip_level,
                                0, &mip_desc, V9X_DDLOCK_WAIT, 0) == 0) {
                            v9x_write_uint("TexMipLevelLock",
                                           (DWORD)mip_desc.lpSurface);
                            texture_mip_level->vtbl->Unlock(texture_mip_level,
                                                            0);
                        }
                    }
                }

                if (texture_hr == 0 && texture_surface != 0) {
                    texture_hr = texture_surface->vtbl->QueryInterface(
                        texture_surface, &v9x_iid_d3d_texture2,
                        (void **)&texture);
                }
                if (texture_hr == 0 && texture != 0) {
                    texture_hr = texture->vtbl->GetHandle(
                        texture, d3d_device, &texture_handle);
                }
                if (texture2_hr == 0 && texture_surface2 != 0) {
                    texture2_hr = texture_surface2->vtbl->QueryInterface(
                        texture_surface2, &v9x_iid_d3d_texture2,
                        (void **)&texture2);
                }
                if (texture2_hr == 0 && texture2 != 0) {
                    texture2_hr = texture2->vtbl->GetHandle(
                        texture2, d3d_device, &texture_handle2);
                }
                v9x_write_hresult("TexHandleHr",
                    texture_hr != 0 ? texture_hr : texture2_hr);
                v9x_write_uint("TexHandle", texture_handle);
                v9x_write_uint("TexHandle2", texture_handle2);

                swap_hr = texture_hr != 0 ? texture_hr : texture2_hr;
                if (swap_hr == 0) {
                    swap_hr = texture2->vtbl->Load(texture2, texture);
                }
                v9x_write_hresult("TexLoadHr", swap_hr);
                if (swap_hr == 0) {
                    swap_hr = d3d_device->vtbl->SwapTextureHandles(
                        d3d_device, texture, texture2);
                }
                v9x_write_hresult("TexSwapHr", swap_hr);
                if (texture_surface2 != 0) {
                    v9x_fill_surface(texture_surface2, 0x83e083e0ul);
                }
                if (texture_mip_level != 0) {
                    v9x_fill_surface(texture_mip_level, 0x801f801ful);
                }

                viewport_hr = d3d->vtbl->CreateViewport(
                    d3d, (void **)&d3d_viewport, 0);
                v9x_write_hresult("D3DCreateViewportHr", viewport_hr);
                if (viewport_hr == 0 && d3d_viewport != 0) {
                    viewport_hr = d3d_device->vtbl->AddViewport(
                        d3d_device, d3d_viewport);
                }
                v9x_write_hresult("D3DAddViewportHr", viewport_hr);
                if (viewport_hr == 0) {
                    v9x_zero(&viewport_desc, sizeof(viewport_desc));
                    viewport_desc.dwSize = sizeof(viewport_desc);
                    viewport_desc.dwWidth = 64ul;
                    viewport_desc.dwHeight = 64ul;
                    viewport_desc.dvClipX = -1.0f;
                    viewport_desc.dvClipY = 1.0f;
                    viewport_desc.dvClipWidth = 2.0f;
                    viewport_desc.dvClipHeight = 2.0f;
                    viewport_desc.dvMinZ = 0.0f;
                    viewport_desc.dvMaxZ = 1.0f;
                    viewport_hr = d3d_viewport->vtbl->SetViewport2(
                        d3d_viewport, &viewport_desc);
                }
                v9x_write_hresult("D3DSetViewportHr", viewport_hr);
                if (viewport_hr == 0) {
                    viewport_hr = d3d_device->vtbl->SetCurrentViewport(
                        d3d_device, d3d_viewport);
                }
                v9x_write_hresult("D3DCurrentViewportHr", viewport_hr);

                v9x_fill_surface(d3d_target, 0ul);
                /* Exercise the fractional S11.20 setup path advertised by
                 * D3DPRASTERCAPS_SUBPIXEL, not only integer coordinates. */
                triangle[0].sx = 8.25f;
                triangle[0].sy = 8.25f;
                triangle[0].sz = 0.0f;
                triangle[0].rhw = 1.0f;
                triangle[0].color = 0xffff0000ul;
                triangle[0].specular = 0ul;
                triangle[0].tu = 0.0f;
                triangle[0].tv = 0.0f;
                triangle[1] = triangle[0];
                triangle[1].sx = 55.75f;
                triangle[2] = triangle[0];
                triangle[2].sy = 55.75f;

                begin_hr = viewport_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : viewport_hr;
                v9x_write_hresult("D3DBeginSceneHr", begin_hr);
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    v9x_write_hresult("D3DDrawPrimitiveHr", draw_hr);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_hresult("D3DEndSceneHr", end_hr);
                v9x_write_uint("D3DTrianglePixelRaw",
                               v9x_surface_pixel16(d3d_target, 16ul, 16ul));
                v9x_write_uint("D3DTrianglePixelOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                               expect_red) ? 1ul : 0ul);

                /*
                 * The same triangle with its vertex order reversed, then the
                 * other half of the same square in both orders.
                 *
                 * Every triangle this probe drew before 2026-09-03 was wound
                 * the same way, and the software rasterizer's independence
                 * from vertex order is host-tested while the ViRGE engine's
                 * never was. A quad's two triangles are commonly wound in
                 * opposite directions, and Final Reality's 3D scene on the
                 * emulated ViRGE lost one triangle of every quad as the clear
                 * colour while the same scene on the software engine lost
                 * none. An engine whose span setup walks the wrong way for one
                 * winding puts those spans outside the clip rectangle and
                 * draws nothing - which is exactly what that looks like.
                 */
                {
                    V9X_D3DTLVERTEX wound[3];
                    HRESULT cull_hr;

                    /*
                     * Culling off first. Direct3D's default is CULLMODE=CCW
                     * and the runtime applies it before the HAL sees the
                     * triangle, so without this the reversed rungs below
                     * measure the runtime, not the driver: they read 0 on the
                     * software engine too, whose rasterizer is order-
                     * independent by host test. Restored to CCW afterwards so
                     * the rungs that follow see the state they were written
                     * against.
                     */
                    cull_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_CULLMODE,
                        V9X_D3DCULL_NONE);
                    v9x_write_hresult("D3DCullNoneHr", cull_hr);

                    {
                        static const BYTE permutation[6][3] = {
                            { 0u, 1u, 2u }, { 0u, 2u, 1u },
                            { 1u, 0u, 2u }, { 1u, 2u, 0u },
                            { 2u, 0u, 1u }, { 2u, 1u, 0u }
                        };
                        V9X_D3DTLVERTEX permuted[3];
                        DWORD permutation_ok = cull_hr == 0 ? 1ul : 0ul;
                        DWORD mismatch;
                        DWORD p;
                        DWORD v;
                        char mismatch_key[] = "D3DSlotPerm0Mismatch";

                        for (p = 0ul; p < 6ul; ++p) {
                            v9x_fill_surface(d3d_target, 0ul);
                            for (v = 0ul; v < 3ul; ++v) {
                                permuted[v] = triangle[permutation[p][v]];
                            }
                            begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                            if (begin_hr == 0) {
                                draw_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, permuted, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                            } else {
                                draw_hr = begin_hr;
                                end_hr = begin_hr;
                            }
                            if (p == 0ul) {
                                mismatch = v9x_surface_capture16(
                                    d3d_target,
                                    v9x_m64_permutation_reference) != 0ul
                                    ? 0ul : 0xfffffffful;
                            } else {
                                mismatch = v9x_surface_compare16(
                                    d3d_target,
                                    v9x_m64_permutation_reference);
                            }
                            mismatch_key[11] = (char)('0' + p);
                            v9x_write_uint(mismatch_key, mismatch);
                            if (begin_hr != 0 || draw_hr != 0 || end_hr != 0 ||
                                mismatch != 0ul) {
                                permutation_ok = 0ul;
                            }
                        }
                        v9x_write_uint("D3DSlotPermutationsOk", permutation_ok);
                    }

                    {
                        V9X_D3DTLVERTEX fan[6];
                        DWORD partial_ok = 1ul;
                        DWORD mismatch;

                        fan[0] = triangle[0];
                        fan[1] = triangle[1];
                        fan[2] = triangle[2];
                        fan[3] = triangle[0];
                        fan[4] = triangle[2];
                        fan[5] = triangle[1];
                        fan[5].sx = 55.75f;
                        fan[5].sy = 55.75f;

                        v9x_fill_surface(d3d_target, 0ul);
                        begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, fan, 3ul, 0ul);
                            if (draw_hr == 0) {
                                draw_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, fan + 3, 3ul, 0ul);
                            }
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        } else {
                            draw_hr = begin_hr;
                            end_hr = begin_hr;
                        }
                        if (begin_hr != 0 || draw_hr != 0 || end_hr != 0 ||
                            v9x_surface_capture16(d3d_target,
                                v9x_m64_permutation_reference) == 0ul) {
                            partial_ok = 0ul;
                        }

                        v9x_fill_surface(d3d_target, 0ul);
                        begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, fan, 6ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        } else {
                            draw_hr = begin_hr;
                            end_hr = begin_hr;
                        }
                        mismatch = v9x_surface_compare16(
                            d3d_target, v9x_m64_permutation_reference);
                        v9x_write_uint("D3DSlotPartialMismatch", mismatch);
                        if (begin_hr != 0 || draw_hr != 0 || end_hr != 0 ||
                            mismatch != 0ul) {
                            partial_ok = 0ul;
                        }
                        v9x_write_uint("D3DSlotPartialOk", partial_ok);
                    }

                    v9x_fill_surface(d3d_target, 0ul);
                    wound[0] = triangle[0];
                    wound[1] = triangle[2];
                    wound[2] = triangle[1];
                    begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                    if (begin_hr == 0) {
                        draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, wound, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                    } else {
                        draw_hr = begin_hr;
                        end_hr = begin_hr;
                    }
                    v9x_write_uint("D3DTriangleReverseRaw",
                                   v9x_surface_pixel16(d3d_target, 16ul,
                                                       16ul));
                    v9x_write_uint("D3DTriangleReverseOk",
                        draw_hr == 0 && end_hr == 0 &&
                        v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                                   expect_red) ? 1ul : 0ul);

                    /* The other half of the square: (55.75,8.25),
                     * (55.75,55.75), (8.25,55.75), sampled at (48,48). First
                     * in that order, then reversed. */
                    v9x_fill_surface(d3d_target, 0ul);
                    wound[0] = triangle[0];
                    wound[0].sx = 55.75f;
                    wound[0].sy = 8.25f;
                    wound[1] = triangle[0];
                    wound[1].sx = 55.75f;
                    wound[1].sy = 55.75f;
                    wound[2] = triangle[0];
                    wound[2].sx = 8.25f;
                    wound[2].sy = 55.75f;
                    begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                    if (begin_hr == 0) {
                        draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, wound, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                    } else {
                        draw_hr = begin_hr;
                        end_hr = begin_hr;
                    }
                    v9x_write_uint("D3DTriangleOtherHalfRaw",
                                   v9x_surface_pixel16(d3d_target, 48ul,
                                                       48ul));
                    v9x_write_uint("D3DTriangleOtherHalfOk",
                        draw_hr == 0 && end_hr == 0 &&
                        v9x_surface_pixel16_equals(d3d_target, 48ul, 48ul,
                                                   expect_red) ? 1ul : 0ul);

                    v9x_fill_surface(d3d_target, 0ul);
                    {
                        V9X_D3DTLVERTEX swap = wound[1];
                        wound[1] = wound[2];
                        wound[2] = swap;
                    }
                    begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                    if (begin_hr == 0) {
                        draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, wound, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                    } else {
                        draw_hr = begin_hr;
                        end_hr = begin_hr;
                    }
                    v9x_write_uint("D3DTriangleOtherHalfReverseRaw",
                                   v9x_surface_pixel16(d3d_target, 48ul,
                                                       48ul));
                    v9x_write_uint("D3DTriangleOtherHalfReverseOk",
                        draw_hr == 0 && end_hr == 0 &&
                        v9x_surface_pixel16_equals(d3d_target, 48ul, 48ul,
                                                   expect_red) ? 1ul : 0ul);

                    /*
                     * A ladder of triangle shapes, still with culling off.
                     *
                     * Every triangle this probe drew before this ladder was
                     * the same comfortable right-angled shape. The core's
                     * clipper hands the engine something else entirely for a
                     * polygon that leaves the screen: a fan of slivers, flat-
                     * topped and flat-bottomed pieces, obtuse triangles whose
                     * long edge lies on either side, and edges running along
                     * the target border. Final Reality's scene on the emulated
                     * ViRGE lost whole triangles of that kind while the
                     * software engine, fed the same clipped fans, lost none.
                     * Each entry is a shape class, sampled at a point well
                     * inside it, in a 64x64 target.
                     */
                    {
                        static const struct v9x_shape {
                            float x0, y0, x1, y1, x2, y2;
                            DWORD px, py;
                            const char *key;
                        } shapes[] = {
                            /* flat top, apex below, long edge left */
                            {  4.f,  4.f, 60.f,  4.f,  4.f, 60.f, 12ul, 12ul, "D3DShapeFlatTopLRaw" },
                            /* flat top, apex below, long edge right */
                            {  4.f,  4.f, 60.f,  4.f, 60.f, 60.f, 52ul, 12ul, "D3DShapeFlatTopRRaw" },
                            /* flat bottom, apex above, long edge left */
                            {  4.f, 60.f, 60.f, 60.f,  4.f,  4.f, 12ul, 52ul, "D3DShapeFlatBotLRaw" },
                            /* flat bottom, apex above, long edge right */
                            {  4.f, 60.f, 60.f, 60.f, 60.f,  4.f, 52ul, 52ul, "D3DShapeFlatBotRRaw" },
                            /* obtuse, middle vertex far right of long edge */
                            {  4.f,  4.f, 60.f, 20.f,  8.f, 60.f, 20ul, 20ul, "D3DShapeObtuseRRaw" },
                            /* obtuse, middle vertex far left of long edge */
                            { 60.f,  4.f,  4.f, 20.f, 56.f, 60.f, 44ul, 20ul, "D3DShapeObtuseLRaw" },
                            /* acute, middle vertex right */
                            { 30.f,  4.f, 40.f, 32.f, 30.f, 60.f, 33ul, 32ul, "D3DShapeAcuteRRaw" },
                            /* acute, middle vertex left */
                            { 34.f,  4.f, 24.f, 32.f, 34.f, 60.f, 31ul, 32ul, "D3DShapeAcuteLRaw" },
                            /* wide sliver, three scanlines tall */
                            {  2.f, 30.f, 62.f, 31.f,  2.f, 33.f, 20ul, 31ul, "D3DShapeSliverRaw" },
                            /* edge on the left border */
                            {  0.f,  4.f,  0.f, 60.f, 40.f, 32.f,  8ul, 32ul, "D3DShapeBorderLRaw" },
                            /* edge on the right border (63 = width-1) */
                            { 63.f,  4.f, 63.f, 60.f, 24.f, 32.f, 55ul, 32ul, "D3DShapeBorderRRaw" },
                            /* edge on the bottom border (63 = height-1) */
                            {  4.f, 63.f, 60.f, 63.f, 32.f, 24.f, 32ul, 55ul, "D3DShapeBorderBRaw" }
                        };
                        DWORD shape;
                        DWORD shapes_ok = 0ul;

                        for (shape = 0ul;
                             shape < sizeof(shapes) / sizeof(shapes[0]);
                             ++shape) {
                            WORD raw;

                            v9x_fill_surface(d3d_target, 0ul);
                            wound[0] = triangle[0];
                            wound[0].sx = shapes[shape].x0;
                            wound[0].sy = shapes[shape].y0;
                            wound[1] = triangle[0];
                            wound[1].sx = shapes[shape].x1;
                            wound[1].sy = shapes[shape].y1;
                            wound[2] = triangle[0];
                            wound[2].sx = shapes[shape].x2;
                            wound[2].sy = shapes[shape].y2;
                            begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                            if (begin_hr == 0) {
                                draw_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, wound, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                            } else {
                                draw_hr = begin_hr;
                                end_hr = begin_hr;
                            }
                            raw = v9x_surface_pixel16(d3d_target,
                                                      shapes[shape].px,
                                                      shapes[shape].py);
                            v9x_write_uint(shapes[shape].key, raw);
                            if (draw_hr == 0 && end_hr == 0 &&
                                raw == (WORD)expect_red) {
                                ++shapes_ok;
                            }
                        }
                        v9x_write_uint("D3DShapesOk", shapes_ok);
                        v9x_write_uint("D3DShapesCount",
                                       (DWORD)(sizeof(shapes) /
                                               sizeof(shapes[0])));
                    }

                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_CULLMODE,
                        V9X_D3DCULL_CCW);

                    /* Put the original back for the rungs that follow. */
                    v9x_fill_surface(d3d_target, 0ul);
                    begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                    if (begin_hr == 0) {
                        draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                    }
                }
                v9x_write_uint("D3DSubpixelTriangleOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                               expect_red) ? 1ul : 0ul);

                /*
                 * Is it a triangle, or is it the triangle's bounding box?
                 *
                 * Nothing above can tell those apart: (16,16) is inside both.
                 * The vertices are (8.25,8.25), (55.75,8.25) and (8.25,55.75),
                 * so the hypotenuse is x + y = 64 and (48,48) is far outside
                 * the triangle while sitting squarely inside its box. The
                 * surface was cleared to zero before the draw, so an unpainted
                 * pixel is zero and a filled box is not.
                 *
                 * This exists because mode 2 shipped a deliberate bounding-box
                 * stub as its first stage - it was the instrument that proved
                 * the path on a card with no 3D engine - and the pixel it
                 * produced at (16,16) is indistinguishable from a rasterizer's.
                 * The colour is not asserted here: what the two engines call
                 * red is a separate open question recorded against
                 * D3DTrianglePixelRaw, and folding it in would make one key
                 * answer two questions.
                 */
                v9x_write_uint("D3DTriangleOutsideRaw",
                               v9x_surface_pixel16(d3d_target, 48ul, 48ul));
                v9x_write_uint("D3DTriangleShapeOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16(d3d_target, 16ul, 16ul) != 0u &&
                    v9x_surface_pixel16(d3d_target, 48ul, 48ul) == 0u
                        ? 1ul : 0ul);

                /*
                 * Does a triangle that overhangs the render target reach its
                 * last row and column?
                 *
                 * The driver's clipper cuts geometry to [0, extent - 1], so
                 * the furthest coordinate any vertex can carry is the bottom
                 * row's top edge rather than its bottom. Under a coverage rule
                 * that samples pixel centres, that row's centre then sits half
                 * a pixel past the furthest thing the clipper will express and
                 * is never covered - a one-pixel dark line down the right and
                 * along the bottom of anything full-screen.
                 *
                 * Whether that happens is a property of the engine's coverage
                 * rule, and the two engines here have different ones, so it is
                 * measured rather than reasoned about. The centre key is the
                 * control: it says the triangle drew at all, which is what
                 * separates "the edge is missing" from "nothing is there".
                 *
                 * The vertices deliberately overhang by a wide margin so the
                 * clipper, not the geometry, is what decides the edge.
                 */
                v9x_fill_surface(d3d_target, 0ul);
                triangle[0].sx = -32.0f;
                triangle[0].sy = -32.0f;
                triangle[1] = triangle[0];
                triangle[1].sx = 224.0f;
                triangle[2] = triangle[0];
                triangle[2].sy = 224.0f;
                if (begin_hr == 0) {
                    HRESULT edge_begin =
                        d3d_device->vtbl->BeginScene(d3d_device);

                    if (edge_begin == 0) {
                        d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                        d3d_device->vtbl->EndScene(d3d_device);
                    }
                    v9x_write_hresult("D3DEdgeBeginSceneHr", edge_begin);
                }
                v9x_write_uint("D3DEdgeCentreRaw",
                               v9x_surface_pixel16(d3d_target, 32ul, 32ul));
                v9x_write_uint("D3DEdgeRightRaw",
                               v9x_surface_pixel16(d3d_target, 63ul, 32ul));
                v9x_write_uint("D3DEdgeBottomRaw",
                               v9x_surface_pixel16(d3d_target, 32ul, 63ul));
                v9x_write_uint("D3DEdgeTopLeftRaw",
                               v9x_surface_pixel16(d3d_target, 0ul, 0ul));

                /* Put the geometry back. Every test below this point reuses
                 * `triangle` for its own subject - specular, fog, alpha,
                 * texture - and reads the pixel at (16,16), which the
                 * overhanging triangle above does not put where they expect
                 * it. Leaving the coordinates changed would move six later
                 * results without touching the code that produces them. */
                triangle[0].sx = 8.25f;
                triangle[0].sy = 8.25f;
                triangle[1].sx = 55.75f;
                triangle[1].sy = 8.25f;
                triangle[2].sx = 8.25f;
                triangle[2].sy = 55.75f;

                /*
                 * The same triangle into a full-screen-sized render target.
                 *
                 * Every Direct3D test above draws into a 64x64 surface, which
                 * the heap places low in video memory and whose pitch is 128
                 * bytes. A game renders into something the size of the screen:
                 * a 640x480 target has a 1280-byte pitch and lands at a high
                 * offset, behind the primary and its back buffer. Those are
                 * the two values the engine's DEST_BASE and DEST_SRC_STRIDE
                 * registers carry, and nothing here has ever exercised them
                 * at a game's magnitudes.
                 *
                 * This exists because of a report from a physical S3 Trio3D on
                 * 2026-09-02: Final Reality's intro displayed, its 3D section
                 * rendered at 8 flips a second with no engine fault, and the
                 * screen stayed black throughout - while every 64x64 pixel
                 * test in this probe passed on the same machine and the same
                 * boot. An engine that draws correctly into a small target and
                 * wrongly into a large one produces exactly that, and no key
                 * here could tell.
                 *
                 * Read back through Lock rather than GDI, so this says
                 * something about where the engine wrote rather than about
                 * which page GDI owns - see the FlipPixelOk issue for what
                 * happens when that distinction is skipped.
                 *
                 * Behind /bigtarget rather than default, only because it is
                 * new: the probe's default set runs on every family and this
                 * has been through two targets. Promote it after an ATI and a
                 * VBE run.
                 *
                 * Its first version omitted the viewport that the 64x64 test
                 * above creates, and a device with no current viewport faults
                 * inside DrawPrimitive. It died on a physical Trio3D, an
                 * emulated ViRGE and an emulated Trio64 in software mode,
                 * which read like a defect in shared driver code and was a
                 * defect in this test. See
                 * docs\issues\2026-09-02-large-render-target-kills-the-caller.md
                 * for the retraction.
                 */
                if (v9x_has_switch("/bigtarget")) {
                    struct v9x_dds *big_target = 0;
                    struct v9x_d3d_device2 *big_device = 0;
                    struct v9x_d3d_viewport2 *big_viewport = 0;
                    HRESULT big_hr;
                    HRESULT big_draw = (HRESULT)V9X_DDERR_UNSUPPORTED;
                    WORD big_raw = 0xffffu;
                    WORD big_outside = 0xffffu;

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT;
                    desc.dwWidth = 640ul;
                    desc.dwHeight = 480ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_3DDEVICE |
                                          V9X_DDSCAPS_OFFSCREENPLAIN |
                                          V9X_DDSCAPS_VIDEOMEMORY;
                    big_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                        &big_target, 0);
                    v9x_write_hresult("D3DBigTargetHr", big_hr);
                    if (big_hr == 0 && big_target != 0) {
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        if (big_target->vtbl->GetSurfaceDesc(big_target,
                                                             &desc) == 0) {
                            v9x_write_uint("D3DBigPitch",
                                           (DWORD)desc.lPitch);
                        }
                        big_hr = d3d->vtbl->CreateDevice(d3d,
                                                         &v9x_iid_d3d_hal,
                                                         big_target,
                                                         &big_device);
                        v9x_write_hresult("D3DBigDeviceHr", big_hr);
                    }
                    if (big_hr == 0 && big_device != 0) {
                        /*
                         * Its own viewport, and this is not optional: a
                         * device with no current viewport faults inside
                         * DrawPrimitive. The first version of this test
                         * omitted it and died on every target - a real
                         * ViRGE-path chip, an emulated ViRGE and an emulated
                         * Trio64 in software mode - which reads exactly like
                         * a driver defect and was not one.
                         */
                        big_hr = d3d->vtbl->CreateViewport(
                            d3d, (void **)&big_viewport, 0);
                        if (big_hr == 0 && big_viewport != 0) {
                            big_hr = big_device->vtbl->AddViewport(
                                big_device, big_viewport);
                        }
                        if (big_hr == 0) {
                            v9x_zero(&viewport_desc, sizeof(viewport_desc));
                            viewport_desc.dwSize = sizeof(viewport_desc);
                            viewport_desc.dwWidth = 640ul;
                            viewport_desc.dwHeight = 480ul;
                            viewport_desc.dvClipX = -1.0f;
                            viewport_desc.dvClipY = 1.0f;
                            viewport_desc.dvClipWidth = 2.0f;
                            viewport_desc.dvClipHeight = 2.0f;
                            viewport_desc.dvMinZ = 0.0f;
                            viewport_desc.dvMaxZ = 1.0f;
                            big_hr = big_viewport->vtbl->SetViewport2(
                                big_viewport, &viewport_desc);
                        }
                        if (big_hr == 0) {
                            big_hr = big_device->vtbl->SetCurrentViewport(
                                big_device, big_viewport);
                        }
                        v9x_write_hresult("D3DBigViewportHr", big_hr);
                    }
                    if (big_hr == 0 && big_device != 0) {
                        v9x_write_uint("D3DBigStage", 1ul);
                        v9x_fill_surface(big_target, 0ul);
                        v9x_write_uint("D3DBigStage", 2ul);
                        /*
                         * Wholly inside the target, so that this test changes
                         * exactly one thing against the 64x64 case: the size
                         * of the render target, and with it the DEST_BASE
                         * offset and the 1280-byte stride.
                         *
                         * An earlier version ran to y = 503.75 in a 480-high
                         * target, which also made it the first large-target
                         * triangle the clipper had to cut - two variables at
                         * once, and no way to tell which mattered.
                         *
                         * (100,100) is inside; (400,300) is outside the
                         * hypotenuse and inside the bounding box.
                         */
                        triangle[0].sx = 8.25f;
                        triangle[0].sy = 8.25f;
                        triangle[1].sx = 503.75f;
                        triangle[1].sy = 8.25f;
                        triangle[2].sx = 8.25f;
                        triangle[2].sy = 400.75f;
                        if (big_device->vtbl->BeginScene(big_device) == 0) {
                            v9x_write_uint("D3DBigStage", 3ul);
                            big_draw = big_device->vtbl->DrawPrimitive(
                                big_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            v9x_write_uint("D3DBigStage", 4ul);
                            big_device->vtbl->EndScene(big_device);
                            v9x_write_uint("D3DBigStage", 5ul);
                        }
                        v9x_write_hresult("D3DBigDrawHr", big_draw);
                        big_raw = v9x_surface_pixel16(big_target, 100ul,
                                                      100ul);
                        v9x_write_uint("D3DBigStage", 6ul);
                        big_outside = v9x_surface_pixel16(big_target, 400ul,
                                                          300ul);
                        v9x_write_uint("D3DBigStage", 7ul);
                    }
                    v9x_write_uint("D3DBigRaw", big_raw);
                    v9x_write_uint("D3DBigOutsideRaw", big_outside);
                    v9x_write_uint("D3DBigShapeOk",
                        big_draw == 0 && big_raw != 0u && big_raw != 0xffffu &&
                        big_outside == 0u ? 1ul : 0ul);
                    if (big_viewport != 0) {
                        struct v9x_dds *unknown =
                            (struct v9x_dds *)big_viewport;

                        unknown->vtbl->Release(unknown);
                    }
                    if (big_device != 0) {
                        struct v9x_dds *unknown =
                            (struct v9x_dds *)big_device;

                        unknown->vtbl->Release(unknown);
                    }
                    if (big_target != 0) {
                        big_target->vtbl->Release(big_target);
                    }

                    /* Restore the 64x64 geometry for the tests below. */
                    triangle[0].sx = 8.25f;
                    triangle[0].sy = 8.25f;
                    triangle[1].sx = 55.75f;
                    triangle[1].sy = 8.25f;
                    triangle[2].sx = 8.25f;
                    triangle[2].sy = 55.75f;
                }

                v9x_fill_surface(d3d_target, 0ul);
                state_hr = d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_FOGENABLE, 0ul);
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_SPECULARENABLE, 1ul);
                }
                v9x_write_hresult("D3DSpecularStateHr", state_hr);
                triangle[0].color = 0xff000000ul;
                triangle[0].specular = 0xff00ff00ul;
                triangle[1].color = triangle[0].color;
                triangle[1].specular = triangle[0].specular;
                triangle[2].color = triangle[0].color;
                triangle[2].specular = triangle[0].specular;
                begin_hr = state_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : state_hr;
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_uint("D3DSpecularGouraudOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                               expect_green) ? 1ul : 0ul);

                /*
                 * Specular over a texture (2026-09-29): an 8x8 green texel,
                 * MODULATE with white, plus red specular. The add after the
                 * texture gives yellow; no add gives green.
                 */
                {
                    WORD spec_raw = 0u;
                    HRESULT spec_hr;
                    DWORD sc;

                    for (sc = 0ul; sc < 3ul; ++sc) {
                        triangle[sc].specular = 0xffff0000ul;
                    }
                    spec_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_MODULATE, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful, 0.25f, 0.25f,
                        &spec_raw);
                    /*
                     * Fog over a texture (2026-09-29): the same green texel,
                     * COPY, fog colour blue, the vertex fog factor in the
                     * specular alpha. 255 is no fog (green), 128 about
                     * half, 0 all fog (blue). Keys D3DFogTex<a>Raw, and
                     * D3DFogTexOk when all three hold.
                     */
                    {
                        static const DWORD fog_alpha[3] = {
                            0xff000000ul, 0x80000000ul, 0x00000000ul };
                        static const char *fog_key[3] = {
                            "D3DFogTex255Raw", "D3DFogTex128Raw",
                            "D3DFogTex0Raw" };
                        WORD fog_raw[3];
                        HRESULT fog_hr = 0;
                        DWORD fi;
                        int fog_ok;

                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_SPECULARENABLE, 0ul);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGCOLOR, 0x000000fful);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGENABLE, 1ul);
                        for (fi = 0ul; fi < 3ul; ++fi) {
                            for (sc = 0ul; sc < 3ul; ++sc) {
                                triangle[sc].specular = fog_alpha[fi];
                            }
                            fog_raw[fi] = 0u;
                            if (v9x_probe_tex8_draw(ddraw, d3d_device,
                                    d3d_target, triangle,
                                    &v9x_probe_tex8_1555, V9X_D3DTBLEND_COPY,
                                    V9X_D3DFILTER_NEAREST,
                                    V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                                    0.25f, 0.25f, &fog_raw[fi]) != 0) {
                                fog_hr = 1;
                            }
                            v9x_write_uint(fog_key[fi], fog_raw[fi]);
                        }
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGENABLE, 0ul);
                        fog_ok = fog_hr == 0 && target_layout.valid != 0ul &&
                            v9x_layout_green(&target_layout, fog_raw[0]) >= 197ul &&
                            v9x_layout_blue(&target_layout, fog_raw[0]) <= 33ul &&
                            v9x_layout_green(&target_layout, fog_raw[1]) >= 96ul &&
                            v9x_layout_green(&target_layout, fog_raw[1]) <= 160ul &&
                            v9x_layout_blue(&target_layout, fog_raw[1]) >= 96ul &&
                            v9x_layout_blue(&target_layout, fog_raw[1]) <= 160ul &&
                            v9x_layout_blue(&target_layout, fog_raw[2]) >= 197ul &&
                            v9x_layout_green(&target_layout, fog_raw[2]) <= 33ul;
                        v9x_write_uint("D3DFogTexOk", fog_ok ? 1ul : 0ul);
                    }
                    /*
                     * A fogged multiply (2026-10-15): the target white, a
                     * red RGB565 texel, COPY, blend DESTCOLOR/ZERO, fog
                     * colour blue and the vertex fog factor 255, 128 and 0.
                     * Over white the multiply is the fogged source, so a
                     * driver that fogs the blend reads red, a red-blue mix
                     * and blue; one that drops the fog reads red each time.
                     * Thief II's lightmap pass is this draw. Keys
                     * D3DFogMul<a>Raw, and D3DFogMulOk when all three hold.
                     */
                    {
                        static const V9X_PROBE_TEX8 mul_red = {
                            0x40ul, 0xf800ul, 0x07e0ul, 0x001ful, 0ul,
                            0xf800u, 0xf800u };
                        static const DWORD mul_alpha[3] = {
                            0xff000000ul, 0x80000000ul, 0x00000000ul };
                        static const char *mul_key[3] = {
                            "D3DFogMul255Raw", "D3DFogMul128Raw",
                            "D3DFogMul0Raw" };
                        WORD mul_raw[3];
                        HRESULT mul_hr = 0;
                        DWORD mi;
                        DWORD mc;

                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_SPECULARENABLE, 0ul);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGCOLOR, 0x000000fful);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGENABLE, 1ul);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_SRCBLEND,
                            V9X_D3DBLEND_DESTCOLOR);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_DESTBLEND,
                            V9X_D3DBLEND_ZERO_F);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                        v9x_probe_keep_target = 1;
                        for (mi = 0ul; mi < 3ul; ++mi) {
                            for (mc = 0ul; mc < 3ul; ++mc) {
                                triangle[mc].specular = mul_alpha[mi];
                            }
                            v9x_fill_surface(d3d_target, 0xfffffffful);
                            mul_raw[mi] = 0u;
                            if (v9x_probe_tex8_draw(ddraw, d3d_device,
                                    d3d_target, triangle, &mul_red,
                                    V9X_D3DTBLEND_COPY,
                                    V9X_D3DFILTER_NEAREST,
                                    V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                                    0.25f, 0.25f, &mul_raw[mi]) != 0) {
                                mul_hr = 1;
                            }
                            v9x_write_uint(mul_key[mi], mul_raw[mi]);
                        }
                        v9x_probe_keep_target = 0;
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_SRCBLEND,
                            V9X_D3DBLEND_ONE_F);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGENABLE, 0ul);
                        v9x_write_uint("D3DFogMulOk",
                            mul_hr == 0 && target_layout.valid != 0ul &&
                            v9x_layout_red(&target_layout, mul_raw[0]) >= 197ul &&
                            v9x_layout_blue(&target_layout, mul_raw[0]) <= 33ul &&
                            v9x_layout_red(&target_layout, mul_raw[1]) >= 96ul &&
                            v9x_layout_red(&target_layout, mul_raw[1]) <= 160ul &&
                            v9x_layout_blue(&target_layout, mul_raw[1]) >= 96ul &&
                            v9x_layout_blue(&target_layout, mul_raw[1]) <= 160ul &&
                            v9x_layout_blue(&target_layout, mul_raw[2]) >= 197ul &&
                            v9x_layout_red(&target_layout, mul_raw[2]) <= 33ul
                            ? 1ul : 0ul);
                    }
                    v9x_write_uint("D3DSpecularTexRaw", spec_raw);
                    v9x_write_uint("D3DSpecularTexOk",
                        spec_hr == 0 && target_layout.valid != 0ul &&
                        v9x_layout_red(&target_layout, spec_raw) >= 197ul &&
                        v9x_layout_green(&target_layout, spec_raw) >= 197ul &&
                        v9x_layout_blue(&target_layout, spec_raw) <= 33ul
                        ? 1ul : 0ul);
                    for (sc = 0ul; sc < 3ul; ++sc) {
                        triangle[sc].specular = 0ul;
                    }
                }

                v9x_fill_surface(d3d_target, 0ul);
                state_hr = d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_SPECULARENABLE, 0ul);
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_FOGCOLOR,
                        0x000000fful);
                }
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_FOGENABLE, 1ul);
                }
                v9x_write_hresult("D3DFogStateHr", state_hr);
                triangle[0].color = 0xffff0000ul;
                triangle[0].specular = 0x00000000ul;
                triangle[1].color = triangle[0].color;
                triangle[1].specular = triangle[0].specular;
                triangle[2].color = triangle[0].color;
                triangle[2].specular = triangle[0].specular;
                begin_hr = state_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : state_hr;
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_uint("D3DDepthFogOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                               expect_blue) ? 1ul : 0ul);

                /*
                 * Table fog (2026-10-14): a red triangle at one depth, fog
                 * colour blue, FOGTABLEMODE and its range set, and the
                 * vertex fog factor 255 - so any fog seen is the table's,
                 * which the HAL computes per vertex (d3d_fog.h). Expected
                 * red is 255 * f: LINEAR 0..1 at z 0, 0.5 and 1; EXP and
                 * EXP2 at density 2; and LINEAR 100..500, eye units, at
                 * W = 400. Keys D3DTableFog<n>Raw, <n>Red, <n>Blue, and
                 * D3DTableFogOk when every red is within 16 of expected
                 * and blue is 255 - red within 16.
                 */
                {
                    static const DWORD tf_mode[6] = { 3ul, 3ul, 3ul, 1ul, 2ul, 3ul };
                    static const float tf_start[6] = {
                        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 100.0f };
                    static const float tf_end[6] = {
                        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 500.0f };
                    static const float tf_density[6] = {
                        1.0f, 1.0f, 1.0f, 2.0f, 2.0f, 1.0f };
                    static const float tf_z[6] = {
                        0.5f, 0.0f, 1.0f, 0.5f, 1.0f, 0.5f };
                    static const float tf_rhw[6] = {
                        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0025f };
                    static const DWORD tf_red[6] = {
                        128ul, 255ul, 0ul, 94ul, 5ul, 64ul };
                    static const char *tf_key[6] = {
                        "D3DTableFog0", "D3DTableFog1", "D3DTableFog2",
                        "D3DTableFog3", "D3DTableFog4", "D3DTableFog5" };
                    union { float f; DWORD d; } tf_bits;
                    char tf_name[32];
                    WORD tf_raw;
                    DWORD tf_index;
                    DWORD tf_v;
                    DWORD tf_r;
                    DWORD tf_b;
                    int tf_ok = target_layout.valid != 0ul;

                    for (tf_index = 0ul; tf_index < 6ul; ++tf_index) {
                        v9x_fill_surface(d3d_target, 0ul);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGTABLEMODE,
                            tf_mode[tf_index]);
                        tf_bits.f = tf_start[tf_index];
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGTABLESTART, tf_bits.d);
                        tf_bits.f = tf_end[tf_index];
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGTABLEEND, tf_bits.d);
                        tf_bits.f = tf_density[tf_index];
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_FOGTABLEDENSITY, tf_bits.d);
                        for (tf_v = 0ul; tf_v < 3ul; ++tf_v) {
                            triangle[tf_v].color = 0xffff0000ul;
                            triangle[tf_v].specular = 0xff000000ul;
                            triangle[tf_v].sz = tf_z[tf_index];
                            triangle[tf_v].rhw = tf_rhw[tf_index];
                        }
                        begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        } else {
                            draw_hr = begin_hr;
                            end_hr = begin_hr;
                        }
                        tf_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                        tf_r = target_layout.valid != 0ul
                            ? v9x_layout_red(&target_layout, tf_raw) : 0ul;
                        tf_b = target_layout.valid != 0ul
                            ? v9x_layout_blue(&target_layout, tf_raw) : 0ul;
                        wsprintfA(tf_name, "%sRaw", tf_key[tf_index]);
                        v9x_write_uint(tf_name, tf_raw);
                        wsprintfA(tf_name, "%sRed", tf_key[tf_index]);
                        v9x_write_uint(tf_name, tf_r);
                        wsprintfA(tf_name, "%sBlue", tf_key[tf_index]);
                        v9x_write_uint(tf_name, tf_b);
                        if (draw_hr != 0 || end_hr != 0 ||
                            tf_r + 16ul < tf_red[tf_index] ||
                            tf_r > tf_red[tf_index] + 16ul ||
                            tf_b + 16ul < 255ul - tf_red[tf_index] ||
                            tf_b > 255ul - tf_red[tf_index] + 16ul) {
                            tf_ok = 0;
                        }
                    }
                    v9x_write_uint("D3DTableFogOk", tf_ok ? 1ul : 0ul);
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_FOGTABLEMODE, 0ul);
                    for (tf_v = 0ul; tf_v < 3ul; ++tf_v) {
                        triangle[tf_v].sz = 0.0f;
                        triangle[tf_v].rhw = 1.0f;
                        triangle[tf_v].specular = 0ul;
                    }
                }
                (void)d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_FOGENABLE, 0ul);

                v9x_probe_reset_state(d3d_device, triangle);
                v9x_fill_surface(d3d_target,
                                 ((DWORD)expect_blue << 16) |
                                 (DWORD)expect_blue);
                state_hr = d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                    V9X_D3DBLEND_SRCALPHA);
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                        V9X_D3DBLEND_INVSRCALPHA);
                }
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                }
                v9x_write_hresult("D3DVertexAlphaStateHr", state_hr);
                triangle[0].color = 0x80ff0000ul;
                triangle[0].specular = 0ul;
                triangle[1].color = triangle[0].color;
                triangle[1].specular = triangle[0].specular;
                triangle[2].color = triangle[0].color;
                triangle[2].specular = triangle[0].specular;
                begin_hr = state_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : state_hr;
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                /*
                 * Half-alpha red over a blue destination, so both channels
                 * land near the middle. A range on 0..255 channels rather
                 * than the old exact 0x400F: that literal is a 1555 bit
                 * pattern, and the same colour in 565 is a different number
                 * with a different green field width. The window is +/- 20
                 * levels, which is wider than either format's quantisation
                 * and far narrower than the difference between blending and
                 * not.
                 */
                {
                    WORD blend_raw =
                        v9x_surface_pixel16(d3d_target, 16ul, 16ul);

                    v9x_write_uint("D3DVertexAlphaBlendRaw", blend_raw);
                    v9x_write_uint("D3DVertexAlphaBlendOk",
                        draw_hr == 0 && end_hr == 0 &&
                        target_layout.valid != 0ul &&
                        v9x_layout_red(&target_layout, blend_raw) >= 112ul &&
                        v9x_layout_red(&target_layout, blend_raw) <= 152ul &&
                        v9x_layout_green(&target_layout, blend_raw) <= 20ul &&
                        v9x_layout_blue(&target_layout, blend_raw) >= 103ul &&
                        v9x_layout_blue(&target_layout, blend_raw) <= 143ul
                            ? 1ul : 0ul);
                }
                (void)d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);

                v9x_fill_surface(d3d_target, 0ul);
                state_hr = d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                    texture_handle2);
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                        V9X_D3DTBLEND_COPY);
                }
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN,
                        V9X_D3DFILTER_NEAREST);
                }
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAG,
                        V9X_D3DFILTER_NEAREST);
                }
                v9x_write_hresult("D3DTextureStateHr", state_hr);
                triangle[0].color = 0xfffffffful;
                triangle[0].specular = 0ul;
                triangle[0].tu = 0.125f;
                triangle[0].tv = 0.125f;
                triangle[1].color = triangle[0].color;
                triangle[1].specular = triangle[0].specular;
                triangle[1].tu = 0.875f;
                triangle[1].tv = 0.125f;
                triangle[2].color = triangle[0].color;
                triangle[2].specular = triangle[0].specular;
                triangle[2].tu = 0.125f;
                triangle[2].tv = 0.875f;
                begin_hr = state_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : state_hr;
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_uint("D3DBaseTextureOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                               expect_green) ? 1ul : 0ul);
                v9x_write_uint("D3DBaseTextureRaw",
                    v9x_surface_pixel16(d3d_target, 16ul, 16ul));

                /*
                 * A texture created with no pixel format takes the
                 * display's: XRGB1555 on a 5:5:5 desktop, whose top bit is
                 * not alpha. Filled with 0x03E0 - the top bit clear, as an
                 * application writing 555 leaves it - and drawn MODULATE
                 * under SRCALPHA/INVSRCALPHA with opaque white vertices, it
                 * must come out as the texel: a texture without alpha
                 * blends by the vertex's. A driver that samples the top bit
                 * as alpha draws nothing. The expected colour is the
                 * texel's own green read in the target's layout, so 565
                 * and 555 desktops are judged alike.
                 */
                {
                    struct v9x_dds *untagged_surface = 0;
                    struct v9x_d3d_texture2 *untagged = 0;
                    DWORD untagged_handle = 0ul;
                    HRESULT untagged_hr;
                    WORD untagged_raw;

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT;
                    desc.dwWidth = 64ul;
                    desc.dwHeight = 64ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE |
                                          V9X_DDSCAPS_VIDEOMEMORY;
                    untagged_hr = ddraw->vtbl->CreateSurface(
                        ddraw, &desc, &untagged_surface, 0);
                    if (untagged_hr == 0 && untagged_surface != 0) {
                        v9x_fill_surface(untagged_surface, 0x03e003e0ul);
                        untagged_hr = untagged_surface->vtbl->QueryInterface(
                            untagged_surface, &v9x_iid_d3d_texture2,
                            (void **)&untagged);
                    }
                    if (untagged_hr == 0 && untagged != 0) {
                        untagged_hr = untagged->vtbl->GetHandle(
                            untagged, d3d_device, &untagged_handle);
                    }
                    v9x_write_hresult("D3DUntaggedTextureHr", untagged_hr);
                    if (untagged_hr == 0) {
                        v9x_fill_surface(d3d_target, 0ul);
                        state_hr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                            untagged_handle);
                        if (state_hr == 0) {
                            state_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_MODULATE);
                        }
                        if (state_hr == 0) {
                            state_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                V9X_D3DBLEND_SRCALPHA);
                        }
                        if (state_hr == 0) {
                            state_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                V9X_D3DBLEND_INVSRCALPHA);
                        }
                        if (state_hr == 0) {
                            state_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                        }
                        begin_hr = state_hr == 0
                            ? d3d_device->vtbl->BeginScene(d3d_device)
                            : state_hr;
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        } else {
                            draw_hr = begin_hr;
                            end_hr = begin_hr;
                        }
                        untagged_raw =
                            v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                        v9x_write_hresult("D3DUntaggedTextureDrawHr", draw_hr);
                        v9x_write_uint("D3DUntaggedTextureRaw", untagged_raw);
                        v9x_write_uint("D3DUntaggedTextureOk",
                            draw_hr == 0 && end_hr == 0 &&
                            target_layout.valid != 0ul &&
                            v9x_layout_red(&target_layout, untagged_raw) <= 8ul &&
                            v9x_layout_blue(&target_layout, untagged_raw) <= 8ul &&
                            v9x_layout_green(&target_layout, untagged_raw) + 8ul >=
                                v9x_layout_green(&target_layout, 0x03e0ul) &&
                            v9x_layout_green(&target_layout, untagged_raw) <=
                                v9x_layout_green(&target_layout, 0x03e0ul) + 8ul
                                ? 1ul : 0ul);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE,
                            0ul);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                            V9X_D3DTBLEND_COPY);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                            texture_handle2);
                    }
                    if (untagged != 0) {
                        untagged->vtbl->Release(untagged);
                    }
                    if (untagged_surface != 0) {
                        untagged_surface->vtbl->Release(untagged_surface);
                    }
                }

                /*
                 * The same texture, tiled: coordinates from 0 to 2 across
                 * the triangle, then from -0.5 to 0.5. Every texel is green,
                 * so a green pixel anywhere says the sampler wrapped and a
                 * black one says it returned the border colour instead. The
                 * default address mode is WRAP and nothing here sets it,
                 * which is how every application that tiles a texture uses
                 * it. Final Reality's black wedges on the emulated ViRGE were
                 * this rung failing, drawn a thousand times.
                 */
                v9x_fill_surface(d3d_target, 0ul);
                triangle[0].tu = 0.0f;
                triangle[0].tv = 0.0f;
                triangle[1].tu = 2.0f;
                triangle[1].tv = 0.0f;
                triangle[2].tu = 0.0f;
                triangle[2].tv = 2.0f;
                begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_hresult("D3DTiledTextureDrawHr", draw_hr);
                v9x_write_uint("D3DTiledTextureRaw",
                    v9x_surface_pixel16(d3d_target, 40ul, 12ul));
                v9x_write_uint("D3DTiledTextureRaw2",
                    v9x_surface_pixel16(d3d_target, 12ul, 12ul));
                v9x_write_uint("D3DTiledTextureOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 40ul, 12ul,
                                               expect_green) &&
                    v9x_surface_pixel16_equals(d3d_target, 12ul, 12ul,
                                               expect_green) ? 1ul : 0ul);

                v9x_fill_surface(d3d_target, 0ul);
                triangle[0].tu = -0.5f;
                triangle[0].tv = -0.5f;
                triangle[1].tu = 0.5f;
                triangle[1].tv = -0.5f;
                triangle[2].tu = -0.5f;
                triangle[2].tv = 0.5f;
                begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_hresult("D3DTiledNegativeDrawHr", draw_hr);
                v9x_write_hresult("D3DTiledNegativeEndHr", end_hr);
                v9x_write_uint("D3DTiledNegativeRaw",
                    v9x_surface_pixel16(d3d_target, 12ul, 12ul));
                v9x_write_uint("D3DTiledNegativeRaw2",
                    v9x_surface_pixel16(d3d_target, 30ul, 20ul));
                v9x_write_uint("D3DTiledNegativeOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 12ul, 12ul,
                                               expect_green) ? 1ul : 0ul);
                /* The rungs below set their own coordinates. */

                v9x_fill_surface(d3d_target, 0ul);
                /*
                 * The TWO-LEVEL texture. After SwapTextureHandles above,
                 * that is texture_handle: Direct3D exchanges the two
                 * handles' textures, and texture_handle2 now names the plain
                 * 64x64 green texture with no chain.
                 *
                 * History: until 2026-09-03 this bound texture_handle; it was
                 * then moved to texture_handle2 on the reading that
                 * texture_handle had no chain. At that time the core's
                 * TextureSwap moved the surface but left the resolved local
                 * half behind, so each handle still sampled its original
                 * memory. With the swap fixed, texture_handle2 read level 0
                 * of the plain texture on the Mach64 (green), which is the
                 * right answer for it (2026-09-29). The trilinear rung below
                 * inherits this binding.
                 * See docs\issues\2026-09-03-trio3d-alpha-and-mip-differ-from-virge-dx.md.
                 */
                state_hr = d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                    texture_handle);
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN,
                        V9X_D3DFILTER_MIPNEAREST);
                }
                v9x_write_hresult("D3DMipmapStateHr", state_hr);
                triangle[0].tu = 0.0f;
                triangle[0].tv = 0.0f;
                triangle[1].tu = 2.0f;
                triangle[1].tv = 0.0f;
                triangle[2].tu = 0.0f;
                triangle[2].tv = 2.0f;
                begin_hr = state_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : state_hr;
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                v9x_write_uint("D3DMipmapLevelSelectOk",
                    draw_hr == 0 && end_hr == 0 &&
                    v9x_surface_pixel16_equals(d3d_target, 16ul, 16ul,
                                               expect_blue) ? 1ul : 0ul);
                v9x_write_uint("D3DMipmapLevelRaw",
                    v9x_surface_pixel16(d3d_target, 16ul, 16ul));

                v9x_fill_surface(d3d_target, 0ul);
                state_hr = d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN,
                    V9X_D3DFILTER_LINEARMIPLINEAR);
                if (state_hr == 0) {
                    state_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAG,
                        V9X_D3DFILTER_LINEAR);
                }
                v9x_write_hresult("D3DTrilinearStateHr", state_hr);
                /* 64 texels * 1.11328125 UV / 47.5 pixels = 1.5,
                 * selecting LOD 0.5 exactly between the green and blue
                 * levels. */
                triangle[0].tu = 0.0f;
                triangle[0].tv = 0.0f;
                triangle[1].tu = 1.11328125f;
                triangle[1].tv = 0.0f;
                triangle[2].tu = 0.0f;
                triangle[2].tv = 1.11328125f;
                begin_hr = state_hr == 0
                    ? d3d_device->vtbl->BeginScene(d3d_device) : state_hr;
                if (begin_hr == 0) {
                    draw_hr = d3d_device->vtbl->DrawPrimitive(
                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                        V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                    end_hr = d3d_device->vtbl->EndScene(d3d_device);
                } else {
                    draw_hr = begin_hr;
                    end_hr = begin_hr;
                }
                trilinear_raw = v9x_surface_pixel16(
                    d3d_target, 16ul, 16ul);
                v9x_write_uint("D3DTrilinearRaw", trilinear_raw);
                /* Half green, half blue, as 0..255 channels. The old
                 * form masked the 1555 fields directly: green 12..18 of 31
                 * and blue 12..20 of 31, which is 39%..58% and 39%..65%.
                 * These are those same fractions, and they now mean the same
                 * thing whichever format the target is in. */
                v9x_write_uint("D3DTrilinearBlendOk",
                    draw_hr == 0 && end_hr == 0 &&
                    target_layout.valid != 0ul &&
                    v9x_layout_green(&target_layout, trilinear_raw) >= 95ul &&
                    v9x_layout_green(&target_layout, trilinear_raw) <= 152ul &&
                    v9x_layout_blue(&target_layout, trilinear_raw) >= 95ul &&
                    v9x_layout_blue(&target_layout, trilinear_raw) <= 168ul
                        ? 1ul : 0ul);
                /*
                 * ARGB4444 sampling.
                 *
                 * The texel is 0xf0f0: opaque pure green in 4444. Read as
                 * ARGB1555 - the driver's only other texture format, and what
                 * it assumed unconditionally before it classified surfaces -
                 * the same bits decode to strong red and blue with little
                 * green, so the channel balance distinguishes correct
                 * sampling from a misread format without having to predict
                 * how the hardware expands four bits.
                 *
                 * The expected value is in ZRGB1555, not the RGB565 of the
                 * display: the ViRGE triangle engine writes its own 1555
                 * layout into the target, which is why the flat-colour test
                 * above reads 0x7c00 for red rather than 0xf800.
                 */
                {
                    struct v9x_dds *surface4444 = 0;
                    struct v9x_d3d_texture2 *texture4444 = 0;
                    DWORD handle4444 = 0ul;
                    HRESULT hr4444;
                    WORD raw4444 = 0u;

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                    desc.dwWidth = 64ul;
                    desc.dwHeight = 64ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                    desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                    desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                    desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                    desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x0000f000ul;
                    hr4444 = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                        &surface4444, 0);
                    v9x_write_hresult("Tex4444SurfaceHr", hr4444);
                    if (hr4444 == 0 && surface4444 != 0) {
                        v9x_fill_surface(surface4444, 0xf0f0f0f0ul);
                        hr4444 = surface4444->vtbl->QueryInterface(
                            surface4444, &v9x_iid_d3d_texture2,
                            (void **)&texture4444);
                        v9x_write_hresult("Tex4444InterfaceHr", hr4444);
                    }
                    if (hr4444 == 0 && texture4444 != 0) {
                        hr4444 = texture4444->vtbl->GetHandle(
                            texture4444, d3d_device, &handle4444);
                        v9x_write_hresult("Tex4444HandleHr", hr4444);
                    }
                    if (hr4444 == 0 && handle4444 != 0ul) {
                        v9x_fill_surface(d3d_target, 0ul);
                        hr4444 = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                            handle4444);
                        if (hr4444 == 0) {
                            hr4444 = d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_COPY);
                        }
                        triangle[0].tu = 0.125f;
                        triangle[0].tv = 0.125f;
                        triangle[1].tu = 0.875f;
                        triangle[1].tv = 0.125f;
                        triangle[2].tu = 0.125f;
                        triangle[2].tv = 0.875f;
                        begin_hr = hr4444 == 0
                            ? d3d_device->vtbl->BeginScene(d3d_device)
                            : hr4444;
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        }
                        raw4444 = v9x_surface_pixel16(d3d_target,
                                                      16ul, 16ul);
                        v9x_write_uint("Tex4444Raw", raw4444);
                        v9x_write_uint("Tex4444PixelOk",
                            begin_hr == 0 && draw_hr == 0 && end_hr == 0 &&
                            target_layout.valid != 0ul &&
                            v9x_layout_green(&target_layout,
                                             raw4444) >= 197ul &&
                            v9x_layout_red(&target_layout,
                                           raw4444) <= 33ul &&
                            v9x_layout_blue(&target_layout,
                                            raw4444) <= 33ul ? 1ul : 0ul);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                    }
                    if (texture4444 != 0) {
                        texture4444->vtbl->Release(texture4444);
                    }
                    if (surface4444 != 0) {
                        surface4444->vtbl->Release(surface4444);
                    }
                }

                (void)d3d_device->vtbl->SetRenderState(
                    d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * A source colour key on a texture.
                 *
                 * The texture is one solid colour and that colour is the
                 * key, so a driver that honours the key draws nothing and
                 * the target keeps its fill; one that ignores it paints the
                 * triangle in the key colour. The key is set through
                 * IDirectDrawSurface::SetColorKey, which reaches the HAL's
                 * SetColorKey callback - whose data-block layout the trace
                 * block records raw so that these known values (low 0x7c1f,
                 * high 0x7c1f, DDCKEY_SRCBLT) can be found in it.
                 */
                {
                    struct v9x_dds *keyed = 0;
                    struct v9x_d3d_texture2 *keyed_texture = 0;
                    DWORD keyed_handle = 0ul;
                    V9X_DDCOLORKEY key;
                    HRESULT key_hr;
                    HRESULT set_key_hr = 0x80004005ul;
                    WORD keyed_raw = 0u;

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                    desc.dwWidth = 64ul;
                    desc.dwHeight = 64ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                    desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                    desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                    desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                    desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                    key_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                        &keyed, 0);
                    v9x_write_hresult("ColorKeySurfaceHr", key_hr);
                    if (key_hr == 0 && keyed != 0) {
                        /* Magenta with the alpha bit set: opaque to a
                         * driver that does not rewrite it. */
                        v9x_fill_surface(keyed, 0xfc1ffc1ful);
                        key.dwColorSpaceLowValue = 0x7c1ful;
                        key.dwColorSpaceHighValue = 0x7c1ful;
                        set_key_hr = keyed->vtbl->SetColorKey(
                            keyed, V9X_DDCKEY_SRCBLT, &key);
                        v9x_write_hresult("ColorKeySetHr", set_key_hr);
                        key_hr = keyed->vtbl->QueryInterface(
                            keyed, &v9x_iid_d3d_texture2,
                            (void **)&keyed_texture);
                    }
                    if (key_hr == 0 && keyed_texture != 0) {
                        key_hr = keyed_texture->vtbl->GetHandle(
                            keyed_texture, d3d_device, &keyed_handle);
                    }
                    if (key_hr == 0 && keyed_handle != 0ul) {
                        v9x_fill_surface(d3d_target, 0ul);
                        key_hr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                            keyed_handle);
                        if (key_hr == 0) {
                            key_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_COPY);
                        }
                        if (key_hr == 0) {
                            key_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_COLORKEYENABLE, 1ul);
                        }
                        triangle[0].tu = 0.125f;
                        triangle[0].tv = 0.125f;
                        triangle[1].tu = 0.875f;
                        triangle[1].tv = 0.125f;
                        triangle[2].tu = 0.125f;
                        triangle[2].tv = 0.875f;
                        begin_hr = key_hr == 0
                            ? d3d_device->vtbl->BeginScene(d3d_device)
                            : key_hr;
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        }
                        keyed_raw = v9x_surface_pixel16(d3d_target,
                                                        16ul, 16ul);
                        v9x_write_hresult("ColorKeyDrawHr", draw_hr);
                        v9x_write_uint("ColorKeyRaw", keyed_raw);
                        v9x_write_uint("ColorKeyOk",
                            begin_hr == 0 && draw_hr == 0 && end_hr == 0 &&
                            set_key_hr == 0 && keyed_raw == 0u ? 1ul : 0ul);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device,
                            V9X_D3DRENDERSTATE_COLORKEYENABLE, 0ul);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                    }
                    if (keyed_texture != 0) {
                        keyed_texture->vtbl->Release(keyed_texture);
                    }
                    if (keyed != 0) {
                        keyed->vtbl->Release(keyed);
                    }
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * A source colour key that can fail (2026-10-14). The scene
                 * above draws a texture that is all key over a cleared
                 * target, so a driver that refuses the draw passes it too.
                 * Here the target is blue and the 8x8 texture is the key
                 * (magenta) on the left and green on the right; COPY, a
                 * constant coordinate in each half. Keyed, the left keeps
                 * the blue and the right draws green; ignored, the left is
                 * magenta; refused, both stay blue. RGB565, then ARGB1555
                 * with the alpha bit set and a key without it (the compare
                 * leaves alpha out). Keys ColorKeyHalves<fmt>Left/Right Raw,
                 * and ColorKeyHalvesOk when all four hold.
                 */
                {
                    static const V9X_PROBE_TEX8 keyed_formats[2] = {
                        { 0x40ul, 0xf800ul, 0x07e0ul, 0x001ful, 0ul,
                          0xf81fu, 0x07e0u },
                        { 0x41ul, 0x7c00ul, 0x03e0ul, 0x001ful, 0x8000ul,
                          0xfc1fu, 0x83e0u } };
                    static const DWORD keyed_keys[2] = { 0xf81ful, 0x7c1ful };
                    static const char *keyed_names[2][2] = {
                        { "ColorKeyHalves565LeftRaw",
                          "ColorKeyHalves565RightRaw" },
                        { "ColorKeyHalves1555LeftRaw",
                          "ColorKeyHalves1555RightRaw" } };
                    WORD halves_raw;
                    HRESULT halves_hr;
                    DWORD kf;
                    DWORD side;
                    int halves_ok = target_layout.valid != 0ul;

                    v9x_probe_keep_target = 1;
                    v9x_probe_color_key_on = 1;
                    for (kf = 0ul; kf < 2ul; ++kf) {
                        v9x_probe_color_key = keyed_keys[kf];
                        for (side = 0ul; side < 2ul; ++side) {
                            v9x_fill_surface(d3d_target,
                                             ((DWORD)expect_blue << 16) |
                                             (DWORD)expect_blue);
                            halves_raw = 0u;
                            halves_hr = v9x_probe_tex8_draw(ddraw,
                                d3d_device, d3d_target, triangle,
                                &keyed_formats[kf], V9X_D3DTBLEND_COPY,
                                V9X_D3DFILTER_NEAREST,
                                V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                                side == 0ul ? 0.25f : 0.75f, 0.25f,
                                &halves_raw);
                            v9x_write_uint(keyed_names[kf][side],
                                           halves_raw);
                            if (halves_hr != 0) {
                                halves_ok = 0;
                            } else if (side == 0ul) {
                                if (halves_raw != expect_blue) {
                                    halves_ok = 0;
                                }
                            } else if (v9x_layout_green(&target_layout,
                                                        halves_raw) < 197ul ||
                                       v9x_layout_blue(&target_layout,
                                                       halves_raw) > 33ul) {
                                halves_ok = 0;
                            }
                        }
                    }
                    v9x_probe_color_key_on = 0;
                    v9x_probe_keep_target = 0;
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_COLORKEYENABLE, 0ul);
                    v9x_write_uint("ColorKeyHalvesOk", halves_ok ? 1ul : 0ul);
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * Textures larger than the 64 texels every rung above uses.
                 *
                 * Final Reality's textures are 64 texels across and it draws
                 * correctly on the Trio3D/2X; 3DMark 99's are 128 and 256
                 * and on the same card they draw as scrambled noise while the
                 * emulated ViRGE/DX draws them correctly. Each size here is
                 * filled green on the left and blue on the right and drawn
                 * twice, once from each half. A sampler that addresses the
                 * texture correctly reads green then blue; one that has the
                 * stride, size or level wrong reads something else, and the
                 * raw values say what.
                 *
                 * 8 is first, and smaller than every other texture in this
                 * probe: it was the only size the Mach64 engine accepted
                 * until 2026-09-29, when the policy took square powers of
                 * two up to 256.
                 *
                 * Entries five and six are 8x8 again, in the Mach64's other
                 * two texture formats, RGB565 and ARGB4444, with everything
                 * else the same. Opaque green and blue in each, so all
                 * three formats have to read the same halves. Then 16 and
                 * 32, so every size the Mach64 policy accepts has a scene
                 * of its own, and 4 and 2, below the 8 it took until
                 * 2026-10-03: Half-Life binds 4x4 textures, 357 draws a
                 * run refused for their shape.
                 *
                 * The last two are 8x8 at 32 bits a texel, ARGB8888 and
                 * XRGB8888, which the HD 4600 takes since 2026-10-20. The
                 * XRGB8888 texels carry 0 in the X byte, so an engine that
                 * read it as alpha would still draw them opaque under COPY;
                 * what this checks is the layout and the channel order.
                 * Engines that do not offer the formats refuse the surface,
                 * and the two Hr keys say so.
                 */
                {
                    static const DWORD big_sizes[12] = {
                        8ul, 64ul, 128ul, 256ul, 8ul, 8ul, 16ul, 32ul, 4ul,
                        2ul, 8ul, 8ul };
                    static const char *big_left[12] = {
                        "Tex8LeftRaw", "Tex64LeftRaw", "Tex128LeftRaw",
                        "Tex256LeftRaw", "Tex8R565LeftRaw",
                        "Tex8A4444LeftRaw", "Tex16LeftRaw", "Tex32LeftRaw",
                        "Tex4LeftRaw", "Tex2LeftRaw", "Tex8A8888LeftRaw",
                        "Tex8X8888LeftRaw" };
                    static const char *big_right[12] = {
                        "Tex8RightRaw", "Tex64RightRaw", "Tex128RightRaw",
                        "Tex256RightRaw", "Tex8R565RightRaw",
                        "Tex8A4444RightRaw", "Tex16RightRaw",
                        "Tex32RightRaw", "Tex4RightRaw", "Tex2RightRaw",
                        "Tex8A8888RightRaw", "Tex8X8888RightRaw" };
                    static const char *big_ok[12] = {
                        "Tex8HalvesOk", "Tex64HalvesOk", "Tex128HalvesOk",
                        "Tex256HalvesOk", "Tex8R565HalvesOk",
                        "Tex8A4444HalvesOk", "Tex16HalvesOk",
                        "Tex32HalvesOk", "Tex4HalvesOk", "Tex2HalvesOk",
                        "Tex8A8888HalvesOk", "Tex8X8888HalvesOk" };
                    static const char *big_hr[12] = {
                        "Tex8SurfaceHr", "Tex64SurfaceHr", "Tex128SurfaceHr",
                        "Tex256SurfaceHr", "Tex8R565SurfaceHr",
                        "Tex8A4444SurfaceHr", "Tex16SurfaceHr",
                        "Tex32SurfaceHr", "Tex4SurfaceHr", "Tex2SurfaceHr",
                        "Tex8A8888SurfaceHr", "Tex8X8888SurfaceHr" };
                    /* The pitch DirectDraw gave the surface. The Mach64
                     * builder takes only max(w,h)*2 bytes, and whether
                     * DirectDraw hands out that pitch was never measured. */
                    static const char *big_pitch[12] = {
                        "Tex8Pitch", "Tex64Pitch", "Tex128Pitch",
                        "Tex256Pitch", "Tex8R565Pitch", "Tex8A4444Pitch",
                        "Tex16Pitch", "Tex32Pitch", "Tex4Pitch", "Tex2Pitch",
                        "Tex8A8888Pitch", "Tex8X8888Pitch" };
                    /* Pixel format per entry: ARGB1555 unless listed. */
                    static const DWORD big_bits[12] = {
                        16ul, 16ul, 16ul, 16ul, 16ul, 16ul, 16ul, 16ul, 16ul,
                        16ul, 32ul, 32ul };
                    static const DWORD big_flags[12] = {
                        0x41ul, 0x41ul, 0x41ul, 0x41ul, 0x40ul, 0x41ul,
                        0x41ul, 0x41ul, 0x41ul, 0x41ul, 0x41ul, 0x40ul };
                    static const DWORD big_rmask[12] = {
                        0x7c00ul, 0x7c00ul, 0x7c00ul, 0x7c00ul,
                        0xf800ul, 0x0f00ul, 0x7c00ul, 0x7c00ul, 0x7c00ul,
                        0x7c00ul, 0x00ff0000ul, 0x00ff0000ul };
                    static const DWORD big_gmask[12] = {
                        0x03e0ul, 0x03e0ul, 0x03e0ul, 0x03e0ul,
                        0x07e0ul, 0x00f0ul, 0x03e0ul, 0x03e0ul, 0x03e0ul,
                        0x03e0ul, 0x0000ff00ul, 0x0000ff00ul };
                    static const DWORD big_bmask[12] = {
                        0x001ful, 0x001ful, 0x001ful, 0x001ful,
                        0x001ful, 0x000ful, 0x001ful, 0x001ful, 0x001ful,
                        0x001ful, 0x000000fful, 0x000000fful };
                    static const DWORD big_amask[12] = {
                        0x8000ul, 0x8000ul, 0x8000ul, 0x8000ul,
                        0x0000ul, 0xf000ul, 0x8000ul, 0x8000ul, 0x8000ul,
                        0x8000ul, 0xff000000ul, 0ul };
                    static const DWORD big_green[12] = {
                        0x83e0ul, 0x83e0ul, 0x83e0ul, 0x83e0ul, 0x07e0ul,
                        0xf0f0ul, 0x83e0ul, 0x83e0ul, 0x83e0ul, 0x83e0ul,
                        0xff00ff00ul, 0x0000ff00ul };
                    static const DWORD big_blue[12] = {
                        0x801ful, 0x801ful, 0x801ful, 0x801ful, 0x001ful,
                        0xf00ful, 0x801ful, 0x801ful, 0x801ful, 0x801ful,
                        0xff0000fful, 0x000000fful };
                    DWORD big_index;

                    for (big_index = 0ul; big_index < 12ul; ++big_index) {
                        struct v9x_dds *big = 0;
                        struct v9x_d3d_texture2 *big_texture = 0;
                        DWORD big_handle = 0ul;
                        HRESULT big_hr_value;
                        WORD left_raw = 0u;
                        WORD right_raw = 0u;
                        HRESULT left_hr = 0x80004005ul;
                        HRESULT right_hr = 0x80004005ul;

                        v9x_step("tex", "create", big_sizes[big_index]);
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                       V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                        desc.dwWidth = big_sizes[big_index];
                        desc.dwHeight = big_sizes[big_index];
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                        desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                        desc.ddpfPixelFormat.dwFlags = big_flags[big_index];
                        desc.ddpfPixelFormat.dwRGBBitCount =
                            big_bits[big_index];
                        desc.ddpfPixelFormat.dwRBitMask = big_rmask[big_index];
                        desc.ddpfPixelFormat.dwGBitMask = big_gmask[big_index];
                        desc.ddpfPixelFormat.dwBBitMask = big_bmask[big_index];
                        desc.ddpfPixelFormat.dwRGBAlphaBitMask =
                            big_amask[big_index];
                        big_hr_value = ddraw->vtbl->CreateSurface(
                            ddraw, &desc, &big, 0);
                        v9x_write_hresult(big_hr[big_index], big_hr_value);
                        if (big_hr_value == 0 && big != 0) {
                            v9x_zero(&desc, sizeof(desc));
                            desc.dwSize = sizeof(desc);
                            if (big->vtbl->GetSurfaceDesc(big, &desc) == 0) {
                                v9x_write_uint(big_pitch[big_index],
                                               (DWORD)desc.lPitch);
                            }
                            if (big_bits[big_index] == 32ul) {
                                v9x_fill_surface_halves32(
                                    big, big_green[big_index],
                                    big_blue[big_index]);
                            } else {
                                v9x_fill_surface_halves(
                                    big, (WORD)big_green[big_index],
                                    (WORD)big_blue[big_index]);
                            }
                            big_hr_value = big->vtbl->QueryInterface(
                                big, &v9x_iid_d3d_texture2,
                                (void **)&big_texture);
                        }
                        if (big_hr_value == 0 && big_texture != 0) {
                            big_hr_value = big_texture->vtbl->GetHandle(
                                big_texture, d3d_device, &big_handle);
                        }
                        if (big_hr_value == 0 && big_handle != 0ul) {
                            big_hr_value = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                big_handle);
                            if (big_hr_value == 0) {
                                big_hr_value = d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                    V9X_D3DTBLEND_COPY);
                            }
                            /* Left half: every coordinate inside u < 0.5. */
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.10f; triangle[0].tv = 0.10f;
                            triangle[1].tu = 0.40f; triangle[1].tv = 0.10f;
                            triangle[2].tu = 0.10f; triangle[2].tv = 0.40f;
                            begin_hr = big_hr_value == 0
                                ? d3d_device->vtbl->BeginScene(d3d_device)
                                : big_hr_value;
                            if (begin_hr == 0) {
                                v9x_step("tex", "draw-left",
                                         big_sizes[big_index]);
                                left_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) left_hr = end_hr;
                            }
                            v9x_step("tex", "read-left", (DWORD)left_hr);
                            left_raw = v9x_surface_pixel16(d3d_target,
                                                           16ul, 16ul);
                            /* Right half: every coordinate inside u > 0.5. */
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.60f; triangle[0].tv = 0.10f;
                            triangle[1].tu = 0.90f; triangle[1].tv = 0.10f;
                            triangle[2].tu = 0.60f; triangle[2].tv = 0.40f;
                            begin_hr = big_hr_value == 0
                                ? d3d_device->vtbl->BeginScene(d3d_device)
                                : big_hr_value;
                            if (begin_hr == 0) {
                                v9x_step("tex", "draw-right",
                                         big_sizes[big_index]);
                                right_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) right_hr = end_hr;
                            }
                            v9x_step("tex", "read-right", (DWORD)right_hr);
                            right_raw = v9x_surface_pixel16(d3d_target,
                                                            16ul, 16ul);
                            v9x_write_uint(big_left[big_index], left_raw);
                            v9x_write_uint(big_right[big_index], right_raw);
                            v9x_write_uint(big_ok[big_index],
                                left_hr == 0 && right_hr == 0 &&
                                target_layout.valid != 0ul &&
                                v9x_layout_green(&target_layout,
                                                 left_raw) >= 197ul &&
                                v9x_layout_blue(&target_layout,
                                                left_raw) <= 33ul &&
                                v9x_layout_blue(&target_layout,
                                                right_raw) >= 197ul &&
                                v9x_layout_green(&target_layout,
                                                 right_raw) <= 33ul
                                ? 1ul : 0ul);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                        }
                        if (big_texture != 0) {
                            big_texture->vtbl->Release(big_texture);
                        }
                        if (big != 0) {
                            big->vtbl->Release(big);
                        }
                    }
                    triangle[0].tu = 0.125f; triangle[0].tv = 0.125f;
                    triangle[1].tu = 0.875f; triangle[1].tv = 0.125f;
                    triangle[2].tu = 0.125f; triangle[2].tv = 0.875f;
                }

                /* Texel phase at 1:1, on whole and half pixels
                 * (v9x_probe_texel_phase). */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    /* Whole and half pixels, then quarters and finer
                     * steps, which place the sample points. */
                    static const float phase_offset[11] = {
                        0.0f, -0.5f, 0.5f, -0.25f, 0.25f, -0.75f, 0.75f,
                        0.125f, 0.3125f, 0.375f, 0.4375f };
                    static const char *phase_cols_key[11] = {
                        "TexPhase0Cols", "TexPhaseM5Cols", "TexPhaseP5Cols",
                        "TexPhaseM25Cols", "TexPhaseP25Cols",
                        "TexPhaseM75Cols", "TexPhaseP75Cols",
                        "TexPhaseP125Cols", "TexPhaseP3125Cols",
                        "TexPhaseP375Cols", "TexPhaseP4375Cols" };
                    static const char *phase_rows_key[11] = {
                        "TexPhase0Rows", "TexPhaseM5Rows", "TexPhaseP5Rows",
                        "TexPhaseM25Rows", "TexPhaseP25Rows",
                        "TexPhaseM75Rows", "TexPhaseP75Rows",
                        "TexPhaseP125Rows", "TexPhaseP3125Rows",
                        "TexPhaseP375Rows", "TexPhaseP4375Rows" };
                    static const char *phase_hr_key[11] = {
                        "TexPhase0Hr", "TexPhaseM5Hr", "TexPhaseP5Hr",
                        "TexPhaseM25Hr", "TexPhaseP25Hr",
                        "TexPhaseM75Hr", "TexPhaseP75Hr",
                        "TexPhaseP125Hr", "TexPhaseP3125Hr",
                        "TexPhaseP375Hr", "TexPhaseP4375Hr" };
                    char phase_cols[17];
                    char phase_rows[17];
                    DWORD phase_index;

                    for (phase_index = 0ul; phase_index < 11ul;
                         ++phase_index) {
                        v9x_write_hresult(phase_hr_key[phase_index],
                            v9x_probe_texel_phase(ddraw, d3d_device,
                                d3d_target, &target_layout,
                                phase_offset[phase_index],
                                phase_cols, phase_rows));
                        v9x_write_text(phase_cols_key[phase_index],
                                       phase_cols);
                        v9x_write_text(phase_rows_key[phase_index],
                                       phase_rows);
                    }
                }

                /*
                 * MODULATE and bilinear on an 8x8 texture, each one state
                 * away from the passing halves test above.
                 *
                 * MODULATE with a half-grey vertex (0x80 per channel) must
                 * halve each half's colour. COPY would leave it full, so
                 * a full-strength pixel means the blend was not applied.
                 *
                 * Bilinear samples u = 0.5, exactly between texel 3 (green)
                 * and texel 4 (blue) under Direct3D's texel-centre rule, so
                 * it must mix the two. Nearest at the same coordinate is
                 * drawn as the control: it gives one pure colour, and which
                 * one says where the sampler puts texel centres. Both
                 * channels between 64 and 192 is the pass. An engine with
                 * no half-texel offset reads nearer one side and fails it,
                 * and the raw value records by how much.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    WORD mod_left = 0u;
                    WORD mod_right = 0u;
                    WORD lin_raw = 0u;
                    WORD near_raw = 0u;
                    HRESULT mod_left_hr;
                    HRESULT mod_right_hr;
                    HRESULT lin_hr;
                    HRESULT near_hr;
                    DWORD lin_green;
                    DWORD lin_blue;

                    mod_left_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_MODULATE, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xff808080ul, 0.25f, 0.25f,
                        &mod_left);
                    mod_right_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_MODULATE, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xff808080ul, 0.75f, 0.25f,
                        &mod_right);
                    v9x_write_hresult("Tex8ModLeftHr", mod_left_hr);
                    v9x_write_hresult("Tex8ModRightHr", mod_right_hr);
                    v9x_write_uint("Tex8ModLeftRaw", mod_left);
                    v9x_write_uint("Tex8ModRightRaw", mod_right);
                    v9x_write_uint("Tex8ModulateOk",
                        mod_left_hr == 0 && mod_right_hr == 0 &&
                        target_layout.valid != 0ul &&
                        v9x_layout_green(&target_layout, mod_left) >= 100ul &&
                        v9x_layout_green(&target_layout, mod_left) <= 156ul &&
                        v9x_layout_red(&target_layout, mod_left) <= 33ul &&
                        v9x_layout_blue(&target_layout, mod_left) <= 33ul &&
                        v9x_layout_blue(&target_layout, mod_right) >= 100ul &&
                        v9x_layout_blue(&target_layout, mod_right) <= 156ul &&
                        v9x_layout_red(&target_layout, mod_right) <= 33ul &&
                        v9x_layout_green(&target_layout, mod_right) <= 33ul
                        ? 1ul : 0ul);

                    near_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful, 0.5f, 0.25f,
                        &near_raw);
                    lin_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_LINEAR,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful, 0.5f, 0.25f,
                        &lin_raw);
                    v9x_write_hresult("Tex8LinNearestHr", near_hr);
                    v9x_write_hresult("Tex8LinearHr", lin_hr);
                    v9x_write_uint("Tex8LinNearestRaw", near_raw);
                    v9x_write_uint("Tex8LinearRaw", lin_raw);
                    lin_green = target_layout.valid != 0ul
                        ? v9x_layout_green(&target_layout, lin_raw) : 0ul;
                    lin_blue = target_layout.valid != 0ul
                        ? v9x_layout_blue(&target_layout, lin_raw) : 0ul;
                    v9x_write_uint("Tex8BilinearOk",
                        lin_hr == 0 && target_layout.valid != 0ul &&
                        lin_green >= 64ul && lin_green <= 192ul &&
                        lin_blue >= 64ul && lin_blue <= 192ul ? 1ul : 0ul);
                }

                /*
                 * DECAL, DECALALPHA and clamp addressing, the rest of what
                 * the Mach64 policy accepts, each one state away again.
                 *
                 * DECAL with the half-grey vertex that halved MODULATE's
                 * colour must give the full texel: green 07E0.
                 *
                 * DECALALPHA over a red vertex: on ARGB4444 with green texels
                 * at alpha 8/15 the colour is red*(1-At) + green*At, so both
                 * channels near half. On RGB565, which has no alpha, the
                 * policy emits REPLACE (ALPHA_DECAL there weights by vertex
                 * alpha, Phase 4 item 10), so it must be pure green.
                 *
                 * Clamp at u = 1.25 must read the right edge, blue. Wrap
                 * at the same u, the control, reads u = 0.25, green.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const V9X_PROBE_TEX8 tex_4444_half = {
                        0x41ul, 0x0f00ul, 0x00f0ul, 0x000ful, 0xf000ul,
                        0x80f0u, 0x800fu };
                    static const V9X_PROBE_TEX8 tex_565 = {
                        0x40ul, 0xf800ul, 0x07e0ul, 0x001ful, 0x0000ul,
                        0x07e0u, 0x001fu };
                    WORD decal_raw = 0u;
                    WORD da4444_raw = 0u;
                    WORD da565_raw = 0u;
                    WORD clamp_raw = 0u;
                    WORD wrap_raw = 0u;
                    HRESULT decal_hr;
                    HRESULT da4444_hr;
                    HRESULT da565_hr;
                    HRESULT clamp_hr;
                    HRESULT wrap_hr;
                    int layout_ok = target_layout.valid != 0ul;

                    decal_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_DECAL, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xff808080ul, 0.25f, 0.25f,
                        &decal_raw);
                    v9x_write_hresult("Tex8DecalHr", decal_hr);
                    v9x_write_uint("Tex8DecalRaw", decal_raw);
                    v9x_write_uint("Tex8DecalOk",
                        decal_hr == 0 && layout_ok &&
                        v9x_layout_green(&target_layout, decal_raw) >= 197ul &&
                        v9x_layout_red(&target_layout, decal_raw) <= 33ul &&
                        v9x_layout_blue(&target_layout, decal_raw) <= 33ul
                        ? 1ul : 0ul);

                    da4444_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &tex_4444_half,
                        V9X_D3DTBLEND_DECALALPHA, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xffff0000ul, 0.25f, 0.25f,
                        &da4444_raw);
                    v9x_write_hresult("Tex8DecalAlpha4444Hr", da4444_hr);
                    v9x_write_uint("Tex8DecalAlpha4444Raw", da4444_raw);
                    v9x_write_uint("Tex8DecalAlpha4444Ok",
                        da4444_hr == 0 && layout_ok &&
                        v9x_layout_red(&target_layout, da4444_raw) >= 80ul &&
                        v9x_layout_red(&target_layout, da4444_raw) <= 176ul &&
                        v9x_layout_green(&target_layout, da4444_raw) >= 80ul &&
                        v9x_layout_green(&target_layout, da4444_raw) <= 176ul &&
                        v9x_layout_blue(&target_layout, da4444_raw) <= 33ul
                        ? 1ul : 0ul);

                    da565_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &tex_565,
                        V9X_D3DTBLEND_DECALALPHA, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xffff0000ul, 0.25f, 0.25f,
                        &da565_raw);
                    v9x_write_hresult("Tex8DecalAlpha565Hr", da565_hr);
                    v9x_write_uint("Tex8DecalAlpha565Raw", da565_raw);
                    v9x_write_uint("Tex8DecalAlpha565Ok",
                        da565_hr == 0 && layout_ok &&
                        v9x_layout_green(&target_layout, da565_raw) >= 197ul &&
                        v9x_layout_red(&target_layout, da565_raw) <= 33ul &&
                        v9x_layout_blue(&target_layout, da565_raw) <= 33ul
                        ? 1ul : 0ul);

                    clamp_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_CLAMP_R, 0xfffffffful, 1.25f, 0.25f,
                        &clamp_raw);
                    wrap_hr = v9x_probe_tex8_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful, 1.25f, 0.25f,
                        &wrap_raw);
                    v9x_write_hresult("Tex8ClampHr", clamp_hr);
                    v9x_write_hresult("Tex8ClampWrapHr", wrap_hr);
                    v9x_write_uint("Tex8ClampRaw", clamp_raw);
                    v9x_write_uint("Tex8ClampWrapRaw", wrap_raw);
                    v9x_write_uint("Tex8ClampOk",
                        clamp_hr == 0 && wrap_hr == 0 && layout_ok &&
                        v9x_layout_blue(&target_layout, clamp_raw) >= 197ul &&
                        v9x_layout_green(&target_layout, clamp_raw) <= 33ul &&
                        v9x_layout_green(&target_layout, wrap_raw) >= 197ul &&
                        v9x_layout_blue(&target_layout, wrap_raw) <= 33ul
                        ? 1ul : 0ul);
                }

                /*
                 * Magnified against minified, at 64 and 256.
                 *
                 * The Mach64's 256x256 halves test read blue on both halves
                 * (2026-09-29) while 8 to 128 passed. Its triangle covers
                 * about 77 texels in 47 pixels, the only minified one of the
                 * sizes. The hypothesis: minifying selects a smaller level
                 * even with mipmapping off, and reads a TEX_n_OFF register
                 * this driver never wrote. Each draw here samples u of about
                 * 0.1 to 0.16, green in every case. Magnified, the span is a
                 * few texels; minified, it is the whole texture. Magnified
                 * green and minified wrong, at both sizes, supports the
                 * hypothesis. 256 failing both ways rules it out.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const DWORD lod_edge[2] = { 64ul, 256ul };
                    static const char *lod_mag_key[2] = {
                        "TexLod64MagRaw", "TexLod256MagRaw" };
                    static const char *lod_min_key[2] = {
                        "TexLod64MinRaw", "TexLod256MinRaw" };
                    static const char *lod_mag_ok[2] = {
                        "TexLod64MagOk", "TexLod256MagOk" };
                    static const char *lod_min_ok[2] = {
                        "TexLod64MinOk", "TexLod256MinOk" };
                    DWORD lod_index;

                    for (lod_index = 0ul; lod_index < 2ul; ++lod_index) {
                        WORD mag_raw = 0u;
                        WORD min_raw = 0u;
                        HRESULT mag_hr;
                        HRESULT min_hr;

                        mag_hr = v9x_probe_tex_draw(ddraw, d3d_device,
                            d3d_target, triangle, &v9x_probe_tex8_1555,
                            lod_edge[lod_index], V9X_D3DTBLEND_COPY,
                            V9X_D3DFILTER_NEAREST, V9X_D3DTADDRESS_WRAP_R,
                            0xfffffffful, 0.1f, 0.1f, 0.02f, &mag_raw);
                        min_hr = v9x_probe_tex_draw(ddraw, d3d_device,
                            d3d_target, triangle, &v9x_probe_tex8_1555,
                            lod_edge[lod_index], V9X_D3DTBLEND_COPY,
                            V9X_D3DFILTER_NEAREST, V9X_D3DTADDRESS_WRAP_R,
                            0xfffffffful, 0.0f, 0.0f, 1.0f, &min_raw);
                        v9x_write_uint(lod_mag_key[lod_index], mag_raw);
                        v9x_write_uint(lod_min_key[lod_index], min_raw);
                        v9x_write_uint(lod_mag_ok[lod_index],
                            mag_hr == 0 && target_layout.valid != 0ul &&
                            v9x_layout_green(&target_layout, mag_raw) >= 197ul &&
                            v9x_layout_blue(&target_layout, mag_raw) <= 33ul
                            ? 1ul : 0ul);
                        v9x_write_uint(lod_min_ok[lod_index],
                            min_hr == 0 && target_layout.valid != 0ul &&
                            v9x_layout_green(&target_layout, min_raw) >= 197ul &&
                            v9x_layout_blue(&target_layout, min_raw) <= 33ul
                            ? 1ul : 0ul);
                    }
                }

                /*
                 * Mip level selection, one factor at a time (2026-09-29).
                 *
                 * The Mach64 selected every MipLadder level (a four-level
                 * 128 chain at ratios 1.1 to 8.8) but D3DMipmapLevelSelect,
                 * a two-level 64 chain at ratio 2.7, read level 0. These
                 * vary the chain length, the top size and the ratio, with
                 * level 1 green in every case:
                 *   ChainA: 64, 2 levels, ratio 2.7 - the repro
                 *   ChainB: 64, 7 levels, ratio 2.7 - a full chain
                 *   ChainC: 128, 4 levels, ratio 2.7 - the ladder's chain
                 *   ChainD: 64, 2 levels, ratio 4.4 - further into level 1
                 * ChainRows is ChainB with level 1 green above and blue
                 * below. The sample at (16,16) is in its top half, so a
                 * sampler reading level 1 at the top level's row stride
                 * reads blue. That tests the per-level pitch the HAL's
                 * placement assumes. ChainE is ChainA drawn mag-linear, the
                 * state D3DMipmapLevelSelect inherits.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const DWORD chain_edge[6] = {
                        64ul, 64ul, 128ul, 64ul, 64ul, 64ul };
                    static const DWORD chain_levels[6] = {
                        2ul, 7ul, 4ul, 2ul, 7ul, 2ul };
                    /* ChainRows at ratio 1.7: level 1 under any threshold
                     * the first run allowed (1 at 2.2, 2 at 2.7). */
                    static const float chain_span[6] = {
                        2.0f, 2.0f, 1.0f, 3.265625f, 1.26171875f, 2.0f };
                    static const char *chain_raw_key[6] = {
                        "ChainARaw", "ChainBRaw", "ChainCRaw", "ChainDRaw",
                        "ChainRowsRaw", "ChainERaw" };
                    static const char *chain_ok_key[6] = {
                        "ChainAOk", "ChainBOk", "ChainCOk", "ChainDOk",
                        "ChainRowsOk", "ChainEOk" };
                    DWORD chain_index;

                    for (chain_index = 0ul; chain_index < 6ul; ++chain_index) {
                        WORD chain_raw = 0u;
                        HRESULT chain_hr;

                        chain_hr = v9x_probe_chain_draw(ddraw, d3d_device,
                            d3d_target, triangle, chain_edge[chain_index],
                            chain_levels[chain_index], chain_index == 4ul,
                            chain_index == 5ul ? V9X_D3DFILTER_LINEAR
                                               : V9X_D3DFILTER_NEAREST,
                            chain_span[chain_index], &chain_raw);
                        v9x_write_uint(chain_raw_key[chain_index], chain_raw);
                        v9x_write_uint(chain_ok_key[chain_index],
                            chain_hr == 0 && target_layout.valid != 0ul &&
                            v9x_layout_green(&target_layout,
                                             chain_raw) >= 197ul &&
                            v9x_layout_red(&target_layout, chain_raw) <= 33ul &&
                            v9x_layout_blue(&target_layout, chain_raw) <= 33ul
                            ? 1ul : 0ul);
                    }
                }

                /*
                 * Where the Mach64 puts each level boundary: a full 64 chain
                 * at twelve ratios, level 0 red, 1 green, 2 blue, 3 and
                 * below magenta. ChainB and ChainC read level 2 at ratio 2.7
                 * where Direct3D's nearest level is 1; MipLadder read level
                 * 1 at 2.2. Raw values only: the reading is the record.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float sweep_ratio[12] = {
                        1.4f, 1.7f, 2.0f, 2.3f, 2.5f, 2.7f,
                        3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f };
                    static const char *sweep_key[12] = {
                        "ChainSweep14Raw", "ChainSweep17Raw",
                        "ChainSweep20Raw", "ChainSweep23Raw",
                        "ChainSweep25Raw", "ChainSweep27Raw",
                        "ChainSweep30Raw", "ChainSweep35Raw",
                        "ChainSweep40Raw", "ChainSweep50Raw",
                        "ChainSweep60Raw", "ChainSweep70Raw" };
                    DWORD sweep_index;

                    for (sweep_index = 0ul; sweep_index < 12ul;
                         ++sweep_index) {
                        WORD sweep_raw = 0u;

                        (void)v9x_probe_chain_draw(ddraw, d3d_device,
                            d3d_target, triangle, 64ul, 7ul, 0,
                            V9X_D3DFILTER_NEAREST,
                            sweep_ratio[sweep_index] * 47.5f / 64.0f,
                            &sweep_raw);
                        v9x_write_uint(sweep_key[sweep_index], sweep_raw);
                    }
                }

                /*
                 * The sweep again under MIPLINEAR, bilinear within the
                 * selected level (the DDK's reading; OpenGL's
                 * LINEAR_MIPMAP_NEAREST). Each level is one colour, so the
                 * filter cannot change a reading: the cell passes when the
                 * level choice matches the MIPNEAREST sweep's at the same
                 * rate, which says the bilinear sampler and the level
                 * selection work together.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float lin_ratio[5] = {
                        1.4f, 2.0f, 2.7f, 4.0f, 5.0f };
                    static const char *lin_key[5] = {
                        "ChainLin14Raw", "ChainLin20Raw", "ChainLin27Raw",
                        "ChainLin40Raw", "ChainLin50Raw" };
                    WORD lin_raw[5];
                    WORD near_raw[5];
                    DWORD lin_index;
                    DWORD lin_same = 1ul;

                    for (lin_index = 0ul; lin_index < 5ul; ++lin_index) {
                        (void)v9x_probe_chain_draw(ddraw, d3d_device,
                            d3d_target, triangle, 64ul, 7ul, 0,
                            V9X_D3DFILTER_NEAREST,
                            lin_ratio[lin_index] * 47.5f / 64.0f,
                            &near_raw[lin_index]);
                        v9x_probe_chain_min = V9X_D3DFILTER_MIPLINEAR;
                        (void)v9x_probe_chain_draw(ddraw, d3d_device,
                            d3d_target, triangle, 64ul, 7ul, 0,
                            V9X_D3DFILTER_NEAREST,
                            lin_ratio[lin_index] * 47.5f / 64.0f,
                            &lin_raw[lin_index]);
                        v9x_probe_chain_min = V9X_D3DFILTER_MIPNEAREST;
                        v9x_write_uint(lin_key[lin_index], lin_raw[lin_index]);
                        if (lin_raw[lin_index] != near_raw[lin_index] ||
                            lin_raw[lin_index] == 0u) {
                            lin_same = 0ul;
                        }
                    }
                    v9x_write_uint("ChainLinOk", lin_same);
                }

                /*
                 * Which rate the Mach64 turns into a level (2026-09-29).
                 * The sweep above stretches u and v alike and reads about a
                 * third of a level coarser than Direct3D; the tunnel's
                 * walls read 1 to 1.5 levels coarser. A formula that sums
                 * the u and v rates, or the x and y ones, would explain
                 * both. The same 64 chain, one factor each:
                 *   LodX: u runs `ratio` texels a pixel in x, v 1 in y;
                 *   LodY: the transpose;
                 *   LodR: the square sweep turned 45 degrees in texture
                 *         space, each axis moving u and v by ratio/sqrt 2,
                 *         so each axis's rate is still `ratio`.
                 * Direct3D's nearest level is round(log2 ratio) for all
                 * three. Raw values only: the reading is the record.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float lod_ratio[5] = {
                        1.4f, 2.0f, 2.8f, 4.0f, 5.6f };
                    static const char *lod_key[3][5] = {
                        { "LodX14Raw", "LodX20Raw", "LodX28Raw",
                          "LodX40Raw", "LodX56Raw" },
                        { "LodY14Raw", "LodY20Raw", "LodY28Raw",
                          "LodY40Raw", "LodY56Raw" },
                        { "LodR14Raw", "LodR20Raw", "LodR28Raw",
                          "LodR40Raw", "LodR56Raw" } };
                    /* Texture units per 47.5-pixel edge for one texel a
                     * pixel on the 64 top level. */
                    const float unit = 47.5f / 64.0f;
                    DWORD lod_shape;
                    DWORD lod_index;
                    DWORD corner;

                    for (lod_shape = 0ul; lod_shape < 3ul; ++lod_shape) {
                        for (lod_index = 0ul; lod_index < 5ul; ++lod_index) {
                            float along = lod_ratio[lod_index] * unit;
                            float diagonal = along * 0.70710678f;
                            WORD lod_raw = 0u;

                            for (corner = 0ul; corner < 3ul; ++corner) {
                                triangle[corner].color = 0xfffffffful;
                                triangle[corner].tu = 0.0f;
                                triangle[corner].tv = 0.0f;
                            }
                            /* Vertex 1 is along x, vertex 2 along y. */
                            if (lod_shape == 0ul) {
                                triangle[1].tu = along;
                                triangle[2].tv = unit;
                            } else if (lod_shape == 1ul) {
                                triangle[1].tu = unit;
                                triangle[2].tv = along;
                            } else {
                                triangle[1].tu = diagonal;
                                triangle[1].tv = diagonal;
                                triangle[2].tu = -diagonal;
                                triangle[2].tv = diagonal;
                            }
                            (void)v9x_probe_chain_draw(ddraw, d3d_device,
                                d3d_target, triangle, 64ul, 7ul, 0,
                                V9X_D3DFILTER_NEAREST, -1.0f, &lod_raw);
                            v9x_write_uint(lod_key[lod_shape][lod_index],
                                           lod_raw);
                        }
                    }
                }

                /*
                 * The same square sweep over the top level's size and the
                 * chain's length. The 64 and 128 chains place the Mach64's
                 * boundaries near 1.125 * 2^(n-1) texels a pixel; the
                 * tunnel's 256 chain of 6 levels switched at about half
                 * those rates. LodE<edge>L<levels>_<n>, rate lod_rate[n].
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const DWORD size_edge[4] = {
                        32ul, 128ul, 256ul, 256ul };
                    static const DWORD size_levels[4] = {
                        6ul, 8ul, 9ul, 6ul };
                    static const char *size_prefix[4] = {
                        "LodE32L6_", "LodE128L8_", "LodE256L9_",
                        "LodE256L6_" };
                    static const float lod_rate[9] = {
                        0.8f, 1.0f, 1.2f, 1.6f, 2.0f, 2.4f, 3.2f, 4.0f,
                        4.8f };
                    static const char *rate_suffix[9] = {
                        "08Raw", "10Raw", "12Raw", "16Raw", "20Raw", "24Raw",
                        "32Raw", "40Raw", "48Raw" };
                    char size_key[24];
                    DWORD size_index;
                    DWORD rate_index;

                    for (size_index = 0ul; size_index < 4ul; ++size_index) {
                        for (rate_index = 0ul; rate_index < 9ul;
                             ++rate_index) {
                            WORD size_raw = 0u;

                            (void)v9x_probe_chain_draw(ddraw, d3d_device,
                                d3d_target, triangle, size_edge[size_index],
                                size_levels[size_index], 0,
                                V9X_D3DFILTER_NEAREST,
                                lod_rate[rate_index] * 47.5f /
                                    (float)size_edge[size_index],
                                &size_raw);
                            size_key[0] = 0;
                            v9x_probe_cat(size_key, size_prefix[size_index]);
                            v9x_probe_cat(size_key, rate_suffix[rate_index]);
                            v9x_write_uint(size_key, size_raw);
                        }
                    }
                }

                /*
                 * Levels under perspective. The sweeps above are affine;
                 * on the tunnel the Mach64 switched at about half their
                 * rates. The 64 chain with rhw 1 at vertices 0 and 2 and
                 * 0.25 at vertex 1, u across x from 0 to 2 (PLodA) or 2 to
                 * 0 (PLodB), v one texel a pixel in y; the row y 10 is read
                 * at x 10 to 54. Both have the same rate at every pixel, so
                 * a difference between them is the engine's estimate
                 * depending on u itself.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const char *plod_prefix[2] = { "PLodA_", "PLodB_" };
                    char plod_key[16];
                    DWORD plod_variant;
                    DWORD plod_column;
                    DWORD corner;
                    WORD plod_raw = 0u;

                    for (plod_variant = 0ul; plod_variant < 2ul;
                         ++plod_variant) {
                        for (corner = 0ul; corner < 3ul; ++corner) {
                            triangle[corner].color = 0xfffffffful;
                            triangle[corner].tv = 0.0f;
                            triangle[corner].rhw = 1.0f;
                        }
                        triangle[1].rhw = 0.25f;
                        triangle[0].tu = plod_variant == 0ul ? 0.0f : 2.0f;
                        triangle[1].tu = plod_variant == 0ul ? 2.0f : 0.0f;
                        triangle[2].tu = triangle[0].tu;
                        triangle[2].tv = 47.5f / 64.0f;
                        (void)v9x_probe_chain_draw(ddraw, d3d_device,
                            d3d_target, triangle, 64ul, 7ul, 0,
                            V9X_D3DFILTER_NEAREST, -1.0f, &plod_raw);
                        for (plod_column = 0ul; plod_column < 12ul;
                             ++plod_column) {
                            plod_key[0] = 0;
                            v9x_probe_cat(plod_key, plod_prefix[plod_variant]);
                            plod_key[6] = (char)('A' + plod_column);
                            plod_key[7] = 0;
                            v9x_write_uint(plod_key,
                                v9x_surface_pixel16(d3d_target,
                                                    10ul + plod_column * 4ul,
                                                    10ul));
                        }
                    }
                    for (corner = 0ul; corner < 3ul; ++corner) {
                        triangle[corner].rhw = 1.0f;
                    }
                }

                /*
                 * Perspective (2026-09-29). Every scene above draws rhw 1 at
                 * every vertex; 3DMark's texture tunnel, all perspective,
                 * drew flat averaged colours on the Mach64 while a face-on
                 * scene drew right.
                 *
                 * W range: the same chain at ratio 1.7 (level 1, green) and
                 * the same magnified halves (green) with every rhw 0.05 and
                 * then 8. A uniform rhw divides out of S/W and T/W, so any
                 * change of colour is the engine mishandling W's range.
                 *
                 * Perspective: 64x64 halves, u 0 to 1 along the top edge
                 * with rhw 1 at vertex 0 and 0.25 at vertex 1. Correct
                 * interpolation reaches u = 0.5 at 80% of the edge; affine
                 * at 50%. At (39,10), 65% along, correct reads green and
                 * affine blue. At (52,10), 92%, both read blue.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float w_scale[6] = {
                        0.05f, 0.5f, 1.5f, 2.0f, 4.0f, 8.0f };
                    static const char *w_chain_key[6] = {
                        "PerspWChain005Raw", "PerspWChain05Raw",
                        "PerspWChain15Raw", "PerspWChain2Raw",
                        "PerspWChain4Raw", "PerspWChain8Raw" };
                    static const char *w_mag_key[6] = {
                        "PerspWMag005Raw", "PerspWMag05Raw",
                        "PerspWMag15Raw", "PerspWMag2Raw",
                        "PerspWMag4Raw", "PerspWMag8Raw" };
                    static const char *persp_row_key[12] = {
                        "PerspRow10Raw", "PerspRow14Raw", "PerspRow18Raw",
                        "PerspRow22Raw", "PerspRow26Raw", "PerspRow30Raw",
                        "PerspRow34Raw", "PerspRow38Raw", "PerspRow42Raw",
                        "PerspRow46Raw", "PerspRow50Raw", "PerspRow54Raw" };
                    WORD w_raw = 0u;
                    WORD persp_mid = 0u;
                    WORD persp_far = 0u;
                    HRESULT persp_hr;
                    DWORD w_index;
                    DWORD corner;

                    for (w_index = 0ul; w_index < 6ul; ++w_index) {
                        for (corner = 0ul; corner < 3ul; ++corner) {
                            triangle[corner].rhw = w_scale[w_index];
                        }
                        (void)v9x_probe_chain_draw(ddraw, d3d_device,
                            d3d_target, triangle, 64ul, 7ul, 0,
                            V9X_D3DFILTER_NEAREST, 1.7f * 47.5f / 64.0f,
                            &w_raw);
                        v9x_write_uint(w_chain_key[w_index], w_raw);
                        (void)v9x_probe_tex_draw(ddraw, d3d_device,
                            d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                            V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                            V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                            0.1f, 0.1f, 0.02f, &w_raw);
                        v9x_write_uint(w_mag_key[w_index], w_raw);
                    }

                    triangle[0].rhw = 1.0f;
                    triangle[1].rhw = 0.25f;
                    triangle[2].rhw = 1.0f;
                    v9x_probe_sample_x = 39ul;
                    v9x_probe_sample_y = 10ul;
                    persp_hr = v9x_probe_tex_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                        0.0f, 0.0f, 1.0f, &persp_mid);
                    v9x_probe_sample_x = 52ul;
                    (void)v9x_probe_tex_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                        0.0f, 0.0f, 1.0f, &persp_far);
                    /* The whole row y = 10 of that draw: correct turns blue
                     * near x 45, affine near 32. */
                    for (corner = 0ul; corner < 12ul; ++corner) {
                        v9x_write_uint(persp_row_key[corner],
                            v9x_surface_pixel16(d3d_target,
                                                10ul + corner * 4ul, 10ul));
                    }
                    v9x_probe_sample_x = 16ul;
                    v9x_probe_sample_y = 16ul;
                    v9x_write_uint("PerspMidRaw", persp_mid);
                    v9x_write_uint("PerspFarRaw", persp_far);
                    v9x_write_uint("PerspOk",
                        persp_hr == 0 && target_layout.valid != 0ul &&
                        v9x_layout_green(&target_layout, persp_mid) >= 197ul &&
                        v9x_layout_blue(&target_layout, persp_mid) <= 33ul &&
                        v9x_layout_blue(&target_layout, persp_far) >= 197ul
                        ? 1ul : 0ul);
                    for (corner = 0ul; corner < 3ul; ++corner) {
                        triangle[corner].rhw = 1.0f;
                    }
                }

                /*
                 * Coordinate range (2026-09-29). After the S/T fix, 3DMark's
                 * "Point Sampling With Mip-Mapping" tunnel drew one wall
                 * right and two as radial streaks, near the camera as much
                 * as far, so not a mip level. Its walls tile their texture
                 * many times. The same magnified 64-texel halves as
                 * PerspWMag, sampled at u of about 0.103 (green) past an
                 * integer offset of 10, 100 or 1000, and then at an offset
                 * of 10000. A range limit in S reads blue or garbage past it.
                 * Tiled: u 0 to 8 across the triangle, sampled where the
                 * colour is the same whether pixel centres sit at the
                 * integer or the half: x = 10 (u 0.30 or 0.38, green), 12
                 * (0.63 or 0.72, blue), 16 (1.31 or 1.39, green) and 24
                 * (2.65 or 2.74, blue), all on row 16.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float range_offset[4] = {
                        10.0f, 100.0f, 1000.0f, 10000.0f };
                    static const char *range_key[4] = {
                        "RangeU10Raw", "RangeU100Raw", "RangeU1000Raw",
                        "RangeU10000Raw" };
                    WORD range_raw = 0u;
                    DWORD range_index;

                    for (range_index = 0ul; range_index < 4ul;
                         ++range_index) {
                        (void)v9x_probe_tex_draw(ddraw, d3d_device,
                            d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                            V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                            V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                            range_offset[range_index] + 0.1f, 0.1f, 0.02f,
                            &range_raw);
                        v9x_write_uint(range_key[range_index], range_raw);
                    }
                    (void)v9x_probe_tex_draw(ddraw, d3d_device,
                        d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                        V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                        0.0f, 0.0f, 8.0f, &range_raw);
                    v9x_write_uint("RangeTiled16Raw", range_raw);
                    v9x_write_uint("RangeTiled10Raw",
                        v9x_surface_pixel16(d3d_target, 10ul, 16ul));
                    v9x_write_uint("RangeTiled12Raw",
                        v9x_surface_pixel16(d3d_target, 12ul, 16ul));
                    v9x_write_uint("RangeTiled24Raw",
                        v9x_surface_pixel16(d3d_target, 24ul, 16ul));
                }

                /*
                 * W dynamic range (2026-09-29). The tunnel's streaked walls
                 * have colour constant along every ray from the vanishing
                 * point, which is what perspective interpolation gives when
                 * the far vertex's W counts as zero. Vertex 1 here has rhw r
                 * and u = span; the others rhw 1 and u = 0. span is chosen
                 * per r so that correct interpolation reads u = 0.75 (blue) at
                 * (52,10) and about 0.12 (green) at (39,10). A far W lost to
                 * precision reads green at both.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float ratio_w[4] = {
                        0.1f, 0.01f, 0.001f, 0.0001f };
                    static const char *ratio_far_key[4] = {
                        "WRatio10FarRaw", "WRatio100FarRaw",
                        "WRatio1000FarRaw", "WRatio10000FarRaw" };
                    static const char *ratio_mid_key[4] = {
                        "WRatio10MidRaw", "WRatio100MidRaw",
                        "WRatio1000MidRaw", "WRatio10000MidRaw" };
                    WORD ratio_raw = 0u;
                    DWORD ratio_index;

                    for (ratio_index = 0ul; ratio_index < 4ul;
                         ++ratio_index) {
                        float r = ratio_w[ratio_index];
                        float span = 0.75f * (0.079f + 0.921f * r) /
                                     (0.921f * r);

                        triangle[0].rhw = 1.0f;
                        triangle[1].rhw = r;
                        triangle[2].rhw = 1.0f;
                        v9x_probe_sample_x = 52ul;
                        v9x_probe_sample_y = 10ul;
                        (void)v9x_probe_tex_draw(ddraw, d3d_device,
                            d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                            V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                            V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                            0.0f, 0.0f, span, &ratio_raw);
                        v9x_write_uint(ratio_far_key[ratio_index], ratio_raw);
                        v9x_write_uint(ratio_mid_key[ratio_index],
                            v9x_surface_pixel16(d3d_target, 39ul, 10ul));
                    }
                    v9x_probe_sample_x = 16ul;
                    v9x_probe_sample_y = 16ul;
                    triangle[0].rhw = 1.0f;
                    triangle[1].rhw = 1.0f;
                    triangle[2].rhw = 1.0f;
                }

                /*
                 * A huge coordinate at a far vertex: rhw 0.0001 there, and a
                 * span that puts u = 100.75 and then 1000.75 (blue) at
                 * (52,10). The vertex's u is then about 86,000 and 860,000,
                 * past the range RangeU10000 found, while u times rhw stays
                 * under 100. A tunnel wall is this triangle.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    static const float huge_target[2] = { 100.75f, 1000.75f };
                    static const char *huge_key[2] = {
                        "WHuge100Raw", "WHuge1000Raw" };
                    WORD huge_raw = 0u;
                    DWORD huge_index;

                    for (huge_index = 0ul; huge_index < 2ul; ++huge_index) {
                        float r = 0.0001f;
                        float span = huge_target[huge_index] *
                                     (0.079f + 0.921f * r) / (0.921f * r);

                        triangle[0].rhw = 1.0f;
                        triangle[1].rhw = r;
                        triangle[2].rhw = 1.0f;
                        v9x_probe_sample_x = 52ul;
                        v9x_probe_sample_y = 10ul;
                        (void)v9x_probe_tex_draw(ddraw, d3d_device,
                            d3d_target, triangle, &v9x_probe_tex8_1555, 64ul,
                            V9X_D3DTBLEND_COPY, V9X_D3DFILTER_NEAREST,
                            V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                            0.0f, 0.0f, span, &huge_raw);
                        v9x_write_uint(huge_key[huge_index], huge_raw);
                    }
                    v9x_probe_sample_x = 16ul;
                    v9x_probe_sample_y = 16ul;
                    triangle[0].rhw = 1.0f;
                    triangle[1].rhw = 1.0f;
                    triangle[2].rhw = 1.0f;
                }

                /*
                 * D3DMipmapLevelSelect again, late (2026-09-29), on
                 * texture_handle2: after the swap that is the plain texture,
                 * so level 0 (green) is right here. Kept as the control for
                 * the rung above, which binds the chain.
                 */
                v9x_probe_reset_state(d3d_device, triangle);
                {
                    HRESULT late_hr;

                    v9x_fill_surface(d3d_target, 0ul);
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_TEXTUREHANDLE, texture_handle2);
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                        V9X_D3DTBLEND_COPY);
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_TEXTUREMIN,
                        V9X_D3DFILTER_MIPNEAREST);
                    triangle[0].tu = 0.0f; triangle[0].tv = 0.0f;
                    triangle[1].tu = 2.0f; triangle[1].tv = 0.0f;
                    triangle[2].tu = 0.0f; triangle[2].tv = 2.0f;
                    late_hr = d3d_device->vtbl->BeginScene(d3d_device);
                    if (late_hr == 0) {
                        late_hr = d3d_device->vtbl->DrawPrimitive(d3d_device,
                            V9X_D3DPT_TRIANGLELIST, V9X_D3DVT_TLVERTEX,
                            triangle, 3ul, 0ul);
                        (void)d3d_device->vtbl->EndScene(d3d_device);
                    }
                    v9x_write_hresult("MipSelectLateHr", late_hr);
                    v9x_write_uint("MipSelectLateRaw",
                        v9x_surface_pixel16(d3d_target, 16ul, 16ul));
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * Texel alpha, per format, under a MODULATE blend.
                 *
                 * 3DMark 99's sprites on the Trio3D/2X draw with opaque black
                 * boxes where the emulated ViRGE/DX draws them transparent;
                 * they are ARGB4444 textures blended with MODULATE. Each
                 * rung here fills a texture opaque green on the left and
                 * alpha-zero blue on the right, enables SRCALPHA over
                 * INVSRCALPHA with MODULATE and white vertices, and draws each
                 * half over a black target. A sampler that honours texel
                 * alpha reads green then black; one that does not reads green
                 * then blue.
                 */
                {
                    static const char *alpha_names[2][4] = {
                        { "Alpha4444SurfaceHr", "Alpha4444LeftRaw",
                          "Alpha4444RightRaw", "Alpha4444Ok" },
                        { "Alpha1555SurfaceHr", "Alpha1555LeftRaw",
                          "Alpha1555RightRaw", "Alpha1555Ok" } };
                    DWORD alpha_index;

                    for (alpha_index = 0ul; alpha_index < 2ul; ++alpha_index) {
                        struct v9x_dds *asurf = 0;
                        struct v9x_d3d_texture2 *atex = 0;
                        DWORD ahandle = 0ul;
                        HRESULT ahr;
                        WORD left_raw = 0u;
                        WORD right_raw = 0u;
                        HRESULT left_hr = 0x80004005ul;
                        HRESULT right_hr = 0x80004005ul;

                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                       V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                        desc.dwWidth = 64ul;
                        desc.dwHeight = 64ul;
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                        desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                        desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                        desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                        if (alpha_index == 0ul) {
                            desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x0000f000ul;
                        } else {
                            desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                        }
                        ahr = ddraw->vtbl->CreateSurface(ddraw, &desc, &asurf, 0);
                        v9x_write_hresult(alpha_names[alpha_index][0], ahr);
                        if (ahr == 0 && asurf != 0) {
                            if (alpha_index == 0ul) {
                                v9x_fill_surface_halves(asurf, 0xf0f0u, 0x000fu);
                            } else {
                                v9x_fill_surface_halves(asurf, 0x83e0u, 0x001fu);
                            }
                            ahr = asurf->vtbl->QueryInterface(
                                asurf, &v9x_iid_d3d_texture2, (void **)&atex);
                        }
                        if (ahr == 0 && atex != 0) {
                            ahr = atex->vtbl->GetHandle(atex, d3d_device, &ahandle);
                        }
                        if (ahr == 0 && ahandle != 0ul) {
                            ahr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                ahandle);
                            if (ahr == 0) ahr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_MODULATE);
                            if (ahr == 0) ahr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                V9X_D3DBLEND_SRCALPHA);
                            if (ahr == 0) ahr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                V9X_D3DBLEND_INVSRCALPHA);
                            if (ahr == 0) ahr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE,
                                1ul);
                            triangle[0].color = 0xffffffff;
                            triangle[1].color = 0xffffffff;
                            triangle[2].color = 0xffffffff;
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.10f; triangle[0].tv = 0.10f;
                            triangle[1].tu = 0.40f; triangle[1].tv = 0.10f;
                            triangle[2].tu = 0.10f; triangle[2].tv = 0.40f;
                            begin_hr = ahr == 0
                                ? d3d_device->vtbl->BeginScene(d3d_device) : ahr;
                            if (begin_hr == 0) {
                                left_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) left_hr = end_hr;
                            }
                            left_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.60f; triangle[0].tv = 0.10f;
                            triangle[1].tu = 0.90f; triangle[1].tv = 0.10f;
                            triangle[2].tu = 0.60f; triangle[2].tv = 0.40f;
                            begin_hr = ahr == 0
                                ? d3d_device->vtbl->BeginScene(d3d_device) : ahr;
                            if (begin_hr == 0) {
                                right_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) right_hr = end_hr;
                            }
                            right_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                            v9x_write_uint(alpha_names[alpha_index][1], left_raw);
                            v9x_write_uint(alpha_names[alpha_index][2], right_raw);
                            v9x_write_uint(alpha_names[alpha_index][3],
                                left_hr == 0 && right_hr == 0 &&
                                target_layout.valid != 0ul &&
                                v9x_layout_green(&target_layout, left_raw) >= 197ul &&
                                right_raw == 0u ? 1ul : 0ul);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                        }
                        if (atex != 0) atex->vtbl->Release(atex);
                        if (asurf != 0) asurf->vtbl->Release(asurf);
                    }
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * THE ALPHA TRANSFER CURVE.
                 *
                 * The matrix says every blended cell fails on the Trio3D/2X
                 * and every unblended one passes, but not what value of A the
                 * part used. Its three readings tell three different stories:
                 * an opaque texel drew nothing, an alpha-0 texel correctly
                 * drew nothing, and a half-alpha texel drew a neutral grey
                 * out of a texel that has colour in one channel
                 * (docs/decisions/2026-09-04-the-trio3d-runs-the-matrix.md).
                 *
                 * This walks A instead of sampling it at one point. The
                 * destination is filled red - not black, so the destination's
                 * own contribution is visible and separable from the
                 * source's - and one uniform blue ARGB4444 texture is drawn
                 * over it nine times with the texel's alpha stepped 0, 2, 4
                 * ... 14, 15. Under destination = source * A + destination *
                 * (1 - A) the blue rises and the red falls, monotonically,
                 * between the two ends. Both ends are measured rather than
                 * assumed: AlphaCurveDstRaw is the fill read back with
                 * nothing drawn over it, AlphaCurveSrcRaw the same texel
                 * drawn with the blend off.
                 *
                 * The walk is then repeated with vertex alpha on an
                 * untextured triangle, which is the engine's other alpha path
                 * - ALPHA_SOURCE|ALPHA_ENABLE where the textured one sets
                 * ALPHA_ENABLE alone - so a defect common to both is told
                 * apart from one that is not.
                 *
                 * The walk is taken three times over rotated operand pairs -
                 * blue over red, red over green, green over blue - so a
                 * blend that mishandles A is told from one the operands never
                 * reach.
                 *
                 * Keys: AlphaCurve_<a>_Raw, AlphaCurveB_<a>_Raw and
                 * AlphaCurveC_<a>_Raw for the three pairs,
                 * VtxAlphaCurve_<a>_Raw for the vertex walk, each with
                 * *DstRaw, *SrcRaw, *Hr and *Ok. Ok means both ends landed
                 * where the blend equation puts them and the source's channel
                 * never fell as A rose.
                 */
                {
                    /*
                     * The steps. Texel alpha is four bits, so 0..15 by twos
                     * with the endpoint; vertex alpha is eight, stepped to
                     * the same nine points so the two curves line up.
                     */
                    static const DWORD curve_texel_alpha[9] = {
                        0ul, 2ul, 4ul, 6ul, 8ul, 10ul, 12ul, 14ul, 15ul };
                    static const DWORD curve_vertex_alpha[9] = {
                        0ul, 34ul, 68ul, 102ul, 136ul, 170ul, 204ul,
                        238ul, 255ul };
                    /*
                     * Three operand pairs, not one. A curve taken with a
                     * single pair of colours cannot tell a blend that
                     * mishandles alpha from one that never sees the operands
                     * at all: rotate them, and if the output's channels do
                     * not rotate with them, the operands are not what is
                     * reaching the blender. Each pair's source is an opaque
                     * primary in the texture and its destination a different
                     * primary in the target.
                     */
                    static const char *curve_tex_keys[3][9] = {
                        { "AlphaCurve_0_Raw", "AlphaCurve_2_Raw",
                          "AlphaCurve_4_Raw", "AlphaCurve_6_Raw",
                          "AlphaCurve_8_Raw", "AlphaCurve_10_Raw",
                          "AlphaCurve_12_Raw", "AlphaCurve_14_Raw",
                          "AlphaCurve_15_Raw" },
                        { "AlphaCurveB_0_Raw", "AlphaCurveB_2_Raw",
                          "AlphaCurveB_4_Raw", "AlphaCurveB_6_Raw",
                          "AlphaCurveB_8_Raw", "AlphaCurveB_10_Raw",
                          "AlphaCurveB_12_Raw", "AlphaCurveB_14_Raw",
                          "AlphaCurveB_15_Raw" },
                        { "AlphaCurveC_0_Raw", "AlphaCurveC_2_Raw",
                          "AlphaCurveC_4_Raw", "AlphaCurveC_6_Raw",
                          "AlphaCurveC_8_Raw", "AlphaCurveC_10_Raw",
                          "AlphaCurveC_12_Raw", "AlphaCurveC_14_Raw",
                          "AlphaCurveC_15_Raw" } };
                    static const char *curve_pair_keys[3][4] = {
                        { "AlphaCurveDstRaw", "AlphaCurveSrcRaw",
                          "AlphaCurveHr", "AlphaCurveOk" },
                        { "AlphaCurveBDstRaw", "AlphaCurveBSrcRaw",
                          "AlphaCurveBHr", "AlphaCurveBOk" },
                        { "AlphaCurveCDstRaw", "AlphaCurveCSrcRaw",
                          "AlphaCurveCHr", "AlphaCurveCOk" } };
                    /* Destination r,g,b; source texel; dst then src channel. */
                    static const DWORD curve_pairs[3][6] = {
                        { 255ul, 0ul, 0ul, 0x0000000ful,
                          V9X_PROBE_CHANNEL_RED, V9X_PROBE_CHANNEL_BLUE },
                        { 0ul, 255ul, 0ul, 0x00000f00ul,
                          V9X_PROBE_CHANNEL_GREEN, V9X_PROBE_CHANNEL_RED },
                        { 0ul, 0ul, 255ul, 0x000000f0ul,
                          V9X_PROBE_CHANNEL_BLUE, V9X_PROBE_CHANNEL_GREEN } };
                    static const char *curve_vtx_keys[9] = {
                        "VtxAlphaCurve_0_Raw", "VtxAlphaCurve_34_Raw",
                        "VtxAlphaCurve_68_Raw", "VtxAlphaCurve_102_Raw",
                        "VtxAlphaCurve_136_Raw", "VtxAlphaCurve_170_Raw",
                        "VtxAlphaCurve_204_Raw", "VtxAlphaCurve_238_Raw",
                        "VtxAlphaCurve_255_Raw" };
                    /*
                     * A channel is 0..255 after the layout expands it. 197
                     * and 33 are the thresholds the hue classifier already
                     * uses for "present" and "absent"; a curve that rises
                     * must not fall by more than one 5-bit step, which is 8.
                     */
                    static const DWORD curve_present = 197ul;
                    static const DWORD curve_absent = 33ul;
                    static const DWORD curve_step_slack = 8ul;
                    /*
                     * One 5-bit step is 8 of 255; two of them is the room a
                     * chip needs for its own rounding of A and of the
                     * multiply, and is still a twelfth of the range - far too
                     * tight for a saturated channel or a duplicated one to
                     * hide in.
                     */
                    static const DWORD curve_channel_slack = 17ul;
                    struct v9x_dds *curve_surface = 0;
                    struct v9x_d3d_texture2 *curve_texture = 0;
                    DWORD curve_handle = 0ul;
                    WORD curve_dst_raw = 0u;
                    WORD curve_src_raw = 0u;
                    WORD curve_tex_raw[9];
                    WORD curve_vtx_raw[9];
                    DWORD curve_fill;
                    DWORD ci;
                    DWORD curve_pair;
                    DWORD curve_ok;
                    HRESULT curve_hr;
                    HRESULT curve_draw_hr = 0;
                    V9X_PROBE_COUNTS curve_before;
                    V9X_PROBE_COUNTS curve_after;
                    int curve_counts_ok = v9x_probe_counts(&curve_before);

                    for (ci = 0ul; ci < 9ul; ++ci) {
                        curve_tex_raw[ci] = 0u;
                        curve_vtx_raw[ci] = 0u;
                    }

                    curve_fill = 0ul;
                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                    desc.dwWidth = 64ul;
                    desc.dwHeight = 64ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                    desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                    desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                    desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                    desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x0000f000ul;
                    curve_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                          &curve_surface, 0);
                    v9x_write_hresult("AlphaCurveSurfaceHr", curve_hr);
                    if (curve_hr == 0 && curve_surface != 0) {
                        curve_hr = curve_surface->vtbl->QueryInterface(
                            curve_surface, &v9x_iid_d3d_texture2,
                            (void **)&curve_texture);
                    }
                    if (curve_hr == 0 && curve_texture != 0) {
                        curve_hr = curve_texture->vtbl->GetHandle(
                            curve_texture, d3d_device, &curve_handle);
                    }

                    for (curve_pair = 0ul; curve_pair < 3ul; ++curve_pair) {
                        DWORD dst_channel = curve_pairs[curve_pair][4];
                        DWORD src_channel = curve_pairs[curve_pair][5];
                        DWORD opaque_texel = curve_pairs[curve_pair][3] |
                                             0x0000f000ul;

                        curve_fill = target_layout.valid != 0ul
                            ? (DWORD)v9x_layout_pack(&target_layout,
                                                     curve_pairs[curve_pair][0],
                                                     curve_pairs[curve_pair][1],
                                                     curve_pairs[curve_pair][2])
                            : 0x7c00ul;
                        curve_fill |= curve_fill << 16;
                        curve_draw_hr = 0;

                        /* The destination on its own: nothing drawn over it. */
                        v9x_fill_surface(d3d_target, curve_fill);
                        curve_dst_raw = v9x_surface_pixel16(d3d_target,
                                                            16ul, 16ul);
                        v9x_write_uint(curve_pair_keys[curve_pair][0],
                                       curve_dst_raw);

                        if (curve_hr == 0 && curve_handle != 0ul) {
                            /*
                             * The source on its own: the opaque texel with the
                             * blend off, which is the value the curve must
                             * reach at A = 15 and nowhere else.
                             */
                            v9x_fill_surface(curve_surface,
                                opaque_texel | (opaque_texel << 16));
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE, curve_handle);
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_COPY);
                            v9x_fill_surface(d3d_target, curve_fill);
                            begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                            if (begin_hr == 0) {
                                curve_draw_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) curve_draw_hr = end_hr;
                            }
                            curve_src_raw = v9x_surface_pixel16(d3d_target,
                                                                16ul, 16ul);

                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_MODULATE);
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_SRCBLEND,
                                V9X_D3DBLEND_SRCALPHA);
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_DESTBLEND,
                                V9X_D3DBLEND_INVSRCALPHA);
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                            for (ci = 0ul; ci < 9ul; ++ci) {
                                DWORD texel = (curve_texel_alpha[ci] << 12) |
                                              curve_pairs[curve_pair][3];

                                v9x_fill_surface(curve_surface,
                                                 texel | (texel << 16));
                                v9x_fill_surface(d3d_target, curve_fill);
                                begin_hr =
                                    d3d_device->vtbl->BeginScene(d3d_device);
                                if (begin_hr == 0) {
                                    HRESULT step_hr =
                                        d3d_device->vtbl->DrawPrimitive(
                                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                                            V9X_D3DVT_TLVERTEX, triangle,
                                            3ul, 0ul);
                                    end_hr =
                                        d3d_device->vtbl->EndScene(d3d_device);
                                    if (end_hr != 0) step_hr = end_hr;
                                    if (step_hr != 0) curve_draw_hr = step_hr;
                                }
                                curve_tex_raw[ci] =
                                    v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                            }
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                        }

                        v9x_write_uint(curve_pair_keys[curve_pair][1],
                                       curve_src_raw);
                        for (ci = 0ul; ci < 9ul; ++ci) {
                            v9x_write_uint(curve_tex_keys[curve_pair][ci],
                                           curve_tex_raw[ci]);
                        }
                        v9x_write_hresult(curve_pair_keys[curve_pair][2],
                                          curve_draw_hr);

                        /*
                         * Every step against the blend equation, not just the
                         * two ends.
                         *
                         * The first version of this test checked A = 0, A = 15
                         * and that the source's channel never fell in between,
                         * and the Trio3D/2X passed it while getting every
                         * interior step wrong - the destination's term exact,
                         * the source's saturated in its own channel and
                         * duplicated into a channel neither operand has. The
                         * matrix's `halfa` cells had been reporting that all
                         * along and were disbelieved because this rung said
                         * otherwise. A curve is only measured if the middle of
                         * it is.
                         *
                         * dst * (1 - A) in the destination's channel, src * A
                         * in the source's, nothing in the third, to a
                         * tolerance of one 5-bit step either way.
                         */
                        curve_ok = curve_draw_hr == 0 && curve_handle != 0ul &&
                            target_layout.valid != 0ul ? 1ul : 0ul;
                        if (curve_ok != 0ul) {
                            DWORD other_channel =
                                (V9X_PROBE_CHANNEL_RED +
                                 V9X_PROBE_CHANNEL_GREEN +
                                 V9X_PROBE_CHANNEL_BLUE) -
                                dst_channel - src_channel;

                            for (ci = 0ul; ci < 9ul; ++ci) {
                                DWORD a = curve_texel_alpha[ci];
                                DWORD want_src = (255ul * a) / 15ul;
                                DWORD want_dst = (255ul * (15ul - a)) / 15ul;
                                DWORD got_src = v9x_layout_rgb(&target_layout,
                                    curve_tex_raw[ci], src_channel);
                                DWORD got_dst = v9x_layout_rgb(&target_layout,
                                    curve_tex_raw[ci], dst_channel);
                                DWORD got_other = v9x_layout_rgb(&target_layout,
                                    curve_tex_raw[ci], other_channel);

                                if (got_src + curve_channel_slack < want_src ||
                                    want_src + curve_channel_slack < got_src) {
                                    curve_ok = 0ul;
                                }
                                if (got_dst + curve_channel_slack < want_dst ||
                                    want_dst + curve_channel_slack < got_dst) {
                                    curve_ok = 0ul;
                                }
                                if (got_other > curve_channel_slack) {
                                    curve_ok = 0ul;
                                }
                            }
                        }
                        v9x_write_uint(curve_pair_keys[curve_pair][3], curve_ok);
                    }
                    if (curve_counts_ok) {
                        (void)v9x_probe_counts(&curve_after);
                        v9x_probe_write_deltas("AlphaCurve", &curve_before,
                                               &curve_after);
                    }

                    /*
                     * THE FORCED ENCODINGS.
                     *
                     * The S3D command word carries the alpha control in two
                     * bits, and the driver sets one of two encodings from the
                     * blend states. On the Trio3D/2X neither produces a blend
                     * and both give the same wrong answer, so what those bits
                     * mean on that part is open - and the emulator cannot say,
                     * because 86Box's S3D unit has no chip-conditional code.
                     * Only the card can, and answering means putting all four
                     * encodings through the same draw.
                     *
                     * V9X_D3DRENDERSTATE_V9X_ALPHAFORCE is the driver's
                     * instrument for that: 0 leaves the engine's own choice
                     * alone, 1..4 force the bits to 00, 01, 10 and 11. It is
                     * a private state number no application will reach, and a
                     * driver that does not have it ignores the write - which
                     * is why each sweep records its own value rather than
                     * assuming it took, and why AlphaCurveF3 (the encoding the
                     * engine itself uses for a textured blend) must reproduce
                     * AlphaCurve above on any driver where the state works.
                     *
                     * Keys: AlphaCurveF<1..4>_<a>_Raw, over the first pair's
                     * operands - blue over red.
                     */
                    {
                        static const char *force_keys[4][9] = {
                            { "AlphaCurveF1_0_Raw", "AlphaCurveF1_2_Raw",
                              "AlphaCurveF1_4_Raw", "AlphaCurveF1_6_Raw",
                              "AlphaCurveF1_8_Raw", "AlphaCurveF1_10_Raw",
                              "AlphaCurveF1_12_Raw", "AlphaCurveF1_14_Raw",
                              "AlphaCurveF1_15_Raw" },
                            { "AlphaCurveF2_0_Raw", "AlphaCurveF2_2_Raw",
                              "AlphaCurveF2_4_Raw", "AlphaCurveF2_6_Raw",
                              "AlphaCurveF2_8_Raw", "AlphaCurveF2_10_Raw",
                              "AlphaCurveF2_12_Raw", "AlphaCurveF2_14_Raw",
                              "AlphaCurveF2_15_Raw" },
                            { "AlphaCurveF3_0_Raw", "AlphaCurveF3_2_Raw",
                              "AlphaCurveF3_4_Raw", "AlphaCurveF3_6_Raw",
                              "AlphaCurveF3_8_Raw", "AlphaCurveF3_10_Raw",
                              "AlphaCurveF3_12_Raw", "AlphaCurveF3_14_Raw",
                              "AlphaCurveF3_15_Raw" },
                            { "AlphaCurveF4_0_Raw", "AlphaCurveF4_2_Raw",
                              "AlphaCurveF4_4_Raw", "AlphaCurveF4_6_Raw",
                              "AlphaCurveF4_8_Raw", "AlphaCurveF4_10_Raw",
                              "AlphaCurveF4_12_Raw", "AlphaCurveF4_14_Raw",
                              "AlphaCurveF4_15_Raw" } };
                        static const char *force_ok_keys[4] = {
                            "AlphaCurveF1Ok", "AlphaCurveF2Ok",
                            "AlphaCurveF3Ok", "AlphaCurveF4Ok" };
                        /*
                         * Whether the state was accepted at all. A driver
                         * without the instrument, or a runtime that refuses
                         * the state, makes every forced curve a copy of the
                         * unforced one - which would read as a finding rather
                         * than as nothing having happened.
                         */
                        static const char *force_hr_keys[4] = {
                            "AlphaCurveF1Hr", "AlphaCurveF2Hr",
                            "AlphaCurveF3Hr", "AlphaCurveF4Hr" };
                        DWORD fi;

                        if (curve_hr == 0 && curve_handle != 0ul) {
                            curve_fill = target_layout.valid != 0ul
                                ? (DWORD)v9x_layout_pack(&target_layout,
                                                         255ul, 0ul, 0ul)
                                : 0x7c00ul;
                            curve_fill |= curve_fill << 16;
                            for (fi = 0ul; fi < 4ul; ++fi) {
                                HRESULT force_hr;

                                v9x_probe_reset_state(d3d_device, triangle);
                                force_hr = d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_PROBE_RS_ALPHAFORCE,
                                    V9X_PROBE_ALPHAFORCE_MAGIC | (fi + 1ul));
                                v9x_write_hresult(force_hr_keys[fi], force_hr);
                                curve_draw_hr =
                                    d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                        curve_handle);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                    V9X_D3DTBLEND_MODULATE);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                    V9X_D3DBLEND_SRCALPHA);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                    V9X_D3DBLEND_INVSRCALPHA);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                                for (ci = 0ul; ci < 9ul; ++ci) {
                                    DWORD texel =
                                        (curve_texel_alpha[ci] << 12) |
                                        0x0000000ful;

                                    v9x_fill_surface(curve_surface,
                                                     texel | (texel << 16));
                                    v9x_fill_surface(d3d_target, curve_fill);
                                    begin_hr = d3d_device->vtbl->BeginScene(
                                        d3d_device);
                                    if (begin_hr == 0) {
                                        HRESULT step_hr =
                                            d3d_device->vtbl->DrawPrimitive(
                                                d3d_device,
                                                V9X_D3DPT_TRIANGLELIST,
                                                V9X_D3DVT_TLVERTEX, triangle,
                                                3ul, 0ul);
                                        end_hr = d3d_device->vtbl->EndScene(
                                            d3d_device);
                                        if (end_hr != 0) step_hr = end_hr;
                                        if (step_hr != 0) {
                                            curve_draw_hr = step_hr;
                                        }
                                    }
                                    curve_tex_raw[ci] = v9x_surface_pixel16(
                                        d3d_target, 16ul, 16ul);
                                    v9x_write_uint(force_keys[fi][ci],
                                                   curve_tex_raw[ci]);
                                }
                                v9x_write_uint(force_ok_keys[fi],
                                    curve_draw_hr == 0 &&
                                    target_layout.valid != 0ul &&
                                    v9x_layout_red(&target_layout,
                                        curve_tex_raw[0]) >= curve_present &&
                                    v9x_layout_blue(&target_layout,
                                        curve_tex_raw[8]) >= curve_present
                                    ? 1ul : 0ul);
                            }
                            /* Put the instrument back before anything else
                             * draws: it is per-context state and the rungs
                             * after this one expect the engine's own choice. */
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_PROBE_RS_ALPHAFORCE,
                                V9X_PROBE_ALPHAFORCE_MAGIC);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                        }
                    }

                    if (curve_texture != 0) {
                        curve_texture->vtbl->Release(curve_texture);
                    }
                    if (curve_surface != 0) {
                        curve_surface->vtbl->Release(curve_surface);
                    }

                    /*
                     * The same walk with vertex alpha and no texture. The
                     * engine's other alpha path: the untextured blend takes A
                     * from the vertex, and D3DVertexAlphaBlendOk has read 0
                     * on this card since the part was first driven.
                     */
                    v9x_probe_reset_state(d3d_device, triangle);
                    if (curve_counts_ok) {
                        (void)v9x_probe_counts(&curve_before);
                    }
                    /* Back to the first pair's operands: red under blue. */
                    curve_fill = target_layout.valid != 0ul
                        ? (DWORD)v9x_layout_pack(&target_layout, 255ul, 0ul, 0ul)
                        : 0x7c00ul;
                    curve_fill |= curve_fill << 16;
                    v9x_fill_surface(d3d_target, curve_fill);
                    curve_dst_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                    curve_draw_hr = 0;
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                    triangle[0].color = 0xff0000fful;
                    triangle[1].color = 0xff0000fful;
                    triangle[2].color = 0xff0000fful;
                    v9x_fill_surface(d3d_target, curve_fill);
                    begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                    if (begin_hr == 0) {
                        curve_draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        if (end_hr != 0) curve_draw_hr = end_hr;
                    }
                    v9x_write_uint("VtxAlphaCurveSrcRaw",
                                   v9x_surface_pixel16(d3d_target, 16ul, 16ul));
                    v9x_write_uint("VtxAlphaCurveDstRaw", curve_dst_raw);

                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_SRCBLEND, V9X_D3DBLEND_SRCALPHA);
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_DESTBLEND,
                        V9X_D3DBLEND_INVSRCALPHA);
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                    for (ci = 0ul; ci < 9ul; ++ci) {
                        DWORD vertex_colour =
                            (curve_vertex_alpha[ci] << 24) | 0x000000fful;

                        triangle[0].color = vertex_colour;
                        triangle[1].color = vertex_colour;
                        triangle[2].color = vertex_colour;
                        v9x_fill_surface(d3d_target, curve_fill);
                        begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                        if (begin_hr == 0) {
                            HRESULT step_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                            if (end_hr != 0) step_hr = end_hr;
                            if (step_hr != 0) curve_draw_hr = step_hr;
                        }
                        curve_vtx_raw[ci] =
                            v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                        v9x_write_uint(curve_vtx_keys[ci], curve_vtx_raw[ci]);
                    }
                    (void)d3d_device->vtbl->SetRenderState(d3d_device,
                        V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                    v9x_write_hresult("VtxAlphaCurveHr", curve_draw_hr);

                    curve_ok = curve_draw_hr == 0 &&
                        target_layout.valid != 0ul ? 1ul : 0ul;
                    if (curve_ok != 0ul) {
                        if (v9x_layout_red(&target_layout,
                                           curve_vtx_raw[0]) < curve_present ||
                            v9x_layout_blue(&target_layout,
                                            curve_vtx_raw[0]) > curve_absent) {
                            curve_ok = 0ul;
                        }
                        if (v9x_layout_blue(&target_layout,
                                            curve_vtx_raw[8]) < curve_present ||
                            v9x_layout_red(&target_layout,
                                           curve_vtx_raw[8]) > curve_absent) {
                            curve_ok = 0ul;
                        }
                        for (ci = 1ul; ci < 9ul; ++ci) {
                            DWORD prev = v9x_layout_blue(&target_layout,
                                                         curve_vtx_raw[ci - 1ul]);
                            DWORD here = v9x_layout_blue(&target_layout,
                                                         curve_vtx_raw[ci]);

                            if (here + curve_step_slack < prev) {
                                curve_ok = 0ul;
                            }
                        }
                    }
                    v9x_write_uint("VtxAlphaCurveOk", curve_ok);
                    if (curve_counts_ok) {
                        (void)v9x_probe_counts(&curve_after);
                        v9x_probe_write_deltas("VtxAlphaCurve", &curve_before,
                                               &curve_after);
                    }
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * A texture with no mip chain, and known memory after it.
                 *
                 * The Trio3D record of mip-level differences was taken with
                 * the texture stride wrong; this re-asks the question with an
                 * instrument. A 64-texel green texture is created, then a
                 * 32x32 blue texture straight after it - DirectDraw's linear
                 * heap will usually place it where a level 1 would sit, and
                 * MipGapDelta records the actual byte distance so the reading
                 * can be trusted only when it is 8192. The green texture is
                 * drawn with plain LINEAR filtering, and again with
                 * MIPNEAREST, at a size that would want level 1 if there were
                 * one. Green both times is the top level being read; blue is
                 * the memory after it.
                 */
                {
                    struct v9x_dds *top = 0;
                    struct v9x_dds *after = 0;
                    struct v9x_d3d_texture2 *top_tex = 0;
                    DWORD top_handle = 0ul;
                    HRESULT mhr;
                    DWORD top_addr = 0ul;
                    DWORD after_addr = 0ul;
                    WORD linear_raw = 0u;
                    WORD mipnear_raw = 0u;
                    V9X_DDSURFACEDESC adesc;

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                    desc.dwWidth = 64ul;
                    desc.dwHeight = 64ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                    desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                    desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                    desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                    desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                    mhr = ddraw->vtbl->CreateSurface(ddraw, &desc, &top, 0);
                    if (mhr == 0) {
                        desc.dwWidth = 32ul;
                        desc.dwHeight = 32ul;
                        mhr = ddraw->vtbl->CreateSurface(ddraw, &desc, &after, 0);
                    }
                    v9x_write_hresult("MipGapSurfaceHr", mhr);
                    if (mhr == 0 && top != 0 && after != 0) {
                        v9x_fill_surface(top, 0x83e083e0ul);
                        v9x_fill_surface(after, 0x801f801ful);
                        v9x_zero(&adesc, sizeof(adesc));
                        adesc.dwSize = sizeof(adesc);
                        if (top->vtbl->Lock(top, 0, &adesc, V9X_DDLOCK_WAIT, 0) == 0) {
                            top_addr = (DWORD)adesc.lpSurface;
                            top->vtbl->Unlock(top, 0);
                        }
                        v9x_zero(&adesc, sizeof(adesc));
                        adesc.dwSize = sizeof(adesc);
                        if (after->vtbl->Lock(after, 0, &adesc, V9X_DDLOCK_WAIT, 0) == 0) {
                            after_addr = (DWORD)adesc.lpSurface;
                            after->vtbl->Unlock(after, 0);
                        }
                        v9x_write_uint("MipGapDelta", after_addr - top_addr);
                        mhr = top->vtbl->QueryInterface(
                            top, &v9x_iid_d3d_texture2, (void **)&top_tex);
                    }
                    if (mhr == 0 && top_tex != 0) {
                        mhr = top_tex->vtbl->GetHandle(top_tex, d3d_device, &top_handle);
                    }
                    if (mhr == 0 && top_handle != 0ul) {
                        mhr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, top_handle);
                        if (mhr == 0) mhr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                            V9X_D3DTBLEND_COPY);
                        if (mhr == 0) mhr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN,
                            V9X_D3DFILTER_LINEAR);
                        /* Coordinates spanning the whole texture over a small
                         * triangle: what would want a lower level. */
                        triangle[0].tu = 0.0f; triangle[0].tv = 0.0f;
                        triangle[1].tu = 4.0f; triangle[1].tv = 0.0f;
                        triangle[2].tu = 0.0f; triangle[2].tv = 4.0f;
                        v9x_fill_surface(d3d_target, 0ul);
                        begin_hr = mhr == 0 ? d3d_device->vtbl->BeginScene(d3d_device) : mhr;
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        }
                        linear_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                        v9x_write_uint("MipGapLinearRaw", linear_raw);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN,
                            V9X_D3DFILTER_MIPNEAREST);
                        v9x_fill_surface(d3d_target, 0ul);
                        begin_hr = d3d_device->vtbl->BeginScene(d3d_device);
                        if (begin_hr == 0) {
                            draw_hr = d3d_device->vtbl->DrawPrimitive(
                                d3d_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                            end_hr = d3d_device->vtbl->EndScene(d3d_device);
                        }
                        mipnear_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                        v9x_write_uint("MipGapMipNearestRaw", mipnear_raw);
                        v9x_write_uint("MipGapOk",
                            target_layout.valid != 0ul &&
                            v9x_layout_green(&target_layout, linear_raw) >= 197ul &&
                            v9x_layout_green(&target_layout, mipnear_raw) >= 197ul
                            ? 1ul : 0ul);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN,
                            V9X_D3DFILTER_NEAREST);
                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                        triangle[0].tu = 0.125f; triangle[0].tv = 0.125f;
                        triangle[1].tu = 0.875f; triangle[1].tv = 0.125f;
                        triangle[2].tu = 0.125f; triangle[2].tv = 0.875f;
                    }
                    if (top_tex != 0) top_tex->vtbl->Release(top_tex);
                    if (after != 0) after->vtbl->Release(after);
                    if (top != 0) top->vtbl->Release(top);
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * THE MIP LADDER: which level did the sampler actually read.
                 *
                 * The probe's mip and trilinear rungs, and the matrix's
                 * mipnear and trilin cells, do not answer that. The matrix
                 * loosens its rule for a chained trilinear cell to "something
                 * was drawn on both halves", because a genuine trilinear
                 * result is neither level's hue - so a sampler reading a
                 * wrong but non-black level passes. The command-word census
                 * showed the cost of that: 3,775 of 3DMark 99's draws use a
                 * mip filter, they are the only mip usage in the whole run,
                 * and they are where the race scene's noise ground has to
                 * live
                 * (docs\decisions\2026-09-04-the-command-word-census.md).
                 *
                 * This rung gives every level its own colour and asks the
                 * question directly. A four-level chain, 128 down to 16, is
                 * filled red, green, blue, magenta - four hues the classifier
                 * separates, and three adjacent pairs each of which leaves one
                 * channel absent, which is what makes a blend of two levels
                 * checkable rather than merely non-black.
                 *
                 * The triangle's u axis spans 47.5 pixels, the same geometry
                 * the trilinear rung above is calibrated against, so the
                 * texel-per-pixel ratio is set by the tu span alone:
                 * ratio = tu * 128 / 47.5. The four ladder ratios are just
                 * above 1, 2, 4 and 8, which puts the level index a tenth of
                 * a level clear of each boundary in either direction - floor
                 * and nearest agree there, so the reading does not depend on
                 * which rounding rule a part uses.
                 *
                 * Keys: MipLadderAddr<n> and MipLadderDelta<n> say where the
                 * levels went - a reading is worth nothing if the chain is
                 * not the shape it was asked for - then MipLadder_<n>_Raw for
                 * the four MIPNEAREST steps and MipTri_<n>_Raw for the three
                 * LINEARMIPLINEAR steps half a level between them.
                 */
                {
                    static const WORD ladder_fill[4] = {
                        0xfc00u,    /* level 0, 128 texels: red     */
                        0x83e0u,    /* level 1,  64 texels: green   */
                        0x801fu,    /* level 2,  32 texels: blue    */
                        0xfc1fu };  /* level 3,  16 texels: magenta */
                    static const DWORD ladder_hue[4] = {
                        V9X_PROBE_HUE_OTHER, V9X_PROBE_HUE_GREEN,
                        V9X_PROBE_HUE_BLUE, V9X_PROBE_HUE_MAGENTA };
                    /* tu spans: ratio 1.1, 2.2, 4.4 and 8.8 texels a pixel. */
                    static const float ladder_span[4] = {
                        0.40820312f, 0.81640625f, 1.6328125f, 3.265625f };
                    /* And half a level between each pair: 1.56, 3.11, 6.22. */
                    static const float ladder_half[3] = {
                        0.578125f, 1.15625f, 2.3125f };
                    static const char *ladder_keys[4] = {
                        "MipLadder_0_Raw", "MipLadder_1_Raw",
                        "MipLadder_2_Raw", "MipLadder_3_Raw" };
                    static const char *ladder_addr_keys[4] = {
                        "MipLadderAddr0", "MipLadderAddr1",
                        "MipLadderAddr2", "MipLadderAddr3" };
                    static const char *ladder_delta_keys[3] = {
                        "MipLadderDelta1", "MipLadderDelta2",
                        "MipLadderDelta3" };
                    static const char *ladder_tri_keys[3] = {
                        "MipTri_0_Raw", "MipTri_1_Raw", "MipTri_2_Raw" };
                    /* The expected byte distance from each level to the next
                     * on a chain DirectDraw laid out end to end: 128, 64 and
                     * 32 texels square at two bytes a texel. */
                    static const DWORD ladder_expect_delta[3] = {
                        32768ul, 8192ul, 2048ul };
                    struct v9x_dds *ladder[4];
                    struct v9x_d3d_texture2 *ladder_tex = 0;
                    DWORD ladder_handle = 0ul;
                    DWORD ladder_addr[4];
                    WORD ladder_raw[4];
                    WORD ladder_tri_raw[3];
                    HRESULT ladder_hr;
                    HRESULT ladder_draw_hr = 0;
                    DWORD li2;
                    DWORD ladder_ok;
                    DWORD ladder_shape_ok;

                    for (li2 = 0ul; li2 < 4ul; ++li2) {
                        ladder[li2] = 0;
                        ladder_addr[li2] = 0ul;
                        ladder_raw[li2] = 0u;
                    }
                    for (li2 = 0ul; li2 < 3ul; ++li2) {
                        ladder_tri_raw[li2] = 0u;
                    }

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT |
                                   V9X_DDSD_MIPMAPCOUNT;
                    desc.dwWidth = 128ul;
                    desc.dwHeight = 128ul;
                    desc.dwMipMapCount = 4ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE |
                                          V9X_DDSCAPS_COMPLEX |
                                          V9X_DDSCAPS_MIPMAP |
                                          V9X_DDSCAPS_VIDEOMEMORY;
                    desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                    desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                    desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                    desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                    desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                    desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                    ladder_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                           &ladder[0], 0);
                    v9x_write_hresult("MipLadderSurfaceHr", ladder_hr);

                    /* Down the chain, filling and recording as we go. */
                    for (li2 = 0ul; li2 < 4ul && ladder_hr == 0; ++li2) {
                        V9X_DDSURFACEDESC ladder_desc;

                        if (ladder[li2] == 0) {
                            ladder_hr = 0x80004005ul;
                            break;
                        }
                        v9x_fill_surface_rows(ladder[li2], ladder_fill[li2]);
                        /*
                         * Lock, not GetSurfaceDesc. A video-memory surface's
                         * desc carries lpSurface = 0 until it is locked -
                         * which is what TexMipTopAddress and TexMipLevelAddress
                         * have been reading as zero all along - so the chain's
                         * shape has to be taken the way the mip-gap rung above
                         * takes it.
                         */
                        v9x_zero(&ladder_desc, sizeof(ladder_desc));
                        ladder_desc.dwSize = sizeof(ladder_desc);
                        if (ladder[li2]->vtbl->Lock(ladder[li2], 0,
                                &ladder_desc, V9X_DDLOCK_WAIT, 0) == 0) {
                            ladder_addr[li2] = (DWORD)ladder_desc.lpSurface;
                            ladder[li2]->vtbl->Unlock(ladder[li2], 0);
                        }
                        v9x_write_uint(ladder_addr_keys[li2],
                                       ladder_addr[li2]);
                        if (li2 == 3ul) {
                            break;
                        }
                        caps.dwCaps = V9X_DDSCAPS_MIPMAP;
                        ladder_hr = ladder[li2]->vtbl->GetAttachedSurface(
                            ladder[li2], &caps, &ladder[li2 + 1ul]);
                    }
                    v9x_write_hresult("MipLadderChainHr", ladder_hr);

                    ladder_shape_ok = ladder_hr == 0 ? 1ul : 0ul;
                    for (li2 = 0ul; li2 < 3ul; ++li2) {
                        DWORD delta = ladder_addr[li2 + 1ul] -
                                      ladder_addr[li2];

                        v9x_write_uint(ladder_delta_keys[li2], delta);
                        if (delta != ladder_expect_delta[li2]) {
                            ladder_shape_ok = 0ul;
                        }
                    }
                    /*
                     * A record, not a gate. The deltas are DirectDraw's heap
                     * laying the levels end to end, which is the ViRGE's layout
                     * and not Gen3's: from 2026-09-25 the Intel HAL places a
                     * chain itself, level 2 beside level 1 at a shared pitch,
                     * and a correct chain there reads ShapeOk 0. Which level
                     * the sampler read is what the colours below answer, and a
                     * chain in the wrong place fails them by reading the wrong
                     * colour, so they no longer require this.
                     */
                    v9x_write_uint("MipLadderShapeOk", ladder_shape_ok);

                    if (ladder_hr == 0 && ladder[0] != 0) {
                        ladder_hr = ladder[0]->vtbl->QueryInterface(
                            ladder[0], &v9x_iid_d3d_texture2,
                            (void **)&ladder_tex);
                    }
                    if (ladder_hr == 0 && ladder_tex != 0) {
                        ladder_hr = ladder_tex->vtbl->GetHandle(
                            ladder_tex, d3d_device, &ladder_handle);
                    }
                    if (ladder_hr == 0 && ladder_handle != 0ul) {
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE, ladder_handle);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                            V9X_D3DTBLEND_COPY);
                        for (li2 = 0ul; li2 < 7ul; ++li2) {
                            int trilinear = li2 >= 4ul;
                            float span = trilinear
                                ? ladder_half[li2 - 4ul]
                                : ladder_span[li2];

                            (void)d3d_device->vtbl->SetRenderState(d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREMIN,
                                trilinear ? V9X_D3DFILTER_LINEARMIPLINEAR
                                          : V9X_D3DFILTER_MIPNEAREST);
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.0f; triangle[0].tv = 0.0f;
                            triangle[1].tu = span; triangle[1].tv = 0.0f;
                            triangle[2].tu = 0.0f; triangle[2].tv = span;
                            begin_hr =
                                d3d_device->vtbl->BeginScene(d3d_device);
                            if (begin_hr == 0) {
                                HRESULT step_hr =
                                    d3d_device->vtbl->DrawPrimitive(
                                        d3d_device, V9X_D3DPT_TRIANGLELIST,
                                        V9X_D3DVT_TLVERTEX, triangle, 3ul,
                                        0ul);
                                end_hr =
                                    d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) step_hr = end_hr;
                                if (step_hr != 0) ladder_draw_hr = step_hr;
                            }
                            if (trilinear) {
                                ladder_tri_raw[li2 - 4ul] =
                                    v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                                v9x_write_uint(ladder_tri_keys[li2 - 4ul],
                                               ladder_tri_raw[li2 - 4ul]);
                            } else {
                                ladder_raw[li2] =
                                    v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                                v9x_write_uint(ladder_keys[li2],
                                               ladder_raw[li2]);
                            }
                        }
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_TEXTUREMIN,
                            V9X_D3DFILTER_NEAREST);
                        (void)d3d_device->vtbl->SetRenderState(d3d_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                    }
                    v9x_write_hresult("MipLadderHr", ladder_draw_hr);

                    /*
                     * Level 0 is red and the hue classifier has no name for
                     * red, so it is checked by channel; the other three are
                     * hues. Each step must be exactly its own level - this is
                     * the rule the matrix's loosened one replaced.
                     */
                    ladder_ok = ladder_draw_hr == 0 && ladder_handle != 0ul &&
                                target_layout.valid != 0ul ? 1ul : 0ul;
                    if (ladder_ok != 0ul) {
                        if (v9x_layout_red(&target_layout,
                                           ladder_raw[0]) < 197ul ||
                            v9x_layout_green(&target_layout,
                                             ladder_raw[0]) > 33ul ||
                            v9x_layout_blue(&target_layout,
                                            ladder_raw[0]) > 33ul) {
                            ladder_ok = 0ul;
                        }
                        for (li2 = 1ul; li2 < 4ul; ++li2) {
                            if (v9x_probe_hue(&target_layout,
                                              ladder_raw[li2]) !=
                                ladder_hue[li2]) {
                                ladder_ok = 0ul;
                            }
                        }
                    }
                    v9x_write_uint("MipLadderOk", ladder_ok);

                    /*
                     * A trilinear step between levels k and k+1 may be any
                     * mix of their two colours, so what it may not have is
                     * the channel neither of them has: blue between red and
                     * green, red between green and blue, green between blue
                     * and magenta. And it must have both of the channels they
                     * do share the ends of, or nothing was blended at all.
                     */
                    ladder_ok = ladder_draw_hr == 0 && ladder_handle != 0ul &&
                                target_layout.valid != 0ul ? 1ul : 0ul;
                    if (ladder_ok != 0ul) {
                        if (v9x_layout_blue(&target_layout,
                                            ladder_tri_raw[0]) > 33ul ||
                            v9x_layout_red(&target_layout,
                                           ladder_tri_raw[0]) < 33ul ||
                            v9x_layout_green(&target_layout,
                                             ladder_tri_raw[0]) < 33ul) {
                            ladder_ok = 0ul;
                        }
                        if (v9x_layout_red(&target_layout,
                                           ladder_tri_raw[1]) > 33ul ||
                            v9x_layout_green(&target_layout,
                                             ladder_tri_raw[1]) < 33ul ||
                            v9x_layout_blue(&target_layout,
                                            ladder_tri_raw[1]) < 33ul) {
                            ladder_ok = 0ul;
                        }
                        if (v9x_layout_green(&target_layout,
                                             ladder_tri_raw[2]) > 33ul ||
                            v9x_layout_blue(&target_layout,
                                            ladder_tri_raw[2]) < 197ul ||
                            v9x_layout_red(&target_layout,
                                           ladder_tri_raw[2]) < 33ul) {
                            ladder_ok = 0ul;
                        }
                    }
                    v9x_write_uint("MipTriOk", ladder_ok);

                    /*
                     * And the other acceptable answer: no blend at all.
                     *
                     * A part whose engine cannot blend degrades trilinear to
                     * bilinear on the level it selected, which is the honest
                     * half of trilinear rather than a wrong whole. That reads
                     * as one of the two levels' own colours, exactly - not as
                     * a mix, and not as the rotation a broken blend produces.
                     * A run where both MipTriOk and MipTriDegradedOk are zero
                     * is the defect; either one alone is a driver doing what
                     * its chip allows.
                     */
                    ladder_ok = ladder_draw_hr == 0 && ladder_handle != 0ul &&
                                target_layout.valid != 0ul ? 1ul : 0ul;
                    if (ladder_ok != 0ul) {
                        for (li2 = 0ul; li2 < 3ul; ++li2) {
                            if (!v9x_probe_is_level(&target_layout,
                                                    ladder_tri_raw[li2],
                                                    li2) &&
                                !v9x_probe_is_level(&target_layout,
                                                    ladder_tri_raw[li2],
                                                    li2 + 1ul)) {
                                ladder_ok = 0ul;
                            }
                        }
                    }
                    v9x_write_uint("MipTriDegradedOk", ladder_ok);

                    if (ladder_tex != 0) ladder_tex->vtbl->Release(ladder_tex);
                    for (li2 = 4ul; li2 > 0ul; --li2) {
                        if (ladder[li2 - 1ul] != 0) {
                            ladder[li2 - 1ul]->vtbl->Release(
                                ladder[li2 - 1ul]);
                        }
                    }
                    triangle[0].tu = 0.125f; triangle[0].tv = 0.125f;
                    triangle[1].tu = 0.875f; triangle[1].tv = 0.125f;
                    triangle[2].tu = 0.125f; triangle[2].tv = 0.875f;
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * THE TEXTURE MATRIX.
                 *
                 * Every texture rung above tests one point; the faults found
                 * on the Trio3D/2X on 2026-09-03 lived between the points -
                 * a stride that only mattered above 64 texels, alpha that
                 * only mattered in one format. This walks the space:
                 *
                 *   size    64, 128, 256
                 *   format  ARGB1555, ARGB4444
                 *   layout  plain; a two-level chain DirectDraw built
                 *           (contiguous); a two-level chain built by hand
                 *           with a filler surface between the levels (gapped)
                 *   filter  NEAREST, LINEAR, MIPNEAREST, LINEARMIPLINEAR;
                 *           and NEAREST once more with texel alpha blended
                 *
                 * Level 0 is green on the left and blue on the right; level 1
                 * is magenta and cyan. Each cell draws the left half and the
                 * right half over black and classifies both pixels by hue. A
                 * cell passes when the left is green or magenta and the right
                 * is blue or cyan - either level, correctly addressed - or,
                 * for the alpha cell, when the right is black (its texels
                 * have alpha 0). Anything else is a wrong address, a wrong
                 * format, a level that was never allocated, or alpha ignored,
                 * and the raw values say which.
                 *
                 * Keys: TexM_<size>_<fmt>_<layout>_<filter>_L, _R, _Ok, and
                 * TexMatrixOk / TexMatrixCount as the summary. Gapped chains
                 * also record TexM_..._Delta, the byte distance from level 0
                 * to level 1, so a reading is trusted only when the gap is
                 * real; a contiguous chain's delta is the level-0 size.
                 */
                {
                    static const DWORD m_sizes[3] = { 64ul, 128ul, 256ul };
                    static const char *m_size_names[3] = { "64", "128", "256" };
                    static const char *m_fmt_names[2] = { "1555", "4444" };
                    static const char *m_layout_names[3] = { "plain", "chain", "gapped" };
                    static const DWORD m_filters[7] = {
                        V9X_D3DFILTER_NEAREST, V9X_D3DFILTER_LINEAR,
                        V9X_D3DFILTER_MIPNEAREST, V9X_D3DFILTER_LINEARMIPLINEAR,
                        V9X_D3DFILTER_NEAREST, V9X_D3DFILTER_NEAREST,
                        V9X_D3DFILTER_NEAREST };
                    /*
                     * Two cells added 2026-09-03 after the first matrix run:
                     * "wrap" draws with coordinates outside the first repeat
                     * (the wrap-bit rung existed once, at 64 texels, and the
                     * Trio3D taught that once is not a measurement), and
                     * "halfa" blends an ARGB4444 texel of alpha 8/15 so a
                     * chip that thresholds alpha rather than blending it is
                     * told apart from one that blends - ARGB1555 has one
                     * alpha bit and skips the cell.
                     */
                    static const char *m_filter_names[7] = {
                        "near", "lin", "mipnear", "trilin", "alpha", "wrap", "halfa" };
                    DWORD m_ok = 0ul;
                    DWORD m_count = 0ul;
                    DWORD m_started = GetTickCount();
                    V9X_PROBE_COUNTS m_before;
                    V9X_PROBE_COUNTS m_after;
                    int m_counts_ok = v9x_probe_counts(&m_before);
                    DWORD si, fi, li, ti;

                    v9x_write_uint("TexMatrixCountsOk", m_counts_ok ? 1ul : 0ul);

                    for (si = 0ul; si < 3ul; ++si)
                    for (fi = 0ul; fi < 2ul; ++fi)
                    for (li = 0ul; li < 3ul; ++li) {
                        struct v9x_dds *m_top = 0;
                        struct v9x_dds *m_level = 0;
                        struct v9x_dds *m_filler = 0;
                        struct v9x_d3d_texture2 *m_tex = 0;
                        DWORD m_handle = 0ul;
                        HRESULT m_hr;
                        DWORD top_addr = 0ul;
                        DWORD level_addr = 0ul;
                        WORD left0, right0, left1, right1, right0_alpha;
                        char m_prefix[48];
                        char m_key[64];
                        V9X_DDSURFACEDESC m_desc;

                        m_prefix[0] = 0;
                        v9x_probe_cat(m_prefix, "TexM_");
                        v9x_probe_cat(m_prefix, m_size_names[si]);
                        v9x_probe_cat(m_prefix, "_");
                        v9x_probe_cat(m_prefix, m_fmt_names[fi]);
                        v9x_probe_cat(m_prefix, "_");
                        v9x_probe_cat(m_prefix, m_layout_names[li]);

                        if (fi == 0ul) {
                            left0 = 0x83e0u; right0 = 0x801fu; right0_alpha = 0x001fu;
                            left1 = 0xfc1fu; right1 = 0x83ffu;
                        } else {
                            left0 = 0xf0f0u; right0 = 0xf00fu; right0_alpha = 0x000fu;
                            left1 = 0xff0fu; right1 = 0xf0ffu;
                        }

                        /* Level 0. */
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                       V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                        desc.dwWidth = m_sizes[si];
                        desc.dwHeight = m_sizes[si];
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE |
                                              V9X_DDSCAPS_VIDEOMEMORY;
                        if (li == 1ul) {
                            desc.dwFlags |= V9X_DDSD_MIPMAPCOUNT;
                            desc.dwMipMapCount = 2ul;
                            desc.ddsCaps.dwCaps |= V9X_DDSCAPS_COMPLEX |
                                                   V9X_DDSCAPS_MIPMAP;
                        } else if (li == 2ul) {
                            desc.ddsCaps.dwCaps |= V9X_DDSCAPS_MIPMAP;
                        }
                        desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                        desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                        desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                        if (fi == 0ul) {
                            desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                        } else {
                            desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x0000f000ul;
                        }
                        v9x_step(m_prefix, "create-top", m_sizes[si]);
                        m_hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &m_top, 0);
                        v9x_step(m_prefix, "create-top-hr", (DWORD)m_hr);

                        /* Level 1: from the chain, or built by hand across a
                         * filler so it cannot be where the engine expects. */
                        if (m_hr == 0 && li == 1ul) {
                            caps.dwCaps = V9X_DDSCAPS_MIPMAP;
                            m_hr = m_top->vtbl->GetAttachedSurface(m_top, &caps, &m_level);
                        } else if (m_hr == 0 && li == 2ul) {
                            V9X_DDSURFACEDESC l_desc = desc;

                            l_desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                             V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                            l_desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE |
                                                    V9X_DDSCAPS_VIDEOMEMORY;
                            l_desc.dwWidth = 64ul;
                            l_desc.dwHeight = 64ul;
                            m_hr = ddraw->vtbl->CreateSurface(ddraw, &l_desc, &m_filler, 0);
                            if (m_hr == 0) {
                                l_desc.dwWidth = m_sizes[si] / 2ul;
                                l_desc.dwHeight = m_sizes[si] / 2ul;
                                l_desc.ddsCaps.dwCaps |= V9X_DDSCAPS_MIPMAP;
                                m_hr = ddraw->vtbl->CreateSurface(ddraw, &l_desc, &m_level, 0);
                            }
                            if (m_hr == 0) {
                                m_hr = m_top->vtbl->AddAttachedSurface(m_top, m_level);
                                m_key[0] = 0;
                                v9x_probe_cat(m_key, m_prefix);
                                v9x_probe_cat(m_key, "_AttachHr");
                                v9x_write_hresult(m_key, m_hr);
                            }
                        }
                        if (m_hr == 0 && m_top != 0) {
                            v9x_step(m_prefix, "fill-top", 0ul);
                            v9x_fill_surface_halves(m_top, left0, right0);
                            v9x_zero(&m_desc, sizeof(m_desc));
                            m_desc.dwSize = sizeof(m_desc);
                            if (m_top->vtbl->Lock(m_top, 0, &m_desc, V9X_DDLOCK_WAIT, 0) == 0) {
                                top_addr = (DWORD)m_desc.lpSurface;
                                m_top->vtbl->Unlock(m_top, 0);
                            }
                        }
                        if (m_hr == 0 && m_level != 0) {
                            v9x_step(m_prefix, "fill-level", 0ul);
                            v9x_fill_surface_halves(m_level, left1, right1);
                            v9x_zero(&m_desc, sizeof(m_desc));
                            m_desc.dwSize = sizeof(m_desc);
                            if (m_level->vtbl->Lock(m_level, 0, &m_desc, V9X_DDLOCK_WAIT, 0) == 0) {
                                level_addr = (DWORD)m_desc.lpSurface;
                                m_level->vtbl->Unlock(m_level, 0);
                            }
                            m_key[0] = 0;
                            v9x_probe_cat(m_key, m_prefix);
                            v9x_probe_cat(m_key, "_Delta");
                            v9x_write_uint(m_key, level_addr - top_addr);
                        }
                        if (m_hr == 0 && m_top != 0) {
                            m_hr = m_top->vtbl->QueryInterface(
                                m_top, &v9x_iid_d3d_texture2, (void **)&m_tex);
                        }
                        if (m_hr == 0 && m_tex != 0) {
                            v9x_step(m_prefix, "gethandle", 0ul);
                            m_hr = m_tex->vtbl->GetHandle(m_tex, d3d_device, &m_handle);
                            v9x_step(m_prefix, "gethandle-hr", (DWORD)m_hr);
                        }
                        m_key[0] = 0;
                        v9x_probe_cat(m_key, m_prefix);
                        v9x_probe_cat(m_key, "_Hr");
                        v9x_write_hresult(m_key, m_hr);

                        for (ti = 0ul; ti < 7ul && m_hr == 0 && m_handle != 0ul; ++ti) {
                            WORD l_raw = 0u;
                            WORD r_raw = 0u;
                            HRESULT l_hr = 0x80004005ul;
                            HRESULT r_hr = 0x80004005ul;
                            DWORD l_hue, r_hue;
                            DWORD cell_ok;
                            HRESULT c_hr;
                            int blended = ti == 4ul || ti == 6ul;

                            if (ti == 6ul && fi == 0ul) {
                                continue;   /* one alpha bit: no half */
                            }
                            v9x_step(m_prefix, "cell-reset-state", ti);
                            v9x_probe_reset_state(d3d_device, triangle);
                            if (m_counts_ok) {
                                v9x_step(m_prefix, "cell-counts", ti);
                                v9x_probe_counts(&m_before);
                            }
                            v9x_step(m_prefix, "cell-refill", ti);
                            if (ti == 4ul) {
                                /* Right half alpha 0, then blended. */
                                v9x_fill_surface_halves(m_top, left0, right0_alpha);
                            } else if (ti == 6ul) {
                                /* Right half alpha 8 of 15, then blended. */
                                v9x_fill_surface_halves(m_top, left0, 0x800fu);
                            } else if (ti == 0ul || ti == 5ul) {
                                v9x_fill_surface_halves(m_top, left0, right0);
                            }
                            v9x_step(m_prefix, "cell-states", ti);
                            c_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREHANDLE, m_handle);
                            if (c_hr == 0) c_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                blended ? V9X_D3DTBLEND_MODULATE : V9X_D3DTBLEND_COPY);
                            if (c_hr == 0) c_hr = d3d_device->vtbl->SetRenderState(
                                d3d_device, V9X_D3DRENDERSTATE_TEXTUREMIN, m_filters[ti]);
                            if (c_hr == 0 && blended) {
                                c_hr = d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                    V9X_D3DBLEND_SRCALPHA);
                                if (c_hr == 0) c_hr = d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                    V9X_D3DBLEND_INVSRCALPHA);
                                if (c_hr == 0) c_hr = d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                            }
                            v9x_step(m_prefix, "cell-clear-left", ti);
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.10f; triangle[0].tv = 0.10f;
                            triangle[1].tu = 0.40f; triangle[1].tv = 0.10f;
                            triangle[2].tu = 0.10f; triangle[2].tv = 0.40f;
                            if (ti == 5ul) {
                                triangle[0].tu = -0.40f; triangle[1].tu = -0.10f;
                                triangle[2].tu = -0.40f;
                            }
                            begin_hr = c_hr == 0 ? d3d_device->vtbl->BeginScene(d3d_device) : c_hr;
                            if (begin_hr == 0) {
                                v9x_step(m_prefix, "cell-draw-left", ti);
                                l_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                v9x_step(m_prefix, "cell-endscene-left", (DWORD)l_hr);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) l_hr = end_hr;
                            }
                            v9x_step(m_prefix, "cell-read-left", ti);
                            l_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                            v9x_step(m_prefix, "cell-clear-right", l_raw);
                            v9x_fill_surface(d3d_target, 0ul);
                            triangle[0].tu = 0.60f; triangle[0].tv = 0.10f;
                            triangle[1].tu = 0.90f; triangle[1].tv = 0.10f;
                            triangle[2].tu = 0.60f; triangle[2].tv = 0.40f;
                            if (ti == 5ul) {
                                triangle[0].tu = 1.10f; triangle[1].tu = 1.40f;
                                triangle[2].tu = 1.10f;
                            }
                            begin_hr = c_hr == 0 ? d3d_device->vtbl->BeginScene(d3d_device) : c_hr;
                            if (begin_hr == 0) {
                                v9x_step(m_prefix, "cell-draw-right", ti);
                                r_hr = d3d_device->vtbl->DrawPrimitive(
                                    d3d_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                                end_hr = d3d_device->vtbl->EndScene(d3d_device);
                                if (end_hr != 0) r_hr = end_hr;
                            }
                            v9x_step(m_prefix, "cell-read-right", ti);
                            r_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                            v9x_step(m_prefix, "cell-done", r_raw);
                            l_hue = v9x_probe_hue(&target_layout, l_raw);
                            r_hue = v9x_probe_hue(&target_layout, r_raw);
                            /* LINEARMIPLINEAR may blend the two levels'
                             * colours, which is neither hue; a chain cell
                             * under it passes on "something was drawn on
                             * both halves" and the raw values carry the
                             * rest. Every other cell must be one of the
                             * exact hues. */
                            if (ti == 3ul && li != 0ul) {
                                cell_ok = l_hr == 0 && r_hr == 0 &&
                                    l_hue != V9X_PROBE_HUE_BLACK &&
                                    r_hue != V9X_PROBE_HUE_BLACK ? 1ul : 0ul;
                            } else if (ti == 5ul) {
                                /* Wrapped: the halves swap. */
                                cell_ok = l_hr == 0 && r_hr == 0 &&
                                    (l_hue == V9X_PROBE_HUE_BLUE ||
                                     l_hue == V9X_PROBE_HUE_CYAN) &&
                                    (r_hue == V9X_PROBE_HUE_GREEN ||
                                     r_hue == V9X_PROBE_HUE_MAGENTA) ? 1ul : 0ul;
                            } else if (ti == 6ul) {
                                /* Half alpha: blue at roughly half over
                                 * black, and nothing in the other channels.
                                 * 70..190 of 255 admits the chip's rounding
                                 * and excludes both "opaque" and "gone". */
                                DWORD hb = v9x_layout_blue(&target_layout, r_raw);
                                DWORD hr_ = v9x_layout_red(&target_layout, r_raw);
                                DWORD hg = v9x_layout_green(&target_layout, r_raw);

                                cell_ok = l_hr == 0 && r_hr == 0 &&
                                    (l_hue == V9X_PROBE_HUE_GREEN ||
                                     l_hue == V9X_PROBE_HUE_MAGENTA) &&
                                    target_layout.valid != 0ul &&
                                    hb >= 70ul && hb <= 190ul &&
                                    hr_ <= 33ul && hg <= 33ul ? 1ul : 0ul;
                            } else {
                                cell_ok = l_hr == 0 && r_hr == 0 &&
                                    (l_hue == V9X_PROBE_HUE_GREEN ||
                                     l_hue == V9X_PROBE_HUE_MAGENTA) &&
                                    (ti == 4ul ? r_hue == V9X_PROBE_HUE_BLACK
                                               : (r_hue == V9X_PROBE_HUE_BLUE ||
                                                  r_hue == V9X_PROBE_HUE_CYAN))
                                    ? 1ul : 0ul;
                            }
                            m_key[0] = 0;
                            v9x_probe_cat(m_key, m_prefix);
                            v9x_probe_cat(m_key, "_");
                            v9x_probe_cat(m_key, m_filter_names[ti]);
                            v9x_probe_cat(m_key, "_L");
                            v9x_write_uint(m_key, l_raw);
                            m_key[0] = 0;
                            v9x_probe_cat(m_key, m_prefix);
                            v9x_probe_cat(m_key, "_");
                            v9x_probe_cat(m_key, m_filter_names[ti]);
                            v9x_probe_cat(m_key, "_R");
                            v9x_write_uint(m_key, r_raw);
                            m_key[0] = 0;
                            v9x_probe_cat(m_key, m_prefix);
                            v9x_probe_cat(m_key, "_");
                            v9x_probe_cat(m_key, m_filter_names[ti]);
                            v9x_probe_cat(m_key, "_Ok");
                            v9x_write_uint(m_key, cell_ok);
                            if (l_hr != 0 || r_hr != 0) {
                                m_key[0] = 0;
                                v9x_probe_cat(m_key, m_prefix);
                                v9x_probe_cat(m_key, "_");
                                v9x_probe_cat(m_key, m_filter_names[ti]);
                                v9x_probe_cat(m_key, "_Hr");
                                v9x_write_hresult(m_key, l_hr != 0 ? l_hr : r_hr);
                            }
                            if (m_counts_ok) {
                                v9x_probe_counts(&m_after);
                                m_key[0] = 0;
                                v9x_probe_cat(m_key, m_prefix);
                                v9x_probe_cat(m_key, "_");
                                v9x_probe_cat(m_key, m_filter_names[ti]);
                                v9x_probe_write_deltas(m_key, &m_before, &m_after);
                            }
                            ++m_count;
                            m_ok += cell_ok;
                        }
                        v9x_probe_reset_state(d3d_device, triangle);
                        if (m_tex != 0) m_tex->vtbl->Release(m_tex);
                        if (li == 2ul && m_level != 0) m_level->vtbl->Release(m_level);
                        if (m_filler != 0) m_filler->vtbl->Release(m_filler);
                        if (m_top != 0) m_top->vtbl->Release(m_top);
                    }
                    v9x_write_uint("TexMatrixOk", m_ok);
                    v9x_write_uint("TexMatrixCount", m_count);
                    v9x_write_uint("TexMatrixMs", GetTickCount() - m_started);
                }

                /*
                 * RENDER TARGETS OF REAL SIZES, WITH DEPTH AND A TEXTURE.
                 *
                 * Every target above is one 64x64 offscreen surface. Games
                 * render to 640x480 and up, and a pitch fault would hide at 64
 * exactly as the texture stride fault hid at 64 texels. Each size
                 * here gets its own target, its own 16-bit depth surface, its
                 * own device and viewport, and a 64-texel texture; then three
                 * draws that between them exercise what no rung above does at
                 * once - a texture with depth on:
                 *
                 *   1. ZFUNC ALWAYS, left half of the texture, z 0.5  -> green
                 *   2. ZFUNC LESS,   right half,               z 0.75 -> still green
                 *   3. ZFUNC LESS,   right half,               z 0.25 -> blue
                 *
                 * Keys: Tgt_<w>_Hr, _Pitch, _TexRaw/_TexOk, _ZRejectRaw/Ok,
                 * _ZAcceptRaw/Ok, and TargetsOk / TargetsCount / TargetsMs.
                 * The largest size may not fit beside everything else the
                 * probe has allocated; its _Hr says so and it is not counted.
                 */
                {
                    static const DWORD t_w[4] = { 320ul, 640ul, 800ul, 1024ul };
                    static const DWORD t_h[4] = { 240ul, 480ul, 600ul, 768ul };
                    static const char *t_names[4] = { "320", "640", "800", "1024" };
                    DWORD t_ok = 0ul;
                    DWORD t_count = 0ul;
                    DWORD t_started = GetTickCount();
                    DWORD ti2;

                    for (ti2 = 0ul; ti2 < 4ul; ++ti2) {
                        struct v9x_dds *t_target = 0;
                        struct v9x_dds *t_z = 0;
                        struct v9x_dds *t_texs = 0;
                        struct v9x_d3d_texture2 *t_tex = 0;
                        struct v9x_d3d_device2 *t_device = 0;
                        struct v9x_d3d_viewport2 *t_viewport = 0;
                        V9X_D3D_VIEWPORT_DESC2 t_view;
                        V9X_D3DTLVERTEX t_tri[3];
                        DWORD t_handle = 0ul;
                        HRESULT t_hr;
                        char t_prefix[24];
                        char t_key[48];
                        WORD raw_tex = 0u, raw_rej = 0u, raw_acc = 0u;
                        DWORD ok_tex = 0ul, ok_rej = 0ul, ok_acc = 0ul;
                        V9X_PROBE_COUNTS t_before, t_after;
                        int t_counts_ok;

                        t_prefix[0] = 0;
                        v9x_probe_cat(t_prefix, "Tgt_");
                        v9x_probe_cat(t_prefix, t_names[ti2]);

                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
                        desc.dwWidth = t_w[ti2];
                        desc.dwHeight = t_h[ti2];
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_3DDEVICE |
                                              V9X_DDSCAPS_OFFSCREENPLAIN |
                                              V9X_DDSCAPS_VIDEOMEMORY;
                        t_hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &t_target, 0);
                        t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_TargetHr");
                        v9x_write_hresult(t_key, t_hr);
                        if (t_hr == 0) {
                            v9x_zero(&desc, sizeof(desc));
                            desc.dwSize = sizeof(desc);
                            if (t_target->vtbl->GetSurfaceDesc(t_target, &desc) == 0) {
                                t_key[0] = 0; v9x_probe_cat(t_key, t_prefix);
                                v9x_probe_cat(t_key, "_Pitch");
                                v9x_write_uint(t_key, (DWORD)desc.lPitch);
                            }
                            v9x_zero(&desc, sizeof(desc));
                            desc.dwSize = sizeof(desc);
                            desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                           V9X_DDSD_HEIGHT | V9X_DDSD_ZBUFFERBITDEPTH;
                            desc.dwWidth = t_w[ti2];
                            desc.dwHeight = t_h[ti2];
                            desc.dwMipMapCount = 16ul;   /* dwZBufferBitDepth */
                            desc.ddsCaps.dwCaps = V9X_DDSCAPS_ZBUFFER |
                                                  V9X_DDSCAPS_VIDEOMEMORY;
                            t_hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &t_z, 0);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_ZHr");
                            v9x_write_hresult(t_key, t_hr);
                        }
                        if (t_hr == 0) {
                            t_hr = t_target->vtbl->AddAttachedSurface(t_target, t_z);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_AttachHr");
                            v9x_write_hresult(t_key, t_hr);
                        }
                        if (t_hr == 0) {
                            t_hr = d3d->vtbl->CreateDevice(d3d, &v9x_iid_d3d_hal,
                                                           t_target, &t_device);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_DeviceHr");
                            v9x_write_hresult(t_key, t_hr);
                        }
                        if (t_hr == 0) {
                            t_hr = d3d->vtbl->CreateViewport(d3d, (void **)&t_viewport, 0);
                        }
                        if (t_hr == 0) {
                            t_hr = t_device->vtbl->AddViewport(t_device, t_viewport);
                        }
                        if (t_hr == 0) {
                            v9x_zero(&t_view, sizeof(t_view));
                            t_view.dwSize = sizeof(t_view);
                            t_view.dwWidth = t_w[ti2];
                            t_view.dwHeight = t_h[ti2];
                            t_view.dvClipX = -1.0f;
                            t_view.dvClipY = 1.0f;
                            t_view.dvClipWidth = 2.0f;
                            t_view.dvClipHeight = 2.0f;
                            t_view.dvMinZ = 0.0f;
                            t_view.dvMaxZ = 1.0f;
                            t_hr = t_viewport->vtbl->SetViewport2(t_viewport, &t_view);
                        }
                        if (t_hr == 0) {
                            t_hr = t_device->vtbl->SetCurrentViewport(t_device, t_viewport);
                        }
                        if (t_hr == 0) {
                            v9x_zero(&desc, sizeof(desc));
                            desc.dwSize = sizeof(desc);
                            desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                           V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                            desc.dwWidth = 64ul;
                            desc.dwHeight = 64ul;
                            desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_VIDEOMEMORY;
                            desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                            desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                            desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                            desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                            t_hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &t_texs, 0);
                        }
                        if (t_hr == 0) {
                            v9x_fill_surface_halves(t_texs, 0x83e0u, 0x801fu);
                            t_hr = t_texs->vtbl->QueryInterface(
                                t_texs, &v9x_iid_d3d_texture2, (void **)&t_tex);
                        }
                        if (t_hr == 0) {
                            t_hr = t_tex->vtbl->GetHandle(t_tex, t_device, &t_handle);
                        }
                        t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_Hr");
                        v9x_write_hresult(t_key, t_hr);

                        if (t_hr == 0 && t_handle != 0ul) {
                            DWORD step;
                            static const float step_z[3] = { 0.5f, 0.75f, 0.25f };
                            static const DWORD step_func[3] = {
                                V9X_D3DCMP_ALWAYS, V9X_D3DCMP_LESS, V9X_D3DCMP_LESS };
                            static const float step_u0[3] = { 0.10f, 0.60f, 0.60f };

                            t_counts_ok = v9x_probe_counts(&t_before);
                            v9x_fill_surface(t_target, 0ul);
                            v9x_probe_reset_state(t_device, t_tri);
                            (void)t_device->vtbl->SetRenderState(t_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE, t_handle);
                            (void)t_device->vtbl->SetRenderState(t_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND, V9X_D3DTBLEND_COPY);
                            (void)t_device->vtbl->SetRenderState(t_device,
                                V9X_D3DRENDERSTATE_ZENABLE, 1ul);
                            (void)t_device->vtbl->SetRenderState(t_device,
                                V9X_D3DRENDERSTATE_ZWRITEENABLE, 1ul);
                            for (step = 0ul; step < 3ul; ++step) {
                                WORD raw;
                                HRESULT s_hr;

                                (void)t_device->vtbl->SetRenderState(t_device,
                                    V9X_D3DRENDERSTATE_ZFUNC, step_func[step]);
                                t_tri[0].sx = 8.25f;  t_tri[0].sy = 8.25f;
                                t_tri[1].sx = 55.75f; t_tri[1].sy = 8.25f;
                                t_tri[2].sx = 8.25f;  t_tri[2].sy = 55.75f;
                                t_tri[0].sz = t_tri[1].sz = t_tri[2].sz = step_z[step];
                                t_tri[0].rhw = t_tri[1].rhw = t_tri[2].rhw = 1.0f;
                                t_tri[0].color = t_tri[1].color = t_tri[2].color = 0xffffffff;
                                t_tri[0].specular = t_tri[1].specular = t_tri[2].specular = 0ul;
                                t_tri[0].tu = step_u0[step];         t_tri[0].tv = 0.10f;
                                t_tri[1].tu = step_u0[step] + 0.30f; t_tri[1].tv = 0.10f;
                                t_tri[2].tu = step_u0[step];         t_tri[2].tv = 0.40f;
                                s_hr = t_device->vtbl->BeginScene(t_device);
                                if (s_hr == 0) {
                                    s_hr = t_device->vtbl->DrawPrimitive(
                                        t_device, V9X_D3DPT_TRIANGLELIST,
                                        V9X_D3DVT_TLVERTEX, t_tri, 3ul, 0ul);
                                    end_hr = t_device->vtbl->EndScene(t_device);
                                    if (end_hr != 0) s_hr = end_hr;
                                }
                                raw = v9x_surface_pixel16(t_target, 16ul, 16ul);
                                if (step == 0ul) {
                                    raw_tex = raw;
                                    ok_tex = s_hr == 0 &&
                                        v9x_probe_hue(&target_layout, raw) == V9X_PROBE_HUE_GREEN;
                                } else if (step == 1ul) {
                                    raw_rej = raw;
                                    ok_rej = s_hr == 0 &&
                                        v9x_probe_hue(&target_layout, raw) == V9X_PROBE_HUE_GREEN;
                                } else {
                                    raw_acc = raw;
                                    ok_acc = s_hr == 0 &&
                                        v9x_probe_hue(&target_layout, raw) == V9X_PROBE_HUE_BLUE;
                                }
                                if (s_hr != 0) {
                                    t_key[0] = 0; v9x_probe_cat(t_key, t_prefix);
                                    v9x_probe_cat(t_key, step == 0ul ? "_TexHr" :
                                                         step == 1ul ? "_ZRejectHr" : "_ZAcceptHr");
                                    v9x_write_hresult(t_key, s_hr);
                                }
                            }
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_TexRaw");
                            v9x_write_uint(t_key, raw_tex);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_TexOk");
                            v9x_write_uint(t_key, ok_tex);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_ZRejectRaw");
                            v9x_write_uint(t_key, raw_rej);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_ZRejectOk");
                            v9x_write_uint(t_key, ok_rej);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_ZAcceptRaw");
                            v9x_write_uint(t_key, raw_acc);
                            t_key[0] = 0; v9x_probe_cat(t_key, t_prefix); v9x_probe_cat(t_key, "_ZAcceptOk");
                            v9x_write_uint(t_key, ok_acc);
                            if (t_counts_ok) {
                                v9x_probe_counts(&t_after);
                                v9x_probe_write_deltas(t_prefix, &t_before, &t_after);
                            }
                            t_count += 3ul;
                            t_ok += ok_tex + ok_rej + ok_acc;

                            /*
                             * 3DMark 99's filtering tunnel, one wall
                             * triangle as the Mach64 HAL received it
                             * (M64TRI.TXT line 4, 2026-09-29), at 640x480
                             * with the 64-texel halves: green for
                             * frac(u) < 0.5, blue above. Z off. A 5x12 grid
                             * is read back for comparison with the exact
                             * perspective colour, computed on the host.
                             */
                            if (ti2 == 1ul) {
                                static const float tun[3][5] = {
                                    { 73.98f, 0.00f, 0.25971f, 0.980f, 0.020f },
                                    { 314.69f, 244.23f, 0.00500f, 0.000f, 1.000f },
                                    { 75.28f, 479.50f, 0.25395f, 0.980f, 1.000f } };
                                static const DWORD tun_y[5] = {
                                    50ul, 150ul, 240ul, 330ul, 430ul };
                                char g_key[40];
                                DWORD gy;
                                DWORD gx;
                                DWORD gc;

                                (void)t_device->vtbl->SetRenderState(t_device,
                                    V9X_D3DRENDERSTATE_ZENABLE, 0ul);
                                v9x_fill_surface(t_target, 0ul);
                                for (gc = 0ul; gc < 3ul; ++gc) {
                                    t_tri[gc].sx = tun[gc][0];
                                    t_tri[gc].sy = tun[gc][1];
                                    t_tri[gc].sz = 0.5f;
                                    t_tri[gc].rhw = tun[gc][2];
                                    t_tri[gc].tu = tun[gc][3];
                                    t_tri[gc].tv = tun[gc][4];
                                    t_tri[gc].color = 0xfffffffful;
                                    t_tri[gc].specular = 0ul;
                                }
                                if (t_device->vtbl->BeginScene(t_device) == 0) {
                                    (void)t_device->vtbl->DrawPrimitive(
                                        t_device, V9X_D3DPT_TRIANGLELIST,
                                        V9X_D3DVT_TLVERTEX, t_tri, 3ul, 0ul);
                                    (void)t_device->vtbl->EndScene(t_device);
                                }
                                for (gy = 0ul; gy < 5ul; ++gy) {
                                    for (gx = 0ul; gx < 12ul; ++gx) {
                                        g_key[0] = 0;
                                        v9x_probe_cat(g_key, "Tun_");
                                        g_key[4] = (char)('0' + gy);
                                        g_key[5] = '_';
                                        g_key[6] = (char)('A' + gx);
                                        g_key[7] = 0;
                                        v9x_write_uint(g_key,
                                            v9x_surface_pixel16(t_target,
                                                80ul + gx * 20ul, tun_y[gy]));
                                    }
                                }

                                /* The same triangle on the tunnel's own
                                 * chain shape, 256 down to 8 (six levels),
                                 * MIPNEAREST, one colour per level: which
                                 * level the engine takes across the wall. */
                                {
                                    WORD l_raw;

                                    (void)v9x_probe_chain_draw(ddraw, t_device,
                                        t_target, t_tri, 256ul, 6ul, 0,
                                        V9X_D3DFILTER_NEAREST, -1.0f, &l_raw);
                                    for (gy = 0ul; gy < 5ul; ++gy) {
                                        for (gx = 0ul; gx < 12ul; ++gx) {
                                            g_key[0] = 0;
                                            v9x_probe_cat(g_key, "TunL_");
                                            g_key[5] = (char)('0' + gy);
                                            g_key[6] = '_';
                                            g_key[7] = (char)('A' + gx);
                                            g_key[8] = 0;
                                            v9x_write_uint(g_key,
                                                v9x_surface_pixel16(t_target,
                                                    80ul + gx * 20ul,
                                                    tun_y[gy]));
                                        }
                                    }
                                }

                                /*
                                 * Both of the tunnel's passes, as 3DMark
                                 * draws them: first opaque, depth LESSEQUAL
                                 * with write; then DESTCOLOR x ZERO, the
                                 * multiply, LESSEQUAL without write, at the
                                 * same depth. First pass white, second the
                                 * halves, so a second pass that lands leaves
                                 * the Tun_ grid's pattern and one that does
                                 * not leaves white. Key TunP_<row>_<col>.
                                 */
                                {
                                    static const V9X_PROBE_TEX8 tex_white = {
                                        0x41ul, 0x7c00ul, 0x03e0ul, 0x001ful,
                                        0x8000ul, 0xffffu, 0xffffu };
                                    WORD p_raw;

                                    for (gc = 0ul; gc < 3ul; ++gc) {
                                        t_tri[gc].sx = tun[gc][0];
                                        t_tri[gc].sy = tun[gc][1];
                                        t_tri[gc].sz = 0.5f;
                                        t_tri[gc].rhw = tun[gc][2];
                                        t_tri[gc].tu = tun[gc][3];
                                        t_tri[gc].tv = tun[gc][4];
                                        t_tri[gc].color = 0xfffffffful;
                                        t_tri[gc].specular = 0ul;
                                    }
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device, V9X_D3DRENDERSTATE_ZENABLE,
                                        1ul);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device, V9X_D3DRENDERSTATE_ZFUNC,
                                        V9X_D3DCMP_ALWAYS);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device,
                                        V9X_D3DRENDERSTATE_ZWRITEENABLE, 1ul);
                                    (void)v9x_probe_tex_draw(ddraw, t_device,
                                        t_target, t_tri, &tex_white, 64ul,
                                        V9X_D3DTBLEND_DECAL,
                                        V9X_D3DFILTER_NEAREST,
                                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                                        0.0f, 0.0f, -1.0f, &p_raw);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device, V9X_D3DRENDERSTATE_ZFUNC,
                                        4ul);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device,
                                        V9X_D3DRENDERSTATE_ZWRITEENABLE, 0ul);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                        9ul);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device,
                                        V9X_D3DRENDERSTATE_DESTBLEND, 1ul);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device,
                                        V9X_D3DRENDERSTATE_ALPHABLENDENABLE,
                                        1ul);
                                    v9x_probe_keep_target = 1;
                                    (void)v9x_probe_tex_draw(ddraw, t_device,
                                        t_target, t_tri, &v9x_probe_tex8_1555,
                                        64ul, V9X_D3DTBLEND_DECAL,
                                        V9X_D3DFILTER_NEAREST,
                                        V9X_D3DTADDRESS_WRAP_R, 0xfffffffful,
                                        0.0f, 0.0f, -1.0f, &p_raw);
                                    v9x_probe_keep_target = 0;
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device,
                                        V9X_D3DRENDERSTATE_ALPHABLENDENABLE,
                                        0ul);
                                    (void)t_device->vtbl->SetRenderState(
                                        t_device, V9X_D3DRENDERSTATE_ZENABLE,
                                        0ul);
                                    for (gy = 0ul; gy < 5ul; ++gy) {
                                        for (gx = 0ul; gx < 12ul; ++gx) {
                                            g_key[0] = 0;
                                            v9x_probe_cat(g_key, "TunP_");
                                            g_key[5] = (char)('0' + gy);
                                            g_key[6] = '_';
                                            g_key[7] = (char)('A' + gx);
                                            g_key[8] = 0;
                                            v9x_write_uint(g_key,
                                                v9x_surface_pixel16(t_target,
                                                    80ul + gx * 20ul,
                                                    tun_y[gy]));
                                        }
                                    }
                                }
                            }
                        }
                        if (t_tex != 0) t_tex->vtbl->Release(t_tex);
                        if (t_texs != 0) t_texs->vtbl->Release(t_texs);
                        if (t_viewport != 0) {
                            struct v9x_dds *u = (struct v9x_dds *)t_viewport; u->vtbl->Release(u);
                        }
                        if (t_device != 0) {
                            struct v9x_dds *u = (struct v9x_dds *)t_device; u->vtbl->Release(u);
                        }
                        if (t_z != 0) t_z->vtbl->Release(t_z);
                        if (t_target != 0) t_target->vtbl->Release(t_target);
                    }
                    v9x_write_uint("TargetsOk", t_ok);
                    v9x_write_uint("TargetsCount", t_count);
                    v9x_write_uint("TargetsMs", GetTickCount() - t_started);
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * A blend the S3D unit cannot express: DESTCOLOR over ZERO,
                 * the multiplicative pass lightmaps use. The target is
                 * filled green and the triangle is white, so a correct
                 * multiply leaves green, a driver that declines the pass
                 * leaves green, and a driver that draws it opaque - which is
                 * what produced 3DMark 99's saw-toothed panels - leaves
                 * white. Green is the only acceptable answer; how it was
                 * reached is what D3dBlendSkipped in the trace block says,
                 * and BlendMultiply below asks it with a source that is not
                 * white so that the two ways of passing separate.
                 */
                {
                    HRESULT blend_hr;
                    WORD blend_raw;

                    v9x_fill_surface(d3d_target, 0x03e003e0ul);
                    blend_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                    if (blend_hr == 0) {
                        blend_hr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                            V9X_D3DBLEND_DESTCOLOR);
                    }
                    if (blend_hr == 0) {
                        blend_hr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                            V9X_D3DBLEND_ZERO_F);
                    }
                    triangle[0].color = 0xffffffff;
                    triangle[1].color = 0xffffffff;
                    triangle[2].color = 0xffffffff;
                    begin_hr = blend_hr == 0
                        ? d3d_device->vtbl->BeginScene(d3d_device)
                        : blend_hr;
                    if (begin_hr == 0) {
                        draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                    }
                    blend_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                    v9x_write_hresult("BlendModulateHr", blend_hr);
                    v9x_write_uint("BlendModulateRaw", blend_raw);
                    v9x_write_uint("BlendModulateOk",
                        begin_hr == 0 && draw_hr == 0 && end_hr == 0 &&
                        blend_raw == 0x03e0u ? 1ul : 0ul);
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                        V9X_D3DBLEND_ONE_F);
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                        V9X_D3DBLEND_ZERO_F);
                }

                v9x_probe_reset_state(d3d_device, triangle);
                /*
                 * The same pass again with a source that is not white, which
                 * is the only way to see whether the multiply happened.
                 *
                 * The cell above cannot tell a correct multiply from a
                 * skipped draw, and that is not a flaw in it - white times
                 * anything is that thing, so both leave the fill and both
                 * are acceptable answers to the question it asks, which is
                 * whether the frame survives. This asks the other question.
                 * Green over magenta has no channel in common: a driver that
                 * multiplies leaves black, one that skips leaves magenta,
                 * one that draws it opaque leaves green. Three outcomes,
                 * three hues, no arithmetic that depends on 5:6:5 against
                 * 5:5:5.
                 *
                 * The destination is read back before the draw as well.
                 * Black is also what an empty surface looks like, so the
                 * fill has to be shown to have landed before its
                 * disappearance means anything.
                 */
                {
                    HRESULT mul_hr;
                    DWORD mul_fill;
                    WORD mul_dst_raw;
                    WORD mul_raw;

                    mul_fill = target_layout.valid != 0ul
                        ? (DWORD)v9x_layout_pack(&target_layout, 255ul, 0ul,
                                                 255ul)
                        : 0x7c1ful;
                    mul_fill |= mul_fill << 16;
                    v9x_fill_surface(d3d_target, mul_fill);
                    mul_dst_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);

                    mul_hr = d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                    if (mul_hr == 0) {
                        mul_hr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                            V9X_D3DBLEND_DESTCOLOR);
                    }
                    if (mul_hr == 0) {
                        mul_hr = d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                            V9X_D3DBLEND_ZERO_F);
                    }
                    triangle[0].color = 0xff00ff00ul;
                    triangle[1].color = 0xff00ff00ul;
                    triangle[2].color = 0xff00ff00ul;
                    begin_hr = mul_hr == 0
                        ? d3d_device->vtbl->BeginScene(d3d_device)
                        : mul_hr;
                    if (begin_hr == 0) {
                        draw_hr = d3d_device->vtbl->DrawPrimitive(
                            d3d_device, V9X_D3DPT_TRIANGLELIST,
                            V9X_D3DVT_TLVERTEX, triangle, 3ul, 0ul);
                        end_hr = d3d_device->vtbl->EndScene(d3d_device);
                    }
                    mul_raw = v9x_surface_pixel16(d3d_target, 16ul, 16ul);
                    v9x_write_hresult("BlendMultiplyHr", mul_hr);
                    v9x_write_uint("BlendMultiplyDstRaw", mul_dst_raw);
                    v9x_write_uint("BlendMultiplyRaw", mul_raw);
                    v9x_write_uint("BlendMultiplyOk",
                        begin_hr == 0 && draw_hr == 0 && end_hr == 0 &&
                        v9x_probe_hue(&target_layout, mul_dst_raw) ==
                            V9X_PROBE_HUE_MAGENTA &&
                        v9x_probe_hue(&target_layout, mul_raw) ==
                            V9X_PROBE_HUE_BLACK ? 1ul : 0ul);
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                        V9X_D3DBLEND_ONE_F);
                    (void)d3d_device->vtbl->SetRenderState(
                        d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                        V9X_D3DBLEND_ZERO_F);
                }

                /*
                 * Depth buffering, on the device that has already drawn
                 * everything above.
                 *
                 * Skipped under /zprivate, which runs the private-device
                 * design further down instead. The two are mutually
                 * exclusive on purpose: the driver's depth counters are
                 * cumulative, so a run in which both designs offer a depth
                 * surface cannot say which offer produced which count - and
                 * that ambiguity is the whole reason those counters exist.
                 *
                 * Running last on the working device costs isolation and buys
                 * the thing that matters: the render-state and primitive calls
                 * demonstrably reach the driver, because the driver's counters
                 * move when they run. Every pixel key above is already written
                 * by this point, so nothing here can retract one.
                 *
                 * What this design cannot do is bind the depth surface. It
                 * attaches the surface and re-drives SetRenderTarget, which is
                 * the DDK's own route (D3DCB2.C:45-68) - but on this runtime
                 * IDirect3DDevice2::SetRenderTarget never reaches
                 * V9xD3dSetRenderTarget at all, and returns S_OK regardless.
                 * D3DZDeviceHr = 0 from this block therefore says nothing
                 * about the driver having seen or validated the surface; the
                 * D3dDepthOffered counter is what says that. The declaration
                 * of SetRenderTarget in the vtable above is kept because the
                 * negative result is worth re-checking on any other runtime.
                 *
                 * Every vertex carries the same sz. Depth gradients are not
                 * tested: 86Box doubles a triangle's start depth but not its
                 * per-pixel X gradient (build\reference-vid_s3_virge.c:4261
                 * against :4413), so a sloped test would measure that
                 * inconsistency rather than this driver. D3DZGradientTested
                 * stays 0 to say so.
                 *
                 * The ladders are self-initialising: nothing assumes the depth
                 * buffer starts at any value, because the driver implements no
                 * depth clear and DirectDraw's software one is not what this
                 * is testing.
                 */
                if (!v9x_has_switch("/zprivate")) {
                    struct v9x_dds *z_surface = 0;
                    HRESULT z_hr;

                    v9x_zero(&desc, sizeof(desc));
                    desc.dwSize = sizeof(desc);
                    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                   V9X_DDSD_HEIGHT |
                                   V9X_DDSD_ZBUFFERBITDEPTH;
                    desc.dwWidth = 64ul;
                    desc.dwHeight = 64ul;
                    /* The union slot DDSURFACEDESC shares between
                     * dwMipMapCount, dwZBufferBitDepth and dwRefreshRate. */
                    desc.dwMipMapCount = 16ul;
                    desc.ddsCaps.dwCaps = V9X_DDSCAPS_ZBUFFER |
                                          V9X_DDSCAPS_VIDEOMEMORY;
                    z_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                      &z_surface, 0);
                    v9x_write_hresult("D3DZSurfaceHr", z_hr);

                    if (z_hr == 0 && z_surface != 0) {
                        /* Where it actually landed. "Created but in system
                         * memory" and "not created" must not look the same:
                         * the driver refuses a system-memory depth surface. */
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        if (z_surface->vtbl->GetSurfaceDesc(z_surface,
                                                            &desc) == 0) {
                            v9x_write_uint("D3DZSurfacePitch",
                                           (DWORD)desc.lPitch);
                            v9x_write_uint("D3DZSurfaceCaps",
                                           desc.ddsCaps.dwCaps);
                        }
                        /* Before the attach, so a depth fill is tested on a
                         * plain Z surface rather than on one the render
                         * target owns - the driver's Blt path does not care,
                         * and neither should this. */
                        v9x_probe_depth_fill(z_surface);

                        z_hr = d3d_target->vtbl->AddAttachedSurface(
                            d3d_target, z_surface);
                        v9x_write_hresult("D3DZAttachHr", z_hr);
                    }
                    if (z_hr == 0) {
                        z_hr = d3d_device->vtbl->SetRenderTarget(
                            d3d_device, d3d_target, 0ul);
                        v9x_write_hresult("D3DZDeviceHr", z_hr);
                    }

                    if (z_hr == 0) {
                        DWORD init_raw = 65535ul;
                        DWORD reject_raw = 65535ul;
                        DWORD accept_raw = 65535ul;
                        DWORD update_raw = 65535ul;
                        DWORD nowrite_raw = 65535ul;
                        DWORD mask_raw = 65535ul;
                        HRESULT z_state_hr = 0;
                        HRESULT z_draw_hr = 0;
                        int ladder_ok;
                        int mask_ok;

                        triangle[0].sx = 8.25f;
                        triangle[0].sy = 8.25f;
                        triangle[0].rhw = 1.0f;
                        triangle[0].specular = 0ul;
                        triangle[0].tu = 0.0f;
                        triangle[0].tv = 0.0f;
                        triangle[1] = triangle[0];
                        triangle[1].sx = 55.75f;
                        triangle[2] = triangle[0];
                        triangle[2].sy = 55.75f;

                        /*
                         * PHASE 0.5: ONE SURFACE PAIR, THREE OWNERSHIP
                         * TRANSITIONS.
                         *
                         * The first red draw is hardware and writes depth
                         * 0.5.  Lock then has to wait for it before the CPU
                         * replaces one sample with green at the software
                         * engine's exact 0.25 encoding (round(0.25*65535)).
                         * A blue hardware draw at 0.375 must be rejected at
                         * that sample and accepted at its untouched neighbour.
                         * Reading both surfaces locks them again and proves
                         * the final hardware work was drained and visible.
                         *
                         * Flat primary colours make the expected image an
                         * exact software reference rather than a tolerant
                         * screenshot comparison: green/0x4000 at (16,16),
                         * blue/round(0.375*65535) at (20,16).
                         */
                        if (v9x_has_switch("/mixed")) {
                            DWORD mixed_first = 65535ul;
                            DWORD mixed_reject = 65535ul;
                            WORD mixed_first_z = 0xffffu;
                            WORD mixed_cpu_z = 0xffffu;
                            WORD mixed_reject_z = 0xffffu;
                            WORD mixed_accept_z = 0xffffu;
                            WORD mixed_accept;
                            HRESULT mixed_state_hr = 0;
                            HRESULT mixed_draw_hr = 0;
                            HRESULT mixed_color_hr;
                            HRESULT mixed_depth_hr;
                            int mixed_first_ok;
                            int mixed_second_ok;
                            int mixed_ordering_ok;
                            int mixed_color_encoding_ok;
                            int mixed_depth_encoding_ok;

                            v9x_write_uint("MixedRun", 1ul);
                            v9x_fill_surface(d3d_target, 0ul);
                            v9x_write_hresult("MixedClearDepthHr",
                                v9x_probe_clear_depth(z_surface));
                            v9x_probe_reset_state(d3d_device, triangle);
                            mixed_first_ok = v9x_z_step(
                                d3d_device, triangle, 0.5f, 0xffff0000ul,
                                V9X_D3DCMP_LESS, 1ul, d3d_target,
                                &mixed_first, &mixed_state_hr,
                                &mixed_draw_hr);
                            v9x_write_hresult("MixedFirstDrawHr",
                                mixed_draw_hr != 0 ? mixed_draw_hr
                                                   : mixed_state_hr);
                            (void)v9x_depth_word_at(z_surface, 16ul, 16ul,
                                                    &mixed_first_z);
                            v9x_write_uint("MixedFirstColorRaw", mixed_first);
                            v9x_write_uint("MixedFirstDepthRaw",
                                           (DWORD)mixed_first_z);

                            mixed_color_hr = v9x_surface_store16(
                                d3d_target, 16ul, 16ul, expect_green);
                            mixed_depth_hr = v9x_surface_store16(
                                z_surface, 16ul, 16ul, 0x4000u);
                            v9x_write_hresult("MixedColorStoreHr",
                                              mixed_color_hr);
                            v9x_write_hresult("MixedDepthStoreHr",
                                              mixed_depth_hr);
                            v9x_write_uint("MixedCpuColorRaw",
                                v9x_surface_pixel16(d3d_target, 16ul, 16ul));
                            (void)v9x_depth_word_at(z_surface, 16ul, 16ul,
                                                    &mixed_cpu_z);
                            v9x_write_uint("MixedCpuDepthRaw",
                                           (DWORD)mixed_cpu_z);

                            mixed_second_ok = v9x_z_step(
                                d3d_device, triangle, 0.375f, 0xff0000fful,
                                V9X_D3DCMP_LESS, 1ul, d3d_target,
                                &mixed_reject, 0, &mixed_draw_hr);
                            v9x_write_hresult("MixedSecondDrawHr",
                                              mixed_draw_hr);
                            mixed_accept = v9x_surface_pixel16(
                                d3d_target, 20ul, 16ul);
                            (void)v9x_depth_word_at(z_surface, 16ul, 16ul,
                                                    &mixed_reject_z);
                            (void)v9x_depth_word_at(z_surface, 20ul, 16ul,
                                                    &mixed_accept_z);
                            v9x_write_uint("MixedRejectColorRaw",
                                           mixed_reject);
                            v9x_write_uint("MixedRejectDepthRaw",
                                           (DWORD)mixed_reject_z);
                            v9x_write_uint("MixedAcceptColorRaw",
                                           (DWORD)mixed_accept);
                            v9x_write_uint("MixedAcceptDepthRaw",
                                           (DWORD)mixed_accept_z);
                            mixed_ordering_ok =
                                mixed_first_ok && mixed_second_ok &&
                                mixed_color_hr == 0 && mixed_depth_hr == 0 &&
                                mixed_first != 0ul &&
                                mixed_reject == (DWORD)expect_green &&
                                mixed_accept == expect_blue;
                            mixed_color_encoding_ok =
                                mixed_first == (DWORD)expect_red;
                            mixed_depth_encoding_ok =
                                mixed_first_z == 0x8000u &&
                                mixed_reject_z == 0x4000u &&
                                mixed_accept_z == 0x6000u;
                            v9x_write_uint("MixedOrderingOk",
                                mixed_ordering_ok ? 1ul : 0ul);
                            v9x_write_uint("MixedColorEncodingOk",
                                mixed_color_encoding_ok ? 1ul : 0ul);
                            v9x_write_uint("MixedDepthEncodingOk",
                                mixed_depth_encoding_ok ? 1ul : 0ul);
                            v9x_write_uint("MixedOk",
                                mixed_ordering_ok &&
                                mixed_color_encoding_ok &&
                                mixed_depth_encoding_ok ? 1ul : 0ul);
                        }

                        v9x_step("z", "clear-target", 0ul);
                        v9x_fill_surface(d3d_target, 0ul);

                        /*
                         * Ladder one: does the comparison work, and does a
                         * passing fragment update the buffer. A distinct
                         * colour per rung, so "unchanged" is proved by the
                         * pixel still being the previous colour rather than
                         * merely not being the new one. Rung D closes the last
                         * hole: without it, a buffer that keeps comparing
                         * against A's 0.5 for ever - never taking C's write -
                         * still passes A to C.
                         */
                        ladder_ok = v9x_z_step(d3d_device, triangle, 0.5f,
                                               0xffff0000ul,
                                               V9X_D3DCMP_ALWAYS, 1ul,
                                               d3d_target, &init_raw,
                                               &z_state_hr, &z_draw_hr) &&
                                    init_raw == (DWORD)expect_red;
                        ladder_ok = v9x_z_step(d3d_device, triangle, 0.75f,
                                               0xff00ff00ul,
                                               V9X_D3DCMP_LESS, 1ul,
                                               d3d_target, &reject_raw,
                                               0, 0) &&
                                    reject_raw == (DWORD)expect_red &&
                                    ladder_ok;
                        ladder_ok = v9x_z_step(d3d_device, triangle, 0.25f,
                                               0xff0000fful,
                                               V9X_D3DCMP_LESS, 1ul,
                                               d3d_target, &accept_raw,
                                               0, 0) &&
                                    accept_raw == (DWORD)expect_blue &&
                                    ladder_ok;
                        ladder_ok = v9x_z_step(d3d_device, triangle, 0.5f,
                                               0xfffffffful,
                                               V9X_D3DCMP_LESS, 1ul,
                                               d3d_target, &update_raw,
                                               0, 0) &&
                                    update_raw == (DWORD)expect_blue &&
                                    ladder_ok;
                        v9x_write_hresult("D3DZStateHr", z_state_hr);
                        v9x_write_hresult("D3DZDrawHr", z_draw_hr);
                        v9x_write_uint("D3DZInitRaw", init_raw);
                        v9x_write_uint("D3DZRejectRaw", reject_raw);
                        v9x_write_uint("D3DZAcceptRaw", accept_raw);
                        v9x_write_uint("D3DZUpdateRaw", update_raw);
                        v9x_write_uint("D3DZCompareOk",
                                       ladder_ok ? 1ul : 0ul);

                        /*
                         * Ladder two: does a cleared write-enable really
                         * suppress the depth write. Seed 0.25, draw 0.125 with
                         * the write masked off, then draw 0.1875 - which is
                         * behind 0.125 but in front of 0.25, so it is accepted
                         * only if the masked draw left the buffer at 0.25.
                         */
                        v9x_fill_surface(d3d_target, 0ul);
                        mask_ok = v9x_z_step(d3d_device, triangle, 0.25f,
                                             0xfffffffful,
                                             V9X_D3DCMP_ALWAYS, 1ul,
                                             d3d_target, &mask_raw, 0, 0) &&
                                  mask_raw == (DWORD)expect_white;
                        mask_ok = v9x_z_step(d3d_device, triangle, 0.125f,
                                             0xff00ff00ul,
                                             V9X_D3DCMP_LESS, 0ul,
                                             d3d_target, &nowrite_raw,
                                             0, 0) &&
                                  nowrite_raw == (DWORD)expect_green &&
                                  mask_ok;
                        mask_ok = v9x_z_step(d3d_device, triangle, 0.1875f,
                                             0xffff0000ul,
                                             V9X_D3DCMP_LESS, 1ul,
                                             d3d_target, &mask_raw, 0, 0) &&
                                  mask_raw == (DWORD)expect_red && mask_ok;
                        v9x_write_uint("D3DZNoWriteRaw", nowrite_raw);
                        v9x_write_uint("D3DZMaskRaw", mask_raw);
                        v9x_write_uint("D3DZWriteMaskOk",
                                       mask_ok ? 1ul : 0ul);

                        /*
                         * Every comparison at EQUAL depth (2026-09-29).
                         * 3DMark's tunnel draws each wall twice at the same
                         * depth, the second pass under LESSEQUAL; the
                         * ladders above only ever compare unequal depths
                         * under LESS and ALWAYS. For each D3D comparison 1
                         * (NEVER) to 8 (ALWAYS): lay red at 0.5 with ALWAYS
                         * and write, then blue at 0.5 with the comparison
                         * and no write. Blue is expected for EQUAL,
                         * LESSEQUAL, GREATEREQUAL and ALWAYS; red for the
                         * rest. Key ZEqual<n>Raw.
                         */
                        {
                            static const char *eq_key[8] = {
                                "ZEqual1Raw", "ZEqual2Raw", "ZEqual3Raw",
                                "ZEqual4Raw", "ZEqual5Raw", "ZEqual6Raw",
                                "ZEqual7Raw", "ZEqual8Raw" };
                            DWORD eq_raw = 0ul;
                            DWORD eq_func;

                            for (eq_func = 1ul; eq_func <= 8ul; ++eq_func) {
                                (void)v9x_z_step(d3d_device, triangle, 0.5f,
                                                 0xffff0000ul,
                                                 V9X_D3DCMP_ALWAYS, 1ul,
                                                 d3d_target, &eq_raw, 0, 0);
                                (void)v9x_z_step(d3d_device, triangle, 0.5f,
                                                 0xff0000fful, eq_func, 0ul,
                                                 d3d_target, &eq_raw, 0, 0);
                                v9x_write_uint(eq_key[eq_func - 1ul], eq_raw);
                            }
                        }

                        /*
                         * THE SPRITE RUNG.
                         *
                         * 3DMark 99 draws its sprites and HUD in opaque black
                         * boxes on the Trio3D/2X, at both resolutions, on a
                         * boot where every alpha rung this probe has reads
                         * correct
                         * (docs\decisions\2026-09-04-four-megabytes-is-the-resolution-limit.md).
                         * So "the part cannot blend" is not the explanation,
                         * and the difference has to be something the probe
                         * does not currently cross.
                         *
                         * The census says what: 3DMark's blended 4444 draws
                         * are Z:LESS with no depth write where every alpha
                         * cell here is depth-off, LINEAR where they are
                         * NEAREST, and half of them are UNLIT where they are
                         * LIT with MODULATE. This crosses those three, eight
                         * cells.
                         *
                         * And it draws over **red**, which is the other thing
                         * the matrix cannot do. Its alpha cells draw over a
                         * black target and expect the transparent half to
                         * read black - which a driver that correctly keeps
                         * the destination and one that writes an opaque black
                         * box both satisfy. Over red the two are different
                         * readings, and the black box, if it is here, is
                         * visible as a right half that is not red.
                         *
                         * Keys: Spr_<depth>_<filter>_<shade>_L and _R, _Ok,
                         * with SpriteOk over all eight.
                         */
                        {
                            static const char *spr_names[8] = {
                                "Spr_zoff_near_mod", "Spr_zoff_near_copy",
                                "Spr_zoff_lin_mod",  "Spr_zoff_lin_copy",
                                "Spr_zon_near_mod",  "Spr_zon_near_copy",
                                "Spr_zon_lin_mod",   "Spr_zon_lin_copy" };
                            struct v9x_dds *spr_surface = 0;
                            struct v9x_d3d_texture2 *spr_tex = 0;
                            DWORD spr_handle = 0ul;
                            DWORD spr_fill;
                            DWORD spr_ok_all = 0ul;
                            DWORD si2;
                            HRESULT spr_hr;

                            spr_fill = target_layout.valid != 0ul
                                ? (DWORD)v9x_layout_pack(&target_layout,
                                                         255ul, 0ul, 0ul)
                                : 0x7c00ul;
                            spr_fill |= spr_fill << 16;

                            v9x_zero(&desc, sizeof(desc));
                            desc.dwSize = sizeof(desc);
                            desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                           V9X_DDSD_HEIGHT |
                                           V9X_DDSD_PIXELFORMAT;
                            desc.dwWidth = 64ul;
                            desc.dwHeight = 64ul;
                            desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                            desc.ddpfPixelFormat.dwSize =
                                sizeof(V9X_DDPIXELFORMAT);
                            desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                            desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                            desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask =
                                0x0000f000ul;
                            spr_hr = ddraw->vtbl->CreateSurface(
                                ddraw, &desc, &spr_surface, 0);
                            v9x_write_hresult("SpriteSurfaceHr", spr_hr);
                            if (spr_hr == 0 && spr_surface != 0) {
                                /* Opaque green, then alpha-zero blue. */
                                v9x_fill_surface_halves(spr_surface,
                                                        0xf0f0u, 0x000fu);
                                spr_hr = spr_surface->vtbl->QueryInterface(
                                    spr_surface, &v9x_iid_d3d_texture2,
                                    (void **)&spr_tex);
                            }
                            if (spr_hr == 0 && spr_tex != 0) {
                                spr_hr = spr_tex->vtbl->GetHandle(
                                    spr_tex, d3d_device, &spr_handle);
                            }
                            if (spr_hr == 0 && spr_handle != 0ul) {
                                spr_ok_all = 1ul;
                                v9x_probe_depth_fill(z_surface);
                            }
                            for (si2 = 0ul;
                                 si2 < 8ul && spr_hr == 0 && spr_handle != 0ul;
                                 ++si2) {
                                int z_on = si2 >= 4ul;
                                int linear = (si2 & 2ul) != 0ul;
                                int copy = (si2 & 1ul) != 0ul;
                                DWORD filter = linear
                                    ? V9X_D3DFILTER_LINEAR
                                    : V9X_D3DFILTER_NEAREST;
                                WORD left_raw;
                                WORD right_raw;
                                HRESULT cell_hr = 0;
                                char spr_key[48];

                                v9x_probe_reset_state(d3d_device, triangle);
                                triangle[0].color = 0xfffffffful;
                                triangle[1].color = 0xfffffffful;
                                triangle[2].color = 0xfffffffful;
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_ZENABLE,
                                    z_on ? 1ul : 0ul);
                                if (z_on) {
                                    (void)d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_ZFUNC,
                                        V9X_D3DCMP_LESS);
                                    (void)d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_ZWRITEENABLE, 0ul);
                                }
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                    spr_handle);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                    copy ? V9X_D3DTBLEND_COPY
                                         : V9X_D3DTBLEND_MODULATE);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMIN, filter);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMAG, filter);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                    V9X_D3DBLEND_SRCALPHA);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                    V9X_D3DBLEND_INVSRCALPHA);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);

                                v9x_fill_surface(d3d_target, spr_fill);
                                triangle[0].tu = 0.10f; triangle[0].tv = 0.10f;
                                triangle[1].tu = 0.40f; triangle[1].tv = 0.10f;
                                triangle[2].tu = 0.10f; triangle[2].tv = 0.40f;
                                begin_hr =
                                    d3d_device->vtbl->BeginScene(d3d_device);
                                if (begin_hr == 0) {
                                    cell_hr =
                                        d3d_device->vtbl->DrawPrimitive(
                                            d3d_device,
                                            V9X_D3DPT_TRIANGLELIST,
                                            V9X_D3DVT_TLVERTEX, triangle,
                                            3ul, 0ul);
                                    end_hr =
                                        d3d_device->vtbl->EndScene(d3d_device);
                                    if (end_hr != 0) cell_hr = end_hr;
                                }
                                left_raw = v9x_surface_pixel16(d3d_target,
                                                               16ul, 16ul);

                                v9x_fill_surface(d3d_target, spr_fill);
                                triangle[0].tu = 0.60f; triangle[0].tv = 0.10f;
                                triangle[1].tu = 0.90f; triangle[1].tv = 0.10f;
                                triangle[2].tu = 0.60f; triangle[2].tv = 0.40f;
                                begin_hr =
                                    d3d_device->vtbl->BeginScene(d3d_device);
                                if (begin_hr == 0) {
                                    HRESULT r_hr =
                                        d3d_device->vtbl->DrawPrimitive(
                                            d3d_device,
                                            V9X_D3DPT_TRIANGLELIST,
                                            V9X_D3DVT_TLVERTEX, triangle,
                                            3ul, 0ul);
                                    end_hr =
                                        d3d_device->vtbl->EndScene(d3d_device);
                                    if (end_hr != 0) r_hr = end_hr;
                                    if (r_hr != 0) cell_hr = r_hr;
                                }
                                right_raw = v9x_surface_pixel16(d3d_target,
                                                                16ul, 16ul);

                                spr_key[0] = 0;
                                v9x_probe_cat(spr_key, spr_names[si2]);
                                v9x_probe_cat(spr_key, "_L");
                                v9x_write_uint(spr_key, left_raw);
                                spr_key[0] = 0;
                                v9x_probe_cat(spr_key, spr_names[si2]);
                                v9x_probe_cat(spr_key, "_R");
                                v9x_write_uint(spr_key, right_raw);
                                spr_key[0] = 0;
                                v9x_probe_cat(spr_key, spr_names[si2]);
                                v9x_probe_cat(spr_key, "_Ok");
                                {
                                    /*
                                     * Left: the opaque half wins outright.
                                     * Right: the destination survives, red -
                                     * not black, which is the whole point of
                                     * filling it red.
                                     */
                                    DWORD cell_ok =
                                        cell_hr == 0 &&
                                        target_layout.valid != 0ul &&
                                        v9x_layout_green(&target_layout,
                                            left_raw) >= 197ul &&
                                        v9x_layout_red(&target_layout,
                                            left_raw) <= 33ul &&
                                        v9x_layout_red(&target_layout,
                                            right_raw) >= 197ul &&
                                        v9x_layout_green(&target_layout,
                                            right_raw) <= 33ul &&
                                        v9x_layout_blue(&target_layout,
                                            right_raw) <= 33ul ? 1ul : 0ul;

                                    v9x_write_uint(spr_key, cell_ok);
                                    if (cell_ok == 0ul) {
                                        spr_ok_all = 0ul;
                                    }
                                }
                            }
                            v9x_write_uint("SpriteOk", spr_ok_all);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                            (void)d3d_device->vtbl->SetRenderState(
                                d3d_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                            if (spr_tex != 0) spr_tex->vtbl->Release(spr_tex);
                            if (spr_surface != 0) {
                                spr_surface->vtbl->Release(spr_surface);
                            }
                        }

                        /*
                         * THE RAMP: a sprite, as an application draws one.
                         *
                         * Every alpha rung so far holds alpha constant over a
                         * draw and varies it between draws. A sprite does the
                         * opposite - one quad, one draw, alpha varying across
                         * it, interpolated by the sampler - and it lands on a
                         * destination that is itself textured, not a flat
                         * fill. Neither of those has been measured.
                         *
                         * So: paint the target with an opaque green texture,
                         * then draw a blue ARGB4444 texture over it whose
                         * alpha runs 0 to 15 across u, and read seven points
                         * along the result. Correct is green fading to blue
                         * with no red anywhere, since neither operand has any.
                         *
                         * This is the rung that says whether the partial-alpha
                         * defect - the source's channel saturating while the
                         * destination's term stays exact
                         * (docs\decisions\2026-09-04-the-halfa-cells-were-right.md)
                         * - is what draws 3DMark 99's black boxes.
                         */
                        {
                            /*
                             * The triangle's u axis runs x = 8.25 to 55.75, so
                             * a sample at x has alpha (x - 8.25) / 47.5 of
                             * full. These are those seven fractions as 0..255,
                             * which is what the layout helpers return.
                             */
                            static const DWORD ramp_x[7] = {
                                12ul, 18ul, 24ul, 30ul, 36ul, 42ul, 48ul };
                            static const DWORD ramp_expect_src[7] = {
                                20ul, 52ul, 85ul, 117ul, 149ul, 181ul, 213ul };
                            static const char *ramp_keys[7] = {
                                "Ramp_x12_Raw", "Ramp_x18_Raw", "Ramp_x24_Raw",
                                "Ramp_x30_Raw", "Ramp_x36_Raw", "Ramp_x42_Raw",
                                "Ramp_x48_Raw" };
                            /*
                             * Looser than the curve's tolerance, and for a
                             * reason: alpha here is interpolated across a
                             * triangle and quantised by a 64-wide texture, so
                             * the value at a sample point carries the
                             * geometry's error as well as the chip's. Four
                             * 5-bit steps still cannot hide a saturated
                             * channel.
                             */
                            static const DWORD ramp_slack = 34ul;
                            struct v9x_dds *ramp_dst_surf = 0;
                            struct v9x_dds *ramp_src_surf = 0;
                            struct v9x_d3d_texture2 *ramp_dst_tex = 0;
                            struct v9x_d3d_texture2 *ramp_src_tex = 0;
                            DWORD ramp_dst_handle = 0ul;
                            DWORD ramp_src_handle = 0ul;
                            WORD ramp_raw[7];
                            HRESULT ramp_hr;
                            HRESULT ramp_draw_hr = 0;
                            DWORD ri;
                            DWORD ramp_ok;

                            for (ri = 0ul; ri < 7ul; ++ri) {
                                ramp_raw[ri] = 0u;
                            }

                            /* The destination texture: opaque green, 1555. */
                            v9x_zero(&desc, sizeof(desc));
                            desc.dwSize = sizeof(desc);
                            desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                           V9X_DDSD_HEIGHT |
                                           V9X_DDSD_PIXELFORMAT;
                            desc.dwWidth = 64ul;
                            desc.dwHeight = 64ul;
                            desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                            desc.ddpfPixelFormat.dwSize =
                                sizeof(V9X_DDPIXELFORMAT);
                            desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                            desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                            desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                            desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                            desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                            desc.ddpfPixelFormat.dwRGBAlphaBitMask =
                                0x00008000ul;
                            ramp_hr = ddraw->vtbl->CreateSurface(
                                ddraw, &desc, &ramp_dst_surf, 0);

                            /* The sprite: blue, alpha 0 to 15 across u. */
                            if (ramp_hr == 0) {
                                v9x_zero(&desc, sizeof(desc));
                                desc.dwSize = sizeof(desc);
                                desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                               V9X_DDSD_HEIGHT |
                                               V9X_DDSD_PIXELFORMAT;
                                desc.dwWidth = 64ul;
                                desc.dwHeight = 64ul;
                                desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                                desc.ddpfPixelFormat.dwSize =
                                    sizeof(V9X_DDPIXELFORMAT);
                                desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                                desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                                desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                                desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                                desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                                desc.ddpfPixelFormat.dwRGBAlphaBitMask =
                                    0x0000f000ul;
                                ramp_hr = ddraw->vtbl->CreateSurface(
                                    ddraw, &desc, &ramp_src_surf, 0);
                            }
                            v9x_write_hresult("RampSurfaceHr", ramp_hr);
                            if (ramp_hr == 0) {
                                v9x_fill_surface(ramp_dst_surf, 0x83e083e0ul);
                                v9x_fill_surface_alpha_ramp(ramp_src_surf,
                                                            0x000fu);
                                ramp_hr =
                                    ramp_dst_surf->vtbl->QueryInterface(
                                        ramp_dst_surf, &v9x_iid_d3d_texture2,
                                        (void **)&ramp_dst_tex);
                            }
                            if (ramp_hr == 0) {
                                ramp_hr = ramp_src_surf->vtbl->QueryInterface(
                                    ramp_src_surf, &v9x_iid_d3d_texture2,
                                    (void **)&ramp_src_tex);
                            }
                            if (ramp_hr == 0) {
                                ramp_hr = ramp_dst_tex->vtbl->GetHandle(
                                    ramp_dst_tex, d3d_device,
                                    &ramp_dst_handle);
                            }
                            if (ramp_hr == 0) {
                                ramp_hr = ramp_src_tex->vtbl->GetHandle(
                                    ramp_src_tex, d3d_device,
                                    &ramp_src_handle);
                            }

                            if (ramp_hr == 0 && ramp_src_handle != 0ul) {
                                v9x_probe_reset_state(d3d_device, triangle);
                                triangle[0].color = 0xfffffffful;
                                triangle[1].color = 0xfffffffful;
                                triangle[2].color = 0xfffffffful;
                                triangle[0].tu = 0.0f; triangle[0].tv = 0.5f;
                                triangle[1].tu = 1.0f; triangle[1].tv = 0.5f;
                                triangle[2].tu = 0.0f; triangle[2].tv = 0.5f;
                                v9x_fill_surface(d3d_target, 0ul);

                                /* The wall: opaque, textured, unblended. */
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                    ramp_dst_handle);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                    V9X_D3DTBLEND_COPY);
                                begin_hr =
                                    d3d_device->vtbl->BeginScene(d3d_device);
                                if (begin_hr == 0) {
                                    ramp_draw_hr =
                                        d3d_device->vtbl->DrawPrimitive(
                                            d3d_device,
                                            V9X_D3DPT_TRIANGLELIST,
                                            V9X_D3DVT_TLVERTEX, triangle,
                                            3ul, 0ul);
                                    end_hr =
                                        d3d_device->vtbl->EndScene(d3d_device);
                                    if (end_hr != 0) ramp_draw_hr = end_hr;
                                }
                                v9x_write_uint("RampWallRaw",
                                    v9x_surface_pixel16(d3d_target,
                                                        16ul, 12ul));

                                /* The sprite over it. */
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                    ramp_src_handle);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                    V9X_D3DTBLEND_MODULATE);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                    V9X_D3DBLEND_SRCALPHA);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                    V9X_D3DBLEND_INVSRCALPHA);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                                begin_hr =
                                    d3d_device->vtbl->BeginScene(d3d_device);
                                if (begin_hr == 0) {
                                    HRESULT s_hr =
                                        d3d_device->vtbl->DrawPrimitive(
                                            d3d_device,
                                            V9X_D3DPT_TRIANGLELIST,
                                            V9X_D3DVT_TLVERTEX, triangle,
                                            3ul, 0ul);
                                    end_hr =
                                        d3d_device->vtbl->EndScene(d3d_device);
                                    if (end_hr != 0) s_hr = end_hr;
                                    if (s_hr != 0) ramp_draw_hr = s_hr;
                                }
                                for (ri = 0ul; ri < 7ul; ++ri) {
                                    ramp_raw[ri] = v9x_surface_pixel16(
                                        d3d_target, ramp_x[ri], 12ul);
                                    v9x_write_uint(ramp_keys[ri],
                                                   ramp_raw[ri]);
                                }
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                                (void)d3d_device->vtbl->SetRenderState(
                                    d3d_device,
                                    V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                            }
                            v9x_write_hresult("RampHr", ramp_draw_hr);

                            ramp_ok = ramp_draw_hr == 0 &&
                                      ramp_src_handle != 0ul &&
                                      target_layout.valid != 0ul ? 1ul : 0ul;
                            if (ramp_ok != 0ul) {
                                for (ri = 0ul; ri < 7ul; ++ri) {
                                    DWORD want_src = ramp_expect_src[ri];
                                    DWORD want_dst = 255ul - want_src;
                                    DWORD got_src = v9x_layout_blue(
                                        &target_layout, ramp_raw[ri]);
                                    DWORD got_dst = v9x_layout_green(
                                        &target_layout, ramp_raw[ri]);
                                    DWORD got_red = v9x_layout_red(
                                        &target_layout, ramp_raw[ri]);

                                    if (got_src + ramp_slack < want_src ||
                                        want_src + ramp_slack < got_src) {
                                        ramp_ok = 0ul;
                                    }
                                    if (got_dst + ramp_slack < want_dst ||
                                        want_dst + ramp_slack < got_dst) {
                                        ramp_ok = 0ul;
                                    }
                                    if (got_red > ramp_slack) {
                                        ramp_ok = 0ul;
                                    }
                                }
                            }
                            v9x_write_uint("RampOk", ramp_ok);

                            /*
                             * The ramp's textures are released after the
                             * chain rung, not here, because the chain rung
                             * draws with their handles. Releasing first left
                             * that rung drawing through two IDirect3DTexture2
                             * objects it had let go of - the surfaces behind
                             * them outlive the block, so the handles may well
                             * still resolve, but "may well" is not a control,
                             * and the rung's whole purpose is to attribute a
                             * black back buffer to one cause.
                             */
                            /*
                             * THE PRIMARY CHAIN, ONE CALL AT A TIME.
                             *
                             * The same draw as the ramp, on the back buffer of
                             * the exclusive-mode flipping chain - which is what
                             * a game blends onto and what this probe has never
                             * used. The first attempt got three successes and
                             * then killed the process, and the file's last key
                             * named the wrong call, because Windows caches INI
                             * writes and a crash loses the cached tail
                             * (docs\issues\2026-09-04-a-second-d3d-device-on-the-primary-chain-kills-the-caller.md).
                             *
                             * So every call here is preceded by a ChainStage
                             * that is written *and flushed*. If the process
                             * dies, the value left in the file is the stage it
                             * was entering, which is the one fact the first
                             * attempt could not produce. Nothing else about
                             * this rung is new; it is the previous one with
                             * markers.
                             */
                            {
                                static const DWORD chain_x[7] = {
                                    12ul, 18ul, 24ul, 30ul, 36ul, 42ul, 48ul };
                                static const char *chain_keys[7] = {
                                    "Chain_x12_Raw", "Chain_x18_Raw",
                                    "Chain_x24_Raw", "Chain_x30_Raw",
                                    "Chain_x36_Raw", "Chain_x42_Raw",
                                    "Chain_x48_Raw" };
                                struct v9x_dds *chain_z = 0;
                                struct v9x_d3d_device2 *chain_device;
                                V9X_DDSURFACEDESC chain_desc;
                                DWORD chain_dst_handle = 0ul;
                                DWORD chain_src_handle = 0ul;
                                HRESULT chain_hr = 0x80004005ul;
                                HRESULT chain_draw_hr = 0;
                                WORD chain_raw[7];
                                DWORD ci2;
                                /*
                                 * The driver's own account of the switch.
                                 *
                                 * Everything else in this rung is read from
                                 * surfaces, and surfaces cannot distinguish
                                 * the two faults that produce these pixels: a
                                 * runtime that never calls the driver's
                                 * SetRenderTarget, and a driver that takes
                                 * the call and draws on the old target
                                 * anyway. These counters name which
                                 * (docs\issues\2026-09-05-setrendertarget-is-accepted-and-ignored.md).
                                 */
                                V9X_PROBE_COUNTS chain_counts_before;
                                V9X_PROBE_COUNTS chain_counts_after;
                                /* Their own pair. Bracketing the sprite draw
                                 * with the switch's snapshot would overwrite
                                 * it, and the switch's deltas are read after
                                 * the sprite - which is a window of one draw
                                 * reported as if it were the switch. */
                                V9X_PROBE_COUNTS chain_sprite_before;
                                V9X_PROBE_COUNTS chain_sprite_after;
                                int chain_counts_ok = 0;

                                for (ci2 = 0ul; ci2 < 7ul; ++ci2) {
                                    chain_raw[ci2] = 0u;
                                }
                                v9x_write_stage("ChainStage", 1ul);
                                v9x_zero(&chain_desc, sizeof(chain_desc));
                                chain_desc.dwSize = sizeof(chain_desc);
                                if (backbuffer != 0 && ramp_src_tex != 0 &&
                                    backbuffer->vtbl->GetSurfaceDesc(
                                        backbuffer, &chain_desc) == 0) {
                                    chain_hr = 0;
                                    v9x_write_uint("ChainBackW",
                                                   chain_desc.dwWidth);
                                    v9x_write_uint("ChainBackH",
                                                   chain_desc.dwHeight);
                                }
                                if (chain_hr == 0) {
                                    v9x_write_stage("ChainStage", 2ul);
                                    v9x_zero(&desc, sizeof(desc));
                                    desc.dwSize = sizeof(desc);
                                    desc.dwFlags = V9X_DDSD_CAPS |
                                                   V9X_DDSD_WIDTH |
                                                   V9X_DDSD_HEIGHT |
                                                   V9X_DDSD_ZBUFFERBITDEPTH;
                                    desc.dwWidth = chain_desc.dwWidth;
                                    desc.dwHeight = chain_desc.dwHeight;
                                    desc.dwMipMapCount = 16ul; /* Z depth */
                                    desc.ddsCaps.dwCaps =
                                        V9X_DDSCAPS_ZBUFFER |
                                        V9X_DDSCAPS_VIDEOMEMORY;
                                    chain_hr = ddraw->vtbl->CreateSurface(
                                        ddraw, &desc, &chain_z, 0);
                                    v9x_write_hresult("ChainZHr", chain_hr);
                                }
                                if (chain_hr == 0) {
                                    v9x_write_stage("ChainStage", 3ul);
                                    chain_hr =
                                        backbuffer->vtbl->AddAttachedSurface(
                                            backbuffer, chain_z);
                                    v9x_write_hresult("ChainAttachHr",
                                                      chain_hr);
                                }
                                if (chain_hr == 0) {
                                    /* Cleared before it is attached to a
                                     * context, not after the draws have
                                     * failed against it. */
                                    v9x_write_hresult("ChainZClearHr",
                                        v9x_probe_clear_depth(chain_z));
                                }
                                /*
                                 * The device already in hand, pointed at the
                                 * chain - not a second one.
                                 *
                                 * A second device made on the back buffer
                                 * accepted every call and drew nothing:
                                 * ChainStage 19, every HRESULT zero, and every
                                 * pixel including the opaque unblended wall
                                 * still black. Two devices alive at once is a
                                 * thing this driver does not do, and measuring
                                 * that is not what this rung is for.
                                 *
                                 * SetRenderTarget was refused earlier only
                                 * because the offscreen target carried a Z
                                 * surface and the back buffer did not. Both
                                 * have one now, so the mismatch is gone and
                                 * the existing device - with its viewport and
                                 * its texture handles already valid - can be
                                 * pointed at the chain and back again.
                                 */
                                if (chain_hr == 0) {
                                    chain_counts_ok = v9x_probe_counts(
                                        &chain_counts_before);
                                    v9x_write_uint("ChainCountsOk",
                                        chain_counts_ok ? 1ul : 0ul);
                                    if (chain_counts_ok) {
                                        v9x_write_uint("ChainTargetOffsetPre",
                                            chain_counts_before.target_offset);
                                        v9x_write_uint("ChainTargetPitchPre",
                                            chain_counts_before.target_pitch);
                                    }
                                    v9x_write_stage("ChainStage", 4ul);
                                    chain_hr =
                                        d3d_device->vtbl->SetRenderTarget(
                                            d3d_device, backbuffer, 0ul);
                                    v9x_write_hresult("ChainSetTargetHr",
                                                      chain_hr);
                                }
                                /*
                                 * Handles fetched again, after the switch.
                                 *
                                 * The runtime destroys the context to perform
                                 * the switch and destroys its texture handles
                                 * with it - measured, ChainTexDestroys=2 -
                                 * and re-creates none. So the values this
                                 * rung carried across the switch named
                                 * nothing, every draw went untextured, and
                                 * the wall came out the white vertex colour;
                                 * three sessions read that as a blend leaving
                                 * no mark
                                 * (docs\issues\2026-09-10-a-target-switch-loses-every-texture.md).
                                 *
                                 * GetHandle on the surviving IDirect3DTexture2
                                 * objects is what an application does after a
                                 * target change, and the old values are kept
                                 * beside the new ones so a run says whether
                                 * they moved.
                                 */
                                chain_dst_handle = ramp_dst_handle;
                                chain_src_handle = ramp_src_handle;
                                if (chain_hr == 0 && ramp_dst_tex != 0 &&
                                    ramp_src_tex != 0) {
                                    DWORD fresh_dst = 0ul;
                                    DWORD fresh_src = 0ul;

                                    v9x_write_hresult("ChainRehandleDstHr",
                                        ramp_dst_tex->vtbl->GetHandle(
                                            ramp_dst_tex, d3d_device,
                                            &fresh_dst));
                                    v9x_write_hresult("ChainRehandleSrcHr",
                                        ramp_src_tex->vtbl->GetHandle(
                                            ramp_src_tex, d3d_device,
                                            &fresh_src));
                                    v9x_write_uint("ChainStaleDstHandle",
                                                   ramp_dst_handle);
                                    v9x_write_uint("ChainStaleSrcHandle",
                                                   ramp_src_handle);
                                    if (fresh_dst != 0ul) {
                                        chain_dst_handle = fresh_dst;
                                    }
                                    if (fresh_src != 0ul) {
                                        chain_src_handle = fresh_src;
                                    }
                                }
                                chain_device = d3d_device;
                                v9x_write_hresult("ChainTargetHr", chain_hr);
                                if (chain_hr == 0) {
                                    v9x_write_stage("ChainStage", 11ul);
                                    v9x_probe_reset_state(chain_device,
                                                          triangle);
                                    triangle[0].color = 0xfffffffful;
                                    triangle[1].color = 0xfffffffful;
                                    triangle[2].color = 0xfffffffful;
                                    triangle[0].tu = 0.0f;
                                    triangle[0].tv = 0.5f;
                                    triangle[1].tu = 1.0f;
                                    triangle[1].tv = 0.5f;
                                    triangle[2].tu = 0.0f;
                                    triangle[2].tv = 0.5f;
                                    triangle[0].sz = V9X_PROBE_SZ_WALL;
                                    triangle[1].sz = V9X_PROBE_SZ_WALL;
                                    triangle[2].sz = V9X_PROBE_SZ_WALL;
                                    /*
                                     * Filled with a value, not with zero, and
                                     * read straight back.
                                     *
                                     * A zero fill cannot tell a draw that did
                                     * nothing from a probe reading memory
                                     * nobody drew into - both read zero. With
                                     * a fill of 0x18E3 in every pixel,
                                     * ChainFillRaw says the read reaches the
                                     * memory the fill wrote, and a wall pixel
                                     * that still carries the fill afterwards
                                     * says the draw did not land there.
                                     */
                                    v9x_fill_surface(backbuffer, 0x18e318e3ul);
                                    v9x_write_uint("ChainFillRaw",
                                        v9x_surface_pixel16(backbuffer,
                                                            16ul, 12ul));
                                    v9x_write_uint("ChainDstHandle",
                                                   chain_dst_handle);
                                    v9x_write_uint("ChainSrcHandle",
                                                   chain_src_handle);

                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                        chain_dst_handle);
                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                        V9X_D3DTBLEND_COPY);
                                    v9x_write_stage("ChainStage", 12ul);
                                    begin_hr = chain_device->vtbl->BeginScene(
                                        chain_device);
                                    if (begin_hr == 0) {
                                        chain_draw_hr =
                                            chain_device->vtbl->DrawPrimitive(
                                                chain_device,
                                                V9X_D3DPT_TRIANGLELIST,
                                                V9X_D3DVT_TLVERTEX, triangle,
                                                3ul, 0ul);
                                        end_hr = chain_device->vtbl->EndScene(
                                            chain_device);
                                        if (end_hr != 0) {
                                            chain_draw_hr = end_hr;
                                        }
                                    }
                                    v9x_write_stage("ChainStage", 13ul);
                                    v9x_write_uint("ChainWallRaw",
                                        v9x_surface_pixel16(backbuffer,
                                                            16ul, 12ul));

                                    /*
                                     * THE SAME WALL, THREE MORE TIMES, ONE
                                     * VARIABLE AT A TIME.
                                     *
                                     * This two-by-two is what found the
                                     * uncleared depth buffer: with sz = 0 on
                                     * every vertex and nothing cleared, the
                                     * wall wrote nothing with depth on and
                                     * wrote with it off, either viewport,
                                     * while the Solo_* rung's identical wall
                                     * landed. The viewport - still 64x64 from
                                     * the offscreen target - was ruled out by
                                     * the same table
                                     * (docs\decisions\2026-09-10-the-render-target-switch-and-the-uncleared-depth-buffer.md).
                                     *
                                     * It is kept, and it now measures the
                                     * fixed rung: the depth surface is
                                     * cleared to the far plane before each
                                     * cell and the wall sits halfway into the
                                     * range, so all four cells must draw.
                                     * Two that draw and two that do not is
                                     * the old fault returning; a depth-off
                                     * cell that draws while its depth-on twin
                                     * does not is the depth path itself.
                                     *
                                     * The fill before each draw is what makes
                                     * "nothing drew" a statement about the
                                     * pixel rather than about the read.
                                     */
                                    {
                                        static const DWORD chain_ctl_z[4] = {
                                            0ul, 1ul, 0ul, 1ul };
                                        static const DWORD chain_ctl_view[4] =
                                            { 0ul, 0ul, 1ul, 1ul };
                                        static const char *chain_ctl_key[4] = {
                                            "ChainWallNoZRaw",
                                            "ChainWallZRaw",
                                            "ChainWallNoZViewRaw",
                                            "ChainWallZViewRaw" };
                                        DWORD cc;
                                        int chain_view_set = 0;

                                        for (cc = 0ul; cc < 4ul; ++cc) {
                                            if (chain_ctl_view[cc] != 0ul &&
                                                !chain_view_set) {
                                                V9X_D3D_VIEWPORT_DESC2 cv;

                                                v9x_zero(&cv, sizeof(cv));
                                                cv.dwSize = sizeof(cv);
                                                cv.dwWidth =
                                                    chain_desc.dwWidth;
                                                cv.dwHeight =
                                                    chain_desc.dwHeight;
                                                cv.dvClipX = -1.0f;
                                                cv.dvClipY = 1.0f;
                                                cv.dvClipWidth = 2.0f;
                                                cv.dvClipHeight = 2.0f;
                                                cv.dvMinZ = 0.0f;
                                                cv.dvMaxZ = 1.0f;
                                                v9x_write_hresult(
                                                    "ChainViewportHr",
                                                    d3d_viewport->vtbl->
                                                        SetViewport2(
                                                            d3d_viewport,
                                                            &cv));
                                                chain_view_set = 1;
                                            }
                                            (void)chain_device->vtbl->
                                                SetRenderState(chain_device,
                                                    V9X_D3DRENDERSTATE_ZENABLE,
                                                    chain_ctl_z[cc]);
                                            (void)v9x_probe_clear_depth(
                                                chain_z);
                                            v9x_fill_surface(backbuffer,
                                                             0x18e318e3ul);
                                            begin_hr = chain_device->vtbl->
                                                BeginScene(chain_device);
                                            if (begin_hr == 0) {
                                                (void)chain_device->vtbl->
                                                    DrawPrimitive(
                                                        chain_device,
                                                        V9X_D3DPT_TRIANGLELIST,
                                                        V9X_D3DVT_TLVERTEX,
                                                        triangle, 3ul, 0ul);
                                                (void)chain_device->vtbl->
                                                    EndScene(chain_device);
                                            }
                                            v9x_write_uint(chain_ctl_key[cc],
                                                v9x_surface_pixel16(
                                                    backbuffer, 16ul, 12ul));
                                        }
                                        /*
                                         * Put the frame back the way the
                                         * sprite cell below needs it: depth
                                         * on, the buffer cleared, and the
                                         * wall drawn once more so the blend
                                         * has something to blend onto and
                                         * something to be in front of.
                                         */
                                        (void)chain_device->vtbl->
                                            SetRenderState(chain_device,
                                                V9X_D3DRENDERSTATE_ZENABLE,
                                                1ul);
                                        (void)v9x_probe_clear_depth(chain_z);
                                        v9x_fill_surface(backbuffer,
                                                         0x18e318e3ul);
                                        begin_hr = chain_device->vtbl->
                                            BeginScene(chain_device);
                                        if (begin_hr == 0) {
                                            (void)chain_device->vtbl->
                                                DrawPrimitive(chain_device,
                                                    V9X_D3DPT_TRIANGLELIST,
                                                    V9X_D3DVT_TLVERTEX,
                                                    triangle, 3ul, 0ul);
                                            (void)chain_device->vtbl->
                                                EndScene(chain_device);
                                        }
                                        v9x_write_uint("ChainWallUnderRaw",
                                            v9x_surface_pixel16(backbuffer,
                                                                16ul, 12ul));
                                    }

                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                        chain_src_handle);
                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                        V9X_D3DTBLEND_MODULATE);
                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_SRCBLEND,
                                        V9X_D3DBLEND_SRCALPHA);
                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_DESTBLEND,
                                        V9X_D3DBLEND_INVSRCALPHA);
                                    (void)chain_device->vtbl->SetRenderState(
                                        chain_device,
                                        V9X_D3DRENDERSTATE_ALPHABLENDENABLE,
                                        1ul);
                                    /* In front of the wall, so the blend has
                                     * a depth test to pass rather than a tie
                                     * to lose. */
                                    triangle[0].sz = V9X_PROBE_SZ_SPRITE;
                                    triangle[1].sz = V9X_PROBE_SZ_SPRITE;
                                    triangle[2].sz = V9X_PROBE_SZ_SPRITE;
                                    /*
                                     * This one draw, bracketed on its own.
                                     *
                                     * With the depth buffer cleared and the
                                     * wall in front of nothing, this rung's
                                     * wall lands and its blend still does
                                     * not, while the Solo_* rung's blend -
                                     * same kind of texture, same back buffer,
                                     * same pitch - lands. So the question is
                                     * no longer about depth: it is whether
                                     * the driver saw an alpha-blended
                                     * textured draw here at all, and the
                                     * counters that say so are per draw, not
                                     * per rung.
                                     */
                                    if (chain_counts_ok) {
                                        (void)v9x_probe_counts(
                                            &chain_sprite_before);
                                    }
                                    v9x_write_stage("ChainStage", 14ul);
                                    begin_hr = chain_device->vtbl->BeginScene(
                                        chain_device);
                                    if (begin_hr == 0) {
                                        HRESULT c_hr =
                                            chain_device->vtbl->DrawPrimitive(
                                                chain_device,
                                                V9X_D3DPT_TRIANGLELIST,
                                                V9X_D3DVT_TLVERTEX, triangle,
                                                3ul, 0ul);
                                        end_hr = chain_device->vtbl->EndScene(
                                            chain_device);
                                        if (end_hr != 0) c_hr = end_hr;
                                        if (c_hr != 0) chain_draw_hr = c_hr;
                                    }
                                    if (chain_counts_ok &&
                                        v9x_probe_counts(
                                            &chain_sprite_after)) {
                                        v9x_write_uint("ChainSpriteDraws",
                                            chain_sprite_after.
                                                render_primitive_calls -
                                            chain_sprite_before.
                                                render_primitive_calls);
                                        v9x_write_uint("ChainSpriteAlpha",
                                            chain_sprite_after.
                                                texture_alpha_draws -
                                            chain_sprite_before.
                                                texture_alpha_draws);
                                        v9x_probe_write_deltas("ChainSprite",
                                            &chain_sprite_before,
                                            &chain_sprite_after);
                                    }
                                    v9x_write_stage("ChainStage", 15ul);
                                    for (ci2 = 0ul; ci2 < 7ul; ++ci2) {
                                        chain_raw[ci2] = v9x_surface_pixel16(
                                            backbuffer, chain_x[ci2], 12ul);
                                        v9x_write_uint(chain_keys[ci2],
                                                       chain_raw[ci2]);
                                    }
                                    /*
                                     * Where did it go? Three places it could
                                     * be if it is not on the back buffer: the
                                     * front of the same chain, the offscreen
                                     * target the device had before, or
                                     * nowhere. Reading all three is what tells
                                     * "the driver drew somewhere else" from
                                     * "the driver drew nothing".
                                     */
                                    v9x_write_uint("ChainFrontRaw",
                                        v9x_surface_pixel16(primary,
                                                            16ul, 12ul));
                                    v9x_write_uint("ChainOffscreenRaw",
                                        v9x_surface_pixel16(d3d_target,
                                                            16ul, 12ul));
                                    /*
                                     * Read after the draws rather than
                                     * straight after the switch, so the
                                     * target the engine reports is the one it
                                     * drew with: v9x_d3d_refresh_target
                                     * reprograms DEST_BASE per draw, and a
                                     * value read before any draw would be the
                                     * switch's intent rather than its effect.
                                     */
                                    if (chain_counts_ok) {
                                        chain_counts_ok = v9x_probe_counts(
                                            &chain_counts_after);
                                    }
                                    if (chain_counts_ok) {
                                        v9x_write_uint("ChainSetTargetCalls",
                                            chain_counts_after.
                                                set_render_target_calls -
                                            chain_counts_before.
                                                set_render_target_calls);
                                        v9x_write_uint("ChainDepthOffered",
                                            chain_counts_after.depth_offered -
                                            chain_counts_before.
                                                depth_offered);
                                        v9x_write_uint("ChainDepthAccepted",
                                            chain_counts_after.
                                                depth_accepted -
                                            chain_counts_before.
                                                depth_accepted);
                                        v9x_write_uint("ChainCtxCreates",
                                            chain_counts_after.
                                                context_creates -
                                            chain_counts_before.
                                                context_creates);
                                        v9x_write_uint("ChainCtxDestroys",
                                            chain_counts_after.
                                                context_destroys -
                                            chain_counts_before.
                                                context_destroys);
                                        /* Whether the runtime re-created its
                                         * textures for the rebuilt context,
                                         * or left the driver's records
                                         * dropped and the application's
                                         * handles pointing at nothing. */
                                        v9x_write_uint("ChainTexCreates",
                                            chain_counts_after.
                                                texture_creates -
                                            chain_counts_before.
                                                texture_creates);
                                        v9x_write_uint("ChainTexDestroys",
                                            chain_counts_after.
                                                texture_destroys -
                                            chain_counts_before.
                                                texture_destroys);
                                        v9x_write_uint("ChainDrawCalls",
                                            chain_counts_after.
                                                render_primitive_calls -
                                            chain_counts_before.
                                                render_primitive_calls);
                                        v9x_write_uint("ChainTargetOffsetPost",
                                            chain_counts_after.target_offset);
                                        v9x_write_uint("ChainTargetPitchPost",
                                            chain_counts_after.target_pitch);
                                        v9x_probe_write_deltas("Chain",
                                            &chain_counts_before,
                                            &chain_counts_after);
                                    }
                                }
                                v9x_write_hresult("ChainHr", chain_draw_hr);
                                /* Back to the offscreen target, or every rung
                                 * after this one measures the chain without
                                 * saying so. */
                                v9x_write_stage("ChainStage", 16ul);
                                if (chain_hr == 0) {
                                    v9x_write_hresult("ChainRestoreHr",
                                        d3d_device->vtbl->SetRenderTarget(
                                            d3d_device, d3d_target, 0ul));
                                }
                                v9x_write_stage("ChainStage", 18ul);
                                if (chain_z != 0) {
                                    (void)backbuffer->vtbl->
                                        DeleteAttachedSurface(backbuffer, 0ul,
                                                              chain_z);
                                    chain_z->vtbl->Release(chain_z);
                                }
                                v9x_write_stage("ChainStage", 19ul);
                            }

                            /*
                             * A TEXTURE THE RUNTIME PUT IN SYSTEM MEMORY.
                             *
                             * The software engine has always refused one,
                             * because it reaches a texture through the
                             * framebuffer aperture, and that refusal is what
                             * makes every textured pixel read its texels
                             * across the PCI bus. [Velocity9x] D3DSoftSysMem
                             * lifts it; this cell is the pixel that says
                             * whether the second addressing arm works.
                             *
                             * Asked for explicitly with DDSCAPS_SYSTEMMEMORY
                             * rather than left to the runtime's preference,
                             * because the question is whether the *driver*
                             * can sample one, not which placement DirectDraw
                             * favours. The expected readings are opposite by
                             * design: with the setting off the texel must not
                             * appear and the driver must count a refusal;
                             * with it on the texel must appear and nothing
                             * must be refused.
                             */
                            {
                                struct v9x_dds *sys_surf = 0;
                                struct v9x_d3d_texture2 *sys_tex = 0;
                                DWORD sys_handle = 0ul;
                                V9X_PROBE_COUNTS sys_before;
                                V9X_PROBE_COUNTS sys_after;
                                int sys_counts_ok;
                                HRESULT sys_hr;

                                v9x_zero(&desc, sizeof(desc));
                                desc.dwSize = sizeof(desc);
                                desc.dwFlags = V9X_DDSD_CAPS |
                                               V9X_DDSD_WIDTH |
                                               V9X_DDSD_HEIGHT |
                                               V9X_DDSD_PIXELFORMAT;
                                desc.dwWidth = 64ul;
                                desc.dwHeight = 64ul;
                                desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE |
                                                      V9X_DDSCAPS_SYSTEMMEMORY;
                                desc.ddpfPixelFormat.dwSize =
                                    sizeof(V9X_DDPIXELFORMAT);
                                desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                                desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                                desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                                desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                                desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                                desc.ddpfPixelFormat.dwRGBAlphaBitMask =
                                    0x00008000ul;
                                sys_hr = ddraw->vtbl->CreateSurface(
                                    ddraw, &desc, &sys_surf, 0);
                                v9x_write_hresult("SysMemTexCreateHr", sys_hr);

                                if (sys_hr == 0) {
                                    v9x_fill_surface(sys_surf, 0x83e083e0ul);
                                    sys_hr = sys_surf->vtbl->QueryInterface(
                                        sys_surf, &v9x_iid_d3d_texture2,
                                        (void **)&sys_tex);
                                }
                                if (sys_hr == 0) {
                                    sys_hr = sys_tex->vtbl->GetHandle(
                                        sys_tex, d3d_device, &sys_handle);
                                    v9x_write_hresult("SysMemTexHandleHr",
                                                      sys_hr);
                                }
                                if (sys_hr == 0) {
                                    v9x_probe_reset_state(d3d_device,
                                                          triangle);
                                    triangle[0].tu = 0.5f;
                                    triangle[0].tv = 0.5f;
                                    triangle[1].tu = 0.5f;
                                    triangle[1].tv = 0.5f;
                                    triangle[2].tu = 0.5f;
                                    triangle[2].tv = 0.5f;
                                    v9x_fill_surface(d3d_target, 0x18e318e3ul);
                                    (void)d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                        sys_handle);
                                    (void)d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                        V9X_D3DTBLEND_COPY);
                                    sys_counts_ok =
                                        v9x_probe_counts(&sys_before);
                                    if (d3d_device->vtbl->BeginScene(
                                            d3d_device) == 0) {
                                        sys_hr =
                                            d3d_device->vtbl->DrawPrimitive(
                                                d3d_device,
                                                V9X_D3DPT_TRIANGLELIST,
                                                V9X_D3DVT_TLVERTEX, triangle,
                                                3ul, 0ul);
                                        (void)d3d_device->vtbl->EndScene(
                                            d3d_device);
                                    }
                                    v9x_write_hresult("SysMemTexHr", sys_hr);
                                    v9x_write_uint("SysMemTexRaw",
                                        v9x_surface_pixel16(d3d_target,
                                                            16ul, 12ul));
                                    if (sys_counts_ok &&
                                        v9x_probe_counts(&sys_after)) {
                                        v9x_probe_write_deltas("SysMemTex",
                                            &sys_before, &sys_after);
                                    }
                                }
                                if (sys_tex != 0) {
                                    sys_tex->vtbl->Release(sys_tex);
                                }
                                if (sys_surf != 0) {
                                    sys_surf->vtbl->Release(sys_surf);
                                }
                            }

                            /*
                             * A TEXTURE THAT NAMES NO PIXEL FORMAT.
                             *
                             * Every other texture cell in this probe passes
                             * DDSD_PIXELFORMAT, because the question they
                             * were written to ask is which formats the
                             * driver accepts. That is not how an application
                             * ordinarily creates one: it asks for a texture
                             * and takes what the runtime gives, which is the
                             * display's format, and DirectDraw then does not
                             * set DDRAWISURF_HASPIXELFORMAT on it because
                             * the surface does not differ from the primary.
                             *
                             * The driver refused every such texture until
                             * 2026-09-11, reading the absent flag as an
                             * unknown format - so Final Reality's Robots
                             * scene drew entirely untextured while every
                             * call returned success. No cell here could see
                             * it. This is that cell.
                             *
                             * Green over the 0x18E3 fill: green would be the
                             * texel, and anything else means the texture was
                             * not sampled.
                             *
                             * NO VERDICT KEY, DELIBERATELY. This cell does
                             * not yet agree with the application it was
                             * written for. On the Trio64 guest, boot 351,
                             * with the fix in place and Final Reality
                             * rendering the same kind of texture correctly,
                             * the draw here writes nothing at all - both
                             * sampled pixels read back the fill, while
                             * BeginScene and DrawPrimitive return zero and
                             * every refusal counter stays at zero. The
                             * neighbouring system-memory cell, same
                             * geometry, same target, draws fine in the same
                             * run. Swapping COPY for MODULATE changed
                             * nothing.
                             *
                             * So the readings below are reported and the
                             * judgement is not: what DirectDraw chose for
                             * the surface, and what came back. An Ok key
                             * here would currently claim the driver fails a
                             * case the application demonstrably passes.
                             * Until the disagreement is explained this is an
                             * observation, not a gate
                             * (docs\issues\2026-09-11-every-final-reality-texture-is-refused-for-having-no-pixel-format.md).
                             */
                            {
                                struct v9x_dds *dfmt_surf = 0;
                                struct v9x_d3d_texture2 *dfmt_tex = 0;
                                DWORD dfmt_handle = 0ul;
                                DWORD dfmt_fill;
                                WORD dfmt_raw = 0u;
                                HRESULT dfmt_hr;
                                HRESULT dfmt_begin_hr = 0;

                                v9x_zero(&desc, sizeof(desc));
                                desc.dwSize = sizeof(desc);
                                desc.dwFlags = V9X_DDSD_CAPS |
                                               V9X_DDSD_WIDTH |
                                               V9X_DDSD_HEIGHT;
                                desc.dwWidth = 64ul;
                                desc.dwHeight = 64ul;
                                desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                                dfmt_hr = ddraw->vtbl->CreateSurface(
                                    ddraw, &desc, &dfmt_surf, 0);
                                v9x_write_hresult("DisplayFmtTexCreateHr",
                                                  dfmt_hr);

                                if (dfmt_hr == 0) {
                                    /* Where DirectDraw put it and in which
                                     * format, both of which this cell leaves
                                     * to the runtime on purpose - so the
                                     * report has to say what it chose, or a
                                     * failure here is unreadable. */
                                    V9X_DDSURFACEDESC dfmt_desc;

                                    v9x_zero(&dfmt_desc, sizeof(dfmt_desc));
                                    dfmt_desc.dwSize = sizeof(dfmt_desc);
                                    if (dfmt_surf->vtbl->GetSurfaceDesc(
                                            dfmt_surf, &dfmt_desc) == 0) {
                                        v9x_write_uint("DisplayFmtTexCaps",
                                            dfmt_desc.ddsCaps.dwCaps);
                                        v9x_write_uint("DisplayFmtTexPitch",
                                            (DWORD)dfmt_desc.lPitch);
                                        v9x_write_uint("DisplayFmtTexPfFlags",
                                            dfmt_desc.ddpfPixelFormat.dwFlags);
                                        v9x_write_uint("DisplayFmtTexPfBits",
                                            dfmt_desc.ddpfPixelFormat.
                                                dwRGBBitCount);
                                        v9x_write_uint("DisplayFmtTexPfRed",
                                            dfmt_desc.ddpfPixelFormat.
                                                dwRBitMask);
                                    }

                                    dfmt_fill = target_layout.valid != 0ul
                                        ? (DWORD)v9x_layout_pack(
                                              &target_layout, 0ul, 255ul, 0ul)
                                        : 0x03e0ul;
                                    dfmt_fill |= dfmt_fill << 16;
                                    v9x_fill_surface(dfmt_surf, dfmt_fill);
                                    /* Read the texel back before drawing it.
                                     * v9x_fill_surface returns nothing and
                                     * gives up silently on a failed Lock, so
                                     * without this a texture that was never
                                     * filled and a texture that was never
                                     * sampled produce the same key. */
                                    v9x_write_uint("DisplayFmtTexTexelRaw",
                                        v9x_surface_pixel16(dfmt_surf,
                                                            8ul, 8ul));
                                    dfmt_hr =
                                        dfmt_surf->vtbl->QueryInterface(
                                            dfmt_surf,
                                            &v9x_iid_d3d_texture2,
                                            (void **)&dfmt_tex);
                                }
                                if (dfmt_hr == 0) {
                                    dfmt_hr = dfmt_tex->vtbl->GetHandle(
                                        dfmt_tex, d3d_device, &dfmt_handle);
                                    v9x_write_hresult("DisplayFmtTexHandleHr",
                                                      dfmt_hr);
                                }
                                if (dfmt_hr == 0) {
                                    v9x_probe_reset_state(d3d_device,
                                                          triangle);
                                    triangle[0].tu = 0.5f;
                                    triangle[0].tv = 0.5f;
                                    triangle[1].tu = 0.5f;
                                    triangle[1].tv = 0.5f;
                                    triangle[2].tu = 0.5f;
                                    triangle[2].tv = 0.5f;
                                    v9x_fill_surface(d3d_target, 0x18e318e3ul);
                                    (void)d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                        dfmt_handle);
                                    /* MODULATE against the white vertices
                                     * reset_state leaves, not COPY: this
                                     * cell is modelled on what an
                                     * application does, and white times the
                                     * texel is the texel either way. */
                                    (void)d3d_device->vtbl->SetRenderState(
                                        d3d_device,
                                        V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                        V9X_D3DTBLEND_MODULATE);
                                    /* Reported separately. A failed
                                     * BeginScene skips the draw without
                                     * touching dfmt_hr, which would leave
                                     * the cell claiming success for a draw
                                     * that never happened. */
                                    dfmt_begin_hr =
                                        d3d_device->vtbl->BeginScene(
                                            d3d_device);
                                    v9x_write_hresult("DisplayFmtTexBeginHr",
                                                      dfmt_begin_hr);
                                    if (dfmt_begin_hr == 0) {
                                        dfmt_hr =
                                            d3d_device->vtbl->DrawPrimitive(
                                                d3d_device,
                                                V9X_D3DPT_TRIANGLELIST,
                                                V9X_D3DVT_TLVERTEX, triangle,
                                                3ul, 0ul);
                                        (void)d3d_device->vtbl->EndScene(
                                            d3d_device);
                                    } else {
                                        dfmt_hr = dfmt_begin_hr;
                                    }
                                    /* The corner the triangle certainly
                                     * covers as well as the sample point, so
                                     * a geometry miss and an unsampled
                                     * texture are different readings. */
                                    dfmt_raw = v9x_surface_pixel16(
                                        d3d_target, 16ul, 12ul);
                                    v9x_write_uint("DisplayFmtTexNearRaw",
                                        v9x_surface_pixel16(d3d_target,
                                                            6ul, 6ul));
                                    v9x_write_hresult("DisplayFmtTexHr",
                                                      dfmt_hr);
                                }
                                v9x_write_uint("DisplayFmtTexRaw", dfmt_raw);
                                if (dfmt_tex != 0) {
                                    dfmt_tex->vtbl->Release(dfmt_tex);
                                }
                                if (dfmt_surf != 0) {
                                    dfmt_surf->vtbl->Release(dfmt_surf);
                                }
                            }

                            if (ramp_src_tex != 0) {
                                ramp_src_tex->vtbl->Release(ramp_src_tex);
                            }
                            if (ramp_dst_tex != 0) {
                                ramp_dst_tex->vtbl->Release(ramp_dst_tex);
                            }

                            if (ramp_src_surf != 0) {
                                ramp_src_surf->vtbl->Release(ramp_src_surf);
                            }

                            if (ramp_dst_surf != 0) {
                                ramp_dst_surf->vtbl->Release(ramp_dst_surf);
                            }
                        }

                        (void)d3d_device->vtbl->SetRenderState(
                            d3d_device, V9X_D3DRENDERSTATE_ZENABLE, 0ul);
                    }
                    if (z_surface != 0) {
                        z_surface->vtbl->Release(z_surface);
                    }
                }

                if (d3d_viewport != 0) {
                    d3d_device->vtbl->DeleteViewport(d3d_device,
                                                     d3d_viewport);
                    d3d_viewport->vtbl->Release(d3d_viewport);
                    d3d_viewport = 0;
                }
                if (texture2 != 0) {
                    texture2->vtbl->Release(texture2);
                    texture2 = 0;
                }
                if (texture != 0) {
                    texture->vtbl->Release(texture);
                    texture = 0;
                }
                if (texture_surface2 != 0) {
                    if (texture_mip_level != 0) {
                        texture_mip_level->vtbl->Release(texture_mip_level);
                        texture_mip_level = 0;
                    }
                    texture_surface2->vtbl->Release(texture_surface2);
                    texture_surface2 = 0;
                }
                if (texture_surface != 0) {
                    texture_surface->vtbl->Release(texture_surface);
                    texture_surface = 0;
                }
                d3d_device->vtbl->Release(d3d_device);
                d3d_device = 0;
                v9x_write_uint("D3DContextCycleOk", 1ul);

                /*
                 * THE CHAIN, WITH NOTHING ELSE ALIVE.
                 *
                 * Two attempts to draw on the primary chain's back buffer have
                 * failed in two different ways, and both had a second Direct3D
                 * device alive at the time. Pointing the existing device at it
                 * with SetRenderTarget succeeds and is ignored - the draw lands
                 * on the previous target
                 * (docs\issues\2026-09-05-setrendertarget-is-accepted-and-ignored.md).
                 * Making a second device on it accepts every call and draws
                 * nowhere. Neither says whether a device on a chain works,
                 * because both measured "two devices at once" as well.
                 *
                 * This runs where that variable is gone. The offscreen device
                 * has just been released, its viewport and textures with it,
                 * and IDirect3D2 and the chain are still alive - so the device
                 * made here is the only one, which is the arrangement a game
                 * is in. It carries its own everything: Z surface, textures,
                 * viewport, vertices.
                 *
                 * Stage markers throughout, flushed, because the last attempt
                 * at this crashed and the file could not say where.
                 */
                if (backbuffer != 0 && d3d != 0) {
                    static const DWORD solo_x[7] = {
                        12ul, 18ul, 24ul, 30ul, 36ul, 42ul, 48ul };
                    static const char *solo_keys[7] = {
                        "Solo_x12_Raw", "Solo_x18_Raw", "Solo_x24_Raw",
                        "Solo_x30_Raw", "Solo_x36_Raw", "Solo_x42_Raw",
                        "Solo_x48_Raw" };
                    struct v9x_dds *solo_z = 0;
                    struct v9x_dds *solo_wall = 0;
                    struct v9x_dds *solo_sprite = 0;
                    struct v9x_d3d_texture2 *solo_wall_tex = 0;
                    struct v9x_d3d_texture2 *solo_sprite_tex = 0;
                    struct v9x_d3d_device2 *solo_device = 0;
                    struct v9x_d3d_viewport2 *solo_viewport = 0;
                    V9X_D3D_VIEWPORT_DESC2 solo_view;
                    V9X_DDSURFACEDESC solo_back;
                    V9X_D3DTLVERTEX solo_tri[3];
                    DWORD solo_wall_handle = 0ul;
                    DWORD solo_sprite_handle = 0ul;
                    V9X_PROBE_COUNTS solo_counts_before;
                    V9X_PROBE_COUNTS solo_counts_after;
                    HRESULT solo_hr;
                    HRESULT solo_draw_hr = 0;
                    DWORD si3;

                    v9x_write_stage("SoloStage", 1ul);
                    v9x_zero(&solo_back, sizeof(solo_back));
                    solo_back.dwSize = sizeof(solo_back);
                    solo_hr = backbuffer->vtbl->GetSurfaceDesc(backbuffer,
                                                               &solo_back);
                    if (solo_hr == 0) {
                        V9X_DDSURFACEDESC solo_lock;

                        v9x_write_uint("SoloBackW", solo_back.dwWidth);
                        v9x_write_uint("SoloBackH", solo_back.dwHeight);
                        /*
                         * The back buffer's own address and pitch, by Lock -
                         * the desc of a video-memory surface carries
                         * lpSurface = 0 until it is locked. These are what
                         * D3dTargetOffset and D3dTargetPitch have to agree
                         * with: the driver publishes what it programmed into
                         * DEST_BASE and the stride register, and if a blend
                         * onto this surface draws nothing, the first question
                         * is whether the engine was pointed at it at all.
                         */
                        v9x_zero(&solo_lock, sizeof(solo_lock));
                        solo_lock.dwSize = sizeof(solo_lock);
                        if (backbuffer->vtbl->Lock(backbuffer, 0, &solo_lock,
                                                   V9X_DDLOCK_WAIT, 0) == 0) {
                            v9x_write_uint("SoloBackAddr",
                                           (DWORD)solo_lock.lpSurface);
                            v9x_write_uint("SoloBackPitch",
                                           (DWORD)solo_lock.lPitch);
                            backbuffer->vtbl->Unlock(backbuffer, 0);
                        }
                        v9x_write_stage("SoloStage", 2ul);
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                       V9X_DDSD_HEIGHT |
                                       V9X_DDSD_ZBUFFERBITDEPTH;
                        desc.dwWidth = solo_back.dwWidth;
                        desc.dwHeight = solo_back.dwHeight;
                        desc.dwMipMapCount = 16ul;   /* dwZBufferBitDepth */
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_ZBUFFER |
                                              V9X_DDSCAPS_VIDEOMEMORY;
                        solo_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                             &solo_z, 0);
                        v9x_write_hresult("SoloZHr", solo_hr);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 3ul);
                        solo_hr = backbuffer->vtbl->AddAttachedSurface(
                            backbuffer, solo_z);
                        v9x_write_hresult("SoloAttachHr", solo_hr);
                    }
                    if (solo_hr == 0) {
                        v9x_write_hresult("SoloZClearHr",
                            v9x_probe_clear_depth(solo_z));
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 4ul);
                        solo_hr = d3d->vtbl->CreateDevice(
                            d3d, &v9x_iid_d3d_hal, backbuffer, &solo_device);
                        v9x_write_hresult("SoloDeviceHr", solo_hr);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 5ul);
                        solo_hr = d3d->vtbl->CreateViewport(
                            d3d, (void **)&solo_viewport, 0);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 6ul);
                        solo_hr = solo_device->vtbl->AddViewport(solo_device,
                                                                 solo_viewport);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 7ul);
                        v9x_zero(&solo_view, sizeof(solo_view));
                        solo_view.dwSize = sizeof(solo_view);
                        solo_view.dwWidth = 64ul;
                        solo_view.dwHeight = 64ul;
                        solo_view.dvClipX = -1.0f;
                        solo_view.dvClipY = 1.0f;
                        solo_view.dvClipWidth = 2.0f;
                        solo_view.dvClipHeight = 2.0f;
                        solo_view.dvMinZ = 0.0f;
                        solo_view.dvMaxZ = 1.0f;
                        solo_hr = solo_viewport->vtbl->SetViewport2(
                            solo_viewport, &solo_view);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 8ul);
                        solo_hr = solo_device->vtbl->SetCurrentViewport(
                            solo_device, solo_viewport);
                    }
                    v9x_write_hresult("SoloViewportHr", solo_hr);
                    /* The wall, opaque green ARGB1555. */
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 9ul);
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                       V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                        desc.dwWidth = 64ul;
                        desc.dwHeight = 64ul;
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                        desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                        desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                        desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                        desc.ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
                        desc.ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
                        desc.ddpfPixelFormat.dwBBitMask = 0x0000001ful;
                        desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x00008000ul;
                        solo_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                             &solo_wall, 0);
                    }
                    /* The sprite, blue ARGB4444 with alpha 0 to 15 across u. */
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 10ul);
                        v9x_fill_surface(solo_wall, 0x83e083e0ul);
                        v9x_zero(&desc, sizeof(desc));
                        desc.dwSize = sizeof(desc);
                        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                                       V9X_DDSD_HEIGHT | V9X_DDSD_PIXELFORMAT;
                        desc.dwWidth = 64ul;
                        desc.dwHeight = 64ul;
                        desc.ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
                        desc.ddpfPixelFormat.dwSize = sizeof(V9X_DDPIXELFORMAT);
                        desc.ddpfPixelFormat.dwFlags = 0x00000041ul;
                        desc.ddpfPixelFormat.dwRGBBitCount = 16ul;
                        desc.ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
                        desc.ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
                        desc.ddpfPixelFormat.dwBBitMask = 0x0000000ful;
                        desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0x0000f000ul;
                        solo_hr = ddraw->vtbl->CreateSurface(ddraw, &desc,
                                                             &solo_sprite, 0);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 11ul);
                        v9x_fill_surface_alpha_ramp(solo_sprite, 0x000fu);
                        solo_hr = solo_wall->vtbl->QueryInterface(
                            solo_wall, &v9x_iid_d3d_texture2,
                            (void **)&solo_wall_tex);
                    }
                    if (solo_hr == 0) {
                        solo_hr = solo_sprite->vtbl->QueryInterface(
                            solo_sprite, &v9x_iid_d3d_texture2,
                            (void **)&solo_sprite_tex);
                    }
                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 12ul);
                        solo_hr = solo_wall_tex->vtbl->GetHandle(
                            solo_wall_tex, solo_device, &solo_wall_handle);
                    }
                    if (solo_hr == 0) {
                        solo_hr = solo_sprite_tex->vtbl->GetHandle(
                            solo_sprite_tex, solo_device, &solo_sprite_handle);
                    }
                    v9x_write_hresult("SoloSetupHr", solo_hr);

                    if (solo_hr == 0) {
                        v9x_write_stage("SoloStage", 13ul);
                        v9x_zero(solo_tri, sizeof(solo_tri));
                        solo_tri[0].sx = 8.25f;  solo_tri[0].sy = 8.25f;
                        solo_tri[0].sz = V9X_PROBE_SZ_WALL;
                        solo_tri[0].rhw = 1.0f;
                        solo_tri[0].color = 0xfffffffful;
                        solo_tri[0].tu = 0.0f;   solo_tri[0].tv = 0.5f;
                        solo_tri[1] = solo_tri[0];
                        solo_tri[1].sx = 55.75f; solo_tri[1].tu = 1.0f;
                        solo_tri[2] = solo_tri[0];
                        solo_tri[2].sy = 55.75f;

                        v9x_probe_reset_state(solo_device, solo_tri);
                        solo_tri[0].tu = 0.0f;   solo_tri[0].tv = 0.5f;
                        solo_tri[1].tu = 1.0f;   solo_tri[1].tv = 0.5f;
                        solo_tri[2].tu = 0.0f;   solo_tri[2].tv = 0.5f;
                        v9x_fill_surface(backbuffer, 0ul);

                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                            solo_wall_handle);
                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                            V9X_D3DTBLEND_COPY);
                        v9x_write_stage("SoloStage", 14ul);
                        begin_hr = solo_device->vtbl->BeginScene(solo_device);
                        if (begin_hr == 0) {
                            solo_draw_hr = solo_device->vtbl->DrawPrimitive(
                                solo_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, solo_tri, 3ul, 0ul);
                            end_hr = solo_device->vtbl->EndScene(solo_device);
                            if (end_hr != 0) solo_draw_hr = end_hr;
                        }
                        v9x_write_stage("SoloStage", 15ul);
                        v9x_write_uint("SoloWallRaw",
                            v9x_surface_pixel16(backbuffer, 16ul, 12ul));

                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                            solo_sprite_handle);
                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                            V9X_D3DTBLEND_MODULATE);
                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_SRCBLEND,
                            V9X_D3DBLEND_SRCALPHA);
                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_DESTBLEND,
                            V9X_D3DBLEND_INVSRCALPHA);
                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                        /* In front of the wall, as in the chain rung. */
                        solo_tri[0].sz = V9X_PROBE_SZ_SPRITE;
                        solo_tri[1].sz = V9X_PROBE_SZ_SPRITE;
                        solo_tri[2].sz = V9X_PROBE_SZ_SPRITE;
                        /* Bracketed like the chain rung's blend, and for its
                         * sake: this one lands, so its counters are what a
                         * working alpha-blended textured draw looks like. */
                        v9x_probe_counts(&solo_counts_before);
                        v9x_write_stage("SoloStage", 16ul);
                        begin_hr = solo_device->vtbl->BeginScene(solo_device);
                        if (begin_hr == 0) {
                            HRESULT s_hr = solo_device->vtbl->DrawPrimitive(
                                solo_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, solo_tri, 3ul, 0ul);
                            end_hr = solo_device->vtbl->EndScene(solo_device);
                            if (end_hr != 0) s_hr = end_hr;
                            if (s_hr != 0) solo_draw_hr = s_hr;
                        }
                        if (v9x_probe_counts(&solo_counts_after)) {
                            v9x_write_uint("SoloSpriteDraws",
                                solo_counts_after.render_primitive_calls -
                                solo_counts_before.render_primitive_calls);
                            v9x_write_uint("SoloSpriteAlpha",
                                solo_counts_after.texture_alpha_draws -
                                solo_counts_before.texture_alpha_draws);
                            v9x_probe_write_deltas("SoloSprite",
                                &solo_counts_before, &solo_counts_after);
                        }
                        v9x_write_stage("SoloStage", 17ul);
                        for (si3 = 0ul; si3 < 7ul; ++si3) {
                            v9x_write_uint(solo_keys[si3],
                                v9x_surface_pixel16(backbuffer,
                                                    solo_x[si3], 12ul));
                        }
                        v9x_write_uint("SoloFrontRaw",
                            v9x_surface_pixel16(primary, 16ul, 12ul));

                        /*
                         * The same blend with no texture at all.
                         *
                         * A textured draw puts the *texture's* pitch in the
                         * low half of DEST_SRC_STRIDE; an untextured one puts
                         * the destination's. If the low half is what a blend
                         * reads the destination back through, then on a
                         * surface whose pitch is not the texture's - which is
                         * every chain back buffer, 1280 against 128 - the
                         * textured blend reads the wrong rows and the
                         * untextured one does not. So this is the
                         * discriminator: if a vertex-alpha blend lands here
                         * and the textured one did not, the low half is
                         * implicated; if neither lands, it is not.
                         */
                        v9x_write_stage("SoloStage", 23ul);
                        (void)solo_device->vtbl->SetRenderState(solo_device,
                            V9X_D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
                        solo_tri[0].color = 0x800000fful;
                        solo_tri[1].color = 0x800000fful;
                        solo_tri[2].color = 0x800000fful;
                        /* Nearer again, because the sprite above wrote its
                         * own depth: at the sprite's own sz this draw would
                         * tie, and LESS loses a tie. */
                        solo_tri[0].sz = V9X_PROBE_SZ_SPRITE / 2.0f;
                        solo_tri[1].sz = V9X_PROBE_SZ_SPRITE / 2.0f;
                        solo_tri[2].sz = V9X_PROBE_SZ_SPRITE / 2.0f;
                        begin_hr = solo_device->vtbl->BeginScene(solo_device);
                        if (begin_hr == 0) {
                            HRESULT v_hr = solo_device->vtbl->DrawPrimitive(
                                solo_device, V9X_D3DPT_TRIANGLELIST,
                                V9X_D3DVT_TLVERTEX, solo_tri, 3ul, 0ul);
                            end_hr = solo_device->vtbl->EndScene(solo_device);
                            if (end_hr != 0) v_hr = end_hr;
                            v9x_write_hresult("SoloVtxHr", v_hr);
                        }
                        v9x_write_uint("SoloVtxRaw",
                            v9x_surface_pixel16(backbuffer, 16ul, 12ul));

                        /*
                         * THE WHOLE CELL AGAIN WITH DEPTH OFF.
                         *
                         * Because the Chain_* rung's two-by-two showed that
                         * an opaque wall onto this same back buffer writes
                         * nothing with depth on and writes with it off, and
                         * the reason applies here in full: attaching a Z
                         * surface turns testing on at D3DCMP_LESS with
                         * writing on, nothing clears it, and every vertex
                         * above has sz = 0. So the wall wrote zero into the
                         * depth buffer and the sprite that followed lost
                         * LESS against it, at every pixel.
                         *
                         * If the blend lands here, "a blend onto the primary
                         * chain draws nothing"
                         * (docs\decisions\2026-09-05-a-blend-onto-the-primary-chain-draws-nothing.md)
                         * is this probe's uncleared depth buffer and not a
                         * driver defect. The fill before each draw keeps the
                         * read honest.
                         */
                        {
                            static const char *solo_noz_keys[7] = {
                                "SoloNoZ_x12_Raw", "SoloNoZ_x18_Raw",
                                "SoloNoZ_x24_Raw", "SoloNoZ_x30_Raw",
                                "SoloNoZ_x36_Raw", "SoloNoZ_x42_Raw",
                                "SoloNoZ_x48_Raw" };

                            v9x_write_stage("SoloStage", 24ul);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device, V9X_D3DRENDERSTATE_ZENABLE, 0ul);
                            solo_tri[0].color = 0xfffffffful;
                            solo_tri[1].color = 0xfffffffful;
                            solo_tri[2].color = 0xfffffffful;
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                solo_wall_handle);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_COPY);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
                            v9x_fill_surface(backbuffer, 0x18e318e3ul);
                            begin_hr = solo_device->vtbl->BeginScene(
                                solo_device);
                            if (begin_hr == 0) {
                                (void)solo_device->vtbl->DrawPrimitive(
                                    solo_device, V9X_D3DPT_TRIANGLELIST,
                                    V9X_D3DVT_TLVERTEX, solo_tri, 3ul, 0ul);
                                (void)solo_device->vtbl->EndScene(
                                    solo_device);
                            }
                            v9x_write_uint("SoloWallNoZRaw",
                                v9x_surface_pixel16(backbuffer, 16ul, 12ul));

                            (void)solo_device->vtbl->SetRenderState(
                                solo_device,
                                V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                                solo_sprite_handle);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device,
                                V9X_D3DRENDERSTATE_TEXTUREMAPBLEND,
                                V9X_D3DTBLEND_MODULATE);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device, V9X_D3DRENDERSTATE_SRCBLEND,
                                V9X_D3DBLEND_SRCALPHA);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device, V9X_D3DRENDERSTATE_DESTBLEND,
                                V9X_D3DBLEND_INVSRCALPHA);
                            (void)solo_device->vtbl->SetRenderState(
                                solo_device,
                                V9X_D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
                            v9x_write_stage("SoloStage", 25ul);
                            begin_hr = solo_device->vtbl->BeginScene(
                                solo_device);
                            if (begin_hr == 0) {
                                HRESULT n_hr = solo_device->vtbl->
                                    DrawPrimitive(solo_device,
                                        V9X_D3DPT_TRIANGLELIST,
                                        V9X_D3DVT_TLVERTEX, solo_tri, 3ul,
                                        0ul);

                                (void)solo_device->vtbl->EndScene(
                                    solo_device);
                                v9x_write_hresult("SoloNoZHr", n_hr);
                            }
                            for (si3 = 0ul; si3 < 7ul; ++si3) {
                                v9x_write_uint(solo_noz_keys[si3],
                                    v9x_surface_pixel16(backbuffer,
                                                        solo_x[si3], 12ul));
                            }
                        }
                    }
                    v9x_write_hresult("SoloHr", solo_draw_hr);

                    v9x_write_stage("SoloStage", 18ul);
                    if (solo_sprite_tex != 0) {
                        solo_sprite_tex->vtbl->Release(solo_sprite_tex);
                    }
                    if (solo_wall_tex != 0) {
                        solo_wall_tex->vtbl->Release(solo_wall_tex);
                    }
                    if (solo_sprite != 0) {
                        solo_sprite->vtbl->Release(solo_sprite);
                    }
                    if (solo_wall != 0) {
                        solo_wall->vtbl->Release(solo_wall);
                    }
                    v9x_write_stage("SoloStage", 19ul);
                    if (solo_viewport != 0) {
                        if (solo_device != 0) {
                            (void)solo_device->vtbl->DeleteViewport(
                                solo_device, solo_viewport);
                        }
                        solo_viewport->vtbl->Release(solo_viewport);
                    }
                    v9x_write_stage("SoloStage", 20ul);
                    if (solo_device != 0) {
                        solo_device->vtbl->Release(solo_device);
                    }
                    v9x_write_stage("SoloStage", 21ul);
                    if (solo_z != 0) {
                        (void)backbuffer->vtbl->DeleteAttachedSurface(
                            backbuffer, 0ul, solo_z);
                        solo_z->vtbl->Release(solo_z);
                    }
                    v9x_write_stage("SoloStage", 22ul);
                }
            } else {
                v9x_write_uint("D3DContextCycleOk", 0ul);
            }
        }
    }

    /*
     * Depth buffering, second design: a private render target, a depth
     * surface attached to it before CreateDevice, and a private device.
     *
     * This is the only route by which this runtime can hand the driver a
     * depth surface. IDirect3DDevice2::SetRenderTarget never reaches
     * V9xD3dSetRenderTarget - the driver's counter for it stays absent across
     * every run, including runs whose pixels are correct - so lpDDSZ in
     * D3DHAL_CONTEXTCREATEDATA, filled at context creation, is what is left.
     * That is why the surface is attached before CreateDevice and not after.
     *
     * Run only under /zprivate, so the driver's depth counters belong
     * unambiguously to this block. It gets its own target rather than sharing
     * d3d_target because a depth surface that failed validation would fail
     * context creation with it, taking every pixel result above down with it
     * for a reason that has nothing to do with what they measure.
     *
     * An earlier attempt at this design reported S_OK from every call and
     * moved none of the driver's counters. It was read as a driver fault. The
     * device-identity report below exists because that reading was never
     * checked: CreateDevice returning S_OK for IID_IDirect3DHALDevice does
     * not establish that the object returned is the HAL.
     *
     * Every vertex carries the same sz. Depth gradients are deliberately
     * untested: 86Box doubles a triangle's start depth but not its per-pixel
     * X gradient (build\reference-vid_s3_virge.c:4261 against :4413), so a
     * sloped test would measure that inconsistency rather than this driver.
     *
     * The ladders are self-initialising - nothing assumes the depth buffer
     * starts at any value, because the driver implements no depth clear.
     */
    if (d3d != 0 && d3d_result.hal_found != 0ul &&
        v9x_has_switch("/zprivate")) {
        struct v9x_dds *z_target = 0;
        struct v9x_dds *z_surface = 0;
        struct v9x_d3d_device2 *z_device = 0;
        struct v9x_d3d_viewport2 *z_viewport = 0;
        HRESULT z_hr;

        v9x_write_uint("D3DZPrivateRun", 1ul);

        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
        desc.dwWidth = 64ul;
        desc.dwHeight = 64ul;
        desc.ddsCaps.dwCaps = V9X_DDSCAPS_3DDEVICE |
                              V9X_DDSCAPS_OFFSCREENPLAIN |
                              V9X_DDSCAPS_VIDEOMEMORY;
        z_hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &z_target, 0);
        v9x_write_hresult("D3DZPTargetHr", z_hr);

        if (z_hr == 0 && z_target != 0) {
            v9x_zero(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH |
                           V9X_DDSD_HEIGHT | V9X_DDSD_ZBUFFERBITDEPTH;
            desc.dwWidth = 64ul;
            desc.dwHeight = 64ul;
            /* The union slot DDSURFACEDESC shares between dwMipMapCount,
             * dwZBufferBitDepth and dwRefreshRate. */
            desc.dwMipMapCount = 16ul;
            desc.ddsCaps.dwCaps = V9X_DDSCAPS_ZBUFFER |
                                  V9X_DDSCAPS_VIDEOMEMORY;
            z_hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &z_surface, 0);
            v9x_write_hresult("D3DZPSurfaceHr", z_hr);
        }

        if (z_hr == 0 && z_surface != 0) {
            /* Where it actually landed. "Created but in system memory" and
             * "not created" must not look the same: the driver refuses a
             * system-memory depth surface. */
            v9x_zero(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            if (z_surface->vtbl->GetSurfaceDesc(z_surface, &desc) == 0) {
                v9x_write_uint("D3DZPSurfacePitch", (DWORD)desc.lPitch);
                v9x_write_uint("D3DZPSurfaceCaps", desc.ddsCaps.dwCaps);
            }
            z_hr = z_target->vtbl->AddAttachedSurface(z_target, z_surface);
            v9x_write_hresult("D3DZPAttachHr", z_hr);
        }

        if (z_hr == 0 && z_target != 0) {
            z_hr = d3d->vtbl->CreateDevice(d3d, &v9x_iid_d3d_hal,
                                           z_target, &z_device);
            v9x_write_hresult("D3DZPDeviceHr", z_hr);
        }

        if (z_hr == 0 && z_device != 0) {
            v9x_report_device("D3DZP", z_device);
        }

        if (z_hr == 0 && z_device != 0) {
            V9X_D3DTLVERTEX z_tri[3];
            V9X_D3D_VIEWPORT_DESC2 z_view;
            DWORD init_raw = 65535ul;
            DWORD reject_raw = 65535ul;
            DWORD accept_raw = 65535ul;
            DWORD update_raw = 65535ul;
            DWORD nowrite_raw = 65535ul;
            DWORD mask_raw = 65535ul;
            HRESULT z_state_hr = 0;
            HRESULT z_draw_hr = 0;
            int ladder_ok;
            int mask_ok;

            z_hr = d3d->vtbl->CreateViewport(d3d, (void **)&z_viewport, 0);
            if (z_hr == 0 && z_viewport != 0) {
                z_hr = z_device->vtbl->AddViewport(z_device, z_viewport);
            }
            if (z_hr == 0) {
                v9x_zero(&z_view, sizeof(z_view));
                z_view.dwSize = sizeof(z_view);
                z_view.dwWidth = 64ul;
                z_view.dwHeight = 64ul;
                z_view.dvClipX = -1.0f;
                z_view.dvClipY = 1.0f;
                z_view.dvClipWidth = 2.0f;
                z_view.dvClipHeight = 2.0f;
                z_view.dvMinZ = 0.0f;
                z_view.dvMaxZ = 1.0f;
                z_hr = z_viewport->vtbl->SetViewport2(z_viewport, &z_view);
            }
            if (z_hr == 0) {
                z_hr = z_device->vtbl->SetCurrentViewport(z_device,
                                                          z_viewport);
            }
            v9x_write_hresult("D3DZPViewportHr", z_hr);

            if (z_hr == 0) {
                z_tri[0].sx = 8.25f;
                z_tri[0].sy = 8.25f;
                z_tri[0].sz = 0.5f;
                z_tri[0].rhw = 1.0f;
                z_tri[0].color = 0xffff0000ul;
                z_tri[0].specular = 0ul;
                z_tri[0].tu = 0.0f;
                z_tri[0].tv = 0.0f;
                z_tri[1] = z_tri[0];
                z_tri[1].sx = 55.75f;
                z_tri[2] = z_tri[0];
                z_tri[2].sy = 55.75f;

                v9x_fill_surface(z_target, 0ul);

                /*
                 * Ladder one: does the comparison work, and does a passing
                 * fragment update the buffer. A distinct colour per rung, so
                 * "unchanged" is proved by the pixel still being the previous
                 * colour rather than merely not being the new one. Rung D
                 * closes the last hole: without it, a buffer that keeps
                 * comparing against A's 0.5 for ever - never taking C's write
                 * - still passes A to C.
                 */
                ladder_ok = v9x_z_step(z_device, z_tri, 0.5f, 0xffff0000ul,
                                       V9X_D3DCMP_ALWAYS, 1ul,
                                       z_target, &init_raw,
                                       &z_state_hr, &z_draw_hr) &&
                            init_raw == (DWORD)expect_red;
                ladder_ok = v9x_z_step(z_device, z_tri, 0.75f, 0xff00ff00ul,
                                       V9X_D3DCMP_LESS, 1ul,
                                       z_target, &reject_raw, 0, 0) &&
                            reject_raw == (DWORD)expect_red && ladder_ok;
                ladder_ok = v9x_z_step(z_device, z_tri, 0.25f, 0xff0000fful,
                                       V9X_D3DCMP_LESS, 1ul,
                                       z_target, &accept_raw, 0, 0) &&
                            accept_raw == (DWORD)expect_blue && ladder_ok;
                ladder_ok = v9x_z_step(z_device, z_tri, 0.5f, 0xfffffffful,
                                       V9X_D3DCMP_LESS, 1ul,
                                       z_target, &update_raw, 0, 0) &&
                            update_raw == (DWORD)expect_blue && ladder_ok;
                v9x_write_hresult("D3DZPStateHr", z_state_hr);
                v9x_write_hresult("D3DZPDrawHr", z_draw_hr);
                v9x_write_uint("D3DZPInitRaw", init_raw);
                v9x_write_uint("D3DZPRejectRaw", reject_raw);
                v9x_write_uint("D3DZPAcceptRaw", accept_raw);
                v9x_write_uint("D3DZPUpdateRaw", update_raw);
                v9x_write_uint("D3DZPCompareOk", ladder_ok ? 1ul : 0ul);

                /*
                 * Ladder two: does a cleared write-enable really suppress the
                 * depth write. Seed 0.25, draw 0.125 with the write masked
                 * off, then draw 0.1875 - which is behind 0.125 but in front
                 * of 0.25, so it is accepted only if the masked draw left the
                 * buffer at 0.25.
                 */
                v9x_fill_surface(z_target, 0ul);
                mask_ok = v9x_z_step(z_device, z_tri, 0.25f, 0xfffffffful,
                                     V9X_D3DCMP_ALWAYS, 1ul,
                                     z_target, &mask_raw, 0, 0) &&
                          mask_raw == (DWORD)expect_white;
                mask_ok = v9x_z_step(z_device, z_tri, 0.125f, 0xff00ff00ul,
                                     V9X_D3DCMP_LESS, 0ul,
                                     z_target, &nowrite_raw, 0, 0) &&
                          nowrite_raw == (DWORD)expect_green && mask_ok;
                mask_ok = v9x_z_step(z_device, z_tri, 0.1875f, 0xffff0000ul,
                                     V9X_D3DCMP_LESS, 1ul,
                                     z_target, &mask_raw, 0, 0) &&
                          mask_raw == (DWORD)expect_red && mask_ok;
                v9x_write_uint("D3DZPNoWriteRaw", nowrite_raw);
                v9x_write_uint("D3DZPMaskRaw", mask_raw);
                v9x_write_uint("D3DZPWriteMaskOk", mask_ok ? 1ul : 0ul);
            }
        }

        /*
         * Teardown only. Nothing above returns early, so Result still reaches
         * COMPLETE whether or not any of this worked.
         */
        if (z_viewport != 0) {
            if (z_device != 0) {
                z_device->vtbl->DeleteViewport(z_device, z_viewport);
            }
            z_viewport->vtbl->Release(z_viewport);
        }
        if (z_device != 0) {
            z_device->vtbl->Release(z_device);
        }
        if (z_surface != 0) {
            z_surface->vtbl->Release(z_surface);
        }
        if (z_target != 0) {
            z_target->vtbl->Release(z_target);
        }
    }

    if (backbuffer != 0) {
        HRESULT fill_done;
        HRESULT fill_can;
        DWORD can_tries;
        DWORD can_started;
        DWORD can_waited;
        HRESULT can_first;

        started = 0ul;
        /*
         * CANBLT asks whether a blit can start now, and WASSTILLDRAWING is a
         * legal answer: the driver may still be running work it was given
         * (here, most likely the clear of the new 640x480 screen; one run
         * in five on the R3E answered busy, docs\decisions\
         * 2026-11-08-mullins-directdraw-on-sdma.md). An application asks
         * again, so the probe does too, for at most V9X_CANBLT_RETRY_MS,
         * and records the first answer and how long the engine took to be
         * free. BltCanHr is the final answer, as before.
         */
        can_started = GetTickCount();
        fill_can = backbuffer->vtbl->GetBltStatus(backbuffer,
                                                  V9X_DDGBS_CANBLT);
        can_first = fill_can;
        can_tries = 1ul;
        while (fill_can == (HRESULT)V9X_DDERR_WASSTILLDRAWING &&
               GetTickCount() - can_started < V9X_CANBLT_RETRY_MS) {
            fill_can = backbuffer->vtbl->GetBltStatus(backbuffer,
                                                      V9X_DDGBS_CANBLT);
            ++can_tries;
        }
        /* Measured before any report write: those flush to disk. */
        can_waited = GetTickCount() - can_started;
        v9x_write_hresult("BltCanFirstHr", can_first);
        v9x_write_hresult("BltCanHr", fill_can);
        v9x_write_uint("BltCanTries", can_tries);
        v9x_write_uint("BltCanWaitMs", can_waited);
        if (v9x_has_switch("/status-only")) {
            if (d3d_target != 0) {
                d3d_target->vtbl->Release(d3d_target);
            }
            if (d3d != 0) {
                d3d->vtbl->Release(d3d);
            }
            backbuffer->vtbl->Release(backbuffer);
            primary->vtbl->Release(primary);
            ddraw->vtbl->RestoreDisplayMode(ddraw);
            ddraw->vtbl->SetCooperativeLevel(ddraw, window,
                                              V9X_DDSCL_NORMAL);
            ddraw->vtbl->Release(ddraw);
            DestroyWindow(window);
            v9x_write_result("STATUS-ONLY");
            ExitProcess(fill_can == 0 ? 0u : 2u);
        }
        if (fill_can == 0) {
            hr = v9x_hardware_fill(backbuffer, 0x000007e0ul, &started,
                                   &fill_done);
        } else {
            hr = fill_can;
            fill_done = fill_can;
        }
        v9x_write_hresult("BltFillHr", hr);
        v9x_write_hresult("BltFillDoneHr", fill_done);
        v9x_write_uint("BltFillMs", started);
        v9x_write_uint("BltFillPixelOk",
                       hr == 0 && fill_done == 0 &&
                       v9x_surface_pixel16_equals(backbuffer, 100ul, 100ul,
                                                  0x07e0u) ? 1ul : 0ul);

        /* Raw surface write cost, then the flip itself. */
        v9x_write_uint("BackFillMs", v9x_time_surface_fill(backbuffer));
        v9x_write_uint("PrimaryFillMs", v9x_time_surface_fill(primary));

        do {
            hr = primary->vtbl->Flip(primary, 0, V9X_DDFLIP_WAIT);
        } while (hr == (HRESULT)V9X_DDERR_WASSTILLDRAWING);
        v9x_write_hresult("FlipHr", hr);
        if (hr == 0) {
            started = v9x_time();
            for (index = 0; index < 20; ++index) {
                DWORD flip_started = v9x_time();

                do {
                    hr = primary->vtbl->Flip(primary, 0, V9X_DDFLIP_WAIT);
                } while (hr == (HRESULT)V9X_DDERR_WASSTILLDRAWING);
                elapsed = v9x_time() - flip_started;
                if (elapsed > flip_max) {
                    flip_max = elapsed;
                }
            }
            flip_total = v9x_time() - started;
            v9x_write_uint("Flip20Ms", flip_total);
            v9x_write_uint("FlipMaxMs", flip_max);

            /* Flip correctness: fill the backbuffer with a known color,
             * flip, and read the visible screen back through GDI. Two
             * rounds with different colors catch a flip that never moves
             * the display as well as one stuck on a single page. */
            {
                HDC screen;
                COLORREF seen_red;
                COLORREF seen_blue;
                int pixel_ok;
                /* /hold pauses on each verification color so the emulated
                 * scanout can be captured from the host: GDI readback only
                 * sees the fixed GDI page once real flips are in play. */
                int hold = v9x_has_switch("/hold");

                v9x_fill_surface(backbuffer, 0xf800f800ul);
                do {
                    hr = primary->vtbl->Flip(primary, 0, V9X_DDFLIP_WAIT);
                } while (hr == (HRESULT)V9X_DDERR_WASSTILLDRAWING);
                if (hold) {
                    Sleep(5000);
                }
                screen = GetDC(0);
                seen_red = GetPixel(screen, 100, 100);
                ReleaseDC(0, screen);

                v9x_fill_surface(backbuffer, 0x001f001ful);
                do {
                    hr = primary->vtbl->Flip(primary, 0, V9X_DDFLIP_WAIT);
                } while (hr == (HRESULT)V9X_DDERR_WASSTILLDRAWING);
                if (hold) {
                    Sleep(5000);
                }
                screen = GetDC(0);
                seen_blue = GetPixel(screen, 100, 100);
                ReleaseDC(0, screen);

                pixel_ok = seen_red != CLR_INVALID &&
                           seen_blue != CLR_INVALID &&
                           GetRValue(seen_red) > 0xc0u &&
                           GetGValue(seen_red) < 0x40u &&
                           GetBValue(seen_red) < 0x40u &&
                           GetBValue(seen_blue) > 0xc0u &&
                           GetRValue(seen_blue) < 0x40u &&
                           GetGValue(seen_blue) < 0x40u;
                v9x_write_uint("FlipPixelOk", pixel_ok ? 1u : 0u);
            }

            /*
             * /reuse: does the panel still show a buffer after the driver
             * says its flip is done?
             *
             * The front is painted red and the back blue, each with a white
             * row marker every 32nd row so a wrong stride shows as a slant
             * or a stretch, and the two surfaces' addresses and pitches are
             * reported first. Then, for each delay in turn: flip, wait until
             * GetFlipStatus says the flip is done, wait the delay, and paint
             * the RETIRED buffer - the one just flipped away from, which the
             * driver says is off screen - solid green; hold, repaint its
             * colour, flip back. Green on the panel, seen by eye or camera,
             * is the display fetching a buffer the driver has released:
             * premature reuse or an overlapping scanout, and the smallest
             * delay at which it stops is the latch delay in frames. Memory
             * readback cannot answer this; only the panel can.
             */
            if (v9x_has_switch("/reuse")) {
                static const DWORD delays_ms[4] = { 0ul, 17ul, 34ul, 100ul };
                static const DWORD red = 0xf800f800ul;
                static const DWORD blue = 0x001f001ful;
                static const DWORD green = 0x07e007e0ul;
                DWORD stage;
                DWORD cycle;
                DWORD done_ms_max = 0ul;
                char key[32];

                v9x_write_reuse_surface("ReuseFront", primary);
                v9x_write_reuse_surface("ReuseBack", backbuffer);
                v9x_fill_surface_marked(primary, red);
                v9x_fill_surface_marked(backbuffer, blue);
                Sleep(2000);

                /*
                 * Every stage records what actually happened (review R5): a
                 * Flip that returned an error, a completion that timed out
                 * or errored, a green fill that failed, and the measured
                 * time from reported completion to the first green pixel -
                 * a requested delay of zero is not a write at zero. A stage
                 * with any failure is marked inconclusive; a clean-looking
                 * panel then proves nothing.
                 */
                for (stage = 0ul; stage < 4ul; ++stage) {
                    DWORD retired_colour = red;
                    DWORD flips_ok = 0ul;
                    DWORD flip_errors = 0ul;
                    DWORD done_ok = 0ul;
                    DWORD done_timeouts = 0ul;
                    DWORD done_errors = 0ul;
                    DWORD green_ok = 0ul;
                    DWORD green_errors = 0ul;
                    DWORD write_ms_min = 0xfffffffful;
                    DWORD write_ms_max = 0ul;
                    char prefix[12];

                    prefix[0] = 'R'; prefix[1] = 'e'; prefix[2] = 'u';
                    prefix[3] = 's'; prefix[4] = 'e'; prefix[5] = 'S';
                    prefix[6] = (char)('0' + stage); prefix[7] = '\0';

                    for (cycle = 0ul; cycle < 30ul; ++cycle) {
                        DWORD flipped_at;
                        DWORD called_at = v9x_time();
                        DWORD done_at;
                        DWORD first_write = 0ul;
                        HRESULT status;

                        do {
                            hr = primary->vtbl->Flip(primary, 0,
                                                     V9X_DDFLIP_WAIT);
                        } while (hr == (HRESULT)V9X_DDERR_WASSTILLDRAWING &&
                                 v9x_time() - called_at < 2000ul);
                        if (hr != 0) {
                            ++flip_errors;
                            continue;
                        }
                        ++flips_ok;
                        flipped_at = v9x_time();
                        do {
                            status = primary->vtbl->GetFlipStatus(
                                primary, V9X_DDGFS_ISFLIPDONE);
                        } while (status == (HRESULT)V9X_DDERR_WASSTILLDRAWING &&
                                 v9x_time() - flipped_at < 500ul);
                        done_at = v9x_time();
                        if (status == (HRESULT)V9X_DDERR_WASSTILLDRAWING) {
                            ++done_timeouts;
                            continue;
                        }
                        if (status != 0) {
                            ++done_errors;
                            continue;
                        }
                        ++done_ok;
                        if (done_at - flipped_at > done_ms_max) {
                            done_ms_max = done_at - flipped_at;
                        }
                        if (delays_ms[stage] != 0ul) {
                            Sleep(delays_ms[stage]);
                        }
                        /* The retired buffer is now the back buffer. */
                        if (v9x_fill_surface_timed(backbuffer, green,
                                                   &first_write) == 0) {
                            DWORD lag = first_write - done_at;

                            ++green_ok;
                            if (lag < write_ms_min) { write_ms_min = lag; }
                            if (lag > write_ms_max) { write_ms_max = lag; }
                        } else {
                            ++green_errors;
                        }
                        Sleep(50);
                        if (v9x_fill_surface_marked(backbuffer,
                                                    retired_colour) != 0) {
                            ++green_errors;
                        }
                        retired_colour = retired_colour == red ? blue : red;
                    }
                    v9x_compose_key(key, prefix, "DelayMs");
                    v9x_write_uint(key, delays_ms[stage]);
                    v9x_compose_key(key, prefix, "FlipsOk");
                    v9x_write_uint(key, flips_ok);
                    v9x_compose_key(key, prefix, "FlipErrors");
                    v9x_write_uint(key, flip_errors);
                    v9x_compose_key(key, prefix, "DoneOk");
                    v9x_write_uint(key, done_ok);
                    v9x_compose_key(key, prefix, "DoneTimeouts");
                    v9x_write_uint(key, done_timeouts);
                    v9x_compose_key(key, prefix, "DoneErrors");
                    v9x_write_uint(key, done_errors);
                    v9x_compose_key(key, prefix, "GreenOk");
                    v9x_write_uint(key, green_ok);
                    v9x_compose_key(key, prefix, "GreenErrors");
                    v9x_write_uint(key, green_errors);
                    v9x_compose_key(key, prefix, "WriteMsMin");
                    v9x_write_uint(key, green_ok != 0ul ? write_ms_min : 0ul);
                    v9x_compose_key(key, prefix, "WriteMsMax");
                    v9x_write_uint(key, write_ms_max);
                    v9x_compose_key(key, prefix, "Conclusive");
                    v9x_write_uint(key, (flip_errors == 0ul &&
                                         done_timeouts == 0ul &&
                                         done_errors == 0ul &&
                                         green_errors == 0ul &&
                                         green_ok == 30ul) ? 1ul : 0ul);
                    Sleep(1500);
                }
                v9x_write_uint("ReuseDoneMsMax", done_ms_max);
            }
        }
    }

    /* Stage-surface availability, mirroring the game's fallback ladder. */
    v9x_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
    desc.dwWidth = 640ul;
    desc.dwHeight = 480ul;
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_OFFSCREENPLAIN |
                          V9X_DDSCAPS_VIDEOMEMORY;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &stage, 0);
    v9x_write_hresult("VideoStageHr", hr);
    if (hr == 0 && stage != 0) {
        stage->vtbl->Release(stage);
        stage = 0;
    }
    desc.ddsCaps.dwCaps = V9X_DDSCAPS_OFFSCREENPLAIN |
                          V9X_DDSCAPS_SYSTEMMEMORY;
    hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &stage, 0);
    v9x_write_hresult("SystemStageHr", hr);
    if (hr == 0 && stage != 0) {
        stage->vtbl->Release(stage);
        stage = 0;
    }

    /*
     * Source-copy blit. The driver advertises ROP3 SRCCOPY because the Win9x
     * runtime refuses a DDCAPS_BLT HAL without it, but implements only solid
     * colour fills, so this blit must be declined by the HAL and completed by
     * the HEL. The pixel check proves the fallback is correct, and pairing it
     * with the HAL's BltEngine counter proves the driver did not execute it.
     */
    if (backbuffer != 0) {
        v9x_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = V9X_DDSD_CAPS | V9X_DDSD_WIDTH | V9X_DDSD_HEIGHT;
        desc.dwWidth = 64ul;
        desc.dwHeight = 64ul;
        desc.ddsCaps.dwCaps = V9X_DDSCAPS_OFFSCREENPLAIN |
                              V9X_DDSCAPS_VIDEOMEMORY;
        hr = ddraw->vtbl->CreateSurface(ddraw, &desc, &stage, 0);
        v9x_write_hresult("SrcCopySurfaceHr", hr);
        if (hr == 0 && stage != 0) {
            RECT source_rect;
            RECT destination_rect;
            V9X_DDCOLORKEY source_key;
            V9X_DDBLTFX key_fill;

            v9x_fill_surface(stage, 0x001f001ful);
            v9x_fill_surface(backbuffer, 0xf800f800ul);
            source_rect.left = 0;
            source_rect.top = 0;
            source_rect.right = 64;
            source_rect.bottom = 64;
            destination_rect.left = 32;
            destination_rect.top = 32;
            destination_rect.right = 96;
            destination_rect.bottom = 96;
            hr = backbuffer->vtbl->Blt(backbuffer, &destination_rect, stage,
                                       &source_rect, V9X_DDBLT_WAIT, 0);
            v9x_write_hresult("SrcCopyBltHr", hr);
            v9x_write_uint("SrcCopyPixelOk",
                           hr == 0 &&
                           v9x_surface_pixel16_equals(backbuffer, 64ul, 64ul,
                                                      0x001fu) &&
                           v9x_surface_pixel16_equals(backbuffer, 16ul, 16ul,
                                                      0xf800u) ? 1ul : 0ul);

            /* Operations the driver deliberately does not advertise. The
             * runtime owns the refusal - DDCAPS_BLTSTRETCH and
             * DDCAPS_COLORKEY are absent - so these must fail without ever
             * reaching the HAL, which could not complete them. */
            destination_rect.right = 160;
            destination_rect.bottom = 160;
            hr = backbuffer->vtbl->Blt(backbuffer, &destination_rect, stage,
                                       &source_rect, V9X_DDBLT_WAIT, 0);
            v9x_write_hresult("StretchBltHr", hr);
            destination_rect.right = 96;
            destination_rect.bottom = 96;
            source_key.dwColorSpaceLowValue = 0x001ful;
            source_key.dwColorSpaceHighValue = 0x001ful;
            hr = stage->vtbl->SetColorKey(stage, V9X_DDCKEY_SRCBLT,
                                          &source_key);
            v9x_write_hresult("KeySrcSetHr", hr);
            hr = backbuffer->vtbl->Blt(backbuffer, &destination_rect, stage,
                                       &source_rect,
                                       V9X_DDBLT_WAIT | V9X_DDBLT_KEYSRC, 0);
            v9x_write_hresult("KeySrcBltHr", hr);

            /*
             * The key over a stage the driver filled, not the CPU: the
             * runtime emulates the keyed blit, and a driver whose fill
             * writes bits the format leaves unused (the RIVA 128's engine
             * sets bit 15 at 5:5:5) would make the stage's pixels miss the
             * key if the emulation compares them. All the stage is the
             * key, so the back buffer must keep its red.
             */
            v9x_zero(&key_fill, sizeof(key_fill));
            key_fill.dwSize = sizeof(key_fill);
            key_fill.dwFillColor = 0x001ful;
            hr = stage->vtbl->Blt(stage, 0, 0, 0,
                                  V9X_DDBLT_COLORFILL | V9X_DDBLT_WAIT,
                                  &key_fill);
            v9x_write_hresult("KeySrcFillHr", hr);
            v9x_write_uint("KeySrcFillRaw",
                           (DWORD)v9x_surface_pixel16(stage, 0ul, 0ul));
            v9x_fill_surface(backbuffer, 0xf800f800ul);
            hr = backbuffer->vtbl->Blt(backbuffer, &destination_rect, stage,
                                       &source_rect,
                                       V9X_DDBLT_WAIT | V9X_DDBLT_KEYSRC, 0);
            v9x_write_hresult("KeySrcFillBltHr", hr);
            v9x_write_uint("KeySrcFillRawAfter",
                           (DWORD)v9x_surface_pixel16(backbuffer, 64ul, 64ul));
            v9x_write_uint("KeySrcFillPixelOk",
                           hr == 0 &&
                           v9x_surface_pixel16_equals(backbuffer, 64ul, 64ul,
                                                      0xf800u) ? 1ul : 0ul);

            stage->vtbl->Release(stage);
            stage = 0;
        }
    }

    v9x_test_overlap(ddraw, backbuffer);

    /* Diagnostic hold keeps the DirectDraw object and HAL instance alive so
     * V9XTRACE can snapshot callback dispatch from a second process. */
    if (v9x_has_switch("/hold")) {
        v9x_write_text("Hold", "active");
        Sleep(15000ul);
    }

    if (backbuffer != 0) {
        backbuffer->vtbl->Release(backbuffer);
    }
    if (primary != 0) {
        primary->vtbl->Release(primary);
    }
    if (d3d_target != 0) {
        d3d_target->vtbl->Release(d3d_target);
    }
    if (d3d != 0) {
        d3d->vtbl->Release(d3d);
    }
    hr = ddraw->vtbl->RestoreDisplayMode(ddraw);
    v9x_write_hresult("RestoreHr", hr);
    ddraw->vtbl->SetCooperativeLevel(ddraw, window, V9X_DDSCL_NORMAL);
    ddraw->vtbl->Release(ddraw);
    DestroyWindow(window);
    v9x_write_result("COMPLETE");
    /* All files, not the first: the Result key may have rolled into a numbered
     * file, and ResultFiles is stale if a rollover happened after the last
     * stage checkpoint. */
    v9x_flush_results();
    ExitProcess(0u);
}
