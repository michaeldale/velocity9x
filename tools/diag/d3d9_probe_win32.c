#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "probe_lock.h"
#include "d3d9_probe_sm3.h"
#include "d3d9_probe_sm3_asm.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

/*
 * V9XD9.EXE: the Direct3D 9 test program of docs\plans\directx9c-shader-
 * model-3.md (step 7), first built for step 1, the DDI 9 handshake.
 *
 * It creates a Direct3D 9 object and a windowed HAL device with software
 * vertex processing, by COM from C (Open Watcom has no d3d9.h, and the
 * program imports nothing past KERNEL32 and USER32: D3D9.DLL is loaded at
 * run time). Then:
 *
 *   caps   every DWORD of the D3DCAPS9 the runtime reports for the HAL
 *          (Caps00-Caps75; 53-75 are the DirectX 9 tail,
 *          docs\specifications\ddi9-on-win9x.md section 3), with the
 *          shader versions named;
 *   draw   a 64x64 lockable back buffer cleared blue, one pre-transformed
 *          red triangle over its top-left half (FVF XYZRHW | DIFFUSE,
 *          DrawPrimitiveUP), the back buffer read with LockRect: a pixel
 *          well inside must be red and one well outside blue.
 *
 * Result=PASS when the device was made and both pixels are right. The
 * driver's own record of the handshake is C:\V9XDIAG\V9XD7.LOG
 * (gdi2-dxversion, gdi2-caps9, dx9-op, dx9-count lines); this program
 * reports what the runtime made of it. Each step's Stage line is written
 * and flushed before it runs, so a hang names its step.
 *
 * The vtable slots are counted from d3d9.h's declaration order, IUnknown's
 * three first (the MinGW and the Windows SDK headers agree). IDirect3D9:
 * GetAdapterDisplayMode 8, GetDeviceCaps 14, CreateDevice 16.
 * IDirect3DDevice9: Present 17, GetBackBuffer 18, BeginScene 41, EndScene
 * 42, Clear 43, SetRenderState 57, DrawPrimitiveUP 83, SetFVF 89.
 * IDirect3DSurface9: GetDesc 12, LockRect 13, UnlockRect 14.
 */

#define D9_TEXT_PATH "C:\\V9XDIAG\\V9XD9.TXT"

#define COM_RELEASE 2
#define D3D9_GET_ADAPTER_DISPLAY_MODE 8
#define D3D9_GET_DEVICE_CAPS 14
#define D3D9_CREATE_DEVICE 16
#define DEV9_PRESENT 17
#define DEV9_GET_BACK_BUFFER 18
#define DEV9_BEGIN_SCENE 41
#define DEV9_END_SCENE 42
#define DEV9_CLEAR 43
#define DEV9_SET_RENDER_STATE 57
#define DEV9_SET_SCISSOR_RECT 75
#define DEV9_DRAW_PRIMITIVE_UP 83
#define DEV9_SET_FVF 89
#define SURF9_GET_DESC 12
#define SURF9_LOCK_RECT 13
#define SURF9_UNLOCK_RECT 14
/* For the PS 2.0 rows (step 4d), by the same count: IDirect3DDevice9
 * CreateTexture 23, SetTexture 65, CreatePixelShader 106, SetPixelShader
 * 107, SetPixelShaderConstantF 109; IDirect3DTexture9 (IUnknown 3,
 * IDirect3DResource9 8, IDirect3DBaseTexture9 6) LockRect 19,
 * UnlockRect 20. */
#define DEV9_CREATE_TEXTURE 23
#define DEV9_CREATE_DEPTH_STENCIL_SURFACE 29
#define DEV9_SET_DEPTH_STENCIL_SURFACE 39
#define DEV9_SET_TEXTURE 65
#define DEV9_CREATE_PIXEL_SHADER 106
#define DEV9_SET_PIXEL_SHADER 107
#define DEV9_SET_PIXEL_SHADER_CONSTANT_F 109
#define DEV9_SET_SAMPLER_STATE 69
/* D3DSAMPLERSTATETYPE MAGFILTER 5, MINFILTER 6, MIPFILTER 7; D3DTEXF_NONE
 * 0, POINT 1 (d3d9types.h). */
#define D9_SAMP_MAGFILTER 5ul
#define D9_SAMP_MINFILTER 6ul
#define D9_SAMP_MIPFILTER 7ul
#define D9_TEXF_NONE 0ul
#define D9_TEXF_POINT 1ul
#define DEV9_SET_PIXEL_SHADER_CONSTANT_I 111
#define DEV9_SET_PIXEL_SHADER_CONSTANT_B 113
/* IDirect3DDevice9 slots for the vs_3_0 rows (umd3d9.h order). */
#define DEV9_CREATE_VERTEX_DECLARATION 86
#define DEV9_SET_VERTEX_DECLARATION 87
#define DEV9_CREATE_VERTEX_SHADER 91
#define DEV9_SET_VERTEX_SHADER 92
#define DEV9_SET_VERTEX_SHADER_CONSTANT_F 94
/* IDirect3DTexture9: IDirect3DBaseTexture9::GetLevelCount (IUnknown 3,
 * Resource 8, SetLOD, GetLOD, then it). */
#define TEX9_GET_LEVEL_COUNT 13
#define TEX9_LOCK_RECT 19
#define TEX9_UNLOCK_RECT 20

/* D3D_SDK_VERSION of the DirectX 9.0c SDK (d3d9.h). */
#define D9_SDK_VERSION 32u
/* D3DCAPS9 is 76 DWORDs (docs\specifications\ddi9-on-win9x.md). */
#define D9_CAPS_FIELDS 76ul
#define D9_CAPS_PIXEL_SHADER_VERSION 51ul
#define D9_CAPS_VERTEX_SHADER_VERSION 49ul
#define D9_CAPS_MAX_USER_CLIP_PLANES 41u
#define D9_CAPS_NUM_SIMULTANEOUS_RTS 60ul

/* d3d9types.h and d3d9caps.h values used here. */
#define D9_DEVTYPE_HAL 1ul
#define D9_CREATE_SOFTWARE_VERTEXPROCESSING 0x00000020ul
#define D9_SWAPEFFECT_COPY 3ul
#define D9_PRESENTFLAG_LOCKABLE_BACKBUFFER 0x00000001ul
#define D9_PRESENT_INTERVAL_IMMEDIATE 0x80000000ul
#define D9_CLEAR_TARGET 0x00000001ul
#define D9_RS_CULLMODE 22ul
#define D9_CULL_NONE 1ul
#define D9_CULL_CW 2ul
#define D9_CULL_CCW 3ul
#define D9_RS_LIGHTING 137ul
#define D9_RS_SCISSORTESTENABLE 174ul
#define D9_CAPS_RASTER 9ul
/* Slice 5f1's blending: D3DCAPS9 PrimitiveMiscCaps (8) and SrcBlendCaps
 * (11); D3DPMISCCAPS_COLORWRITEENABLE 80h, BLENDOP 800h;
 * D3DPBLENDCAPS_BLENDFACTOR 2000h; D3DRS_SRCBLEND 19, DESTBLEND 20,
 * ALPHABLENDENABLE 27, COLORWRITEENABLE 168, BLENDOP 171, BLENDFACTOR
 * 193; D3DBLEND and D3DBLENDOP values. */
#define D9_CAPS_MISC 8ul
#define D9_CAPS_SRC_BLEND 11ul
#define D9_PMISCCAPS_BLEND9 0x00000880ul
#define D9_PBLENDCAPS_BLENDFACTOR 0x00002000ul
#define D9_RS_SRCBLEND 19ul
#define D9_RS_DESTBLEND 20ul
#define D9_RS_ALPHABLENDENABLE 27ul
#define D9_RS_COLORWRITEENABLE 168ul
#define D9_RS_BLENDOP 171ul
#define D9_RS_BLENDFACTOR 193ul
#define D9_BLEND_ZERO 1ul
#define D9_BLEND_ONE 2ul
#define D9_BLEND_DESTALPHA 7ul
#define D9_BLEND_INVDESTALPHA 8ul
#define D9_BLEND_BOTHINVSRCALPHA 13ul
#define D9_BLEND_BLENDFACTOR 14ul
#define D9_BLEND_INVBLENDFACTOR 15ul
#define D9_BLENDOP_ADD 1ul
#define D9_BLENDOP_SUBTRACT 2ul
#define D9_BLENDOP_REVSUBTRACT 3ul
#define D9_BLENDOP_MIN 4ul
#define D9_BLENDOP_MAX 5ul
/* Slice 5f2: D3DRS_SLOPESCALEDEPTHBIAS 175, DEPTHBIAS 195 (floats);
 * D3DSAMP_MIPMAPLODBIAS 8; D3DPRASTERCAPS_MIPMAPLODBIAS 2000h,
 * SLOPESCALEDEPTHBIAS 2000000h, DEPTHBIAS 4000000h. */
#define D9_RS_SLOPESCALEDEPTHBIAS 175ul
#define D9_RS_DEPTHBIAS 195ul
#define D9_SAMP_MIPMAPLODBIAS 8ul
#define D9_PRASTERCAPS_BIAS9 0x06002000ul
/* Slice 5f3: D3DCAPS9 TextureAddressCaps (19), BORDER | INDEPENDENTUV |
 * MIRRORONCE 38h, D3DPRASTERCAPS_ANISOTROPY 20000h; D3DSAMP_ADDRESSU 1,
 * ADDRESSV 2, BORDERCOLOR 4, MAXANISOTROPY 10; D3DTADDRESS values;
 * D3DTEXF_LINEAR 2, ANISOTROPIC 3. */
#define D9_CAPS_TEXTURE_ADDRESS 19ul
#define D9_PTADDRESSCAPS_SAMPLER9 0x00000038ul
#define D9_PRASTERCAPS_ANISOTROPY 0x00020000ul
#define D9_SAMP_ADDRESSU 1ul
#define D9_SAMP_ADDRESSV 2ul
#define D9_SAMP_BORDERCOLOR 4ul
#define D9_SAMP_MAXANISOTROPY 10ul
#define D9_TADDRESS_WRAP 1ul
#define D9_TADDRESS_CLAMP 3ul
#define D9_TADDRESS_BORDER 4ul
#define D9_TADDRESS_MIRRORONCE 5ul
#define D9_TEXF_LINEAR 2ul
#define D9_TEXF_ANISOTROPIC 3ul
/* Slice 5f3b: D3DCAPS9 TextureCaps (15), TEXREPEATNOTSCALEDBYSIZE |
 * PROJECTED 440h; MaxTextureWidth (22) and MaxTextureRepeat (25);
 * SetTextureStageState (67), D3DTSS_TEXTURETRANSFORMFLAGS 24, COUNT4 4,
 * PROJECTED 100h; D3DFVF_TEXCOORDSIZE4(0) 20000h. */
#define D9_CAPS_TEXTURE 15ul
#define D9_CAPS_MAX_TEXTURE_WIDTH 22ul
#define D9_CAPS_MAX_TEXTURE_REPEAT 25ul
#define D9_PTEXTURECAPS_SIZE9 0x00000440ul
#define DEV9_SET_TEXTURE_STAGE_STATE 67
#define D9_TSS_TEXTURETRANSFORMFLAGS 24ul
#define D9_TTFF_COUNT4_PROJECTED 0x00000104ul
#define D9_FVF_TEXCOORDSIZE4_0 0x00020000ul
/* Slice 5f4: D3DCAPS9 StencilCaps (34), the eight ops and TWOSIDED 1FFh;
 * D3DFMT_D24S8 75; D3DCLEAR_STENCIL 4; D3DRS_STENCILENABLE 52 to
 * STENCILWRITEMASK 59, TWOSIDEDSTENCILMODE 185, CCW_STENCILFAIL 186 to
 * CCW_STENCILFUNC 189; D3DSTENCILOP and D3DCMP values. */
#define D9_CAPS_STENCIL 34ul
#define D9_STENCILCAPS_STENCIL9 0x000001fful
#define D9_FMT_D24S8 75ul
#define D9_CLEAR_STENCIL 0x00000004ul
#define D9_RS_STENCILENABLE 52ul
#define D9_RS_STENCILFAIL 53ul
#define D9_RS_STENCILZFAIL 54ul
#define D9_RS_STENCILPASS 55ul
#define D9_RS_STENCILFUNC 56ul
#define D9_RS_STENCILREF 57ul
#define D9_RS_STENCILMASK 58ul
#define D9_RS_STENCILWRITEMASK 59ul
#define D9_RS_TWOSIDEDSTENCILMODE 185ul
#define D9_RS_CCW_STENCILFAIL 186ul
#define D9_RS_CCW_STENCILZFAIL 187ul
#define D9_RS_CCW_STENCILPASS 188ul
#define D9_RS_CCW_STENCILFUNC 189ul
#define D9_STENCILOP_KEEP 1ul
#define D9_STENCILOP_ZERO 2ul
#define D9_STENCILOP_REPLACE 3ul
#define D9_STENCILOP_INCRSAT 4ul
#define D9_STENCILOP_DECRSAT 5ul
#define D9_STENCILOP_INVERT 6ul
#define D9_STENCILOP_INCR 7ul
#define D9_STENCILOP_DECR 8ul
#define D9_CMP_EQUAL 3ul
#define D9_CMP_ALWAYS 8ul
/* Slice 5f5: D3DPTEXTURECAPS_VOLUMEMAP 2000h, MaxVolumeExtent (24);
 * CreateVolumeTexture (24); the volume texture's LockBox (19), UnlockBox
 * (20) and PreLoad (9); D3DFVF_TEXCOORDSIZE3(0) 10000h. */
#define D9_PTEXTURECAPS_VOLUMEMAP 0x00002000ul
#define D9_CAPS_MAX_VOLUME_EXTENT 24ul
#define DEV9_CREATE_VOLUME_TEXTURE 24
#define VTEX9_PRELOAD 9
#define VTEX9_LOCK_BOX 19
#define VTEX9_UNLOCK_BOX 20
#define D9_FVF_TEXCOORDSIZE3_0 0x00010000ul
#define D9_PRASTERCAPS_SCISSORTEST 0x01000000ul
#define D9_FVF_XYZRHW 0x004ul
#define D9_FVF_DIFFUSE 0x040ul
#define D9_PT_TRIANGLELIST 4ul
#define D9_BACKBUFFER_TYPE_MONO 0ul
#define D9_LOCK_READONLY 0x00000010ul
#define D9_FMT_A8R8G8B8 21ul
#define D9_FMT_X8R8G8B8 22ul
#define D9_FMT_R5G6B5 23ul
#define D9_FMT_X1R5G5B5 24ul

#define D9_SIDE 64u
#define D9_RED 0xffff0000ul
#define D9_BLUE 0xff0000fful
#define D9_GREEN 0xff00ff00ul
#define D9_MAGENTA 0xffff00fful
#define D9_YELLOW 0xffffff00ul
#define D9_CYAN 0xff00fffful
/* A yellow and a cyan texel times (1, 0.5, 1, 1). */
#define D9_ORANGE 0xffff8000ul
#define D9_AZURE 0xff0080fful
#define D9_DARK_GREEN 0xff008000ul
#define D9_PS_2_0 0xffff0200ul
#define D9_PS_3_0 0xffff0300ul
#define D9_FVF_TEX1 0x100ul
#define D9_POOL_MANAGED 1ul
#define D9_TEXTURE_SIDE 4u
/* The depth rows: D3DCLEAR_ZBUFFER, D3DRS_ZENABLE 7, ZWRITEENABLE 14,
 * ZFUNC 23, D3DCMP_LESS 2, D3DCMP_LESSEQUAL 4 (the default), D16 80,
 * D24X8 77. */
#define D9_CLEAR_ZBUFFER 0x00000002ul
#define D9_RS_ZENABLE 7ul
#define D9_RS_ZWRITEENABLE 14ul
#define D9_RS_ZFUNC 23ul
#define D9_CMP_LESS 2ul
#define D9_CMP_LESSEQUAL 4ul
#define D9_FMT_D16 80ul
#define D9_FMT_D24X8 77ul

typedef struct d9_object { void **vtbl; } D9_OBJECT;

/* D3DPRESENT_PARAMETERS, d3d9types.h: 14 four-byte fields. */
typedef struct d9_present {
    UINT width;
    UINT height;
    DWORD format;
    UINT back_buffers;
    DWORD multisample;
    DWORD multisample_quality;
    DWORD swap_effect;
    HWND window;
    BOOL windowed;
    BOOL auto_depth;
    DWORD auto_depth_format;
    DWORD flags;
    UINT refresh;
    UINT interval;
} D9_PRESENT;

/* D3DDISPLAYMODE, D3DSURFACE_DESC and D3DLOCKED_RECT, d3d9types.h. */
typedef struct d9_mode {
    UINT width;
    UINT height;
    UINT refresh;
    DWORD format;
} D9_MODE;

typedef struct d9_surface_desc {
    DWORD format;
    DWORD type;
    DWORD usage;
    DWORD pool;
    DWORD multisample;
    DWORD multisample_quality;
    UINT width;
    UINT height;
} D9_SURFACE_DESC;

typedef struct d9_locked {
    INT pitch;
    void *bits;
} D9_LOCKED;

typedef struct d9_vertex {
    float x;
    float y;
    float z;
    float rhw;
    DWORD colour;
} D9_VERTEX;

typedef D9_OBJECT *(WINAPI *d9_create_fn)(UINT);
typedef ULONG (WINAPI *d9_release_fn)(D9_OBJECT *);
typedef HRESULT (WINAPI *d9_mode_fn)(D9_OBJECT *, UINT, D9_MODE *);
typedef HRESULT (WINAPI *d9_caps_fn)(D9_OBJECT *, UINT, DWORD, DWORD *);
typedef HRESULT (WINAPI *d9_create_device_fn)(D9_OBJECT *, UINT, DWORD,
                                              HWND, DWORD, D9_PRESENT *,
                                              D9_OBJECT **);
typedef HRESULT (WINAPI *d9_present_fn)(D9_OBJECT *, const RECT *,
                                        const RECT *, HWND, const void *);
typedef HRESULT (WINAPI *d9_back_buffer_fn)(D9_OBJECT *, UINT, UINT, DWORD,
                                            D9_OBJECT **);
typedef HRESULT (WINAPI *d9_plain_fn)(D9_OBJECT *);
typedef HRESULT (WINAPI *d9_clear_fn)(D9_OBJECT *, DWORD, const void *,
                                      DWORD, DWORD, float, DWORD);
typedef HRESULT (WINAPI *d9_state_fn)(D9_OBJECT *, DWORD, DWORD);
typedef HRESULT (WINAPI *d9_draw_up_fn)(D9_OBJECT *, DWORD, UINT,
                                        const void *, UINT);
typedef HRESULT (WINAPI *d9_fvf_fn)(D9_OBJECT *, DWORD);
typedef HRESULT (WINAPI *d9_desc_fn)(D9_OBJECT *, D9_SURFACE_DESC *);
typedef HRESULT (WINAPI *d9_lock_fn)(D9_OBJECT *, D9_LOCKED *,
                                     const RECT *, DWORD);
typedef HRESULT (WINAPI *d9_scissor_fn)(D9_OBJECT *, const RECT *);
typedef HRESULT (WINAPI *d9_create_texture_fn)(D9_OBJECT *, UINT, UINT, UINT,
                                               DWORD, DWORD, DWORD,
                                               D9_OBJECT **, void *);
typedef HRESULT (WINAPI *d9_set_texture_fn)(D9_OBJECT *, DWORD, D9_OBJECT *);
typedef HRESULT (WINAPI *d9_create_ps_fn)(D9_OBJECT *, const DWORD *,
                                          D9_OBJECT **);
typedef HRESULT (WINAPI *d9_set_ps_fn)(D9_OBJECT *, D9_OBJECT *);
typedef HRESULT (WINAPI *d9_ps_const_fn)(D9_OBJECT *, UINT, const float *,
                                         UINT);
typedef HRESULT (WINAPI *d9_ps_const_i_fn)(D9_OBJECT *, UINT, const int *,
                                           UINT);
typedef HRESULT (WINAPI *d9_sampler_fn)(D9_OBJECT *, DWORD, DWORD, DWORD);
typedef DWORD (WINAPI *d9_level_count_fn)(D9_OBJECT *);
typedef HRESULT (WINAPI *d9_ps_const_b_fn)(D9_OBJECT *, UINT, const BOOL *,
                                           UINT);
typedef HRESULT (WINAPI *d9_tex_lock_fn)(D9_OBJECT *, UINT, D9_LOCKED *,
                                         const RECT *, DWORD);
typedef HRESULT (WINAPI *d9_tex_unlock_fn)(D9_OBJECT *, UINT);
typedef HRESULT (WINAPI *d9_create_depth_fn)(D9_OBJECT *, UINT, UINT, DWORD,
                                             DWORD, DWORD, BOOL,
                                             D9_OBJECT **, void *);
typedef HRESULT (WINAPI *d9_set_depth_fn)(D9_OBJECT *, D9_OBJECT *);

/* The HAL's RasterCaps and PixelShaderVersion, as the runtime reported
 * them (d9_caps). */
static DWORD d9_raster_caps;
static DWORD d9_ps_version;
static DWORD d9_vs_version;
static DWORD d9_clip_planes;
static DWORD d9_misc_caps;
static DWORD d9_src_blend_caps;
static DWORD d9_address_caps;
static DWORD d9_texture_caps;
static DWORD d9_max_texture_width;
static DWORD d9_max_texture_repeat;
static DWORD d9_stencil_caps;
static DWORD d9_max_volume_extent;

/* A pre-transformed vertex with one coordinate set (XYZRHW | TEX1). */
typedef struct d9_tex_vertex {
    float x;
    float y;
    float z;
    float rhw;
    float u;
    float v;
} D9_TEX_VERTEX;

/* ps_2_0, hand assembled (docs\specifications\ddi9-on-win9x.md section
 * 6's token layout):
 *   mov oC0, c31 */
static const DWORD d9_ps_constant[] = {
    0xffff0200ul,
    0x02000001ul, 0x800f0800ul, 0xa0e4001ful,
    0x0000fffful
};

/*   mov oDepth, c30.x; mov oC0, c31 (oDepth's write mask all, then x
 * alone, whichever the runtime takes). */
static const DWORD d9_ps_depth[] = {
    0xffff0200ul,
    0x02000001ul, 0x900f0800ul, 0xa000001eul,
    0x02000001ul, 0x800f0800ul, 0xa0e4001ful,
    0x0000fffful
};
static const DWORD d9_ps_depth_x[] = {
    0xffff0200ul,
    0x02000001ul, 0x90010800ul, 0xa000001eul,
    0x02000001ul, 0x800f0800ul, 0xa0e4001ful,
    0x0000fffful
};

/* 1.4's depth: texcrd r5.xyz, t0; phase; texdepth r5; mov r0, c7. The depth
 * is r5's red over its green: the coordinates' u / v. */
static const DWORD d9_ps_depth_14[] = {
    0xffff0104ul,
    0x00000040ul, 0x80070005ul, 0xb0e40000ul,
    0x0000fffdul,
    0x00000057ul, 0x800f0005ul,
    0x00000001ul, 0x800f0000ul, 0xa0e40007ul,
    0x0000fffful
};

/* Slice 5f5 (dcl_volume's sampler type D3DSTT_VOLUME, 4, at 30:27):
 *   dcl t0.xyz; dcl_volume s15; texld r0, t0, s15; mov oC0, r0 */
static const DWORD d9_ps_volume[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0xb0070000ul,
    0x0200001ful, 0xa0000000ul, 0xa00f080ful,
    0x03000042ul, 0x800f0000ul, 0xb0e40000ul, 0xa0e4080ful,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/* Slice 5f3b (the texld token's bit 16 is D3DSI_TEXLD_PROJECT):
 *   dcl t0; dcl_2d s15; texldp r0, t0, s15; mov oC0, r0 */
static const DWORD d9_ps_texldp[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0xb00f0000ul,
    0x0200001ful, 0x90000000ul, 0xa00f080ful,
    0x03010042ul, 0x800f0000ul, 0xb0e40000ul, 0xa0e4080ful,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/*   dcl t0.xy; dcl_2d s15; texld r0, t0, s15; mul r0, r0, c31;
 *   mov oC0, r0 */
static const DWORD d9_ps_texture[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0xb0030000ul,
    0x0200001ful, 0x90000000ul, 0xa00f080ful,
    0x03000042ul, 0x800f0000ul, 0xb0e40000ul, 0xa0e4080ful,
    0x03000005ul, 0x800f0000ul, 0x80e40000ul, 0xa0e4001ful,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/* ps_1_4 (1.x tokens carry no length; the result shift is the
 * destination's bits 27:24, _x2 1):
 *   texld r1, t0; mul_x2 r0, r1, c1 */
static const DWORD d9_ps14_texture[] = {
    0xffff0104ul,
    0x00000042ul, 0x800f0001ul, 0xb0e40000ul,
    0x00000005ul, 0x810f0000ul, 0x80e40001ul, 0xa0e40001ul,
    0x0000fffful
};

/* ps_1_4, three coordinate sets read last first:
 *   texcrd r2.rgb, t2; texcrd r1.rgb, t1; texcrd r0.rgb, t0
 *   mul r0.rgb, r0, c0; mad r0.rgb, r1, c1, r0; mad r0.rgb, r2, c2, r0
 *   mov r0.a, c3 */
static const DWORD d9_ps14_sets[] = {
    0xffff0104ul,
    0x00000040ul, 0x80070002ul, 0xb0e40002ul,
    0x00000040ul, 0x80070001ul, 0xb0e40001ul,
    0x00000040ul, 0x80070000ul, 0xb0e40000ul,
    0x00000005ul, 0x80070000ul, 0x80e40000ul, 0xa0e40000ul,
    0x00000004ul, 0x80070000ul, 0x80e40001ul, 0xa0e40001ul, 0x80e40000ul,
    0x00000004ul, 0x80070000ul, 0x80e40002ul, 0xa0e40002ul, 0x80e40000ul,
    0x00000001ul, 0x80080000ul, 0xa0e40003ul,
    0x0000fffful
};

/* The same at ps_2_0: dcl t2; dcl t1; dcl t0; then mul, mad, mad and
 * mov oC0. */
static const DWORD d9_ps20_sets[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0xb0070002ul,
    0x0200001ful, 0x80000000ul, 0xb0070001ul,
    0x0200001ful, 0x80000000ul, 0xb0070000ul,
    0x02000001ul, 0x800f0000ul, 0xa0e40003ul,
    0x03000005ul, 0x80070000ul, 0xb0e40000ul, 0xa0e40000ul,
    0x04000004ul, 0x80070000ul, 0xb0e40001ul, 0xa0e40001ul, 0x80e40000ul,
    0x04000004ul, 0x80070000ul, 0xb0e40002ul, 0xa0e40002ul, 0x80e40000ul,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/* ps_1_4, a lookup after arithmetic, its sets in order:
 *   texcrd r1.rgb, t0; dp3 r2, r1, r1; phase; texld r0, t1 */
static const DWORD d9_ps14_late[] = {
    0xffff0104ul,
    0x00000040ul, 0x80070001ul, 0xb0e40000ul,
    0x00000008ul, 0x800f0002ul, 0x80e40001ul, 0x80e40001ul,
    0x0000fffdul,
    0x00000042ul, 0x800f0000ul, 0xb0e40001ul,
    0x0000fffful
};

/* ps_1_4, 3DMark03's plain light, word for word:
 *   texld r2, t2; texcrd r4.xyz, t4; dp3_sat r3.x, r4, r2_bx2; phase
 *   texcrd r2.xyz, t1; texld r0, t0; mul r3, r0, r3.x
 *   dp3_sat r0, r2, r2; mul r0, r3, 1-r0.x; mul_x2 r0, v0, r0 */
static const DWORD d9_ps14_light[] = {
0xffff0104ul,
    0x00000042ul, 0x800f0002ul, 0xb0e40002ul,
    0x00000040ul, 0x80070004ul, 0xb0e40004ul,
    0x00000008ul, 0x80110003ul, 0x80e40004ul, 0x84e40002ul,
    0x0000fffdul,
    0x00000040ul, 0x80070002ul, 0xb0e40001ul,
    0x00000042ul, 0x800f0000ul, 0xb0e40000ul,
    0x00000005ul, 0x800f0003ul, 0x80e40000ul, 0x80000003ul,
    0x00000008ul, 0x801f0000ul, 0x80e40002ul, 0x80e40002ul,
    0x00000005ul, 0x800f0000ul, 0x80e40003ul, 0x86000000ul,
    0x00000005ul, 0x810f0000ul, 0x90e40000ul, 0x80e40000ul,
    0x0000fffful
};

/* ps_1_3 (t# is the texture register its stage's lookup writes):
 *   tex t0; texreg2ar t1, t0; mul r0, t0, t1; mul_x2 r0, r0, c1 */
static const DWORD d9_ps13_texreg[] = {
    0xffff0103ul,
    0x00000042ul, 0xb00f0000ul,
    0x00000045ul, 0xb00f0001ul, 0xb0e40000ul,
    0x00000005ul, 0x800f0000ul, 0xb0e40000ul, 0xb0e40001ul,
    0x00000005ul, 0x810f0000ul, 0x80e40000ul, 0xa0e40001ul,
    0x0000fffful
};

static HANDLE d9_file = INVALID_HANDLE_VALUE;

static void d9_hex(char *text, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    int index;

    text[0] = '0';
    text[1] = 'x';
    for (index = 0; index < 8; ++index) {
        text[2 + index] = digits[(value >> ((7 - index) * 4)) & 15u];
    }
    text[10] = '\0';
}

/* One line, written through and flushed before the caller goes on. */
static void d9_line(const char *key, const char *value)
{
    DWORD written;

    if (d9_file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(d9_file, key, (DWORD)lstrlenA(key), &written, 0);
    WriteFile(d9_file, "=", 1ul, &written, 0);
    WriteFile(d9_file, value, (DWORD)lstrlenA(value), &written, 0);
    WriteFile(d9_file, "\r\n", 2ul, &written, 0);
    FlushFileBuffers(d9_file);
}

static void d9_hx(const char *key, DWORD value)
{
    char text[11];

    d9_hex(text, value);
    d9_line(key, text);
}

static void d9_finish(const char *result, UINT code)
{
    d9_line("Result", result);
    if (d9_file != INVALID_HANDLE_VALUE) {
        CloseHandle(d9_file);
    }
    ExitProcess(code);
}

static void d9_release(D9_OBJECT *object)
{
    if (object != 0) {
        ((d9_release_fn)object->vtbl[COM_RELEASE])(object);
    }
}

static LRESULT CALLBACK d9_window_proc(HWND window, UINT message,
                                       WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

static void d9_zero(void *memory, DWORD bytes)
{
    BYTE *at = (BYTE *)memory;
    DWORD i;

    for (i = 0ul; i < bytes; ++i) {
        at[i] = 0u;
    }
}

/*
 * What CheckDeviceFormat (IDirect3D9 slot 10) answers for DXT1, DXT3 and
 * DXT5 as a texture, a cube and a volume (D3DRTYPE_TEXTURE 3,
 * VOLUMETEXTURE 4, CUBETEXTURE 5), on the desktop's format and on
 * X8R8G8B8: 3DMark03 warned of no DXT1 and DXT3 on the t630's Carrizo
 * while V9XD32's Direct3D 8 rows drew them (step 5 of docs\plans\
 * ati-carrizo-dx9-3dmark03.md). Reported only; Result does not take it.
 */
#define D3D9_CHECK_DEVICE_FORMAT 10
#define D9_RTYPE_TEXTURE 3ul
#define D9_RTYPE_VOLUMETEXTURE 4ul
#define D9_RTYPE_CUBETEXTURE 5ul
#define D9_FMT_DXT1 0x31545844ul
#define D9_FMT_DXT3 0x33545844ul
#define D9_FMT_DXT5 0x35545844ul

typedef HRESULT (WINAPI *d9_check_format_fn)(D9_OBJECT *, UINT, DWORD, DWORD,
                                              DWORD, DWORD, DWORD);

/*
 * D3DUSAGE_QUERY_SRGBREAD and _SRGBWRITE: whether A8R8G8B8 is read and
 * X8R8G8B8 written as sRGB, which an engine that lights in linear space asks
 * before it does (Portal). Srgb9 below draws where both are said.
 */
#define D9_USAGE_QUERY_SRGBREAD  0x00010000ul
#define D9_USAGE_QUERY_SRGBWRITE 0x00040000ul
static int d9_srgb_claimed;

static void d9_formats(D9_OBJECT *d3d, DWORD desktop)
{
    static const DWORD formats[3] = { D9_FMT_DXT1, D9_FMT_DXT3, D9_FMT_DXT5 };
    static const char *const format_names[3] = { "Dxt1", "Dxt3", "Dxt5" };
    static const DWORD types[3] = { D9_RTYPE_TEXTURE, D9_RTYPE_CUBETEXTURE,
                                    D9_RTYPE_VOLUMETEXTURE };
    static const char *const type_names[3] = { "Tex", "Cube", "Vol" };
    DWORD adapters[2];
    char key[40];
    DWORD a;
    DWORD f;
    DWORD t;
    HRESULT hr;

    d9_line("Stage", "formats9");
    hr = ((d9_check_format_fn)d3d->vtbl[D3D9_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D9_DEVTYPE_HAL, D9_FMT_X8R8G8B8, D9_USAGE_QUERY_SRGBREAD,
        D9_RTYPE_TEXTURE, D9_FMT_A8R8G8B8);
    d9_hx("Srgb9ReadHr", (DWORD)hr);
    d9_srgb_claimed = hr == 0;
    hr = ((d9_check_format_fn)d3d->vtbl[D3D9_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D9_DEVTYPE_HAL, D9_FMT_X8R8G8B8, D9_USAGE_QUERY_SRGBREAD,
        D9_RTYPE_TEXTURE, D9_FMT_DXT1);
    d9_hx("Srgb9ReadDxt1Hr", (DWORD)hr);
    hr = ((d9_check_format_fn)d3d->vtbl[D3D9_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D9_DEVTYPE_HAL, D9_FMT_X8R8G8B8,
        D9_USAGE_QUERY_SRGBWRITE | 1ul /* RENDERTARGET */, D9_RTYPE_TEXTURE,
        D9_FMT_A8R8G8B8);
    d9_hx("Srgb9WriteHr", (DWORD)hr);
    d9_srgb_claimed = d9_srgb_claimed && hr == 0;
    adapters[0] = desktop;
    adapters[1] = D9_FMT_X8R8G8B8;
    for (a = 0ul; a < 2ul; ++a) {
        for (f = 0ul; f < 3ul; ++f) {
            for (t = 0ul; t < 3ul; ++t) {
                hr = ((d9_check_format_fn)
                          d3d->vtbl[D3D9_CHECK_DEVICE_FORMAT])(
                    d3d, 0u, D9_DEVTYPE_HAL, adapters[a], 0ul, types[t],
                    formats[f]);
                wsprintfA(key, "Formats9%s%s%s", a == 0ul ? "Desk" : "X8",
                          format_names[f], type_names[t]);
                d9_hx(key, (DWORD)hr);
            }
        }
    }
}

/* Every D3DCAPS9 field as the runtime reports it for the HAL device. */
static void d9_caps(D9_OBJECT *d3d)
{
    static DWORD caps[128];
    char key[16];
    HRESULT hr;
    DWORD index;

    d9_line("Stage", "caps");
    d9_zero(caps, sizeof(caps));
    hr = ((d9_caps_fn)d3d->vtbl[D3D9_GET_DEVICE_CAPS])(d3d, 0u,
                                                       D9_DEVTYPE_HAL,
                                                       caps);
    d9_hx("CapsHr", (DWORD)hr);
    d9_raster_caps = caps[D9_CAPS_RASTER];
    d9_ps_version = caps[D9_CAPS_PIXEL_SHADER_VERSION];
    d9_misc_caps = caps[D9_CAPS_MISC];
    d9_src_blend_caps = caps[D9_CAPS_SRC_BLEND];
    d9_address_caps = caps[D9_CAPS_TEXTURE_ADDRESS];
    d9_texture_caps = caps[D9_CAPS_TEXTURE];
    d9_max_texture_width = caps[D9_CAPS_MAX_TEXTURE_WIDTH];
    d9_max_texture_repeat = caps[D9_CAPS_MAX_TEXTURE_REPEAT];
    d9_stencil_caps = caps[D9_CAPS_STENCIL];
    d9_max_volume_extent = caps[D9_CAPS_MAX_VOLUME_EXTENT];
    d9_hx("PixelShaderVersion", caps[D9_CAPS_PIXEL_SHADER_VERSION]);
    d9_hx("VertexShaderVersion", caps[D9_CAPS_VERTEX_SHADER_VERSION]);
    d9_vs_version = caps[D9_CAPS_VERTEX_SHADER_VERSION];
    d9_clip_planes = caps[D9_CAPS_MAX_USER_CLIP_PLANES];
    d9_hx("NumSimultaneousRTs", caps[D9_CAPS_NUM_SIMULTANEOUS_RTS]);
    for (index = 0ul; index < D9_CAPS_FIELDS; ++index) {
        wsprintfA(key, "Caps%02lu", index);
        d9_hx(key, caps[index]);
    }
}

/* The pixel at (x, y) of a locked surface as A8R8G8B8, or 0 with *known
 * cleared for a format this program does not read. */
static DWORD d9_pixel(const D9_LOCKED *locked, DWORD format, UINT x, UINT y,
                      int *known)
{
    const BYTE *row = (const BYTE *)locked->bits + (INT)y * locked->pitch;
    DWORD p;

    *known = 1;
    if (format == D9_FMT_A8R8G8B8 || format == D9_FMT_X8R8G8B8) {
        return ((const DWORD *)row)[x] | 0xff000000ul;
    }
    if (format == D9_FMT_R5G6B5) {
        p = ((const WORD *)row)[x];
        return 0xff000000ul | ((p & 0xf800ul) << 8) | ((p & 0x07e0ul) << 5) |
               ((p & 0x001ful) << 3);
    }
    if (format == D9_FMT_X1R5G5B5) {
        p = ((const WORD *)row)[x];
        return 0xff000000ul | ((p & 0x7c00ul) << 9) | ((p & 0x03e0ul) << 6) |
               ((p & 0x001ful) << 3);
    }
    *known = 0;
    return 0ul;
}

/* Whether a read pixel is the expected full-scale colour, allowing for
 * a 5- or 6-bit channel's low bits. */
static int d9_matches(DWORD pixel, DWORD expected)
{
    int channel;

    for (channel = 0; channel < 24; channel += 8) {
        DWORD got = (pixel >> channel) & 0xfful;
        DWORD want = (expected >> channel) & 0xfful;
        DWORD diff = got > want ? got - want : want - got;

        if (diff > 8ul) {
            return 0;
        }
    }
    return 1;
}

static void d9_vertex(D9_VERTEX *v, float x, float y, DWORD colour)
{
    v->x = x;
    v->y = y;
    v->z = 0.5f;
    v->rhw = 1.0f;
    v->colour = colour;
}

/* The red, green and blue widths of the format d9_read last read, for
 * d9_channel_near. */
static DWORD d9_read_bits[3] = { 8ul, 8ul, 8ul };

/*
 * The back buffer's pixels at (x[i], y[i]) for count points, as
 * A8R8G8B8 into argb. 0 when the buffer cannot be read or its format is
 * not one d9_pixel reads.
 */
static int d9_read(D9_OBJECT *device, const char *prefix, DWORD count,
                   const UINT *x, const UINT *y, DWORD *argb)
{
    D9_OBJECT *surface = 0;
    D9_SURFACE_DESC desc;
    D9_LOCKED locked;
    HRESULT hr;
    /* A prefix and "BackBufferFormat": 32 bytes overran with a 30-letter
     * prefix and took the stack's surface pointer with it (V9XD9 faulted
     * at Stencil9StencilClearKeepsDepth, 2026-12-07). */
    char key[80];
    DWORD i;
    int known = 1;

    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    wsprintfA(key, "%sBackBufferHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&desc, sizeof(desc));
    ((d9_desc_fn)surface->vtbl[SURF9_GET_DESC])(surface, &desc);
    wsprintfA(key, "%sBackBufferFormat", prefix);
    d9_hx(key, desc.format);
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    wsprintfA(key, "%sLockHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || locked.bits == 0) {
        d9_release(surface);
        return 0;
    }
    d9_read_bits[0] = 8ul;
    d9_read_bits[1] = 8ul;
    d9_read_bits[2] = 8ul;
    if (desc.format == D9_FMT_R5G6B5 || desc.format == D9_FMT_X1R5G5B5) {
        d9_read_bits[0] = 5ul;
        d9_read_bits[1] = desc.format == D9_FMT_R5G6B5 ? 6ul : 5ul;
        d9_read_bits[2] = 5ul;
    }
    for (i = 0ul; i < count; ++i) {
        int k;

        argb[i] = d9_pixel(&locked, desc.format, x[i], y[i], &k);
        known = known && k;
    }
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    return known;
}

/*
 * The scissor row: the back buffer cleared blue, the scissor set to
 * (16, 16)-(48, 48) and turned on, a red quad over the whole target,
 * the scissor off. Inside the rectangle red, outside blue. 1 when right,
 * also when the HAL does not claim D3DPRASTERCAPS_SCISSORTEST (skipped).
 */
static int d9_scissor(D9_OBJECT *device)
{
    static const UINT x[3] = { 32u, 4u, 60u };
    static const UINT y[3] = { 32u, 4u, 60u };
    RECT rect;
    D9_VERTEX v[6];
    DWORD argb[3];
    HRESULT hr;
    int pass;

    if ((d9_raster_caps & D9_PRASTERCAPS_SCISSORTEST) == 0ul) {
        d9_line("Scissor", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "scissor");
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    rect.left = 16;
    rect.top = 16;
    rect.right = 48;
    rect.bottom = 48;
    hr = ((d9_scissor_fn)device->vtbl[DEV9_SET_SCISSOR_RECT])(device, &rect);
    d9_hx("ScissorRectHr", (DWORD)hr);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_SCISSORTESTENABLE, 1ul);
    d9_vertex(&v[0], 0.0f, 0.0f, D9_RED);
    d9_vertex(&v[1], (float)D9_SIDE, 0.0f, D9_RED);
    d9_vertex(&v[2], 0.0f, (float)D9_SIDE, D9_RED);
    d9_vertex(&v[3], (float)D9_SIDE, 0.0f, D9_RED);
    d9_vertex(&v[4], (float)D9_SIDE, (float)D9_SIDE, D9_RED);
    d9_vertex(&v[5], 0.0f, (float)D9_SIDE, D9_RED);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    d9_hx("ScissorDrawHr", (DWORD)hr);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_SCISSORTESTENABLE, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, "Scissor", 3ul, x, y, argb)) {
        d9_line("Scissor", "FORMAT");
        return 0;
    }
    d9_hx("ScissorInside", argb[0]);
    d9_hx("ScissorCornerTopLeft", argb[1]);
    d9_hx("ScissorCornerBottomRight", argb[2]);
    pass = d9_matches(argb[0], D9_RED) && d9_matches(argb[1], D9_BLUE) &&
           d9_matches(argb[2], D9_BLUE);
    d9_line("Scissor", pass ? "PASS" : "FAIL");
    return pass;
}

/* A D9_TEXTURE_SIDE square managed A8R8G8B8 texture of one colour, or 0. */
static D9_OBJECT *d9_texture(D9_OBJECT *device, DWORD argb,
                             const char *key)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_TEXTURE_SIDE, D9_TEXTURE_SIDE, 1u, 0ul, D9_FMT_A8R8G8B8,
        D9_POOL_MANAGED, &texture, 0);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_release(texture);
        return 0;
    }
    for (y = 0u; y < D9_TEXTURE_SIDE; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);

        for (x = 0u; x < D9_TEXTURE_SIDE; ++x) {
            row[x] = argb;
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

/* One full-target quad drawn under the bound shader and read at the
 * centre; 1 when the pixel is expected. */
static int d9_ps_quad(D9_OBJECT *device, const char *key, DWORD expected)
{
    static const UINT x[1] = { D9_SIDE / 2u };
    static const UINT y[1] = { D9_SIDE / 2u };
    D9_TEX_VERTEX v[6];
    DWORD argb[1];
    HRESULT hr;
    char line[40];
    int pass;
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].u = 0.0f; v[2].v = 1.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].u = 1.0f; v[4].v = 1.0f;
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
    wsprintfA(line, "%sDrawHr", key);
    d9_hx(line, (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, 1ul, x, y, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    wsprintfA(line, "%sPixel", key);
    d9_hx(line, argb[0]);
    pass = d9_matches(argb[0], expected);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * The PS 2.0 rows (step 4d of docs\plans\directx9c-shader-model-3.md),
 * where the HAL reports PS 2.0: c31 drawn green, changed to magenta and
 * drawn again, so a dropped constant update shows; then s15 sampled
 * through t0 times c31 (1, 0.5, 1, 1), a yellow texture, then a cyan one
 * swapped in between draws. 1 when every row is right, or skipped.
 */
static int d9_ps20(D9_OBJECT *device)
{
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float magenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
    static const float half[4] = { 1.0f, 0.5f, 1.0f, 1.0f };
    D9_OBJECT *shader = 0;
    D9_OBJECT *yellow;
    D9_OBJECT *cyan;
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Ps20", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "ps20-constant");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &shader);
    d9_hx("Ps20ConstCreateHr", (DWORD)hr);
    if (hr != 0 || shader == 0) {
        d9_line("Ps20", "NO-SHADER");
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    hr = ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, green, 1u);
    d9_hx("Ps20ConstSetHr", (DWORD)hr);
    pass = d9_ps_quad(device, "Ps20C31Green", D9_GREEN);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, magenta, 1u);
    pass = d9_ps_quad(device, "Ps20C31Magenta", D9_MAGENTA) && pass;
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);

    d9_line("Stage", "ps20-texture");
    shader = 0;
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &shader);
    d9_hx("Ps20TexCreateHr", (DWORD)hr);
    yellow = d9_texture(device, D9_YELLOW, "Ps20YellowHr");
    cyan = d9_texture(device, D9_CYAN, "Ps20CyanHr");
    if (hr != 0 || shader == 0 || yellow == 0 || cyan == 0) {
        d9_line("Ps20", "NO-TEXTURE-SHADER");
        d9_release(shader);
        d9_release(yellow);
        d9_release(cyan);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, half, 1u);
    hr = ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             yellow);
    d9_hx("Ps20SetTextureHr", (DWORD)hr);
    pass = d9_ps_quad(device, "Ps20S15Yellow", D9_ORANGE) && pass;
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, cyan);
    pass = d9_ps_quad(device, "Ps20S15Cyan", D9_AZURE) && pass;
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    d9_release(yellow);
    d9_release(cyan);
    d9_line("Ps20", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * The PS 1.4 row (step 4e), where the HAL reports PS 2.0, which promises
 * 1.4: texld r1 samples stage 1 (its destination's number) through t0,
 * then mul_x2 by c1 (1, 0.25, 1, 0.5). A yellow texture on stage 1 alone
 * draws (2, 0.5, 0, 1), orange once the target clamps it; a cyan one
 * swapped in draws azure. Stage 0 has no texture, so a lookup of the
 * wrong stage reads black. 1 when right, or skipped.
 */
static int d9_ps14(D9_OBJECT *device)
{
    static const float scale[4] = { 1.0f, 0.25f, 1.0f, 0.5f };
    D9_OBJECT *shader = 0;
    D9_OBJECT *yellow;
    D9_OBJECT *cyan;
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Ps14", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "ps14-texture");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps14_texture, &shader);
    d9_hx("Ps14CreateHr", (DWORD)hr);
    yellow = d9_texture(device, D9_YELLOW, "Ps14YellowHr");
    cyan = d9_texture(device, D9_CYAN, "Ps14CyanHr");
    if (hr != 0 || shader == 0 || yellow == 0 || cyan == 0) {
        d9_line("Ps14", "NO-SHADER");
        d9_release(shader);
        d9_release(yellow);
        d9_release(cyan);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    hr = ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 1u, scale, 1u);
    d9_hx("Ps14ConstSetHr", (DWORD)hr);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    hr = ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 1ul,
                                                             yellow);
    d9_hx("Ps14SetTextureHr", (DWORD)hr);
    pass = d9_ps_quad(device, "Ps14Stage1Yellow", D9_ORANGE);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 1ul, cyan);
    pass = d9_ps_quad(device, "Ps14Stage1Cyan", D9_AZURE) && pass;
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 1ul, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    d9_release(yellow);
    d9_release(cyan);
    d9_line("Ps14", pass ? "PASS" : "FAIL");
    return pass;
}

/* A vertex with three sets of three coordinates. */
typedef struct {
    float x, y, z, rhw;
    float t[3][3];
} D9_SETS_VERTEX;

/* A full-target quad of them: set n's coordinates (n + 1) / 4 throughout,
 * but set 1's x and y the corner's own where `spread`. */
static void d9_sets_quad(D9_OBJECT *device, int spread)
{
    static const float corner[6][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
        { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f }
    };
    D9_SETS_VERTEX v[6];
    int i;
    int n;

    for (i = 0; i < 6; ++i) {
        v[i].x = corner[i][0] * 64.0f;
        v[i].y = corner[i][1] * 64.0f;
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        for (n = 0; n < 3; ++n) {
            v[i].t[n][0] = (float)(n + 1) * 0.25f;
            v[i].t[n][1] = v[i].t[n][0];
            v[i].t[n][2] = v[i].t[n][0];
        }
        if (spread) {
            v[i].t[1][0] = corner[i][0];
            v[i].t[1][1] = corner[i][1];
        }
    }
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    /* XYZRHW, three sets (3 << 8), each of three floats (1 << 16 + 2n). */
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | 0x00150300ul);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_SETS_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
}

/* The quad for Ps14Light: a grey vertex colour, 80h, doubled by the
 * program; sets 0 and 2 the corner's own, 1 zero, 3 and 4 (1, 0, 0). */
static void d9_light_quad(D9_OBJECT *device)
{
    static const float corner[6][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
        { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f }
    };
    struct {
        float x, y, z, rhw;
        DWORD diffuse;
        float t[5][4];
    } v[6];
    int i;
    int n;

    for (i = 0; i < 6; ++i) {
        v[i].x = corner[i][0] * 64.0f;
        v[i].y = corner[i][1] * 64.0f;
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].diffuse = 0xff808080ul;
        for (n = 0; n < 5; ++n) {
            v[i].t[n][0] = n >= 3 ? 1.0f : (n == 1 ? 0.0f : corner[i][0]);
            v[i].t[n][1] = n == 0 || n == 2 ? corner[i][1] : 0.0f;
            v[i].t[n][2] = 0.0f;
            v[i].t[n][3] = 1.0f;
        }
    }
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    /* Five sets (5 << 8), each of four floats (2 << 16 + 2n). */
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE | 0x02aa0500ul);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(v[0]));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
}

static D9_OBJECT *d9_halves_texture(D9_OBJECT *device);
static int d9_centre_is(D9_OBJECT *device, const char *key, DWORD expected);

/*
 * Sets9: which coordinate set a program reads. 3DMark03's Game Tests 2 and
 * 3 light their surfaces with ps_1_4 programs that read set 2 first, then
 * 4, 1, 0 and 3, and the GMA 950 drew them smeared (2026-12-29).
 *
 *   Ps14Order, Ps20Order  sets 0, 1 and 2 hold 0.25, 0.5 and 0.75 and are
 *              named last first; red is set 0's, green 1's, blue 2's: a
 *              set read for another shows as its value.
 *   Ps14Late   a lookup after arithmetic, its sets named in order: red on
 *              the left half and green on the right.
 *   Ps14Light  the game's own program, the red and green texture on stage 0
 *              and, as the bump map, on stage 2: under a light along +x red
 *              (a normal of 1, -1, -1) is lit and green (-1, 1, -1) is not,
 *              so red on the left and black on the right.
 */
static int d9_sets9(D9_OBJECT *device)
{
    static const float pick[4][4] = {
        { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 1.0f, 1.0f }
    };
    static const UINT x[2] = { 16u, 48u };
    static const UINT y[2] = { 32u, 32u };
    D9_OBJECT *shaders[4];
    D9_OBJECT *halves;
    DWORD argb[2];
    HRESULT hr = 0;
    int pass = 1;
    int i;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Sets9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "sets9");
    for (i = 0; i < 4; ++i) {
        shaders[i] = 0;
        if (hr == 0) {
            hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
                device, i == 0 ? d9_ps14_sets
                               : (i == 1 ? d9_ps20_sets
                                         : (i == 2 ? d9_ps14_late
                                                   : d9_ps14_light)),
                &shaders[i]);
        }
    }
    d9_hx("Sets9CreateHr", (DWORD)hr);
    halves = d9_halves_texture(device);
    if (hr != 0 || shaders[3] == 0 || halves == 0) {
        d9_line("Sets9", "NO-SHADER");
        for (i = 0; i < 4; ++i) {
            d9_release(shaders[i]);
        }
        d9_release(halves);
        return 0;
    }
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, pick[0], 4u);
    for (i = 0; i < 2; ++i) {
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                            shaders[i]);
        d9_sets_quad(device, 0);
        pass = d9_centre_is(device, i == 0 ? "Sets9Ps14Order"
                                           : "Sets9Ps20Order",
                            0xff4080bful) && pass;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, halves);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shaders[2]);
    d9_sets_quad(device, 1);
    if (d9_read(device, "Sets9Ps14Late", 2ul, x, y, argb)) {
        int right = d9_matches(argb[0], D9_RED) &&
                    d9_matches(argb[1], D9_GREEN);

        d9_hx("Sets9Ps14LatePixel0", argb[0]);
        d9_hx("Sets9Ps14LatePixel1", argb[1]);
        d9_line("Sets9Ps14Late", right ? "PASS" : "FAIL");
        pass = right && pass;
    } else {
        pass = 0;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 2ul, halves);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shaders[3]);
    d9_light_quad(device);
    if (d9_read(device, "Sets9Ps14Light", 2ul, x, y, argb)) {
        int right = d9_matches(argb[0], D9_RED) &&
                    d9_matches(argb[1], 0xff000000ul);

        d9_hx("Sets9Ps14LightPixel0", argb[0]);
        d9_hx("Sets9Ps14LightPixel1", argb[1]);
        d9_line("Sets9Ps14Light", right ? "PASS" : "FAIL");
        pass = right && pass;
    } else {
        pass = 0;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 2ul, 0);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    for (i = 0; i < 4; ++i) {
        d9_release(shaders[i]);
    }
    d9_release(halves);
    d9_line("Sets9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * The PS 1.3 row (step 4e), where the HAL reports PS 2.0: tex t0 samples
 * stage 0, texreg2ar t1 samples stage 1 at t0's (a, r), then t0 t1 times
 * c1 (1, 0.25, 1, 0.5), _x2. Stage 1 is cyan throughout. A yellow stage
 * 0 draws (0, 0.5, 0, 1), dark green; a cyan one swapped in draws (0,
 * 0.5, 2, 1), azure once the target clamps it. 1 when right, or skipped.
 */
static int d9_ps13(D9_OBJECT *device)
{
    static const float scale[4] = { 1.0f, 0.25f, 1.0f, 0.5f };
    D9_OBJECT *shader = 0;
    D9_OBJECT *yellow;
    D9_OBJECT *cyan;
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Ps13", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "ps13-texreg");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps13_texreg, &shader);
    d9_hx("Ps13CreateHr", (DWORD)hr);
    yellow = d9_texture(device, D9_YELLOW, "Ps13YellowHr");
    cyan = d9_texture(device, D9_CYAN, "Ps13CyanHr");
    if (hr != 0 || shader == 0 || yellow == 0 || cyan == 0) {
        d9_line("Ps13", "NO-SHADER");
        d9_release(shader);
        d9_release(yellow);
        d9_release(cyan);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    hr = ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 1u, scale, 1u);
    d9_hx("Ps13ConstSetHr", (DWORD)hr);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 1ul, cyan);
    hr = ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                             yellow);
    d9_hx("Ps13SetTextureHr", (DWORD)hr);
    pass = d9_ps_quad(device, "Ps13Stage0Yellow", D9_DARK_GREEN);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, cyan);
    pass = d9_ps_quad(device, "Ps13Stage0Cyan", D9_AZURE) && pass;
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 1ul, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    d9_release(yellow);
    d9_release(cyan);
    d9_line("Ps13", pass ? "PASS" : "FAIL");
    return pass;
}

/*   dcl v0; dcl t1.xy; mov r0, v0; mov r0.x, t1.x; mov oC0, r0 */
static const DWORD d9_ps_decl_float[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0x900f0000ul,
    0x0200001ful, 0x80000000ul, 0xb0030001ul,
    0x02000001ul, 0x800f0000ul, 0x90e40000ul,
    0x02000001ul, 0x80010000ul, 0xb0000001ul,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/* vs_2_0 (output registers: oPos type 4, oD# 5, oT# 6):
 *   dcl_position v0; def c0, 0, 0.5, 1, 1; def c1, 1, 0.25, 0, 0;
 *   mov oPos, v0; mov oD0, c0; mov oT1, c1 */
static const DWORD d9_vs_decl_float[] = {
    0xfffe0200ul,
    0x0200001ful, 0x80000000ul, 0x900f0000ul,
    0x05000051ul, 0xa00f0000ul, 0x00000000ul, 0x3f000000ul, 0x3f800000ul,
        0x3f800000ul,
    0x05000051ul, 0xa00f0001ul, 0x3f800000ul, 0x3e800000ul, 0x00000000ul,
        0x00000000ul,
    0x02000001ul, 0xc00f0000ul, 0x90e40000ul,
    0x02000001ul, 0xd00f0000ul, 0xa0e40000ul,
    0x02000001ul, 0xe00f0001ul, 0xa0e40001ul,
    0x0000fffful
};

/*
 * A vs_2_0's outputs through the core, where the HAL reports PS 2.0: the
 * vertex shader writes oD0 (0, 0.5, 1, 1) and oT1 (1, 0.25) and no oT0,
 * and the pixel shader returns (t1.x, v0.g, v0.b, v0.a), FFFF80FF. Under
 * software vertex processing the runtime runs the vertex shader and
 * sends the results in a declaration of its own (for a vs_3_0, FLOAT4
 * colours: docs\decisions\2026-12-06-sm3-swvp-measurement.md), which
 * V9XD7.LOG's dx9-decl lines show. The runtime refuses a fixed-function
 * draw whose declaration no FVF describes (DrawPrimitiveUP
 * D3DERR_INVALIDCALL, nothing sent), so a shader's outputs are how such
 * a declaration reaches a driver. The quad is clip space, x and y -1 to
 * 1. A draw the core cannot lay out leaves the blue clear. 1 when right,
 * or skipped.
 */
static int d9_vs20_outputs(D9_OBJECT *device)
{
    /* D3DVERTEXELEMENT9 as WORDs: stream, offset, type | method << 8,
     * usage | index << 8: POSITION FLOAT3 (type 2, usage 0), then
     * D3DDECL_END. */
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    static const float quad[18] = {
        -1.0f,  1.0f, 0.5f,   1.0f,  1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         1.0f,  1.0f, 0.5f,   1.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f
    };
    static const UINT x[1] = { D9_SIDE / 2u };
    static const UINT y[1] = { D9_SIDE / 2u };
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[1];
    HRESULT hr;
    int pass = 0;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Vs20Outputs", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "vs20-outputs");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    d9_hx("Vs20DeclHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_vs_decl_float, &vs);
    d9_hx("Vs20VsHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_decl_float, &ps);
    d9_hx("Vs20PsHr", (DWORD)hr);
    if (decl == 0 || vs == 0 || ps == 0) {
        d9_line("Vs20Outputs", "NO-SHADER");
        d9_release(decl);
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, quad, 3u * sizeof(float));
    d9_hx("Vs20OutputsDrawHr", (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "Vs20Outputs", 1ul, x, y, argb)) {
        d9_hx("Vs20OutputsPixel", argb[0]);
        pass = d9_matches(argb[0], 0xffff80fful);
    } else {
        d9_line("Vs20Outputs", "FORMAT");
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    d9_release(decl);
    d9_release(vs);
    d9_release(ps);
    d9_line("Vs20Outputs", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * The first Shader Model 3.0 row (the PS 3.0 step of docs\plans\
 * directx9c-shader-model-3.md), where the HAL reports PS 3.0: the vs_3_0
 * and ps_3_0 of tools\diag\sm3-effects\sm3_vs_outputs.fx, as fxc tokens
 * (d3d9_probe_sm3.h), on this program's software-vertex-processing
 * device. The vertex shader writes TEXCOORD0-7 and COLOR0-1, constants
 * a colour could not carry; the pixel shader checks each by semantic and
 * draws green, or red naming the first wrong one. c0-c3, the shader's
 * WorldViewProj, are the identity, so the quad's positions are clip
 * space. What the runtime then hands the driver (its vertex declaration,
 * V9XD7.LOG's dx9-decl lines, and the ps_3_0 dcls, V9XPS.LOG's ps9-code)
 * is the measurement this row was added for. 1 when right, or skipped.
 */
static int d9_sm3_outputs(D9_OBJECT *device)
{
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    /* D3DVERTEXELEMENT9 as WORDs: stream, offset, type | method << 8,
     * usage | index << 8. POSITION FLOAT3 (type 2), then D3DDECL_END
     * (stream FFh, type UNUSED 17). */
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    /* Two triangles over the target, clip space, z 0.5. */
    static const float quad[18] = {
        -1.0f,  1.0f, 0.5f,   1.0f,  1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         1.0f,  1.0f, 0.5f,   1.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f
    };
    static const UINT x[1] = { D9_SIDE / 2u };
    static const UINT y[1] = { D9_SIDE / 2u };
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[1];
    HRESULT hr;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3Outputs", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "sm3-outputs");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    d9_hx("Sm3DeclHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_outputs_vs, &vs);
    d9_hx("Sm3VsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_outputs_ps, &ps);
    d9_hx("Sm3PsCreateHr", (DWORD)hr);
    if (decl == 0 || vs == 0 || ps == 0) {
        d9_line("Sm3Outputs", "NO-SHADER");
        d9_release(decl);
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, quad, 3u * sizeof(float));
    d9_hx("Sm3OutputsDrawHr", (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "Sm3Outputs", 1ul, x, y, argb)) {
        d9_hx("Sm3OutputsPixel", argb[0]);
        pass = d9_matches(argb[0], D9_GREEN);
    } else {
        d9_line("Sm3Outputs", "FORMAT");
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    d9_release(decl);
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3Outputs", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Pixel shader 3.0's flow control (slice 5b), where the HAL reports PS
 * 3.0: tools\diag\sm3-effects\sm3_flow_hlsl.fx's pair as fxc compiled it.
 * The ps_3_0 runs rep i0 with a break inside an if, an if/else on y, and
 * if b0 around a nested rep, with i0 = 8 and b0 = TRUE set here, so the
 * integer and boolean constants reach the driver (SETPIXELSHADERCONSTI/B).
 * Each of eight bands across x has its own loop count; each is read above
 * and below the middle, where the if/else goes each way. Green when all
 * sixteen are, else red (the loop), blue (the if/else) or yellow (b0 or
 * the nested rep). 1 when right, or skipped.
 */
static int d9_sm3_flow(D9_OBJECT *device)
{
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    /* POSITION FLOAT3, then D3DDECL_END, as d9_sm3_outputs's. */
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    static const float quad[18] = {
        -1.0f,  1.0f, 0.5f,   1.0f,  1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         1.0f,  1.0f, 0.5f,   1.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f
    };
    static const int count[4] = { 8, 0, 1, 0 };
    static const BOOL flip[1] = { TRUE };
    UINT x[16];
    UINT y[16];
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[16];
    char key[24];
    HRESULT hr;
    DWORD i;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3Flow", "SKIP-NOT-CLAIMED");
        return 1;
    }

    /* Band k's middle, a quarter of the way down and up. */
    for (i = 0ul; i < 16ul; ++i) {
        x[i] = (UINT)((2ul * (i & 7ul) + 1ul) * D9_SIDE / 16ul);
        y[i] = (UINT)(i < 8ul ? D9_SIDE / 4u : 3u * D9_SIDE / 4u);
    }

    d9_line("Stage", "sm3-flow");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    d9_hx("Sm3FlowDeclHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_flow_vs, &vs);
    d9_hx("Sm3FlowVsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_flow_ps, &ps);
    d9_hx("Sm3FlowPsCreateHr", (DWORD)hr);
    if (decl == 0 || vs == 0 || ps == 0) {
        d9_line("Sm3Flow", "NO-SHADER");
        d9_release(decl);
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    hr = ((d9_ps_const_i_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_I])(
        device, 0u, count, 1u);
    d9_hx("Sm3FlowConstIHr", (DWORD)hr);
    hr = ((d9_ps_const_b_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_B])(
        device, 0u, flip, 1u);
    d9_hx("Sm3FlowConstBHr", (DWORD)hr);

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, quad, 3u * sizeof(float));
    d9_hx("Sm3FlowDrawHr", (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "Sm3Flow", 16ul, x, y, argb)) {
        pass = 1;
        for (i = 0ul; i < 16ul; ++i) {
            wsprintfA(key, "Sm3FlowPixel%lu", (unsigned long)i);
            d9_hx(key, argb[i]);
            if (!d9_matches(argb[i], D9_GREEN)) {
                pass = 0;
            }
        }
    } else {
        d9_line("Sm3Flow", "FORMAT");
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    d9_release(decl);
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3Flow", pass ? "PASS" : "FAIL");
    return pass;
}

/* The identity, for a vs_3_0 WorldViewProj wherever fxc put it. */
static const float d9_identity[16] = {
    1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
};

/*
 * One full-target quad under vs and ps (vs_3_0's c0-c3 the identity, so
 * the quad is clip space), cleared to magenta first, read at count of
 * the four quadrant centres into argb. 1 when it could be read.
 */
static int d9_sm3_quad(D9_OBJECT *device, D9_OBJECT *vs, D9_OBJECT *ps,
                       const char *prefix, DWORD count, DWORD *argb)
{
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    static const float quad[18] = {
        -1.0f,  1.0f, 0.5f,   1.0f,  1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         1.0f,  1.0f, 0.5f,   1.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f
    };
    static const UINT x[4] = { 16u, 48u, 16u, 48u };
    static const UINT y[4] = { 16u, 16u, 48u, 48u };
    D9_OBJECT *decl = 0;
    char key[32];
    HRESULT hr;
    int read;

    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    if (decl == 0) {
        wsprintfA(key, "%sDeclHr", prefix);
        d9_hx(key, (DWORD)hr);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_MAGENTA, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, quad, 3u * sizeof(float));
    wsprintfA(key, "%sDrawHr", prefix);
    d9_hx(key, (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    read = d9_read(device, prefix, count, x, y, argb);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    d9_release(decl);
    return read;
}

/*
 * Pixel shader 3.0's high constants (slice 5e), where the HAL reports PS
 * 3.0: tools\diag\sm3-effects\sm3_high_constants.fx's pair as fxc
 * compiled it, every fifth of c0-c220 summed and c223 read, with the
 * application setting all of c0-c223: c_i = (i, 0, 0, 1), c223 =
 * (0.001, 0, 0, 1). Green when right, red (how far in green and blue) or
 * blue for c223. 1 when right, or skipped.
 */
static int d9_sm3_constants(D9_OBJECT *device)
{
    static float table[224 * 4];
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[4];
    char key[28];
    HRESULT hr;
    DWORD i;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3Constants", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "sm3-constants");
    for (i = 0ul; i < 224ul; ++i) {
        table[4ul * i] = i == 223ul ? 0.001f : (float)i;
        table[4ul * i + 1ul] = 0.0f;
        table[4ul * i + 2ul] = 0.0f;
        table[4ul * i + 3ul] = 1.0f;
    }
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_constants_vs, &vs);
    d9_hx("Sm3ConstantsVsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_constants_ps, &ps);
    d9_hx("Sm3ConstantsPsCreateHr", (DWORD)hr);
    if (vs == 0 || ps == 0) {
        d9_line("Sm3Constants", "NO-SHADER");
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    hr = ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, table, 224u);
    d9_hx("Sm3ConstantsSetHr", (DWORD)hr);
    /* The effect binds Table to c0 for both shaders, so fxc put the
     * vs_3_0's WorldViewProj at c224: the identity there too, or every
     * vertex lands on the origin (the first runs, 2026-12-06: the
     * target left as cleared). d9_sm3_quad sets c0-c3 as well. */
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 224u, d9_identity, 4u);
    if (d9_sm3_quad(device, vs, ps, "Sm3Constants", 4ul, argb)) {
        pass = 1;
        for (i = 0ul; i < 4ul; ++i) {
            wsprintfA(key, "Sm3ConstantsPixel%lu", (unsigned long)i);
            d9_hx(key, argb[i]);
            if (!d9_matches(argb[i], D9_GREEN)) {
                pass = 0;
            }
        }
    } else {
        d9_line("Sm3Constants", "FORMAT");
    }
    d9_release(ps);
    ps = 0;

    /* The smallest case beside it: mov oC0, c40, c40 set green. */
    table[4ul * 40ul] = 0.0f;
    table[4ul * 40ul + 1ul] = 1.0f;
    table[4ul * 40ul + 2ul] = 0.0f;
    table[4ul * 40ul + 3ul] = 1.0f;
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_c40_ps, &ps);
    d9_hx("Sm3ConstantsC40PsCreateHr", (DWORD)hr);
    if (ps != 0) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 0u, table, 224u);
        if (d9_sm3_quad(device, vs, ps, "Sm3ConstantsC40", 1ul, argb)) {
            d9_hx("Sm3ConstantsC40Pixel", argb[0]);
            if (!d9_matches(argb[0], D9_GREEN)) {
                pass = 0;
            }
        } else {
            pass = 0;
        }
    } else {
        pass = 0;
    }
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3Constants", pass ? "PASS" : "FAIL");
    return pass;
}

static int d9_channel_near(DWORD x, float want, DWORD channel);

/*
 * Long ps_3_0 programs (the 512-slot storage before the PS 3.0 claim),
 * where the HAL reports PS 3.0. First tools\diag\sm3-effects\
 * sm3_constants.fx as fxc compiled it: about 234 slots reading all of
 * c0-c223, more than the shader table held a program of before; c_i =
 * (i, 0, 0, 1) to c219, c220 = (0, 1, 24090, 0.5), c221 = (219, 0, 0,
 * 1), c222 = (10^6, 0, 0, 0), c223 = (0.001, 0, 0, 1); green when right.
 * Then d3d9_probe_sm3_asm.h's 512-slot program, which lowers past an
 * engine's 2048-word kernel entry: its colour is worked out here and the
 * pixel held to it within two 8-bit steps (red, green, blue; the target
 * is X8R8G8B8). 1 when right, or skipped.
 */
static int d9_sm3_long(D9_OBJECT *device)
{
    static const float t0[4] = { 1.0f, -0.5f, 0.0f, 3.5f };
    static float table[224 * 4];
    static DWORD tokens[D9_SM3_LONG512_DWORDS];
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    float want[4];
    DWORD argb[4];
    char key[24];
    HRESULT hr;
    DWORD i;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3Long", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "sm3-long");
    for (i = 0ul; i < 224ul; ++i) {
        table[4ul * i] = (float)i;
        table[4ul * i + 1ul] = 0.0f;
        table[4ul * i + 2ul] = 0.0f;
        table[4ul * i + 3ul] = 1.0f;
    }
    table[4ul * 220ul] = 0.0f;
    table[4ul * 220ul + 1ul] = 1.0f;
    table[4ul * 220ul + 2ul] = 24090.0f;
    table[4ul * 220ul + 3ul] = 0.5f;
    table[4ul * 221ul] = 219.0f;
    table[4ul * 222ul] = 1000000.0f;
    table[4ul * 222ul + 3ul] = 0.0f;
    table[4ul * 223ul] = 0.001f;
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_long_vs, &vs);
    d9_hx("Sm3LongVsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_long_ps, &ps);
    d9_hx("Sm3LongPsCreateHr", (DWORD)hr);
    if (vs == 0 || ps == 0) {
        d9_line("Sm3Long", "NO-SHADER");
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, table, 224u);
    /* Table binds c0 in the vertex shader too: WorldViewProj at c224. */
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 224u, d9_identity, 4u);
    if (d9_sm3_quad(device, vs, ps, "Sm3Long", 4ul, argb)) {
        pass = 1;
        for (i = 0ul; i < 4ul; ++i) {
            wsprintfA(key, "Sm3LongPixel%lu", (unsigned long)i);
            d9_hx(key, argb[i]);
            if (!d9_matches(argb[i], D9_GREEN)) {
                pass = 0;
            }
        }
    } else {
        d9_line("Sm3Long", "FORMAT");
    }
    d9_release(vs);
    d9_release(ps);
    vs = 0;
    ps = 0;

    /* The 512-slot program behind sm3_vs_outputs.fx's vertex shader. */
    for (i = 1ul; i < 224ul; ++i) {
        d9_sm3_long512_constant(i, &table[4ul * i]);
    }
    d9_sm3_long512_want(t0, want);
    d9_sm3_long512(tokens);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_outputs_vs, &vs);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, tokens, &ps);
    d9_hx("Sm3Long512PsCreateHr", (DWORD)hr);
    if (vs == 0 || ps == 0) {
        d9_release(vs);
        d9_release(ps);
        d9_line("Sm3Long", "NO-SHADER-512");
        return 0;
    }
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, table, 224u);
    if (d9_sm3_quad(device, vs, ps, "Sm3Long512", 1ul, argb)) {
        d9_hx("Sm3Long512Pixel", argb[0]);
        if (!d9_channel_near((argb[0] >> 16) & 0xfful, want[0], 0ul) ||
            !d9_channel_near((argb[0] >> 8) & 0xfful, want[1], 1ul) ||
            !d9_channel_near(argb[0] & 0xfful, want[2], 2ul)) {
            pass = 0;
        }
    } else {
        pass = 0;
    }
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3Long", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * x, d9_pixel's 8-bit form of channel (0 red, 1 green, 2 blue) of the
 * buffer d9_read last read, within 0.01 of want on [0, 1], or within one
 * of the channel's own steps where that is wider. At R5G6B5 a step is
 * 1/31 or 1/63: the 4570 wrote Sm3Temps' colour rounded to the nearest
 * level (R 25.70 to 26, B 19.50 to 20, 2026-12-11), which a fixed 0.01
 * failed. The level is read back from x's top bits, not x / 255: d9_pixel
 * shifts, so level 26 of 31 reads D0h, 0.816, not 0.839.
 */
static int d9_channel_near(DWORD x, float want, DWORD channel)
{
    DWORD bits = d9_read_bits[channel];
    float top = (float)((1ul << bits) - 1ul);
    float got = (float)(x >> (8ul - bits)) / top;
    float limit = 1.0f / top;
    float d = got - want;

    if (limit < 0.01f) {
        limit = 0.01f;
    }
    return d <= limit && d >= -limit;
}

/*
 * Pixel shader 3.0's r12-r31 (slice 5e), where the HAL reports PS 3.0:
 * d3d9_probe_sm3_asm.h's hand-assembled chain r11-r31 from TEXCOORD0
 * (sm3_vs_outputs.fx's vs_3_0, which writes (1, -0.5, 0, 3.5) there).
 * The colour is worked out here the same way and the pixel held to it
 * by d9_channel_near. A program past r11 allocates more VGPRs than
 * the others (vi_ps20.h), which this checks the card takes. 1 when
 * right, or skipped.
 */
static int d9_sm3_temps(D9_OBJECT *device)
{
    static const float t0[4] = { 1.0f, -0.5f, 0.0f, 3.5f };
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    float r[4];
    float next[4];
    float r12[4];
    float want[4];
    DWORD argb[1];
    HRESULT hr;
    DWORD n;
    DWORD k;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3Temps", "SKIP-NOT-CLAIMED");
        return 1;
    }

    for (k = 0ul; k < 4ul; ++k) {
        r[k] = t0[k];
    }
    for (n = 12ul; n <= 31ul; ++n) {
        for (k = 0ul; k < 4ul; ++k) {
            next[k] = r[(k + 1ul) & 3ul] * 0.5f + t0[k];
        }
        for (k = 0ul; k < 4ul; ++k) {
            r[k] = next[k];
            if (n == 12ul) {
                r12[k] = next[k];
            }
        }
    }
    r[0] += r12[3];
    r[1] += r12[2];
    for (k = 0ul; k < 4ul; ++k) {
        want[k] = r[k] * 0.0625f + 0.5f;
    }

    d9_line("Stage", "sm3-temps");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_outputs_vs, &vs);
    d9_hx("Sm3TempsVsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_temps_ps, &ps);
    d9_hx("Sm3TempsPsCreateHr", (DWORD)hr);
    if (vs == 0 || ps == 0) {
        d9_line("Sm3Temps", "NO-SHADER");
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    if (d9_sm3_quad(device, vs, ps, "Sm3Temps", 1ul, argb)) {
        d9_hx("Sm3TempsPixel", argb[0]);
        /* Red, green and blue: the back buffer is X8R8G8B8, whose
         * fourth byte reads FFh whatever w was. */
        pass = d9_channel_near((argb[0] >> 16) & 0xfful, want[0], 0ul) &&
               d9_channel_near((argb[0] >> 8) & 0xfful, want[1], 1ul) &&
               d9_channel_near(argb[0] & 0xfful, want[2], 2ul);
    } else {
        d9_line("Sm3Temps", "FORMAT");
    }
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3Temps", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Sm3Limits (after the PS 3.0 claim): the claimed flow-control limits on
 * the card. d9_sm3_nest24_ps and d9_sm3_nest24_false_ps nest 24 dynamic
 * ifs (PS20DynamicFlowControlDepth), d9_sm3_loop4_ps four loops of 13
 * (PS20StaticFlowControlDepth; 28561 iterations, under the 65535
 * instructions executed). Each draws green when right
 * (d9_sm3_quad's first point). 1 when all three do, or skipped.
 */
static int d9_sm3_limits_case(D9_OBJECT *device, D9_OBJECT *vs,
                              const DWORD *tokens, const char *key)
{
    D9_OBJECT *ps = 0;
    DWORD argb[1];
    char line[48];
    HRESULT hr;
    int pass = 0;

    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, tokens, &ps);
    wsprintfA(line, "%sPsCreateHr", key);
    d9_hx(line, (DWORD)hr);
    if (ps == 0) {
        d9_line(key, "NO-SHADER");
        return 0;
    }
    if (d9_sm3_quad(device, vs, ps, key, 1ul, argb)) {
        wsprintfA(line, "%sPixel", key);
        d9_hx(line, argb[0]);
        pass = d9_matches(argb[0], D9_GREEN);
    } else {
        d9_line(key, "FORMAT");
    }
    d9_release(ps);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

static int d9_sm3_limits(D9_OBJECT *device)
{
    D9_OBJECT *vs = 0;
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3Limits", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "sm3-limits");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_outputs_vs, &vs);
    d9_hx("Sm3LimitsVsCreateHr", (DWORD)hr);
    if (vs == 0) {
        d9_line("Sm3Limits", "NO-SHADER");
        return 0;
    }
    pass = d9_sm3_limits_case(device, vs, d9_sm3_nest24_ps,
                              "Sm3LimitsNest24");
    pass = d9_sm3_limits_case(device, vs, d9_sm3_nest24_false_ps,
                              "Sm3LimitsNest24False") && pass;
    pass = d9_sm3_limits_case(device, vs, d9_sm3_loop4_ps,
                              "Sm3LimitsLoop4") && pass;
    d9_release(vs);
    d9_line("Sm3Limits", pass ? "PASS" : "FAIL");
    return pass;
}

/* An 8 x 8 managed A8R8G8B8 texture of four levels, level k red k x 40h
 * (k / 4 near enough), for texldl and texldd to tell the levels apart;
 * 0 when it cannot be made. */
#define D9_LEVELS_SIDE 8u
#define D9_LEVELS      4u

static D9_OBJECT *d9_levels_texture(D9_OBJECT *device)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT level;
    UINT side;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_LEVELS_SIDE, D9_LEVELS_SIDE, D9_LEVELS, 0ul,
        D9_FMT_A8R8G8B8, D9_POOL_MANAGED, &texture, 0);
    d9_hx("Sm3LodTextureHr", (DWORD)hr);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    /* How many levels the runtime gave it: fewer than four means it
     * clamped the count (the mip issue, 2026-12-07). */
    d9_hx("Sm3LodLevels",
          ((d9_level_count_fn)texture->vtbl[TEX9_GET_LEVEL_COUNT])(texture));
    for (level = 0u; level < D9_LEVELS; ++level) {
        side = D9_LEVELS_SIDE >> level;
        d9_zero(&locked, sizeof(locked));
        hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(
            texture, level, &locked, 0, 0ul);
        if (hr != 0 || locked.bits == 0) {
            d9_hx("Sm3LodLockHr", (DWORD)hr);
            d9_release(texture);
            return 0;
        }
        for (y = 0u; y < side; ++y) {
            DWORD *row = (DWORD *)((BYTE *)locked.bits +
                                   (INT)y * locked.pitch);

            for (x = 0u; x < side; ++x) {
                row[x] = 0xff000000ul | ((DWORD)(level * 0x40u) << 16);
            }
        }
        ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, level);
    }
    return texture;
}

/*
 * One of Sm3LodDeriv's derivative probes (d9_sm3_deriv_*_ps), with the
 * row's declaration and vertex shader still set: the quad drawn over
 * cyan, then the eight pixels one SIMD8 dispatch shades (two 2x2
 * subspans, x 16-19, y 16-17) logged and held to want. Logs key PASS or
 * FAIL; the row's result does not depend on it.
 */
static void d9_sm3_deriv_probe(D9_OBJECT *device, const DWORD *tokens,
                               const float *quad, const char *key,
                               const float want[3])
{
    static const UINT x[8] = { 16u, 17u, 16u, 17u, 18u, 19u, 18u, 19u };
    static const UINT y[8] = { 16u, 16u, 17u, 17u, 16u, 16u, 17u, 17u };
    D9_OBJECT *ps = 0;
    DWORD argb[8];
    char line[40];
    HRESULT hr;
    DWORD i;
    int pass = 0;

    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, tokens, &ps);
    wsprintfA(line, "%sPsCreateHr", key);
    d9_hx(line, (DWORD)hr);
    if (ps == 0) {
        d9_line(key, "NO-SHADER");
        return;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_CYAN, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, quad, 3u * sizeof(float));
    wsprintfA(line, "%sDrawHr", key);
    d9_hx(line, (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, key, 8ul, x, y, argb)) {
        pass = 1;
        for (i = 0ul; i < 8ul; ++i) {
            wsprintfA(line, "%sPixel%lu_%lu", key, (unsigned long)x[i],
                      (unsigned long)y[i]);
            d9_hx(line, argb[i]);
            if (!d9_channel_near((argb[i] >> 16) & 0xfful, want[0], 0ul) ||
                !d9_channel_near((argb[i] >> 8) & 0xfful, want[1], 1ul) ||
                !d9_channel_near(argb[i] & 0xfful, want[2], 2ul)) {
                pass = 0;
            }
        }
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(ps);
    d9_line(key, pass ? "PASS" : "FAIL");
}

/*
 * Pixel shader 3.0's derivatives, explicit levels and v#[aL] (slice 5d),
 * where the HAL reports PS 3.0: tools\diag\sm3-effects\
 * sm3_lod_deriv_hlsl.fx's pair as fxc compiled it, c0 = 64 (the target),
 * i0 = 4 (the loop over TEXCOORD0-3), s0 a four-level texture with
 * point filtering between levels. The shader checks dsx/dsy against
 * vPos's and the position's known steps, the v0[aL] sum, texldl's level
 * 2 and texldd's level 1, and draws green, or red, blue, yellow or
 * magenta for the first wrong. Four points, cleared to cyan first. 1
 * when right, or skipped.
 */
static int d9_sm3_lod_deriv(D9_OBJECT *device)
{
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    static const float size[4] = { (float)D9_SIDE, 0.0f, 0.0f, 0.0f };
    static const int count[4] = { 4, 0, 1, 0 };
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    static const float quad[18] = {
        -1.0f,  1.0f, 0.5f,   1.0f,  1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         1.0f,  1.0f, 0.5f,   1.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f
    };
    static const UINT x[4] = { 16u, 48u, 16u, 48u };
    static const UINT y[4] = { 16u, 16u, 48u, 48u };
    static const float deriv_vpos_want[3] = { 0.75f, 0.75f, 0.5f };
    static const float deriv_input_want[3] = { 0.75f, 0.25f, 0.5f };
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    D9_OBJECT *texture = 0;
    DWORD argb[4];
    char key[24];
    HRESULT hr;
    DWORD i;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3LodDeriv", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "sm3-lod-deriv");
    texture = d9_levels_texture(device);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    d9_hx("Sm3LodDeclHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_lod_vs, &vs);
    d9_hx("Sm3LodVsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_lod_ps, &ps);
    d9_hx("Sm3LodPsCreateHr", (DWORD)hr);
    if (texture == 0 || decl == 0 || vs == 0 || ps == 0) {
        d9_line("Sm3LodDeriv", "NO-SHADER");
        d9_release(texture);
        d9_release(decl);
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, size, 1u);
    ((d9_ps_const_i_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_I])(
        device, 0u, count, 1u);
    /* The sampler states before the texture: the runtime makes a managed
     * texture's video-memory copy when it is bound (the mip issue's
     * measurement, 2026-12-07). */
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                        texture);

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_CYAN, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, quad, 3u * sizeof(float));
    d9_hx("Sm3LodDrawHr", (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "Sm3Lod", 4ul, x, y, argb)) {
        pass = 1;
        for (i = 0ul; i < 4ul; ++i) {
            wsprintfA(key, "Sm3LodPixel%lu", (unsigned long)i);
            d9_hx(key, argb[i]);
            if (!d9_matches(argb[i], D9_GREEN)) {
                pass = 0;
            }
        }
        /* The first point's colour names the first check that failed
         * (the effect's order), and what the lookup read: yellow carries
         * texldl's red in blue, magenta texldd's in green. */
        if (!pass) {
            DWORD r = (argb[0] >> 16) & 0xfful;
            DWORD g = (argb[0] >> 8) & 0xfful;
            DWORD b = argb[0] & 0xfful;

            if (r >= 0xc0ul && g < 0x40ul && b < 0x40ul) {
                d9_line("Sm3LodFirstWrong", "derivatives");
            } else if (r < 0x40ul && g < 0x40ul && b >= 0xc0ul) {
                d9_line("Sm3LodFirstWrong", "v0[aL]");
            } else if (r >= 0xc0ul && g == 0xfful) {
                d9_line("Sm3LodFirstWrong", "texldl");
                d9_hx("Sm3LodTexldlRed", b);
            } else if (r >= 0xc0ul && b == 0xfful) {
                d9_line("Sm3LodFirstWrong", "texldd");
                d9_hx("Sm3LodTexlddRed", g);
            } else {
                d9_line("Sm3LodFirstWrong", "undrawn");
            }
        }
    } else {
        d9_line("Sm3LodDeriv", "FORMAT");
    }

    /* The derivatives written out (the 4570 drew red, 2026-12-10). */
    d9_sm3_deriv_probe(device, d9_sm3_deriv_vpos_ps, quad, "Sm3DerivVpos",
                       deriv_vpos_want);
    d9_sm3_deriv_probe(device, d9_sm3_deriv_input_ps, quad, "Sm3DerivInput",
                       deriv_input_want);

    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    d9_release(texture);
    d9_release(decl);
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3LodDeriv", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Pixel shader 3.0's vPos and vFace (slice 5c), where the HAL reports PS
 * 3.0: tools\diag\sm3-effects\sm3_vpos_vface_hlsl.fx's pair as fxc
 * compiled it, c0 the target's 64 x 64. The left half is drawn clockwise
 * on the screen (Direct3D's front face), the right half anticlockwise,
 * culling off. Each pixel checks vPos against the pixel its interpolated
 * position names (red, with the x and y errors in green and blue, when
 * off by more than a quarter), then draws vFace's sign: green front,
 * blue back; cleared to magenta first, so an undrawn pixel fails. Four
 * points each side. 1 when right, or skipped.
 */
static int d9_sm3_vpos_vface(D9_OBJECT *device)
{
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    static const float size[4] = { (float)D9_SIDE, (float)D9_SIDE, 0.0f,
                                   0.0f };
    /* POSITION FLOAT3, then D3DDECL_END, as d9_sm3_outputs's. */
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    /* Clip space, z 0.5. Left: top-left, top-middle, bottom-left, then
     * top-middle, bottom-middle, bottom-left, each clockwise as seen.
     * Right: the same corners taken the other way round. */
    static const float halves[36] = {
        -1.0f,  1.0f, 0.5f,   0.0f,  1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         0.0f,  1.0f, 0.5f,   0.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f,
         0.0f,  1.0f, 0.5f,   0.0f, -1.0f, 0.5f,   1.0f,  1.0f, 0.5f,
         1.0f,  1.0f, 0.5f,   0.0f, -1.0f, 0.5f,   1.0f, -1.0f, 0.5f
    };
    /* Each of a 2x2 subspan's four places on both sides: with only the
     * upper-left read, the 4570's swapped x and y offsets passed
     * (2026-12-11). */
    static const UINT x[8] = { 8u, 25u, 8u, 25u, 40u, 57u, 41u, 56u };
    static const UINT y[8] = { 16u, 16u, 49u, 49u, 16u, 17u, 49u, 48u };
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[8];
    char key[28];
    HRESULT hr;
    DWORD i;
    int pass = 0;

    if (d9_ps_version < D9_PS_3_0) {
        d9_line("Sm3VposVface", "SKIP-NOT-CLAIMED");
        return 1;
    }

    d9_line("Stage", "sm3-vpos-vface");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    d9_hx("Sm3VposDeclHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_sm3_vpos_vs, &vs);
    d9_hx("Sm3VposVsCreateHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_sm3_vpos_ps, &ps);
    d9_hx("Sm3VposPsCreateHr", (DWORD)hr);
    if (decl == 0 || vs == 0 || ps == 0) {
        d9_line("Sm3VposVface", "NO-SHADER");
        d9_release(decl);
        d9_release(vs);
        d9_release(ps);
        return 0;
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_CULLMODE, D9_CULL_NONE);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, size, 1u);

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_MAGENTA, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 4u, halves, 3u * sizeof(float));
    d9_hx("Sm3VposDrawHr", (DWORD)hr);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "Sm3Vpos", 8ul, x, y, argb)) {
        pass = 1;
        for (i = 0ul; i < 8ul; ++i) {
            wsprintfA(key, "Sm3VposPixel%lu", (unsigned long)i);
            d9_hx(key, argb[i]);
            if (!d9_matches(argb[i], i < 4ul ? D9_GREEN : D9_BLUE)) {
                pass = 0;
            }
        }
    } else {
        d9_line("Sm3VposVface", "FORMAT");
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    d9_release(decl);
    d9_release(vs);
    d9_release(ps);
    d9_line("Sm3VposVface", pass ? "PASS" : "FAIL");
    return pass;
}

/* A full-target quad at vertex depth z under the bound shader, with c30
 * = depth (the depth shader's oDepth) and c31 = colour, inside the
 * current scene; nothing cleared or read. */
static void d9_depth_quad(D9_OBJECT *device, float z, float depth,
                          const float *colour)
{
    D9_TEX_VERTEX v[6];
    float c30[4];
    int i;

    for (i = 0; i < 4; ++i) {
        c30[i] = depth;
    }
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 30u, c30, 1u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, colour, 1u);
    for (i = 0; i < 6; ++i) {
        v[i].z = z;
        v[i].rhw = 1.0f;
        v[i].u = 0.0f;
        v[i].v = 0.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f;
    v[5] = v[2];
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
}

/* The same under d9_ps_depth_14: depth in the coordinates, colour in c7. */
static void d9_depth_quad_14(D9_OBJECT *device, float z, float depth,
                             const float *colour)
{
    D9_TEX_VERTEX v[6];
    int i;

    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 7u, colour, 1u);
    for (i = 0; i < 6; ++i) {
        v[i].x = i == 1 || i == 3 || i == 4 ? 64.0f : 0.0f;
        v[i].y = i == 2 || i == 4 || i == 5 ? 64.0f : 0.0f;
        v[i].z = z;
        v[i].rhw = 1.0f;
        v[i].u = depth;
        v[i].v = 1.0f;
    }
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
}

/* The back buffer's centre pixel against expected, logged under key. */
static int d9_centre_is(D9_OBJECT *device, const char *key, DWORD expected)
{
    static const UINT x[1] = { D9_SIDE / 2u };
    static const UINT y[1] = { D9_SIDE / 2u };
    DWORD argb[1];
    char line[40];
    int pass;

    if (!d9_read(device, key, 1ul, x, y, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    wsprintfA(line, "%sPixel", key);
    d9_hx(line, argb[0]);
    pass = d9_matches(argb[0], expected);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

static void d9_depth_begin(D9_OBJECT *device)
{
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
        device, 0ul, 0, D9_CLEAR_TARGET | D9_CLEAR_ZBUFFER, D9_BLUE, 1.0f,
        0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
}

/*
 * The shader-depth rows (step 4d; Microsoft Learn's Output Depth
 * Register: oDepth replaces the interpolated depth for the test). A D16
 * depth surface (D24X8 if not), cleared to 1.0, test LESS; the depth
 * shader writes c30.x to oDepth and c31 to oC0. Expected visibility,
 * worked by hand:
 *
 *   VertexControl  red then green at vertex z 0.2 and 0.9 under the
 *             plain shader: red (0.9 > 0.2), so the test reads depth.
 *
 *   Reverse   red at vertex z 0.2 with shader depth 0.8, then green at
 *             vertex z 0.9 with shader depth 0.3: green (0.3 < 0.8);
 *             interpolated depth would keep red (0.9 > 0.2).
 *   NoWrite   red with depth 0.8 and Z writes off, then green at depth
 *             0.9: green (0.9 < the cleared 1.0); red if 0.8 was written.
 *   Alternate green at depth 0.3, then the plain constant shader (no
 *             oDepth) in magenta at vertex z 0.4: green stays (0.4 >
 *             0.3); then at vertex z 0.2: magenta (0.2 < 0.3).
 *   Ps14      Reverse again, under a 1.4 shader's texdepth.
 *
 * 1 when every row is right, or skipped (no PS 2.0, or no depth surface).
 */
static int d9_depth(D9_OBJECT *device)
{
    static const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float magenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
    D9_OBJECT *depth = 0;
    D9_OBJECT *shader = 0;
    D9_OBJECT *plain = 0;
    D9_OBJECT *shader14 = 0;
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Depth", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "depth");
    hr = ((d9_create_depth_fn)device->vtbl[DEV9_CREATE_DEPTH_STENCIL_SURFACE])(
        device, D9_SIDE, D9_SIDE, D9_FMT_D16, 0ul, 0ul, FALSE, &depth, 0);
    d9_hx("DepthD16Hr", (DWORD)hr);
    if (hr != 0 || depth == 0) {
        depth = 0;
        hr = ((d9_create_depth_fn)
                  device->vtbl[DEV9_CREATE_DEPTH_STENCIL_SURFACE])(
            device, D9_SIDE, D9_SIDE, D9_FMT_D24X8, 0ul, 0ul, FALSE, &depth,
            0);
        d9_hx("DepthD24X8Hr", (DWORD)hr);
    }
    if (hr != 0 || depth == 0) {
        d9_line("Depth", "SKIP-NO-DEPTH-SURFACE");
        return 1;
    }
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_depth, &shader);
    d9_hx("DepthShaderHr", (DWORD)hr);
    if (hr != 0 || shader == 0) {
        shader = 0;
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_depth_x, &shader);
        d9_hx("DepthShaderXHr", (DWORD)hr);
    }
    if (hr == 0 && shader != 0) {
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_constant, &plain);
    }
    if (hr != 0 || shader == 0 || plain == 0) {
        d9_line("Depth", "NO-SHADER");
        d9_release(shader);
        d9_release(plain);
        d9_release(depth);
        return 0;
    }
    hr = ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(
        device, depth);
    d9_hx("DepthSetHr", (DWORD)hr);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_ZENABLE, 1ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_ZWRITEENABLE, 1ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZFUNC,
                                                       D9_CMP_LESS);

    /* Control: the same two quads under the plain shader, no oDepth, so
     * the test reads vertex depth: red stays (0.9 > 0.2). Without it a
     * green Reverse could come from no depth test at all. */
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, plain);
    d9_depth_begin(device);
    d9_depth_quad(device, 0.2f, 0.0f, red);
    d9_depth_quad(device, 0.9f, 0.0f, green);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "DepthVertexControl", D9_RED);

    /* Reverse. */
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    d9_depth_begin(device);
    d9_depth_quad(device, 0.2f, 0.8f, red);
    d9_depth_quad(device, 0.9f, 0.3f, green);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "DepthReverse", D9_GREEN) && pass;

    /* NoWrite. */
    d9_depth_begin(device);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_ZWRITEENABLE, 0ul);
    d9_depth_quad(device, 0.2f, 0.8f, red);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_ZWRITEENABLE, 1ul);
    d9_depth_quad(device, 0.2f, 0.9f, green);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "DepthNoWrite", D9_GREEN) && pass;

    /* Alternate. */
    d9_depth_begin(device);
    d9_depth_quad(device, 0.9f, 0.3f, green);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, plain);
    d9_depth_quad(device, 0.4f, 0.0f, magenta);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "DepthAlternateBehind", D9_GREEN) && pass;
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_depth_quad(device, 0.2f, 0.0f, magenta);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "DepthAlternateFront", D9_MAGENTA) && pass;

    /* Ps14. */
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_depth_14, &shader14);
    d9_hx("DepthPs14Hr", (DWORD)hr);
    if (hr == 0 && shader14 != 0) {
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader14);
        d9_depth_begin(device);
        d9_depth_quad_14(device, 0.2f, 0.8f, red);
        d9_depth_quad_14(device, 0.9f, 0.3f, green);
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        pass = d9_centre_is(device, "DepthPs14", D9_GREEN) && pass;
    } else {
        pass = 0;
    }

    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZFUNC,
                                                       D9_CMP_LESSEQUAL);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_ZENABLE, 0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device,
                                                                    0);
    d9_release(shader14);
    d9_release(shader);
    d9_release(plain);
    d9_release(depth);
    d9_line("Depth", pass ? "PASS" : "FAIL");
    return pass;
}

/* A float's bits, as a float render or sampler state takes it. */
static DWORD d9_float_bits(float value)
{
    union {
        float value;
        DWORD bits;
    } converted;

    converted.value = value;
    return converted.bits;
}

/* A full-target quad under the bound shader, c31 = colour, its left edge
 * at depth z_left and its right at z_right; inside the current scene. */
static void d9_bias_quad(D9_OBJECT *device, float z_left, float z_right,
                         const float *colour)
{
    D9_TEX_VERTEX v[6];
    int i;

    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, colour, 1u);
    for (i = 0; i < 6; ++i) {
        v[i].rhw = 1.0f;
        v[i].u = 0.0f;
        v[i].v = 0.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].z = z_left;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].z = z_right;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].z = z_left;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].z = z_right;
    v[5] = v[2];
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
}

/* One depth-bias case: cleared, red flat at red_z, then green from
 * z_left to z_right under the two biases, the pixel at x (row 32) read. */
static int d9_bias_case(D9_OBJECT *device, const char *key, float red_z,
                        float z_left, float z_right, float bias,
                        float slope, UINT x, DWORD expected)
{
    static const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    UINT xs[1];
    UINT ys[1];
    DWORD argb[1];
    char line[40];
    int pass;

    xs[0] = x;
    ys[0] = D9_SIDE / 2u;
    d9_depth_begin(device);
    d9_bias_quad(device, red_z, red_z, red);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_DEPTHBIAS, d9_float_bits(bias));
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_SLOPESCALEDEPTHBIAS, d9_float_bits(slope));
    d9_bias_quad(device, z_left, z_right, green);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_DEPTHBIAS, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_SLOPESCALEDEPTHBIAS, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, 1ul, xs, ys, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    wsprintfA(line, "%sPixel", key);
    d9_hx(line, argb[0]);
    pass = d9_matches(argb[0], expected);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Slice 5f2's depth bias on a D16 and a D24X8 surface, test LESS, each
 * case a pair a factor of two apart around its threshold, so a bias
 * scaled twice too far or half too short fails one of them:
 *
 *   Control   red at 0.5, green at 0.51, no bias: red.
 *   Near      green biased -0.0125: 0.4975 < 0.5, green.
 *   Short     green biased -0.0075: 0.5025 > 0.5, red.
 *   SlopeOff  red at 0.52; green 0.5 at x 0 to 0.564 at x 64 (dz/dx
 *             0.001 a pixel), read at x 15, where green is 0.515 (pixel
 *             centres on whole coordinates): no bias, green.
 *   SlopeFar  slope scale 6: +0.006, past the 0.005 margin, red.
 *   SlopeNear slope scale 3: +0.003, short of it, green.
 */
static int d9_bias_depth(D9_OBJECT *device, D9_OBJECT *plain, DWORD format,
                         const char *name)
{
    D9_OBJECT *depth = 0;
    HRESULT hr;
    char key[40];
    int pass;

    hr = ((d9_create_depth_fn)device->vtbl[DEV9_CREATE_DEPTH_STENCIL_SURFACE])(
        device, D9_SIDE, D9_SIDE, format, 0ul, 0ul, FALSE, &depth, 0);
    wsprintfA(key, "Bias9%sHr", name);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || depth == 0) {
        wsprintfA(key, "Bias9%s", name);
        d9_line(key, "SKIP-NO-DEPTH-SURFACE");
        return 1;
    }
    ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device,
                                                                    depth);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, plain);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_ZENABLE, 1ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_ZWRITEENABLE, 1ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZFUNC,
                                                       D9_CMP_LESS);
    wsprintfA(key, "Bias9%sControl", name);
    pass = d9_bias_case(device, key, 0.5f, 0.51f, 0.51f, 0.0f, 0.0f, 32u,
                        D9_RED);
    wsprintfA(key, "Bias9%sNear", name);
    pass = d9_bias_case(device, key, 0.5f, 0.51f, 0.51f, -0.0125f, 0.0f,
                        32u, D9_GREEN) && pass;
    wsprintfA(key, "Bias9%sShort", name);
    pass = d9_bias_case(device, key, 0.5f, 0.51f, 0.51f, -0.0075f, 0.0f,
                        32u, D9_RED) && pass;
    wsprintfA(key, "Bias9%sSlopeOff", name);
    pass = d9_bias_case(device, key, 0.52f, 0.5f, 0.564f, 0.0f, 0.0f, 15u,
                        D9_GREEN) && pass;
    wsprintfA(key, "Bias9%sSlopeFar", name);
    pass = d9_bias_case(device, key, 0.52f, 0.5f, 0.564f, 0.0f, 6.0f, 15u,
                        D9_RED) && pass;
    wsprintfA(key, "Bias9%sSlopeNear", name);
    pass = d9_bias_case(device, key, 0.52f, 0.5f, 0.564f, 0.0f, 3.0f, 15u,
                        D9_GREEN) && pass;
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZFUNC,
                                                       D9_CMP_LESSEQUAL);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_ZENABLE, 0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device,
                                                                    0);
    d9_release(depth);
    return pass;
}

/*
 * "/biasunit": the size of the depth biases, for an engine whose Bias9
 * fails. Red flat at a depth, green a gap behind it (or, for the slope,
 * d9_bias_depth's ramp in front), and the bias that just changes the pixel
 * found by halving, in millionths. A constant bias in Direct3D's units
 * crosses a gap of 10000 at 10000, a slope scale its 5000000 at 5; a unit
 * k times too large crosses at a kth.
 */
static void d9_bias_unit(D9_OBJECT *device, const char *key, float red_z,
                         float gap, DWORD high, int slope)
{
    static const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    DWORD low = 0ul;
    UINT xs[1];
    UINT ys[1];
    DWORD argb[1];
    char line[40];

    xs[0] = slope ? 15u : 32u;
    ys[0] = 32u;
    while (high - low > (slope ? 2000ul : 2ul)) {
        DWORD middle = (low + high) / 2ul;
        float bias = (float)(long)middle / 1000000.0f;
        DWORD state = slope ? D9_RS_SLOPESCALEDEPTHBIAS : D9_RS_DEPTHBIAS;

        d9_depth_begin(device);
        d9_bias_quad(device, red_z, red_z, red);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, state, d9_float_bits(slope ? bias : -bias));
        if (slope) {
            d9_bias_quad(device, 0.5f, 0.564f, green);
        } else {
            d9_bias_quad(device, red_z + gap, red_z + gap, green);
        }
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, state,
                                                           0ul);
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (!d9_read(device, key, 1ul, xs, ys, argb)) {
            d9_line(key, "FORMAT");
            return;
        }
        if (d9_matches(argb[0], slope ? D9_RED : D9_GREEN)) {
            high = middle;
        } else {
            low = middle;
        }
    }
    wsprintfA(line, "%lu", high);
    d9_line(key, line);
}

static void d9_bias_units(D9_OBJECT *device)
{
    static const DWORD formats[2] = { D9_FMT_D16, D9_FMT_D24X8 };
    D9_OBJECT *plain = 0;
    D9_OBJECT *depth;
    char key[40];
    HRESULT hr;
    int i;

    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &plain);
    d9_hx("BiasUnitPsCreateHr", (DWORD)hr);
    if (hr != 0 || plain == 0) {
        return;
    }
    for (i = 0; i < 2; ++i) {
        const char *name = i == 0 ? "D16" : "D24";

        depth = 0;
        hr = ((d9_create_depth_fn)
                  device->vtbl[DEV9_CREATE_DEPTH_STENCIL_SURFACE])(
            device, D9_SIDE, D9_SIDE, formats[i], 0ul, 0ul, FALSE, &depth,
            0);
        wsprintfA(key, "BiasUnit%sHr", name);
        d9_hx(key, (DWORD)hr);
        if (hr != 0 || depth == 0) {
            continue;
        }
        ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(
            device, depth);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, plain);
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                                D9_FVF_XYZRHW | D9_FVF_TEX1);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ZENABLE, 1ul);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ZWRITEENABLE, 1ul);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ZFUNC, D9_CMP_LESS);
        /* Two gaps at one depth: the unit, and that it is linear. A third
         * near zero: that it does not follow the depth's exponent. */
        wsprintfA(key, "BiasUnit%sGap10000", name);
        d9_bias_unit(device, key, 0.5f, 0.01f, 20000ul, 0);
        wsprintfA(key, "BiasUnit%sGap40000", name);
        d9_bias_unit(device, key, 0.5f, 0.04f, 80000ul, 0);
        wsprintfA(key, "BiasUnit%sNearGap10000", name);
        d9_bias_unit(device, key, 0.02f, 0.01f, 20000ul, 0);
        wsprintfA(key, "BiasUnit%sSlope", name);
        d9_bias_unit(device, key, 0.52f, 0.0f, 16000000ul, 1);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ZENABLE, 0ul);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
        ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(
            device, 0);
        d9_release(depth);
    }
    d9_release(plain);
}

/* One LOD bias case: a 64 x 64 quad that repeats the levels texture
 * eight times (a texel a pixel, LOD 0) under the bias, through the
 * texture shader (shader nonzero, sampler 15) or fixed function (stage
 * 0), the centre against the level's red. */
static int d9_lod_case(D9_OBJECT *device, D9_OBJECT *shader,
                       const char *key, float bias, DWORD expected)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    DWORD sampler = shader != 0 ? 15ul : 0ul;
    D9_TEX_VERTEX v[6];
    int i;

    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, sampler, D9_SAMP_MIPMAPLODBIAS, d9_float_bits(bias));
    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].u = 8.0f; v[1].v = 0.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].u = 0.0f; v[2].v = 8.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].u = 8.0f; v[4].v = 8.0f;
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    if (shader != 0) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, white, 1u);
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, sampler, D9_SAMP_MIPMAPLODBIAS, 0ul);
    return d9_centre_is(device, key, expected);
}

/*
 * Slice 5f2: depth bias and slope-scale depth bias (d9_bias_depth, D16
 * then D24X8) under the plain constant shader, then the mip LOD bias:
 * the four-level texture at LOD 0 with point mips, biased 1 and 2 (level
 * 1, red 40h; level 2, red 80h) and -1 (clamped to level 0, black),
 * through the texture shader and in fixed function. 1 when right, or
 * skipped (not claimed, or no PS 2.0).
 */
static int d9_bias9(D9_OBJECT *device)
{
    D9_OBJECT *plain = 0;
    D9_OBJECT *textured = 0;
    D9_OBJECT *levels;
    HRESULT hr;
    int pass;
    int pathway;

    if ((d9_raster_caps & D9_PRASTERCAPS_BIAS9) != D9_PRASTERCAPS_BIAS9 ||
        d9_ps_version < D9_PS_2_0) {
        d9_line("Bias9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "bias9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &plain);
    if (hr == 0 && plain != 0) {
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_texture, &textured);
    }
    d9_hx("Bias9PsCreateHr", (DWORD)hr);
    levels = d9_levels_texture(device);
    if (hr != 0 || plain == 0 || textured == 0 || levels == 0) {
        d9_line("Bias9", "NO-SHADER-OR-TEXTURE");
        d9_release(plain);
        d9_release(textured);
        d9_release(levels);
        return 0;
    }
    pass = d9_bias_depth(device, plain, D9_FMT_D16, "D16");
    pass = d9_bias_depth(device, plain, D9_FMT_D24X8, "D24") && pass;

    for (pathway = 0; pathway < 2; ++pathway) {
        DWORD sampler = pathway == 0 ? 15ul : 0ul;
        D9_OBJECT *ps = pathway == 0 ? textured : 0;

        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, sampler,
                                                             levels);
        ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
            device, sampler, D9_SAMP_MINFILTER, D9_TEXF_POINT);
        ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
            device, sampler, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
        ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
            device, sampler, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
        pass = d9_lod_case(device, ps,
                           pathway == 0 ? "Bias9PsLod0" : "Bias9FfLod0",
                           0.0f, 0xff000000ul) && pass;
        pass = d9_lod_case(device, ps,
                           pathway == 0 ? "Bias9PsLod1" : "Bias9FfLod1",
                           1.0f, 0xff400000ul) && pass;
        pass = d9_lod_case(device, ps,
                           pathway == 0 ? "Bias9PsLod2" : "Bias9FfLod2",
                           2.0f, 0xff800000ul) && pass;
        pass = d9_lod_case(device, ps,
                           pathway == 0 ? "Bias9PsLodNeg" : "Bias9FfLodNeg",
                           -1.0f, 0xff000000ul) && pass;
        ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
            device, sampler, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, sampler,
                                                             0);
    }
    d9_release(plain);
    d9_release(textured);
    d9_release(levels);
    d9_line("Bias9", pass ? "PASS" : "FAIL");
    return pass;
}

/* A 4 x 4 managed A8R8G8B8 texture of one level, its left two columns
 * red and its right two green, for slice 5f3's address rows; 0 when it
 * cannot be made. */
static D9_OBJECT *d9_halves_texture(D9_OBJECT *device)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, 4u, 4u, 1u, 0ul, D9_FMT_A8R8G8B8, D9_POOL_MANAGED,
        &texture, 0);
    d9_hx("Sampler9TextureHr", (DWORD)hr);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_release(texture);
        return 0;
    }
    for (y = 0u; y < 4u; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);

        for (x = 0u; x < 4u; ++x) {
            row[x] = x < 2u ? D9_RED : D9_GREEN;
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

/* The four points a Sampler9 case reads, on a quad whose coordinates run
 * from -1 to 2 (u = -1 + 3x / 64): inside (u, v 0.27), U before 0 (u
 * -0.25), V before 0 (v -0.25), and the corner (u, v -0.77). */
#define D9_SAMPLER9_POINTS 4ul

static const UINT d9_sampler9_x[D9_SAMPLER9_POINTS] = { 27u, 16u, 27u, 5u };
static const UINT d9_sampler9_y[D9_SAMPLER9_POINTS] = { 27u, 27u, 16u, 5u };

/* One Sampler9 case under the sampler's states already set: the quad
 * through the texture shader (sampler 15) or fixed function (stage 0),
 * each point against expected[], a 0 entry not read. */
static int d9_sampler9_case(D9_OBJECT *device, D9_OBJECT *shader,
                            const char *key, const DWORD *expected)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    D9_TEX_VERTEX v[6];
    DWORD argb[D9_SAMPLER9_POINTS];
    char line[48];
    DWORD p;
    int pass = 1;
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].u = -1.0f; v[0].v = -1.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].u = 2.0f;  v[1].v = -1.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].u = -1.0f; v[2].v = 2.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].u = 2.0f;  v[4].v = 2.0f;
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    if (shader != 0) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, white, 1u);
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, D9_SAMPLER9_POINTS, d9_sampler9_x,
                 d9_sampler9_y, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    for (p = 0ul; p < D9_SAMPLER9_POINTS; ++p) {
        if (expected[p] == 0ul) {
            continue;
        }
        wsprintfA(line, "%sPixel%lu", key, p);
        d9_hx(line, argb[p]);
        pass = d9_matches(argb[p], expected[p]) && pass;
    }
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

static void d9_sampler9_states(D9_OBJECT *device, DWORD sampler,
                               DWORD address_u, DWORD address_v,
                               DWORD border, DWORD min_filter,
                               DWORD anisotropy)
{
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];

    set(device, sampler, D9_SAMP_ADDRESSU, address_u);
    set(device, sampler, D9_SAMP_ADDRESSV, address_v);
    set(device, sampler, D9_SAMP_BORDERCOLOR, border);
    set(device, sampler, D9_SAMP_MINFILTER, min_filter);
    set(device, sampler, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, sampler, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    set(device, sampler, D9_SAMP_MAXANISOTROPY, anisotropy);
}

/*
 * Slice 5f3: the sampler's addressing, border and anisotropy, on the
 * red-left, green-right texture (d9_halves_texture), points as
 * d9_sampler9_x/y, through the texture shader and in fixed function:
 *
 *   Border     U and V BORDER in FF2060A0, asymmetric so a channel order
 *              shows: inside red, U before 0 and the corner the colour.
 *   White      the same in FFFFFFFF, the preset: the corner white.
 *   MirrorOnce U and V: U before 0 reads u 0.25, red, and the corner u
 *              0.77, green; WRAP, the control, reads green and red.
 *   Wrap       the control.
 *   SplitUV    U WRAP, V BORDER: U before 0 green (wrapped), V before 0
 *              the border colour.
 *   Aniso      16x anisotropic minification over CLAMP: inside red, as
 *              point; the quad is not oblique, so this shows only that
 *              the setting draws.
 *
 * 1 when right, or skipped (not claimed, or no PS 2.0).
 */
static int d9_sampler9(D9_OBJECT *device)
{
    static const DWORD border[D9_SAMPLER9_POINTS] = {
        D9_RED, 0xff2060a0ul, 0xff2060a0ul, 0xff2060a0ul
    };
    static const DWORD white[D9_SAMPLER9_POINTS] = {
        D9_RED, 0ul, 0ul, 0xfffffffful
    };
    static const DWORD mirror_once[D9_SAMPLER9_POINTS] = {
        D9_RED, D9_RED, 0ul, D9_GREEN
    };
    static const DWORD wrap[D9_SAMPLER9_POINTS] = {
        D9_RED, D9_GREEN, 0ul, D9_RED
    };
    static const DWORD split[D9_SAMPLER9_POINTS] = {
        D9_RED, D9_GREEN, 0xff2060a0ul, 0ul
    };
    static const DWORD aniso[D9_SAMPLER9_POINTS] = {
        D9_RED, 0ul, 0ul, 0ul
    };
    D9_OBJECT *shader = 0;
    D9_OBJECT *texture;
    HRESULT hr;
    int pass = 1;
    int pathway;

    if ((d9_address_caps & D9_PTADDRESSCAPS_SAMPLER9) !=
            D9_PTADDRESSCAPS_SAMPLER9 ||
        (d9_raster_caps & D9_PRASTERCAPS_ANISOTROPY) == 0ul ||
        d9_ps_version < D9_PS_2_0) {
        d9_line("Sampler9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "sampler9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &shader);
    d9_hx("Sampler9PsCreateHr", (DWORD)hr);
    texture = d9_halves_texture(device);
    if (hr != 0 || shader == 0 || texture == 0) {
        d9_line("Sampler9", "NO-SHADER-OR-TEXTURE");
        d9_release(shader);
        d9_release(texture);
        return 0;
    }
    for (pathway = 0; pathway < 2; ++pathway) {
        DWORD sampler = pathway == 0 ? 15ul : 0ul;
        D9_OBJECT *ps = pathway == 0 ? shader : 0;
        int s = pathway == 0;

        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, sampler,
                                                             texture);
        d9_sampler9_states(device, sampler, D9_TADDRESS_BORDER,
                           D9_TADDRESS_BORDER, 0xff2060a0ul, D9_TEXF_POINT,
                           1ul);
        pass = d9_sampler9_case(device, ps,
                                s ? "Sampler9PsBorder" : "Sampler9FfBorder",
                                border) && pass;
        d9_sampler9_states(device, sampler, D9_TADDRESS_BORDER,
                           D9_TADDRESS_BORDER, 0xfffffffful, D9_TEXF_POINT,
                           1ul);
        pass = d9_sampler9_case(device, ps,
                                s ? "Sampler9PsWhite" : "Sampler9FfWhite",
                                white) && pass;
        d9_sampler9_states(device, sampler, D9_TADDRESS_MIRRORONCE,
                           D9_TADDRESS_MIRRORONCE, 0ul, D9_TEXF_POINT, 1ul);
        pass = d9_sampler9_case(device, ps,
                                s ? "Sampler9PsMirrorOnce"
                                  : "Sampler9FfMirrorOnce",
                                mirror_once) && pass;
        d9_sampler9_states(device, sampler, D9_TADDRESS_WRAP,
                           D9_TADDRESS_WRAP, 0ul, D9_TEXF_POINT, 1ul);
        pass = d9_sampler9_case(device, ps,
                                s ? "Sampler9PsWrap" : "Sampler9FfWrap",
                                wrap) && pass;
        d9_sampler9_states(device, sampler, D9_TADDRESS_WRAP,
                           D9_TADDRESS_BORDER, 0xff2060a0ul, D9_TEXF_POINT,
                           1ul);
        pass = d9_sampler9_case(device, ps,
                                s ? "Sampler9PsSplitUV" : "Sampler9FfSplitUV",
                                split) && pass;
        d9_sampler9_states(device, sampler, D9_TADDRESS_CLAMP,
                           D9_TADDRESS_CLAMP, 0ul, D9_TEXF_ANISOTROPIC, 16ul);
        pass = d9_sampler9_case(device, ps,
                                s ? "Sampler9PsAniso" : "Sampler9FfAniso",
                                aniso) && pass;
        d9_sampler9_states(device, sampler, D9_TADDRESS_WRAP,
                           D9_TADDRESS_WRAP, 0ul, D9_TEXF_POINT, 1ul);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, sampler,
                                                             0);
    }
    d9_release(shader);
    d9_release(texture);
    d9_line("Sampler9", pass ? "PASS" : "FAIL");
    return pass;
}

typedef HRESULT (WINAPI *d9_tss_fn)(D9_OBJECT *, DWORD, DWORD, DWORD);

/* A vertex with one four-coordinate set (XYZRHW | TEX1 | TEXCOORDSIZE4). */
typedef struct d9_tex4_vertex {
    float x;
    float y;
    float z;
    float rhw;
    float s;
    float t;
    float r;
    float q;
} D9_TEX4_VERTEX;

/*
 * A managed A8R8G8B8 texture of width x height and levels levels: with
 * row_last nonzero one level, every row red but the last green; else
 * level k red k x 10h. 0 when it cannot be made.
 */
static D9_OBJECT *d9_size_texture(D9_OBJECT *device, UINT width,
                                  UINT height, UINT levels, int row_last)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT level;
    UINT x;
    UINT y;
    UINT w;
    UINT h;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, width, height, levels, 0ul, D9_FMT_A8R8G8B8, D9_POOL_MANAGED,
        &texture, 0);
    d9_hx(row_last ? "Size9TallHr" : "Size9WideHr", (DWORD)hr);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    for (level = 0u; level < levels; ++level) {
        w = width >> level;
        h = height >> level;
        w = w != 0u ? w : 1u;
        h = h != 0u ? h : 1u;
        d9_zero(&locked, sizeof(locked));
        hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(
            texture, level, &locked, 0, 0ul);
        if (hr != 0 || locked.bits == 0) {
            d9_hx("Size9LockHr", (DWORD)hr);
            d9_release(texture);
            return 0;
        }
        for (y = 0u; y < h; ++y) {
            DWORD *row = (DWORD *)((BYTE *)locked.bits +
                                   (INT)y * locked.pitch);
            DWORD colour = row_last
                               ? (y + 1u == h ? D9_GREEN : D9_RED)
                               : 0xff000000ul |
                                     ((DWORD)(level * 0x10u) << 16);

            for (x = 0u; x < w; ++x) {
                row[x] = colour;
            }
        }
        ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, level);
    }
    return texture;
}

/* One Size9 case: a 64 x 64 quad whose coordinates run from (u0, v0) to
 * (u1, v1), each pair times q with q its fourth, through shader (sampler
 * 15) or fixed function (stage 0); the points (16, 32) and (48, 32) or,
 * with tall, (32, 0) and (32, 63), against want0 and want1. */
static int d9_size_case(D9_OBJECT *device, D9_OBJECT *shader,
                        const char *key, float u0, float v0, float u1,
                        float v1, float q, int tall, DWORD want0,
                        DWORD want1)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    UINT x[2];
    UINT y[2];
    D9_TEX4_VERTEX v[6];
    DWORD argb[2];
    char line[40];
    int pass;
    int i;

    x[0] = tall ? 32u : 16u;
    y[0] = tall ? 0u : 32u;
    x[1] = tall ? 32u : 48u;
    y[1] = tall ? 63u : 32u;
    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].r = 0.0f;
        v[i].q = q;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].s = u0 * q; v[0].t = v0 * q;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].s = u1 * q; v[1].t = v0 * q;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].s = u0 * q; v[2].t = v1 * q;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].s = u1 * q; v[4].t = v1 * q;
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, white, 1u);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_TEX1 | D9_FVF_TEXCOORDSIZE4_0);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX4_VERTEX));
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, 2ul, x, y, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    wsprintfA(line, "%sPixel0", key);
    d9_hx(line, argb[0]);
    wsprintfA(line, "%sPixel1", key);
    d9_hx(line, argb[1]);
    pass = d9_matches(argb[0], want0) && d9_matches(argb[1], want1);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Slice 5f3b, each case through a shader (texld, or texldp for the
 * projected one) and fixed function, point filtering, WRAP:
 *
 *   Wide13    4096 x 4, 13 levels, level k red k x 10h; one texel a pixel
 *             across (LOD 0), biased 0, 7 and 12: red 00, 70, C0.
 *   Tall      4 x 4096, one level, its last row green: v from 4032.5/4096
 *             a texel a pixel (texel centres), so row 0 of the target
 *             red and row 63, texel 4095, green.
 *   Repeat    the halves texture at u 8000 to 8001: (16, 32) red, (48,
 *             32) green.
 *   Projected the halves texture with (3u, 3v, 0, 3), projection on
 *             (COUNT4 | PROJECTED, texldp): red, green; undivided they
 *             would read u 0.75 and 2.25, green and red.
 *
 * 1 when right, or skipped (not claimed, or no PS 2.0).
 */
static int d9_size9(D9_OBJECT *device)
{
    static const float biases[3] = { 0.0f, 7.0f, 12.0f };
    static const DWORD reds[3] = { 0xff000000ul, 0xff700000ul,
                                   0xffc00000ul };
    static const char *const ps_keys[3] = {
        "Size9PsWide13Lod0", "Size9PsWide13Lod7", "Size9PsWide13Lod12"
    };
    static const char *const ff_keys[3] = {
        "Size9FfWide13Lod0", "Size9FfWide13Lod7", "Size9FfWide13Lod12"
    };
    D9_OBJECT *textured = 0;
    D9_OBJECT *projector = 0;
    D9_OBJECT *wide;
    D9_OBJECT *tall;
    D9_OBJECT *halves;
    HRESULT hr;
    int pass = 1;
    int pathway;
    int b;

    if ((d9_texture_caps & D9_PTEXTURECAPS_SIZE9) != D9_PTEXTURECAPS_SIZE9 ||
        d9_max_texture_width < 4096ul || d9_max_texture_repeat < 8192ul ||
        d9_ps_version < D9_PS_2_0) {
        d9_line("Size9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "size9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &textured);
    if (hr == 0) {
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_texldp, &projector);
    }
    d9_hx("Size9PsCreateHr", (DWORD)hr);
    wide = d9_size_texture(device, 4096u, 4u, 13u, 0);
    tall = d9_size_texture(device, 4u, 4096u, 1u, 1);
    halves = d9_halves_texture(device);
    if (hr != 0 || textured == 0 || projector == 0 || wide == 0 ||
        tall == 0 || halves == 0) {
        d9_line("Size9", "NO-SHADER-OR-TEXTURE");
        d9_release(textured);
        d9_release(projector);
        d9_release(wide);
        d9_release(tall);
        d9_release(halves);
        return 0;
    }
    for (pathway = 0; pathway < 2; ++pathway) {
        DWORD sampler = pathway == 0 ? 15ul : 0ul;
        D9_OBJECT *ps = pathway == 0 ? textured : 0;
        int s = pathway == 0;
        d9_set_texture_fn set_texture =
            (d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE];
        d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];

        set(device, sampler, D9_SAMP_ADDRESSU, D9_TADDRESS_WRAP);
        set(device, sampler, D9_SAMP_ADDRESSV, D9_TADDRESS_WRAP);
        set(device, sampler, D9_SAMP_MINFILTER, D9_TEXF_POINT);
        set(device, sampler, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
        set(device, sampler, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
        set_texture(device, sampler, wide);
        for (b = 0; b < 3; ++b) {
            set(device, sampler, D9_SAMP_MIPMAPLODBIAS,
                d9_float_bits(biases[b]));
            pass = d9_size_case(device, ps, s ? ps_keys[b] : ff_keys[b],
                                0.0f, 0.0f, 64.0f / 4096.0f, 1.0f, 1.0f, 0,
                                reds[b], reds[b]) && pass;
        }
        set(device, sampler, D9_SAMP_MIPMAPLODBIAS, 0ul);
        set(device, sampler, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
        set_texture(device, sampler, tall);
        pass = d9_size_case(device, ps, s ? "Size9PsTall" : "Size9FfTall",
                            0.0f, 4032.5f / 4096.0f, 1.0f, 4096.5f / 4096.0f,
                            1.0f, 1, D9_RED, D9_GREEN) && pass;
        set_texture(device, sampler, halves);
        pass = d9_size_case(device, ps,
                            s ? "Size9PsRepeat" : "Size9FfRepeat",
                            8000.0f, 0.0f, 8001.0f, 1.0f, 1.0f, 0, D9_RED,
                            D9_GREEN) && pass;
        if (pathway == 1) {
            ((d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE])(
                device, 0ul, D9_TSS_TEXTURETRANSFORMFLAGS,
                D9_TTFF_COUNT4_PROJECTED);
        }
        pass = d9_size_case(device, s ? projector : 0,
                            s ? "Size9PsProjected" : "Size9FfProjected",
                            0.0f, 0.0f, 1.0f, 1.0f, 3.0f, 0, D9_RED,
                            D9_GREEN) && pass;
        if (pathway == 1) {
            ((d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE])(
                device, 0ul, D9_TSS_TEXTURETRANSFORMFLAGS, 0ul);
        }
        set_texture(device, sampler, 0);
    }
    d9_release(textured);
    d9_release(projector);
    d9_release(wide);
    d9_release(tall);
    d9_release(halves);
    d9_line("Size9", pass ? "PASS" : "FAIL");
    return pass;
}

/* A fixed-function quad from x0 to x1, full height, at depth z in
 * colour, clockwise or (ccw) counter-clockwise on the screen, inside the
 * current scene. */
static void d9_stencil_quad(D9_OBJECT *device, float x0, float x1, float z,
                            int ccw, DWORD colour)
{
    D9_VERTEX v[6];
    int i;

    d9_vertex(&v[0], x0, 0.0f, colour);
    d9_vertex(&v[1], x1, 0.0f, colour);
    d9_vertex(&v[2], x0, (float)D9_SIDE, colour);
    d9_vertex(&v[3], x1, 0.0f, colour);
    d9_vertex(&v[4], x1, (float)D9_SIDE, colour);
    d9_vertex(&v[5], x0, (float)D9_SIDE, colour);
    for (i = 0; i < 6; ++i) {
        v[i].z = z;
    }
    if (ccw) {
        D9_VERTEX t;

        t = v[1];
        v[1] = v[2];
        v[2] = t;
        t = v[4];
        v[4] = v[5];
        v[5] = t;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
}

/* The stencil state of one draw: test on, func, ops, reference, read and
 * write masks all FFh. */
static void d9_stencil_states(D9_OBJECT *device, DWORD func, DWORD fail,
                              DWORD zfail, DWORD pass, DWORD ref)
{
    d9_state_fn set = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];

    set(device, D9_RS_STENCILENABLE, 1ul);
    set(device, D9_RS_STENCILFUNC, func);
    set(device, D9_RS_STENCILFAIL, fail);
    set(device, D9_RS_STENCILZFAIL, zfail);
    set(device, D9_RS_STENCILPASS, pass);
    set(device, D9_RS_STENCILREF, ref);
    set(device, D9_RS_STENCILMASK, 0xfful);
    set(device, D9_RS_STENCILWRITEMASK, 0xfful);
}

/* An op over the whole target under ALWAYS (ref the REPLACE value), then
 * the target cleared blue and a green quad under EQUAL expected: the
 * centre green when the buffer holds expected. */
static int d9_stencil_step(D9_OBJECT *device, const char *key, DWORD op,
                           DWORD ref, DWORD expected)
{
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_ALWAYS, op, op, op, ref);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_RED);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_EQUAL, D9_STENCILOP_KEEP,
                      D9_STENCILOP_KEEP, D9_STENCILOP_KEEP, expected);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    return d9_centre_is(device, key, D9_GREEN);
}

/*
 * Slice 5f4 on a D24S8, cleared to depth 1 and stencil 0, depth test off
 * unless said, fixed function:
 *
 *   Ops        each op over the whole target under ALWAYS, the value
 *              checked by an EQUAL draw: REPLACE 5, INCRSAT 6, INVERT F9,
 *              DECR F8, INCR F9, ZERO 0, DECR (wraps) FF, INCRSAT (holds)
 *              FF, INCR (wraps) 0, DECRSAT (holds) 0.
 *   Negative   EQUAL 1 over the 0 left: blue.
 *   TwoSided   REPLACE 5, then two-sided: front (clockwise) INCR, back
 *              (counter-clockwise) DECR, a clockwise quad on the left
 *              half and a counter-clockwise one on the right: EQUAL 6
 *              green on the left only, EQUAL 4 on the right only.
 *   StencilClear depth 0.3 drawn red, a stencil-only clear to 7: EQUAL 7
 *              green (the stencil cleared), and a green quad at depth
 *              0.5, test LESS, leaves the red (depth kept).
 *   ZClear     a depth-only clear: EQUAL 7 still green.
 *   Shader     EQUAL 7 under the c31 shader: green.
 *
 * 1 when right, or skipped (not claimed, no D24S8, or no PS 2.0).
 */
static int d9_stencil9(D9_OBJECT *device)
{
    static const UINT x[2] = { 16u, 48u };
    static const UINT y[2] = { 32u, 32u };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    d9_state_fn set = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_OBJECT *depth = 0;
    D9_OBJECT *plain = 0;
    DWORD argb[2];
    HRESULT hr;
    int pass = 1;
    int ok;

    if ((d9_stencil_caps & D9_STENCILCAPS_STENCIL9) !=
            D9_STENCILCAPS_STENCIL9 ||
        d9_ps_version < D9_PS_2_0) {
        d9_line("Stencil9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "stencil9");
    hr = ((d9_create_depth_fn)device->vtbl[DEV9_CREATE_DEPTH_STENCIL_SURFACE])(
        device, D9_SIDE, D9_SIDE, D9_FMT_D24S8, 0ul, 0ul, FALSE, &depth, 0);
    d9_hx("Stencil9D24S8Hr", (DWORD)hr);
    if (hr != 0 || depth == 0) {
        d9_line("Stencil9", "SKIP-NO-D24S8");
        return 1;
    }
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &plain);
    if (hr != 0 || plain == 0) {
        d9_line("Stencil9", "NO-SHADER");
        d9_release(depth);
        return 0;
    }
    ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device,
                                                                    depth);
    set(device, D9_RS_CULLMODE, D9_CULL_NONE);
    set(device, D9_RS_ZENABLE, 0ul);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
        device, 0ul, 0, D9_CLEAR_TARGET | D9_CLEAR_ZBUFFER | D9_CLEAR_STENCIL,
        D9_BLUE, 1.0f, 0ul);

    pass = d9_stencil_step(device, "Stencil9Replace", D9_STENCILOP_REPLACE,
                           5ul, 5ul) && pass;
    pass = d9_stencil_step(device, "Stencil9IncrSat", D9_STENCILOP_INCRSAT,
                           0ul, 6ul) && pass;
    pass = d9_stencil_step(device, "Stencil9Invert", D9_STENCILOP_INVERT,
                           0ul, 0xf9ul) && pass;
    pass = d9_stencil_step(device, "Stencil9Decr", D9_STENCILOP_DECR, 0ul,
                           0xf8ul) && pass;
    pass = d9_stencil_step(device, "Stencil9Incr", D9_STENCILOP_INCR, 0ul,
                           0xf9ul) && pass;
    pass = d9_stencil_step(device, "Stencil9Zero", D9_STENCILOP_ZERO, 0ul,
                           0ul) && pass;
    pass = d9_stencil_step(device, "Stencil9DecrWrap", D9_STENCILOP_DECR,
                           0ul, 0xfful) && pass;
    pass = d9_stencil_step(device, "Stencil9IncrSatHold",
                           D9_STENCILOP_INCRSAT, 0ul, 0xfful) && pass;
    pass = d9_stencil_step(device, "Stencil9IncrWrap", D9_STENCILOP_INCR,
                           0ul, 0ul) && pass;
    pass = d9_stencil_step(device, "Stencil9DecrSatHold",
                           D9_STENCILOP_DECRSAT, 0ul, 0ul) && pass;

    /* Negative: EQUAL 1 over the 0 the last step left. */
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_EQUAL, D9_STENCILOP_KEEP,
                      D9_STENCILOP_KEEP, D9_STENCILOP_KEEP, 1ul);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "Stencil9Negative", D9_BLUE) && pass;

    /* Two-sided. */
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_ALWAYS, D9_STENCILOP_REPLACE,
                      D9_STENCILOP_REPLACE, D9_STENCILOP_REPLACE, 5ul);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_RED);
    d9_stencil_states(device, D9_CMP_ALWAYS, D9_STENCILOP_KEEP,
                      D9_STENCILOP_KEEP, D9_STENCILOP_INCR, 5ul);
    set(device, D9_RS_TWOSIDEDSTENCILMODE, 1ul);
    set(device, D9_RS_CCW_STENCILFUNC, D9_CMP_ALWAYS);
    set(device, D9_RS_CCW_STENCILFAIL, D9_STENCILOP_KEEP);
    set(device, D9_RS_CCW_STENCILZFAIL, D9_STENCILOP_KEEP);
    set(device, D9_RS_CCW_STENCILPASS, D9_STENCILOP_DECR);
    d9_stencil_quad(device, 0.0f, 32.0f, 0.5f, 0, D9_RED);
    d9_stencil_quad(device, 32.0f, 64.0f, 0.5f, 1, D9_RED);
    set(device, D9_RS_TWOSIDEDSTENCILMODE, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_EQUAL, D9_STENCILOP_KEEP,
                      D9_STENCILOP_KEEP, D9_STENCILOP_KEEP, 6ul);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ok = d9_read(device, "Stencil9TwoSided6", 2ul, x, y, argb);
    d9_hx("Stencil9TwoSided6Left", argb[0]);
    d9_hx("Stencil9TwoSided6Right", argb[1]);
    ok = ok && d9_matches(argb[0], D9_GREEN) && d9_matches(argb[1], D9_BLUE);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_EQUAL, D9_STENCILOP_KEEP,
                      D9_STENCILOP_KEEP, D9_STENCILOP_KEEP, 4ul);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ok = d9_read(device, "Stencil9TwoSided4", 2ul, x, y, argb) && ok;
    d9_hx("Stencil9TwoSided4Left", argb[0]);
    d9_hx("Stencil9TwoSided4Right", argb[1]);
    ok = ok && d9_matches(argb[0], D9_BLUE) && d9_matches(argb[1], D9_GREEN);
    d9_line("Stencil9TwoSided", ok ? "PASS" : "FAIL");
    pass = ok && pass;

    /* StencilClear: depth 0.3 written, then the stencil alone cleared. */
    set(device, D9_RS_STENCILENABLE, 0ul);
    set(device, D9_RS_ZENABLE, 1ul);
    set(device, D9_RS_ZWRITEENABLE, 1ul);
    set(device, D9_RS_ZFUNC, D9_CMP_LESS);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
        device, 0ul, 0, D9_CLEAR_TARGET | D9_CLEAR_ZBUFFER, D9_BLUE, 1.0f,
        0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.3f, 0, D9_RED);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_STENCIL,
                                            0ul, 1.0f, 7ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "Stencil9StencilClearKeepsDepth", D9_RED) &&
           pass;
    set(device, D9_RS_ZENABLE, 0ul);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_states(device, D9_CMP_EQUAL, D9_STENCILOP_KEEP,
                      D9_STENCILOP_KEEP, D9_STENCILOP_KEEP, 7ul);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "Stencil9StencilClear", D9_GREEN) && pass;

    /* ZClear: the depth alone cleared, the 7 kept. */
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
        device, 0ul, 0, D9_CLEAR_TARGET | D9_CLEAR_ZBUFFER, D9_BLUE, 1.0f,
        0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_stencil_quad(device, 0.0f, 64.0f, 0.5f, 0, D9_GREEN);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    pass = d9_centre_is(device, "Stencil9ZClear", D9_GREEN) && pass;

    /* Shader: EQUAL 7 under the c31 shader. */
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, plain);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, green, 1u);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_depth_quad(device, 0.5f, 0.0f, green);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    pass = d9_centre_is(device, "Stencil9Shader", D9_GREEN) && pass;

    set(device, D9_RS_STENCILENABLE, 0ul);
    set(device, D9_RS_ZFUNC, D9_CMP_LESSEQUAL);
    set(device, D9_RS_ZENABLE, 0ul);
    ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device,
                                                                    0);
    d9_release(plain);
    d9_release(depth);
    d9_line("Stencil9", pass ? "PASS" : "FAIL");
    return pass;
}

/* D3DLOCKED_BOX (d3d9types.h). */
typedef struct d9_locked_box {
    INT row_pitch;
    INT slice_pitch;
    void *bits;
} D9_LOCKED_BOX;

typedef HRESULT (WINAPI *d9_create_volume_fn)(D9_OBJECT *, UINT, UINT, UINT,
                                              UINT, DWORD, DWORD, DWORD,
                                              D9_OBJECT **, void *);
typedef HRESULT (WINAPI *d9_lock_box_fn)(D9_OBJECT *, UINT, D9_LOCKED_BOX *,
                                         const void *, DWORD);
typedef HRESULT (WINAPI *d9_unlock_box_fn)(D9_OBJECT *, UINT);
typedef void (WINAPI *d9_preload_fn)(D9_OBJECT *);

#define D9_FMT_L16 81ul

#define D9_USAGE_DYNAMIC_VOLUME 0x00000200ul

/*
 * A volume of side x side x side and levels levels, managed or dynamic in
 * the default pool (which LockBox fills in place): A8R8G8B8,
 * level n's slice k red k x 40h plus green n x 40h, or L16, slice k
 * k x 4040h, which is k x 40h in eight bits exactly. 0 when it cannot be
 * made or filled.
 */
static D9_OBJECT *d9_volume_texture_in(D9_OBJECT *device, UINT side,
                                       UINT levels, DWORD d3d_format,
                                       int dynamic)
{
    D9_OBJECT *volume = 0;
    D9_LOCKED_BOX box;
    HRESULT hr;
    UINT level;
    UINT x;
    UINT y;
    UINT z;
    UINT s;

    hr = ((d9_create_volume_fn)device->vtbl[DEV9_CREATE_VOLUME_TEXTURE])(
        device, side, side, side, levels,
        dynamic ? D9_USAGE_DYNAMIC_VOLUME : 0ul, d3d_format,
        dynamic ? 0ul /* D3DPOOL_DEFAULT */ : D9_POOL_MANAGED, &volume, 0);
    d9_hx(dynamic ? "Volume9DynamicCreateHr" : "Volume9CreateHr",
          (DWORD)hr);
    if (hr != 0 || volume == 0) {
        return 0;
    }
    for (level = 0u; level < levels; ++level) {
        s = side >> level;
        s = s != 0u ? s : 1u;
        d9_zero(&box, sizeof(box));
        hr = ((d9_lock_box_fn)volume->vtbl[VTEX9_LOCK_BOX])(volume, level,
                                                            &box, 0, 0ul);
        if (hr != 0 || box.bits == 0) {
            d9_hx("Volume9LockHr", (DWORD)hr);
            d9_release(volume);
            return 0;
        }
        if (dynamic) {
            d9_hx(level == 0u ? "Volume9DynamicSlicePitch0"
                              : "Volume9DynamicSlicePitch1",
                  (DWORD)box.slice_pitch);
        }
        for (z = 0u; z < s; ++z) {
            for (y = 0u; y < s; ++y) {
                DWORD *row = (DWORD *)((BYTE *)box.bits +
                                       (INT)z * box.slice_pitch +
                                       (INT)y * box.row_pitch);

                for (x = 0u; x < s; ++x) {
                    if (d3d_format == D9_FMT_L16) {
                        ((WORD *)row)[x] = (WORD)(z * 0x4040u);
                    } else {
                        row[x] = 0xff000000ul | ((DWORD)(z * 0x40u) << 16) |
                                 ((DWORD)(level * 0x40u) << 8);
                    }
                }
            }
        }
        ((d9_unlock_box_fn)volume->vtbl[VTEX9_UNLOCK_BOX])(volume, level);
    }
    ((d9_preload_fn)volume->vtbl[VTEX9_PRELOAD])(volume);
    return volume;
}

static D9_OBJECT *d9_volume_texture(D9_OBJECT *device, UINT side,
                                    UINT levels, DWORD d3d_format)
{
    return d9_volume_texture_in(device, side, levels, d3d_format, 0);
}

/* A 64 x 64 quad whose third coordinate runs from 0 at the left to 1 at
 * the right, u from 0 to 16 (a texel a pixel of a 4-wide level 0,
 * wrapped, so the LOD is 0 and a bias picks the level; with u still the
 * LOD was w's alone, -4, and a bias of 1 read level 0), v 0.5, through
 * the shader (sampler 15), or stage 0 with none; the slice centres x 8,
 * 24, 40, 56 against want[], a miss reported as `miss`. */
static int d9_volume_draw(D9_OBJECT *device, D9_OBJECT *shader,
                          const char *key, const DWORD *want,
                          const char *miss)
{
    static const UINT x[4] = { 8u, 24u, 40u, 56u };
    static const UINT y[4] = { 32u, 32u, 32u, 32u };
    D9_TEX4_VERTEX v[6];
    DWORD argb[4];
    char line[48];
    int pass = 1;
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].s = 0.5f;
        v[i].t = 0.5f;
        v[i].q = 1.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].r = 0.0f; v[0].s = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].r = 1.0f; v[1].s = 16.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].r = 0.0f; v[2].s = 0.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].r = 1.0f; v[4].s = 16.0f;
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_TEX1 | D9_FVF_TEXCOORDSIZE4_0);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX4_VERTEX));
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, 4ul, x, y, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    for (i = 0; i < 4; ++i) {
        wsprintfA(line, "%sPixel%d", key, i);
        d9_hx(line, argb[i]);
        pass = d9_matches(argb[i], want[i]) && pass;
    }
    d9_line(key, pass ? "PASS" : miss);
    return pass;
}

static int d9_volume_case(D9_OBJECT *device, D9_OBJECT *shader,
                          const char *key, const DWORD *want)
{
    return d9_volume_draw(device, shader, key, want, "FAIL");
}

/*
 * The same volume on fixed-function stage 0, then a dynamic one of two
 * levels filled by LockBox. The GMA 950 drew one slice for either
 * (2026-12-30). Other engines were never held to this, so a miss is
 * WRONG and does not fail the run.
 */
static void d9_volume9_stage(D9_OBJECT *device, D9_OBJECT *volume)
{
    static const DWORD slices[4] = {
        0xff000000ul, 0xff400000ul, 0xff800000ul, 0xffc00000ul
    };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    d9_set_texture_fn bind =
        (d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE];
    D9_OBJECT *dynamic;

    set(device, 0ul, D9_SAMP_ADDRESSU, D9_TADDRESS_WRAP);
    set(device, 0ul, D9_SAMP_ADDRESSV, D9_TADDRESS_CLAMP);
    set(device, 0ul, 3ul /* D3DSAMP_ADDRESSW */, D9_TADDRESS_WRAP);
    set(device, 0ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    set(device, 0ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    bind(device, 0ul, volume);
    (void)d9_volume_draw(device, 0, "Volume9Stage", slices, "WRONG");
    dynamic = d9_volume_texture_in(device, 4u, 2u, D9_FMT_A8R8G8B8, 1);
    if (dynamic == 0) {
        d9_line("Volume9Dynamic", "SKIP-NOT-CREATED");
    } else {
        set(device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
        bind(device, 0ul, dynamic);
        (void)d9_volume_draw(device, 0, "Volume9Dynamic", slices, "WRONG");
        set(device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    }
    bind(device, 0ul, 0);
    d9_release(dynamic);
}

/*
 * Slice 5f5: a 4 x 4 x 4 A8R8G8B8 volume, slice k red k x 40h, read
 * point-filtered across its depth under a dcl_volume ps_2_0 shader: the
 * four slices in order. Then a two-level 4 x 4 x 4 (level 1's green 40h)
 * biased 1: level 1's two slices, green 40h each. 1 when right, or
 * skipped (not claimed, or no PS 2.0).
 */
static int d9_volume9(D9_OBJECT *device)
{
    static const DWORD slices[4] = {
        0xff000000ul, 0xff400000ul, 0xff800000ul, 0xffc00000ul
    };
    static const DWORD level1[4] = {
        0xff004000ul, 0xff004000ul, 0xff404000ul, 0xff404000ul
    };
    static const DWORD greys[4] = {
        0xff000000ul, 0xff404040ul, 0xff808080ul, 0xffc0c0c0ul
    };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *shader = 0;
    D9_OBJECT *volume;
    D9_OBJECT *chain;
    D9_OBJECT *luminance;
    HRESULT hr;
    int pass = 1;

    if ((d9_texture_caps & D9_PTEXTURECAPS_VOLUMEMAP) == 0ul ||
        d9_max_volume_extent < 4ul || d9_ps_version < D9_PS_2_0) {
        d9_line("Volume9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "volume9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_volume, &shader);
    d9_hx("Volume9PsCreateHr", (DWORD)hr);
    volume = d9_volume_texture(device, 4u, 1u, D9_FMT_A8R8G8B8);
    chain = d9_volume_texture(device, 4u, 2u, D9_FMT_A8R8G8B8);
    if (hr != 0 || shader == 0 || volume == 0 || chain == 0) {
        d9_line("Volume9", "NO-SHADER-OR-TEXTURE");
        d9_release(shader);
        d9_release(volume);
        d9_release(chain);
        return 0;
    }
    /* W follows U here (VolumeTextureAddressCaps without INDEPENDENTUV):
     * WRAP on both, w kept inside [0, 1). */
    set(device, 15ul, D9_SAMP_ADDRESSU, D9_TADDRESS_WRAP);
    set(device, 15ul, D9_SAMP_ADDRESSV, D9_TADDRESS_CLAMP);
    set(device, 15ul, 3ul /* D3DSAMP_ADDRESSW */, D9_TADDRESS_WRAP);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                         volume);
    pass = d9_volume_case(device, shader, "Volume9PsSlices", slices) && pass;
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, chain);
    set(device, 15ul, D9_SAMP_MIPMAPLODBIAS, d9_float_bits(1.0f));
    pass = d9_volume_case(device, shader, "Volume9PsLevel1", level1) && pass;
    set(device, 15ul, D9_SAMP_MIPMAPLODBIAS, 0ul);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    /* L16, which 3DMark03 makes its volumes of: grey, where published. */
    luminance = d9_volume_texture(device, 4u, 1u, D9_FMT_L16);
    if (luminance == 0) {
        d9_line("Volume9L16", "SKIP-NOT-CREATED");
    } else {
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             luminance);
        pass = d9_volume_case(device, shader, "Volume9L16", greys) && pass;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
    d9_volume9_stage(device, volume);
    d9_release(shader);
    d9_release(volume);
    d9_release(chain);
    d9_release(luminance);
    d9_line("Volume9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Float9: Direct3D 9's float textures, R16F, G16R16F, A16B16G16R16F, R32F,
 * G32R32F and A32B32G32R32F (111-116), each a managed 4 x 4 texture of
 * red 1.5, green 0.25, blue 0.5, alpha 1 in the channels it has, sampled
 * by the ps_2_0 texture shader (s15, times c31 = 0.5, 0.5, 0.5, 1). Red
 * 0.75 (BFh) shows the value above 1 survived, so the format is a float
 * one; a channel the format lacks reads 1, so 0.5 (80h), as Direct3D 9
 * has it. A format the HAL does not publish fails to create and is
 * skipped. 1 when every created one is right, or skipped.
 */
#define D9_FMT_R16F 111ul

static D9_OBJECT *d9_float_texture(D9_OBJECT *device, DWORD format)
{
    static const WORD halves[4] = { 0x3e00u, 0x3400u, 0x3800u, 0x3c00u };
    static const float floats[4] = { 1.5f, 0.25f, 0.5f, 1.0f };
    static const UINT channels[6] = { 1u, 2u, 4u, 1u, 2u, 4u };
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT n = channels[format - D9_FMT_R16F];
    int half = format < D9_FMT_R16F + 3ul;
    UINT x;
    UINT y;
    UINT c;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_TEXTURE_SIDE, D9_TEXTURE_SIDE, 1u, 0ul, format,
        D9_POOL_MANAGED, &texture, 0);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_release(texture);
        return 0;
    }
    for (y = 0u; y < D9_TEXTURE_SIDE; ++y) {
        BYTE *row = (BYTE *)locked.bits + (INT)y * locked.pitch;

        for (x = 0u; x < D9_TEXTURE_SIDE; ++x) {
            for (c = 0u; c < n; ++c) {
                if (half) {
                    ((WORD *)row)[x * n + c] = halves[c];
                } else {
                    ((DWORD *)row)[x * n + c] = d9_float_bits(floats[c]);
                }
            }
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

static int d9_float9(D9_OBJECT *device)
{
    static const char *const names[6] = {
        "Float9R16F", "Float9G16R16F", "Float9A16B16G16R16F",
        "Float9R32F", "Float9G32R32F", "Float9A32B32G32R32F"
    };
    static const DWORD want[6] = {
        0xffbf8080ul, 0xffbf2080ul, 0xffbf2040ul,
        0xffbf8080ul, 0xffbf2080ul, 0xffbf2040ul
    };
    static const float half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *shader = 0;
    HRESULT hr;
    DWORD i;
    int created = 0;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Float9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "float9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &shader);
    if (hr != 0 || shader == 0) {
        d9_line("Float9", "NO-SHADER");
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, half, 1u);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    for (i = 0ul; i < 6ul; ++i) {
        D9_OBJECT *texture = d9_float_texture(device, D9_FMT_R16F + i);

        if (texture == 0) {
            d9_line(names[i], "SKIP-NOT-CREATED");
            continue;
        }
        ++created;
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             texture);
        pass = d9_ps_quad(device, names[i], want[i]) && pass;
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
        d9_release(texture);
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    d9_line("Float9", created == 0 ? "SKIP-NOT-CREATED"
                                   : (pass ? "PASS" : "FAIL"));
    return pass;
}

/* Slice 5f6: D3DCAPS9 FVFCaps (35) and MaxPointSize (44);
 * D3DFVFCAPS_PSIZE 100000h; D3DPMISCCAPS_CLIPPLANESCALEDPOINTS 100h and
 * CLIPTLVERTS 200h; D3DRS_CLIPPING 136, POINTSIZE 154, POINTSIZE_MIN
 * 155, POINTSPRITEENABLE 156, POINTSIZE_MAX 166; D3DFVF_PSIZE 20h;
 * D3DPT_POINTLIST 1. */
#define D9_CAPS_FVF 35ul
#define D9_CAPS_MAX_POINT_SIZE 44ul
#define D9_FVFCAPS_PSIZE 0x00100000ul
#define D9_PMISCCAPS_CLIPTLVERTS 0x00000200ul
#define D9_RS_CLIPPING 136ul
#define D9_RS_POINTSIZE 154ul
#define D9_RS_POINTSIZE_MIN 155ul
#define D9_RS_POINTSPRITEENABLE 156ul
#define D9_RS_POINTSIZE_MAX 166ul
#define D9_FVF_PSIZE 0x020ul
#define D9_PT_POINTLIST 1ul
/* User clip planes: SetClipPlane (55), D3DRS_CLIPPLANEENABLE 152,
 * D3DFVF_XYZ 2. */
#define D9_PMISCCAPS_CLIPPLANESCALEDPOINTS 0x00000100ul
#define DEV9_SET_CLIP_PLANE 55
#define D9_RS_CLIPPLANEENABLE 152ul
#define D9_FVF_XYZ 0x002ul

typedef HRESULT (WINAPI *d9_clip_plane_fn)(D9_OBJECT *, DWORD,
                                           const float *);

typedef struct d9_psize_vertex {
    float x;
    float y;
    float z;
    float rhw;
    float size;
    DWORD colour;
} D9_PSIZE_VERTEX;

typedef struct d9_sprite_vertex {
    float x;
    float y;
    float z;
    float rhw;
    DWORD colour;
    float u;
    float v;
} D9_SPRITE_VERTEX;

/* A 4 x 4 managed A8R8G8B8 texture in quadrants: red top left, green
 * top right, yellow bottom left, white bottom right; or 0. */
static D9_OBJECT *d9_quadrant_texture(D9_OBJECT *device)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, 4u, 4u, 1u, 0ul, D9_FMT_A8R8G8B8, D9_POOL_MANAGED,
        &texture, 0);
    d9_hx("Point9TextureHr", (DWORD)hr);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_release(texture);
        return 0;
    }
    for (y = 0u; y < 4u; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);

        for (x = 0u; x < 4u; ++x) {
            row[x] = y < 2u ? (x < 2u ? D9_RED : D9_GREEN)
                            : (x < 2u ? D9_YELLOW : 0xfffffffful);
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

/* Read count points of the back buffer against want[], each logged as
 * <key>Pixel<i>; 1 when all match. */
static int d9_points_are(D9_OBJECT *device, const char *key, DWORD count,
                         const UINT *x, const UINT *y, const DWORD *want)
{
    DWORD argb[8];
    char line[64];
    int pass = 1;
    DWORD i;

    if (!d9_read(device, key, count, x, y, argb)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    for (i = 0ul; i < count; ++i) {
        wsprintfA(line, "%sPixel%lu", key, i);
        d9_hx(line, argb[i]);
        pass = d9_matches(argb[i], want[i]) && pass;
    }
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * One sprite case: POINTSPRITEENABLE, POINTSIZE 16, the quadrant texture
 * on stage 0 (fixed function, white diffuse) or sampler 15 (the texture
 * shader, c31 white), one point at (32, 32): its square is pixels 24-39,
 * and the generated coordinates run 0 to 1 across it, so each quadrant
 * of the square is the texture's.
 */
static int d9_sprite_case(D9_OBJECT *device, D9_OBJECT *shader,
                          D9_OBJECT *texture, const char *key)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const UINT x[5] = { 27u, 36u, 27u, 36u, 21u };
    static const UINT y[5] = { 27u, 27u, 36u, 36u, 32u };
    static const DWORD want[5] = {
        D9_RED, D9_GREEN, D9_YELLOW, 0xfffffffful, D9_BLUE
    };
    d9_state_fn state = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    DWORD stage = shader != 0 ? 15ul : 0ul;
    D9_SPRITE_VERTEX v;
    HRESULT hr;
    int pass;

    v.x = 32.0f;
    v.y = 32.0f;
    v.z = 0.5f;
    v.rhw = 1.0f;
    v.colour = 0xfffffffful;
    v.u = 0.0f;
    v.v = 0.0f;
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, stage,
                                                         texture);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, stage, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, stage, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    if (shader != 0) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, white, 1u);
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    state(device, D9_RS_POINTSPRITEENABLE, 1ul);
    state(device, D9_RS_POINTSIZE, d9_float_bits(16.0f));
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE | D9_FVF_TEX1);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_POINTLIST, 1u, &v, sizeof(v));
    state(device, D9_RS_POINTSIZE, d9_float_bits(1.0f));
    state(device, D9_RS_POINTSPRITEENABLE, 0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, stage, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    {
        char line[64];

        wsprintfA(line, "%sDrawHr", key);
        d9_hx(line, (DWORD)hr);
    }
    pass = d9_points_are(device, key, 5ul, x, y, want);
    return pass;
}

/*
 * One TL clip case: a 64 x 64 red quad whose z runs from -0.5 at the
 * left to 1.5 at the right (0 at x 16, 1 at x 48), rhw 1, depth test
 * off, D3DRS_CLIPPING clipping. Clipped, the columns before 16 and past
 * 48 stay blue; not clipped, all four points are red.
 */
static int d9_tl_clip_case(D9_OBJECT *device, D9_OBJECT *shader,
                           DWORD clipping, const char *key)
{
    static const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const UINT x[4] = { 8u, 20u, 44u, 56u };
    static const UINT y[4] = { 32u, 32u, 32u, 32u };
    static const DWORD clipped[4] = { D9_BLUE, D9_RED, D9_RED, D9_BLUE };
    static const DWORD whole[4] = { D9_RED, D9_RED, D9_RED, D9_RED };
    d9_state_fn state = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_VERTEX v[6];

    d9_vertex(&v[0], 0.0f, 0.0f, D9_RED);
    d9_vertex(&v[1], 64.0f, 0.0f, D9_RED);
    d9_vertex(&v[2], 0.0f, 64.0f, D9_RED);
    d9_vertex(&v[4], 64.0f, 64.0f, D9_RED);
    v[0].z = -0.5f;
    v[1].z = 1.5f;
    v[2].z = -0.5f;
    v[4].z = 1.5f;
    v[3] = v[1];
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    if (shader != 0) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, red, 1u);
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    state(device, D9_RS_ZENABLE, 0ul);
    state(device, D9_RS_CLIPPING, clipping);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    state(device, D9_RS_CLIPPING, 1ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    return d9_points_are(device, key, 4ul, x, y,
                         clipping != 0ul ? clipped : whole);
}

/*
 * Slice 5f6: point size and TL clipping, red on blue.
 *
 *   Point9Size: POINTSIZE 8, a point at (32, 32): pixels 28-35 red.
 *   Point9Psize: a PSIZE vertex of 4 under POINTSIZE 1: pixels 30-33.
 *   Point9Clamp: PSIZE 4 under POINTSIZE_MAX 2: pixels 31-32.
 *   Point9SpriteFf / Point9SpritePs: d9_sprite_case.
 *   Clip9TlZ(Ps|Ff), Clip9TlZOff: d9_tl_clip_case.
 *
 * The point cases count where the HAL claims PSIZE and a MaxPointSize of
 * 16 or more; the clip cases where it claims CLIPTLVERTS. Every case runs
 * either way, so a HAL that claims neither shows what the runtime does in
 * their place. 1 when right.
 */
static int d9_point9(D9_OBJECT *device, D9_OBJECT *d3d)
{
    static const UINT size_x[6] = { 27u, 28u, 32u, 35u, 36u, 32u };
    static const UINT size_y[6] = { 32u, 32u, 32u, 32u, 32u, 28u };
    static const DWORD size_want[6] = {
        D9_BLUE, D9_RED, D9_RED, D9_RED, D9_BLUE, D9_RED
    };
    static const UINT psize_x[4] = { 29u, 30u, 33u, 34u };
    static const UINT psize_y[4] = { 32u, 32u, 32u, 32u };
    static const DWORD psize_want[4] = { D9_BLUE, D9_RED, D9_RED, D9_BLUE };
    static const UINT clamp_x[4] = { 30u, 31u, 32u, 33u };
    static const DWORD clamp_want[4] = { D9_BLUE, D9_RED, D9_RED, D9_BLUE };
    static DWORD caps[128];
    d9_state_fn state = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_OBJECT *shader = 0;
    D9_OBJECT *texture;
    D9_VERTEX point;
    D9_PSIZE_VERTEX sized;
    float max_size;
    int points;
    int clips;
    int scaled;
    int ok;
    int pass = 1;

    d9_line("Stage", "point9");
    d9_zero(caps, sizeof(caps));
    ((d9_caps_fn)d3d->vtbl[D3D9_GET_DEVICE_CAPS])(d3d, 0u, D9_DEVTYPE_HAL,
                                                  caps);
    max_size = *(const float *)&caps[D9_CAPS_MAX_POINT_SIZE];
    points = (caps[D9_CAPS_FVF] & D9_FVFCAPS_PSIZE) != 0ul &&
             max_size >= 16.0f;
    clips = (caps[D9_CAPS_MISC] & D9_PMISCCAPS_CLIPTLVERTS) != 0ul;
    scaled = points && (caps[D9_CAPS_MISC] &
                        D9_PMISCCAPS_CLIPPLANESCALEDPOINTS) != 0ul;
    d9_hx("Point9Claimed", (DWORD)points);
    d9_hx("Point9ScaledClaimed", (DWORD)scaled);
    d9_hx("Clip9Claimed", (DWORD)clips);
    state(device, D9_RS_LIGHTING, 0ul);
    state(device, D9_RS_CULLMODE, D9_CULL_NONE);

    d9_vertex(&point, 32.0f, 32.0f, D9_RED);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    state(device, D9_RS_POINTSIZE, d9_float_bits(8.0f));
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_POINTLIST, 1u, &point, sizeof(point));
    state(device, D9_RS_POINTSIZE, d9_float_bits(1.0f));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ok = d9_points_are(device, "Point9Size", 6ul, size_x, size_y,
                       size_want);
    pass = (!points || ok) && pass;

    sized.x = 32.0f;
    sized.y = 32.0f;
    sized.z = 0.5f;
    sized.rhw = 1.0f;
    sized.size = 4.0f;
    sized.colour = D9_RED;
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_PSIZE | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_POINTLIST, 1u, &sized, sizeof(sized));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ok = d9_points_are(device, "Point9Psize", 4ul, psize_x, psize_y,
                       psize_want);
    pass = (!points || ok) && pass;

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    state(device, D9_RS_POINTSIZE_MAX, d9_float_bits(2.0f));
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_PSIZE | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_POINTLIST, 1u, &sized, sizeof(sized));
    state(device, D9_RS_POINTSIZE_MAX, d9_float_bits(max_size >= 1.0f
                                                     ? max_size : 1.0f));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ok = d9_points_are(device, "Point9Clamp", 4ul, clamp_x, psize_y,
                       clamp_want);
    pass = (!points || ok) && pass;

    texture = d9_quadrant_texture(device);
    if (d9_ps_version >= D9_PS_2_0) {
        HRESULT hr = ((d9_create_ps_fn)
                          device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_texture, &shader);

        d9_hx("Point9PsCreateHr", (DWORD)hr);
    }
    if (texture != 0) {
        ok = d9_sprite_case(device, 0, texture, "Point9SpriteFf");
        pass = (!points || ok) && pass;
        if (shader != 0) {
            ok = d9_sprite_case(device, shader, texture, "Point9SpritePs");
            pass = (!points || ok) && pass;
        }
    } else {
        pass = !points && pass;
    }
    d9_release(texture);

    /* An untransformed point (identity transforms: screen x 30.4) of
     * size 16 across user clip plane 0, x >= 0 (screen 32). Clipped as a
     * square, its right half stays: x 26 and 30 blue, 34 and 37 red.
     * Clipped by its centre it goes whole (all blue): what the runtime
     * does under software vertex processing, claimed or not (measured
     * 2026-12-07, which is why the HAL does not claim the cap). Without
     * the claim that is what is checked. */
    {
        static const UINT plane_x[4] = { 26u, 30u, 34u, 37u };
        static const DWORD square_want[4] = {
            D9_BLUE, D9_BLUE, D9_RED, D9_RED
        };
        static const DWORD centre_want[4] = {
            D9_BLUE, D9_BLUE, D9_BLUE, D9_BLUE
        };
        const DWORD *plane_want = scaled ? square_want : centre_want;
        static const float plane[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
        struct {
            float x;
            float y;
            float z;
            DWORD colour;
        } world;

        world.x = -0.05f;
        world.y = 0.0f;
        world.z = 0.5f;
        world.colour = D9_RED;
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, D9_BLUE,
                                                1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_clip_plane_fn)device->vtbl[DEV9_SET_CLIP_PLANE])(device, 0ul,
                                                              plane);
        state(device, D9_RS_CLIPPLANEENABLE, 1ul);
        state(device, D9_RS_POINTSIZE, d9_float_bits(16.0f));
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
            device, D9_FVF_XYZ | D9_FVF_DIFFUSE);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_POINTLIST, 1u, &world, sizeof(world));
        state(device, D9_RS_POINTSIZE, d9_float_bits(1.0f));
        state(device, D9_RS_CLIPPLANEENABLE, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        ok = d9_points_are(device, "Point9ClipPlane", 4ul, plane_x, psize_y,
                           plane_want);
        pass = (!points || ok) && pass;
    }

    ok = d9_tl_clip_case(device, 0, 1ul, "Clip9TlZFf");
    pass = (!clips || ok) && pass;
    if (shader != 0) {
        HRESULT hr;
        D9_OBJECT *constant = 0;

        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_constant, &constant);
        if (hr == 0 && constant != 0) {
            ok = d9_tl_clip_case(device, constant, 1ul, "Clip9TlZPs");
            pass = (!clips || ok) && pass;
        }
        d9_release(constant);
    }
    ok = d9_tl_clip_case(device, 0, 0ul, "Clip9TlZOff");
    pass = (!clips || ok) && pass;
    d9_release(shader);
    d9_line("Point9", pass ? (points && clips ? "PASS" : "PASS-PARTLY-"
                                                         "NOT-CLAIMED")
                           : "FAIL");
    return pass;
}

/*
 * Mip9: d9_levels_texture's managed 8 x 8 chain of four levels (level k
 * red k x 40h), which DDI 9 creates as a lightweight chain, drawn in
 * fixed function on a 64 x 64 quad whose u runs 0 to `repeats` (WRAP),
 * point filtering between levels: 16 repeats are two texels a pixel, LOD
 * 1, red 40h; 32 are four, LOD 2, red 80h. Read at the centre. Every
 * engine draws it; it holds the lightweight chain to its levels.
 */
static int d9_mip9_case(D9_OBJECT *device, float repeats, const char *key,
                        DWORD want)
{
    static const UINT x[1] = { 32u };
    static const UINT y[1] = { 32u };
    D9_TEX_VERTEX v[6];
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].v = 0.5f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].u = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].u = repeats;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].u = 0.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].u = repeats;
    v[5] = v[2];
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    return d9_points_are(device, key, 1ul, x, y, &want);
}

/*
 * Ps20Math: each arithmetic instruction of ps_2_0 whose result a driver's
 * translator must build itself or hand to a function unit of its own, on
 * constants whose answer is known, drawn as a quad and read at the centre.
 * The shader is made here: c0 to c2 into r1 to r3, r0 from r1 so that it is
 * written whole, the instruction into r0, r0 out. sources counts r1 up;
 * replicate takes their x alone, as the scalar instructions require. sincos
 * has its two series constants, and r4 to itself: it leaves the rest of its
 * destination undefined, which the runtime does not let the shader read.
 */
#define D9_MATH_RCP    6u
#define D9_MATH_RSQ    7u
#define D9_MATH_EXP    14u
#define D9_MATH_LOG    15u
#define D9_MATH_LRP    18u
#define D9_MATH_FRC    19u
#define D9_MATH_POW    32u
#define D9_MATH_CRS    33u
#define D9_MATH_ABS    35u
#define D9_MATH_NRM    36u
#define D9_MATH_SINCOS 37u
#define D9_MATH_CMP    88u
#define D9_MATH_DP2ADD 90u

typedef struct d9_math_case {
    const char *key;
    DWORD op;
    DWORD sources;
    DWORD replicate;
    DWORD mask;
    float c[3][4];
    DWORD expected;
} D9_MATH_CASE;

static const D9_MATH_CASE d9_math_cases[] = {
    { "Ps20MathRcp", D9_MATH_RCP, 1ul, 1ul, 15ul,
      { { 4.0f, 0.0f, 0.0f, 0.0f } }, 0xff404040ul },
    { "Ps20MathRsq", D9_MATH_RSQ, 1ul, 1ul, 15ul,
      { { 16.0f, 0.0f, 0.0f, 0.0f } }, 0xff404040ul },
    { "Ps20MathRsqNegative", D9_MATH_RSQ, 1ul, 1ul, 15ul,
      { { -4.0f, 0.0f, 0.0f, 0.0f } }, 0xff808080ul },
    { "Ps20MathExp", D9_MATH_EXP, 1ul, 1ul, 15ul,
      { { -2.0f, 0.0f, 0.0f, 0.0f } }, 0xff404040ul },
    { "Ps20MathLog", D9_MATH_LOG, 1ul, 1ul, 15ul,
      { { 1.4142136f, 0.0f, 0.0f, 0.0f } }, 0xff808080ul },
    { "Ps20MathPow", D9_MATH_POW, 2ul, 1ul, 15ul,
      { { 0.5f, 0.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 0.0f, 0.0f } },
      0xff404040ul },
    { "Ps20MathPowZero", D9_MATH_POW, 2ul, 1ul, 15ul,
      { { 0.0f, 0.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 0.0f, 0.0f } },
      0xff000000ul },
    { "Ps20MathFrc", D9_MATH_FRC, 1ul, 0ul, 15ul,
      { { 2.25f, -0.25f, 1.0f, 0.5f } }, 0xff40bf00ul },
    { "Ps20MathAbs", D9_MATH_ABS, 1ul, 0ul, 15ul,
      { { -0.25f, 0.5f, -0.75f, 1.0f } }, 0xff4080bful },
    { "Ps20MathCmp", D9_MATH_CMP, 3ul, 0ul, 15ul,
      { { -1.0f, 0.0f, 1.0f, 0.0f }, { 0.25f, 0.25f, 0.25f, 1.0f },
        { 0.75f, 0.75f, 0.75f, 1.0f } }, 0xffbf4040ul },
    { "Ps20MathLrp", D9_MATH_LRP, 3ul, 0ul, 15ul,
      { { 0.25f, 0.5f, 1.0f, 1.0f }, { 1.0f, 1.0f, 0.5f, 1.0f },
        { 0.0f, 0.5f, 1.0f, 1.0f } }, 0xff40bf80ul },
    { "Ps20MathDp2add", D9_MATH_DP2ADD, 3ul, 2ul, 15ul,
      { { 0.5f, 0.25f, 9.0f, 9.0f }, { 0.5f, 1.0f, 9.0f, 9.0f },
        { 0.25f, 9.0f, 9.0f, 9.0f } }, 0xffbfbfbful },
    { "Ps20MathNrm", D9_MATH_NRM, 1ul, 0ul, 15ul,
      { { 3.0f, 0.0f, 4.0f, 0.0f } }, 0xff9900ccul },
    { "Ps20MathCrs", D9_MATH_CRS, 2ul, 0ul, 7ul,
      { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, -0.25f, 0.75f, 0.0f } },
      0xff000000ul },
    { "Ps20MathCrsBack", D9_MATH_CRS, 2ul, 0ul, 7ul,
      { { 0.0f, -0.25f, -0.75f, 0.0f }, { 1.0f, 0.0f, 0.0f, 0.0f } },
      0xff000040ul },
    /* pi / 6: x its cosine, 0.866, y its sine, 0.5; z from r1. */
    { "Ps20MathSincos", D9_MATH_SINCOS, 1ul, 1ul, 3ul,
      { { 0.5235988f, 0.0f, 0.25f, 0.0f } }, 0xffdd8040ul },
    /* The same more than a turn on. */
    { "Ps20MathSincosTurns", D9_MATH_SINCOS, 1ul, 1ul, 3ul,
      { { 19.373155f, 0.0f, 0.25f, 0.0f } }, 0xffdd8040ul }
};

static int d9_math_case(D9_OBJECT *device, const D9_MATH_CASE *test)
{
    /* D3DSINCOSCONST1 and 2, as documented with sincos. */
    static const float series[2][4] = {
        { -1.5500992e-006f, -2.1701389e-005f, 0.0026041667f, 0.00026041668f },
        { -0.020833334f, -0.12500000f, 1.0f, 0.50000000f }
    };
    DWORD token[48];
    D9_OBJECT *shader = 0;
    HRESULT hr;
    DWORD at = 0ul;
    DWORD length;
    DWORD i;
    int pass;

    token[at++] = 0xffff0200ul;
    for (i = 0ul; test->op == D9_MATH_SINCOS && i < 2ul; ++i) {
        token[at++] = 0x05000051ul;             /* def c(i + 3) */
        token[at++] = 0xa00f0003ul + i;
        for (length = 0ul; length < 4ul; ++length) {
            token[at++] = d9_float_bits(series[i][length]);
        }
    }
    for (i = 0ul; i < 3ul; ++i) {
        token[at++] = 0x02000001ul;             /* mov r(i + 1), c(i) */
        token[at++] = 0x800f0001ul + i;
        token[at++] = 0xa0e40000ul + i;
    }
    token[at++] = 0x02000001ul;                 /* mov r0, r1 */
    token[at++] = 0x800f0000ul;
    token[at++] = 0x80e40001ul;
    length = 1ul + test->sources +
             (test->op == D9_MATH_SINCOS ? 2ul : 0ul);
    token[at++] = (length << 24) | test->op;
    token[at++] = 0x80000000ul | (test->mask << 16) |
                  (test->op == D9_MATH_SINCOS ? 4ul : 0ul);
    for (i = 0ul; i < test->sources; ++i) {
        /* replicate 1: every source's x; 2: the third's alone. */
        token[at++] = (test->replicate == 1ul ||
                       (test->replicate == 2ul && i == 2ul) ? 0x80000001ul
                                                            : 0x80e40001ul) +
                      i;
    }
    if (test->op == D9_MATH_SINCOS) {
        token[at++] = 0xa0e40003ul;
        token[at++] = 0xa0e40004ul;
        token[at++] = 0x02000001ul;             /* mov r0.xy, r4 */
        token[at++] = 0x80030000ul;
        token[at++] = 0x80e40004ul;
    }
    token[at++] = 0x02000001ul;                 /* mov oC0, r0 */
    token[at++] = 0x800f0800ul;
    token[at++] = 0x80e40000ul;
    token[at++] = 0x0000fffful;

    d9_line("Stage", test->key);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, token, &shader);
    if (hr != 0 || shader == 0) {
        d9_hx("Ps20MathCreateHr", (DWORD)hr);
        d9_line(test->key, "NO-SHADER");
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, &test->c[0][0], 3u);
    pass = d9_ps_quad(device, test->key, test->expected);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    return pass;
}

static int d9_ps20_math(D9_OBJECT *device)
{
    DWORD i;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Ps20Math", "SKIP-NOT-CLAIMED");
        return 1;
    }
    for (i = 0ul; i < sizeof(d9_math_cases) / sizeof(d9_math_cases[0]); ++i) {
        pass = d9_math_case(device, &d9_math_cases[i]) && pass;
    }
    d9_line("Ps20Math", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Ps20Bias: texldb's bias comes from the coordinates' w, a pixel at a time.
 * d9_lod_case's quad, a texel a pixel, so level 0; r0.w from a def of 0, 1
 * and 2 must read level 0, 1 and 2 (red 0, 40h, 80h). A driver that took
 * the bias from anywhere else reads level 0 three times.
 */
static int d9_ps20_bias(D9_OBJECT *device)
{
    static const float bias[3] = { 0.0f, 1.0f, 2.0f };
    static const char *const key[3] = { "Ps20Bias0", "Ps20Bias1",
                                        "Ps20Bias2" };
    static const DWORD want[3] = { 0xff000000ul, 0xff400000ul, 0xff800000ul };
    DWORD token[32] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0xb00f0000ul,       /* dcl t0 */
        0x0200001ful, 0x90000000ul, 0xa00f080ful,       /* dcl_2d s15 */
        0x05000051ul, 0xa00f0000ul, 0ul, 0ul, 0ul, 0ul, /* def c0 */
        0x02000001ul, 0x800f0000ul, 0xb0e40000ul,       /* mov r0, t0 */
        0x02000001ul, 0x80080000ul, 0xa0ff0000ul,       /* mov r0.w, c0.w */
        0x03020042ul, 0x800f0001ul, 0x80e40000ul,       /* texldb r1, r0, */
            0xa0e4080ful,                               /*   s15 */
        0x02000001ul, 0x800f0800ul, 0x80e40001ul,       /* mov oC0, r1 */
        0x0000fffful
    };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *texture;
    int pass = 1;
    int i;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Ps20Bias", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "ps20-bias");
    texture = d9_levels_texture(device);
    if (texture == 0) {
        d9_line("Ps20Bias", "NO-TEXTURE");
        return 0;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                        texture);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
    for (i = 0; i < 3; ++i) {
        D9_OBJECT *shader = 0;
        HRESULT hr;

        token[12] = d9_float_bits(bias[i]);
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, token, &shader);
        if (hr != 0 || shader == 0) {
            d9_hx("Ps20BiasCreateHr", (DWORD)hr);
            pass = 0;
            break;
        }
        pass = d9_lod_case(device, shader, key[i], 0.0f, want[i]) && pass;
        d9_release(shader);
    }
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
    d9_release(texture);
    d9_line("Ps20Bias", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Cull9: culling under a 2.0 shader (2026-12-29), pre-transformed: one
 * triangle of each winding under each cull mode, a cell each, drawn twice -
 * smooth shaded, which an engine may read in place, and flat shaded, which
 * goes a corner at a time through the core. A driver drew them all.
 */
#define D9_RS_SHADEMODE 9ul
#define D9_SHADE_FLAT 1ul
#define D9_SHADE_GOURAUD 2ul

static int d9_cull9(D9_OBJECT *device)
{
    static const DWORD token[] = {
        0xffff0200ul,
        0x02000001ul, 0x800f0800ul, 0xa0e40000ul,       /* mov oC0, c0 */
        0x0000fffful
    };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const DWORD modes[3] = { D9_CULL_NONE, D9_CULL_CW, D9_CULL_CCW };
    static const char *const keys[2] = { "Cull9Smooth", "Cull9Flat" };
    static const UINT xs[6] = { 7u, 27u, 47u, 7u, 27u, 47u };
    static const UINT ys[6] = { 7u, 7u, 7u, 27u, 27u, 27u };
    d9_state_fn state = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_TEX_VERTEX v[3];
    D9_OBJECT *shader = 0;
    DWORD argb[6];
    DWORD wrong;
    HRESULT hr;
    char key[40];
    int passed = 1;
    int pass;
    int flat;
    int cell;
    int k;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Cull9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "cull9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, token, &shader);
    if (hr != 0 || shader == 0) {
        d9_hx("Cull9CreateHr", (DWORD)hr);
        d9_line("Cull9", "NO-SHADER");
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, green, 1u);
    for (flat = 0; flat < 2; ++flat) {
        state(device, D9_RS_SHADEMODE,
              flat ? D9_SHADE_FLAT : D9_SHADE_GOURAUD);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        for (cell = 0; cell < 6; ++cell) {
            float x = 2.0f + 20.0f * (float)(cell % 3);
            float y = 2.0f + 20.0f * (float)(cell / 3);

            state(device, D9_RS_CULLMODE, modes[cell % 3]);
            for (k = 0; k < 3; ++k) {
                v[k].x = x;
                v[k].y = y;
                v[k].z = 0.5f;
                v[k].rhw = 1.0f;
                v[k].u = 0.0f;
                v[k].v = 0.0f;
            }
            /* Along the top and down the left, clockwise; or the other
             * way. */
            v[cell < 3 ? 1 : 2].x = x + 16.0f;
            v[cell < 3 ? 2 : 1].y = y + 16.0f;
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLELIST, 1u, v, sizeof(D9_TEX_VERTEX));
        }
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (!d9_read(device, keys[flat], 6ul, xs, ys, argb)) {
            d9_line(keys[flat], "FORMAT");
            passed = 0;
            continue;
        }
        wrong = 0ul;
        for (cell = 0; cell < 6; ++cell) {
            DWORD mode = modes[cell % 3];
            int kept = mode == D9_CULL_NONE ||
                       (mode == D9_CULL_CW) == (cell >= 3);

            if (!d9_matches(argb[cell], kept ? 0xff00ff00ul : D9_BLUE)) {
                wrong |= 1ul << cell;
            }
        }
        wsprintfA(key, "%sWrong", keys[flat]);
        d9_hx(key, wrong);
        pass = wrong == 0ul;
        d9_line(keys[flat], pass ? "PASS" : "FAIL");
        passed = pass && passed;
    }
    state(device, D9_RS_SHADEMODE, D9_SHADE_GOURAUD);
    state(device, D9_RS_CULLMODE, D9_CULL_NONE);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    d9_line("Cull9", passed ? "PASS" : "FAIL");
    return passed;
}

static int d9_mip9(D9_OBJECT *device)
{
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *texture;
    int pass;

    d9_line("Stage", "mip9");
    texture = d9_levels_texture(device);
    if (texture == 0) {
        d9_line("Mip9", "NO-TEXTURE");
        return 0;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                         texture);
    set(device, 0ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    set(device, 0ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_POINT);
    pass = d9_mip9_case(device, 16.0f, "Mip9Lod1", 0xff400000ul);
    pass = d9_mip9_case(device, 32.0f, "Mip9Lod2", 0xff800000ul) && pass;
    set(device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    d9_release(texture);
    d9_line("Mip9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Npot9 (G4b of docs\plans\gen3-ps20-pixel-shaders.md): a managed
 * A8R8G8B8 texture of one level, 100 x 60, neither edge a power of two,
 * texel (s, t) red where s < 30 and t < 45, green where s >= 30, blue
 * where s < 30 and t >= 45; on a 64 x 64 quad, u and v 0 to 1, CLAMP,
 * point filtering, through the texture shader (sampler 15, c31 white)
 * and fixed function (stage 0). Pixel (x, y) reads texel
 * (x.5 / 64 x 100, y.5 / 64 x 60):
 *
 *   (16, 16) texel (25, 15)  red; at a width of 128, texel 33: green
 *   (24, 16) texel (38, 15)  green
 *   (16, 46) texel (25, 43)  red; at a height of 64, row 46: blue
 *   (16, 56) texel (25, 53)  blue
 *
 * So a sampler that took either edge as the next power of two fails a
 * point. Run where the caps allow the shape: POW2 clear, or
 * NONPOW2CONDITIONAL beside it.
 */
#define D9_PTEXTURECAPS_POW2 0x00000002ul
#define D9_PTEXTURECAPS_NONPOW2CONDITIONAL 0x00000100ul
#define D9_NPOT9_WIDTH 100u
#define D9_NPOT9_HEIGHT 60u

static D9_OBJECT *d9_npot9_texture(D9_OBJECT *device)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_NPOT9_WIDTH, D9_NPOT9_HEIGHT, 1u, 0ul, D9_FMT_A8R8G8B8,
        D9_POOL_MANAGED, &texture, 0);
    d9_hx("Npot9TextureHr", (DWORD)hr);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_hx("Npot9LockHr", (DWORD)hr);
        d9_release(texture);
        return 0;
    }
    for (y = 0u; y < D9_NPOT9_HEIGHT; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);

        for (x = 0u; x < D9_NPOT9_WIDTH; ++x) {
            row[x] = x >= 30u ? D9_GREEN : (y >= 45u ? D9_BLUE : D9_RED);
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

static int d9_npot9(D9_OBJECT *device)
{
    static const UINT x[4] = { 16u, 24u, 16u, 16u };
    static const UINT y[4] = { 16u, 16u, 46u, 56u };
    static const DWORD want[4] = { D9_RED, D9_GREEN, D9_RED, D9_BLUE };
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    d9_set_texture_fn set_texture =
        (d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE];
    D9_OBJECT *shader = 0;
    D9_OBJECT *texture;
    D9_TEX_VERTEX v[6];
    HRESULT hr;
    int pass = 1;
    int pathway;
    int i;

    if ((d9_texture_caps & D9_PTEXTURECAPS_POW2) != 0ul &&
        (d9_texture_caps & D9_PTEXTURECAPS_NONPOW2CONDITIONAL) == 0ul) {
        d9_line("Npot9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "npot9");
    texture = d9_npot9_texture(device);
    if (texture == 0) {
        d9_line("Npot9", "NO-TEXTURE");
        return 0;
    }
    hr = d9_ps_version >= D9_PS_2_0
             ? ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
                   device, d9_ps_texture, &shader)
             : 0;
    d9_hx("Npot9PsCreateHr", (DWORD)hr);
    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].u = 0.0f; v[2].v = 1.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].u = 1.0f; v[4].v = 1.0f;
    v[5] = v[2];
    for (pathway = 0; pathway < 2; ++pathway) {
        DWORD sampler = pathway == 0 ? 15ul : 0ul;

        if (pathway == 0 && shader == 0) {
            continue;
        }
        set(device, sampler, D9_SAMP_ADDRESSU, D9_TADDRESS_CLAMP);
        set(device, sampler, D9_SAMP_ADDRESSV, D9_TADDRESS_CLAMP);
        set(device, sampler, D9_SAMP_MINFILTER, D9_TEXF_POINT);
        set(device, sampler, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
        set(device, sampler, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
        set_texture(device, sampler, texture);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, 0ul, 1.0f,
                                                0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(
            device, pathway == 0 ? shader : 0);
        if (pathway == 0) {
            ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
                device, 31u, white, 1u);
        }
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                                D9_FVF_XYZRHW | D9_FVF_TEX1);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        pass = d9_points_are(device, pathway == 0 ? "Npot9Ps" : "Npot9Ff",
                             4ul, x, y, want) && pass;
        set_texture(device, sampler, 0);
        set(device, sampler, D9_SAMP_ADDRESSU, D9_TADDRESS_WRAP);
        set(device, sampler, D9_SAMP_ADDRESSV, D9_TADDRESS_WRAP);
    }
    d9_release(shader);
    d9_release(texture);
    d9_line("Npot9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Line9: a red line list on blue, (8, 32) to (56, 32) and (32, 8) to
 * (32, 56), through fixed function and under a ps_2_0 (mov oC0, c31, c31
 * red). Lines under a 2.0-3.0 shader were counted undrawn until
 * 2026-12-07. Along each line red, beside and past it blue. 1 when right
 * (the shader case only with PS 2.0 claimed).
 */
#define D9_PT_LINELIST 2ul

static int d9_line9_case(D9_OBJECT *device, D9_OBJECT *shader,
                         const char *key)
{
    static const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const UINT x[6] = { 10u, 54u, 32u, 32u, 60u, 34u };
    static const UINT y[6] = { 32u, 32u, 10u, 54u, 32u, 20u };
    static const DWORD want[6] = {
        D9_RED, D9_RED, D9_RED, D9_RED, D9_BLUE, D9_BLUE
    };
    D9_VERTEX v[4];

    d9_vertex(&v[0], 8.0f, 32.0f, D9_RED);
    d9_vertex(&v[1], 56.0f, 32.0f, D9_RED);
    d9_vertex(&v[2], 32.0f, 8.0f, D9_RED);
    d9_vertex(&v[3], 32.0f, 56.0f, D9_RED);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    if (shader != 0) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, red, 1u);
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_LINELIST, 2u, v, sizeof(D9_VERTEX));
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    return d9_points_are(device, key, 6ul, x, y, want);
}

static int d9_line9(D9_OBJECT *device)
{
    D9_OBJECT *shader = 0;
    int pass;

    d9_line("Stage", "line9");
    pass = d9_line9_case(device, 0, "Line9Ff");
    if (d9_ps_version >= D9_PS_2_0) {
        HRESULT hr = ((d9_create_ps_fn)
                          device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_constant, &shader);

        d9_hx("Line9PsCreateHr", (DWORD)hr);
        pass = shader != 0 && d9_line9_case(device, shader, "Line9Ps") &&
               pass;
        d9_release(shader);
    }
    d9_line("Line9", pass ? "PASS" : "FAIL");
    return pass;
}

/* A second windowed HAL device beside the first, its own window at x;
 * 0 when it cannot be made. */
static D9_OBJECT *d9_second_device(D9_OBJECT *d3d, HWND *window)
{
    D9_OBJECT *device = 0;
    D9_PRESENT present;
    HRESULT hr;

    *window = CreateWindowExA(0ul, "Velocity9xD3d9ProbeWindow",
                              "Velocity9x Direct3D 9 probe B", WS_POPUP,
                              (int)D9_SIDE * 2, 0, D9_SIDE, D9_SIDE, 0, 0,
                              GetModuleHandleA(0), 0);
    if (*window == 0) {
        return 0;
    }
    ShowWindow(*window, SW_SHOWNORMAL);
    d9_zero(&present, sizeof(present));
    present.width = D9_SIDE;
    present.height = D9_SIDE;
    present.format = 0ul;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = *window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, *window,
        D9_CREATE_SOFTWARE_VERTEXPROCESSING, &present, &device);
    d9_hx("ContextsCreateDeviceHr", (DWORD)hr);
    return hr == 0 ? device : 0;
}

/*
 * Two devices at once (step 4d's context-isolation gate): each driver
 * context keeps its own PS 2.0 constants and samplers (d3d_core.c's
 * per-slot state). Device A runs the c31 shader, device B the s15
 * shader times c31 with a yellow texture. Draws alternate, each device
 * changing only its own state, and every read must show only its own:
 *
 *   A green;  B orange (yellow x (1, .5, 1, 1));
 *   A again, nothing set: green (B's c31 did not reach A);
 *   A's c31 set magenta, then B drawn: orange (A's did not reach B);
 *   A magenta; B's texture swapped to cyan: B azure, then A magenta.
 */
static int d9_contexts(D9_OBJECT *d3d, D9_OBJECT *a)
{
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float magenta[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
    static const float half[4] = { 1.0f, 0.5f, 1.0f, 1.0f };
    D9_OBJECT *b;
    D9_OBJECT *shader_a = 0;
    D9_OBJECT *shader_b = 0;
    D9_OBJECT *yellow = 0;
    D9_OBJECT *cyan = 0;
    HWND window = 0;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Contexts", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "contexts");
    b = d9_second_device(d3d, &window);
    if (b == 0) {
        d9_line("Contexts", "NO-SECOND-DEVICE");
        if (window != 0) {
            DestroyWindow(window);
        }
        return 0;
    }
    ((d9_create_ps_fn)a->vtbl[DEV9_CREATE_PIXEL_SHADER])(a, d9_ps_constant,
                                                         &shader_a);
    ((d9_create_ps_fn)b->vtbl[DEV9_CREATE_PIXEL_SHADER])(b, d9_ps_texture,
                                                         &shader_b);
    yellow = d9_texture(b, D9_YELLOW, "ContextsYellowHr");
    cyan = d9_texture(b, D9_CYAN, "ContextsCyanHr");
    if (shader_a == 0 || shader_b == 0 || yellow == 0 || cyan == 0) {
        d9_line("Contexts", "NO-SHADER");
        pass = 0;
    } else {
        ((d9_set_ps_fn)a->vtbl[DEV9_SET_PIXEL_SHADER])(a, shader_a);
        ((d9_fvf_fn)a->vtbl[DEV9_SET_FVF])(a, D9_FVF_XYZRHW | D9_FVF_TEX1);
        ((d9_ps_const_fn)a->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            a, 31u, green, 1u);
        ((d9_set_ps_fn)b->vtbl[DEV9_SET_PIXEL_SHADER])(b, shader_b);
        ((d9_fvf_fn)b->vtbl[DEV9_SET_FVF])(b, D9_FVF_XYZRHW | D9_FVF_TEX1);
        ((d9_ps_const_fn)b->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            b, 31u, half, 1u);
        ((d9_set_texture_fn)b->vtbl[DEV9_SET_TEXTURE])(b, 15ul, yellow);

        pass = d9_ps_quad(a, "ContextsAGreen", D9_GREEN);
        pass = d9_ps_quad(b, "ContextsBOrange", D9_ORANGE) && pass;
        pass = d9_ps_quad(a, "ContextsAStillGreen", D9_GREEN) && pass;
        ((d9_ps_const_fn)a->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            a, 31u, magenta, 1u);
        pass = d9_ps_quad(b, "ContextsBStillOrange", D9_ORANGE) && pass;
        pass = d9_ps_quad(a, "ContextsAMagenta", D9_MAGENTA) && pass;
        ((d9_set_texture_fn)b->vtbl[DEV9_SET_TEXTURE])(b, 15ul, cyan);
        pass = d9_ps_quad(b, "ContextsBAzure", D9_AZURE) && pass;
        pass = d9_ps_quad(a, "ContextsAStillMagenta", D9_MAGENTA) && pass;

        ((d9_set_texture_fn)b->vtbl[DEV9_SET_TEXTURE])(b, 15ul, 0);
        ((d9_set_ps_fn)b->vtbl[DEV9_SET_PIXEL_SHADER])(b, 0);
        ((d9_set_ps_fn)a->vtbl[DEV9_SET_PIXEL_SHADER])(a, 0);
    }
    d9_release(shader_a);
    d9_release(shader_b);
    d9_release(yellow);
    d9_release(cyan);
    d9_release(b);
    DestroyWindow(window);
    d9_line("Contexts", pass ? "PASS" : "FAIL");
    return pass;
}

/* The draw check: 1 when both pixels are right. */
static int d9_draw(D9_OBJECT *device)
{
    D9_OBJECT *surface = 0;
    D9_SURFACE_DESC desc;
    D9_LOCKED locked;
    D9_VERTEX v[3];
    HRESULT hr;
    DWORD inside;
    DWORD outside;
    int known_inside;
    int known_outside;
    int pass;

    d9_line("Stage", "clear");
    hr = ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                 D9_CLEAR_TARGET, D9_BLUE,
                                                 1.0f, 0ul);
    d9_hx("ClearHr", (DWORD)hr);

    d9_line("Stage", "draw");
    hr = ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_hx("BeginSceneHr", (DWORD)hr);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_LIGHTING, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_CULLMODE, D9_CULL_NONE);
    hr = ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    d9_hx("SetFvfHr", (DWORD)hr);
    d9_vertex(&v[0], 0.0f, 0.0f, D9_RED);
    d9_vertex(&v[1], (float)D9_SIDE, 0.0f, D9_RED);
    d9_vertex(&v[2], 0.0f, (float)D9_SIDE, D9_RED);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 1u, v, sizeof(D9_VERTEX));
    d9_hx("DrawHr", (DWORD)hr);
    hr = ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    d9_hx("EndSceneHr", (DWORD)hr);

    d9_line("Stage", "read");
    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    d9_hx("BackBufferHr", (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&desc, sizeof(desc));
    ((d9_desc_fn)surface->vtbl[SURF9_GET_DESC])(surface, &desc);
    d9_hx("BackBufferFormat", desc.format);
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    d9_hx("LockHr", (DWORD)hr);
    if (hr != 0 || locked.bits == 0) {
        d9_release(surface);
        return 0;
    }
    inside = d9_pixel(&locked, desc.format, D9_SIDE / 8u, D9_SIDE / 8u,
                      &known_inside);
    outside = d9_pixel(&locked, desc.format, D9_SIDE - D9_SIDE / 8u,
                       D9_SIDE - D9_SIDE / 8u, &known_outside);
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    d9_hx("Inside", inside);
    d9_hx("Outside", outside);
    pass = known_inside && known_outside && d9_matches(inside, D9_RED) &&
           d9_matches(outside, D9_BLUE);
    d9_line("Draw", pass ? "PASS" : (known_inside ? "FAIL" : "FORMAT"));
    return pass;
}

/* One slice 5f1 case (d9_blend9): the target cleared to D9_BLEND_BASE,
 * a quad over it in argb - through the c31 pixel shader when shader is
 * nonzero, else fixed-function from the vertex colour - under the
 * render states already set, and the centre compared with expected. */
#define D9_BLEND_BASE 0xff406080ul

static int d9_blend_case(D9_OBJECT *device, D9_OBJECT *shader,
                         const char *key, DWORD argb, DWORD expected)
{
    static const UINT x[1] = { D9_SIDE / 2u };
    static const UINT y[1] = { D9_SIDE / 2u };
    D9_VERTEX v[6];
    D9_TEX_VERTEX t[6];
    float colour[4];
    DWORD read[1];
    char line[40];
    int pass;
    int i;

    colour[0] = (float)((argb >> 16) & 0xfful) / 255.0f;
    colour[1] = (float)((argb >> 8) & 0xfful) / 255.0f;
    colour[2] = (float)(argb & 0xfful) / 255.0f;
    colour[3] = (float)((argb >> 24) & 0xfful) / 255.0f;
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLEND_BASE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    if (shader != 0) {
        for (i = 0; i < 6; ++i) {
            t[i].z = 0.5f;
            t[i].rhw = 1.0f;
            t[i].u = 0.0f;
            t[i].v = 0.0f;
        }
        t[0].x = 0.0f;  t[0].y = 0.0f;
        t[1].x = 64.0f; t[1].y = 0.0f;
        t[2].x = 0.0f;  t[2].y = 64.0f;
        t[3] = t[1];
        t[4].x = 64.0f; t[4].y = 64.0f;
        t[5] = t[2];
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                                D9_FVF_XYZRHW | D9_FVF_TEX1);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, colour, 1u);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, t, sizeof(D9_TEX_VERTEX));
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    } else {
        d9_vertex(&v[0], 0.0f, 0.0f, argb);
        d9_vertex(&v[1], (float)D9_SIDE, 0.0f, argb);
        d9_vertex(&v[2], 0.0f, (float)D9_SIDE, argb);
        v[3] = v[1];
        d9_vertex(&v[4], (float)D9_SIDE, (float)D9_SIDE, argb);
        v[5] = v[2];
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
            device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, 1ul, x, y, read)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    wsprintfA(line, "%sPixel", key);
    d9_hx(line, read[0]);
    pass = d9_matches(read[0], expected);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

static void d9_blend_states(D9_OBJECT *device, DWORD enable, DWORD src,
                            DWORD dest, DWORD op, DWORD factor, DWORD write)
{
    d9_state_fn set = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];

    set(device, D9_RS_ALPHABLENDENABLE, enable);
    set(device, D9_RS_SRCBLEND, src);
    set(device, D9_RS_DESTBLEND, dest);
    set(device, D9_RS_BLENDOP, op);
    set(device, D9_RS_BLENDFACTOR, factor);
    set(device, D9_RS_COLORWRITEENABLE, write);
}

/*
 * Slice 5f1 of docs\plans\directx9c-shader-model-3.md: DirectX 9's
 * blending over a target cleared to (40h, 60h, 80h). Each case runs
 * under a ps_2_0 shader (oC0 = c31) and in fixed function, since the two
 * export the colour in different channel orders: REVSUBTRACT and
 * SUBTRACT of ONE x ONE, MIN and MAX, BLENDFACTOR red alone, BOTHINVSRCALPHA
 * at alpha 40h, DESTALPHA (1 on an XRGB target), and COLORWRITEENABLE
 * red and green. Red and blue are unlike in every expected colour, so an
 * exchanged channel shows. 1 when right, or skipped.
 */
static int d9_blend9(D9_OBJECT *device)
{
    D9_OBJECT *shader = 0;
    HRESULT hr;
    int pass = 1;
    int pathway;

    if ((d9_misc_caps & D9_PMISCCAPS_BLEND9) != D9_PMISCCAPS_BLEND9 ||
        (d9_src_blend_caps & D9_PBLENDCAPS_BLENDFACTOR) == 0ul) {
        d9_line("Blend9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "blend9");
    if (d9_ps_version >= D9_PS_2_0) {
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_constant, &shader);
        d9_hx("Blend9PsCreateHr", (DWORD)hr);
    }
    for (pathway = 0; pathway < 2; ++pathway) {
        D9_OBJECT *ps = pathway == 0 ? shader : 0;
        const char *k;

        if (pathway == 0 && shader == 0) {
            continue;
        }
        d9_blend_states(device, 1ul, D9_BLEND_ONE, D9_BLEND_ONE,
                        D9_BLENDOP_REVSUBTRACT, 0xfffffffful, 0xful);
        k = pathway == 0 ? "Blend9PsRevSub" : "Blend9FfRevSub";
        pass = d9_blend_case(device, ps, k, 0xff202020ul, 0xff204060ul) &&
               pass;
        d9_blend_states(device, 1ul, D9_BLEND_ONE, D9_BLEND_ONE,
                        D9_BLENDOP_SUBTRACT, 0xfffffffful, 0xful);
        k = pathway == 0 ? "Blend9PsSub" : "Blend9FfSub";
        pass = d9_blend_case(device, ps, k, 0xfffffffful, 0xffbf9f7ful) &&
               pass;
        d9_blend_states(device, 1ul, D9_BLEND_ONE, D9_BLEND_ONE,
                        D9_BLENDOP_MIN, 0xfffffffful, 0xful);
        k = pathway == 0 ? "Blend9PsMin" : "Blend9FfMin";
        pass = d9_blend_case(device, ps, k, 0xff8020fful, 0xff402080ul) &&
               pass;
        d9_blend_states(device, 1ul, D9_BLEND_ONE, D9_BLEND_ONE,
                        D9_BLENDOP_MAX, 0xfffffffful, 0xful);
        k = pathway == 0 ? "Blend9PsMax" : "Blend9FfMax";
        pass = d9_blend_case(device, ps, k, 0xff8020fful, 0xff8060fful) &&
               pass;
        d9_blend_states(device, 1ul, D9_BLEND_BLENDFACTOR,
                        D9_BLEND_INVBLENDFACTOR, D9_BLENDOP_ADD,
                        0xffff0000ul, 0xful);
        k = pathway == 0 ? "Blend9PsFactor" : "Blend9FfFactor";
        pass = d9_blend_case(device, ps, k, 0xffc01010ul, 0xffc06080ul) &&
               pass;
        d9_blend_states(device, 1ul, D9_BLEND_BOTHINVSRCALPHA, D9_BLEND_ZERO,
                        D9_BLENDOP_ADD, 0xfffffffful, 0xful);
        k = pathway == 0 ? "Blend9PsBothInv" : "Blend9FfBothInv";
        pass = d9_blend_case(device, ps, k, 0x40ff0000ul, 0xffcf1820ul) &&
               pass;
        d9_blend_states(device, 1ul, D9_BLEND_DESTALPHA,
                        D9_BLEND_INVDESTALPHA, D9_BLENDOP_ADD, 0xfffffffful,
                        0xful);
        k = pathway == 0 ? "Blend9PsDestAlpha" : "Blend9FfDestAlpha";
        pass = d9_blend_case(device, ps, k, 0xff808080ul, 0xff808080ul) &&
               pass;
        d9_blend_states(device, 0ul, D9_BLEND_ONE, D9_BLEND_ZERO,
                        D9_BLENDOP_ADD, 0xfffffffful, 0x3ul);
        k = pathway == 0 ? "Blend9PsWrite" : "Blend9FfWrite";
        pass = d9_blend_case(device, ps, k, 0xfffffffful, 0xffffff80ul) &&
               pass;
    }
    d9_blend_states(device, 0ul, D9_BLEND_ONE, D9_BLEND_ZERO, D9_BLENDOP_ADD,
                    0xfffffffful, 0xful);
    d9_release(shader);
    d9_line("Blend9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * TexAlpha9 (GitHub issue 50, Madagascar's white footprints): stage 0
 * taking its colour from the vertex and its alpha from the texture, the
 * way a decal is drawn - a vertex-coloured quad cut out by the texture's
 * alpha. A green-vertex quad (FF00FF00h) textured with red at alpha 40h,
 * blended SRCALPHA x source + INVSRCALPHA x destination over D9_BLEND_BASE
 * (40h, 60h, 80h):
 *
 *   Decal    COLOROP SELECTARG2 (DIFFUSE), ALPHAOP SELECTARG1 (TEXTURE):
 *            a quarter green over the base, (30h, 88h, 60h). A driver
 *            that binds no texture because the colour does not read it
 *            draws the vertex's alpha, FFh: solid green.
 *   Modulate COLOROP MODULATE (TEXTURE, DIFFUSE), same alpha: red x green
 *            is black, a quarter of it over the base, (30h, 48h, 60h).
 *   Factor   COLOROP SELECTARG2 (TFACTOR, opaque blue), ALPHAOP MODULATE
 *            (TEXTURE, DIFFUSE): how Madagascar draws its prints (boot 94
 *            of M-KCC008). A quarter blue over the base, (30h, 48h, A0h).
 *
 * 1 when right.
 */
#define D9_BLEND_SRCALPHA 5ul
#define D9_BLEND_INVSRCALPHA 6ul
#define D9_TSS_COLOROP 1ul
#define D9_TSS_COLORARG1 2ul
#define D9_TSS_COLORARG2 3ul
#define D9_TSS_ALPHAOP 4ul
#define D9_TSS_ALPHAARG1 5ul
#define D9_TSS_ALPHAARG2 6ul
#define D9_TOP_SELECTARG1 2ul
#define D9_TOP_SELECTARG2 3ul
#define D9_TOP_MODULATE 4ul
#define D9_TA_DIFFUSE 0ul
#define D9_TA_TEXTURE 2ul
#define D9_TA_TFACTOR 3ul
#define D9_RS_TEXTUREFACTOR 60ul

typedef struct d9_lit_tex_vertex {
    float x;
    float y;
    float z;
    float rhw;
    DWORD colour;
    float u;
    float v;
} D9_LIT_TEX_VERTEX;

static int d9_texalpha9_case(D9_OBJECT *device, const char *key,
                             DWORD color_op, DWORD color_arg2,
                             DWORD alpha_op, DWORD expected)
{
    static const UINT x[1] = { D9_SIDE / 2u };
    static const UINT y[1] = { D9_SIDE / 2u };
    d9_tss_fn tss = (d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE];
    D9_LIT_TEX_VERTEX v[6];
    DWORD read[1];
    char line[40];
    int pass;
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].colour = 0xff00ff00ul;
    }
    v[0].x = 0.0f;              v[0].y = 0.0f;  v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = (float)D9_SIDE;    v[1].y = 0.0f;  v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = 0.0f; v[2].y = (float)D9_SIDE;     v[2].u = 0.0f; v[2].v = 1.0f;
    v[3] = v[1];
    v[4].x = (float)D9_SIDE; v[4].y = (float)D9_SIDE;
    v[4].u = 1.0f; v[4].v = 1.0f;
    v[5] = v[2];

    tss(device, 0ul, D9_TSS_COLOROP, color_op);
    tss(device, 0ul, D9_TSS_COLORARG1, D9_TA_TEXTURE);
    tss(device, 0ul, D9_TSS_COLORARG2, color_arg2);
    tss(device, 0ul, D9_TSS_ALPHAOP, alpha_op);
    tss(device, 0ul, D9_TSS_ALPHAARG1, D9_TA_TEXTURE);
    tss(device, 0ul, D9_TSS_ALPHAARG2, D9_TA_DIFFUSE);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLEND_BASE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE | D9_FVF_TEX1);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_LIT_TEX_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, key, 1ul, x, y, read)) {
        d9_line(key, "FORMAT");
        return 0;
    }
    wsprintfA(line, "%sPixel", key);
    d9_hx(line, read[0]);
    pass = d9_matches(read[0], expected);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

static int d9_texalpha9(D9_OBJECT *device)
{
    d9_state_fn set = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    d9_tss_fn tss = (d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE];
    D9_OBJECT *texture;
    int pass = 1;

    d9_line("Stage", "texalpha9");
    texture = d9_texture(device, 0x40ff0000ul, "TexAlpha9TextureHr");
    if (texture == 0) {
        d9_line("TexAlpha9", "FAIL");
        return 0;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                         texture);
    set(device, D9_RS_LIGHTING, 0ul);
    set(device, D9_RS_CULLMODE, 1ul);
    set(device, D9_RS_ALPHABLENDENABLE, 1ul);
    set(device, D9_RS_SRCBLEND, D9_BLEND_SRCALPHA);
    set(device, D9_RS_DESTBLEND, D9_BLEND_INVSRCALPHA);
    pass = d9_texalpha9_case(device, "TexAlpha9Decal", D9_TOP_SELECTARG2,
                             D9_TA_DIFFUSE, D9_TOP_SELECTARG1,
                             0xff308860ul) && pass;
    pass = d9_texalpha9_case(device, "TexAlpha9Modulate", D9_TOP_MODULATE,
                             D9_TA_DIFFUSE, D9_TOP_SELECTARG1,
                             0xff304860ul) && pass;
    set(device, D9_RS_TEXTUREFACTOR, 0xff0000fful);
    pass = d9_texalpha9_case(device, "TexAlpha9Factor", D9_TOP_SELECTARG2,
                             D9_TA_TFACTOR, D9_TOP_MODULATE,
                             0xff3048a0ul) && pass;
    set(device, D9_RS_TEXTUREFACTOR, 0xfffffffful);

    /* Back to the defaults the rows after this one assume. */
    tss(device, 0ul, D9_TSS_COLOROP, D9_TOP_MODULATE);
    tss(device, 0ul, D9_TSS_COLORARG2, D9_TA_DIFFUSE);
    tss(device, 0ul, D9_TSS_ALPHAOP, D9_TOP_SELECTARG1);
    set(device, D9_RS_ALPHABLENDENABLE, 0ul);
    set(device, D9_RS_SRCBLEND, D9_BLEND_ONE);
    set(device, D9_RS_DESTBLEND, D9_BLEND_ZERO);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    d9_release(texture);
    d9_line("TexAlpha9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Alpha9, framebuffer alpha: a full-screen HAL device at the desktop's
 * size with an A8R8G8B8 back buffer, made after the windowed one is gone
 * (the desktop may be 16 bpp, where no windowed device can have one).
 *
 *   Clear    cleared to 40FF0000h (red, alpha 40h): the alpha byte 40h.
 *   Draw     an unblended quad of diffuse 80FFFFFFh: the alpha byte 80h.
 *   Blend    over a clear to 40FF0000h, a green quad blended DESTALPHA x
 *            source + INVDESTALPHA x destination: a quarter green and
 *            three quarters red, (BFh, 40h, 0).
 *
 * The bytes are read raw, alpha included, from the locked back buffer.
 * Skipped where A8R8G8B8 cannot be a back buffer (CreateDevice refuses
 * it): framebuffer alpha not offered. 1 when right, or skipped.
 */
static int d9_alpha9_read(D9_OBJECT *device, const char *key, UINT x,
                          UINT y, DWORD *raw)
{
    D9_OBJECT *surface = 0;
    D9_LOCKED locked;
    HRESULT hr;
    char line[64];

    *raw = 0ul;
    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    if (hr != 0 || surface == 0) {
        wsprintfA(line, "%sBackBufferHr", key);
        d9_hx(line, (DWORD)hr);
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    if (hr != 0 || locked.bits == 0) {
        wsprintfA(line, "%sLockHr", key);
        d9_hx(line, (DWORD)hr);
        d9_release(surface);
        return 0;
    }
    *raw = ((const DWORD *)((const BYTE *)locked.bits +
                            (INT)y * locked.pitch))[x];
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    wsprintfA(line, "%sPixel", key);
    d9_hx(line, *raw);
    return 1;
}

static int d9_alpha9_quad(D9_OBJECT *device, DWORD colour, DWORD blend)
{
    d9_state_fn set = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_VERTEX v[6];

    d9_vertex(&v[0], 0.0f, 0.0f, colour);
    d9_vertex(&v[1], (float)D9_SIDE, 0.0f, colour);
    d9_vertex(&v[2], 0.0f, (float)D9_SIDE, colour);
    d9_vertex(&v[3], (float)D9_SIDE, 0.0f, colour);
    d9_vertex(&v[4], (float)D9_SIDE, (float)D9_SIDE, colour);
    d9_vertex(&v[5], 0.0f, (float)D9_SIDE, colour);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    set(device, D9_RS_LIGHTING, 0ul);
    set(device, D9_RS_CULLMODE, 1ul);
    set(device, D9_RS_ALPHABLENDENABLE, blend);
    set(device, D9_RS_SRCBLEND, D9_BLEND_DESTALPHA);
    set(device, D9_RS_DESTBLEND, D9_BLEND_INVDESTALPHA);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    set(device, D9_RS_ALPHABLENDENABLE, 0ul);
    return 1;
}

static int d9_alpha9(D9_OBJECT *d3d, HWND window, UINT width, UINT height)
{
    D9_OBJECT *device = 0;
    D9_PRESENT present;
    HRESULT hr;
    DWORD raw;
    int pass = 1;

    d9_line("Stage", "alpha9");
    d9_zero(&present, sizeof(present));
    present.width = width;
    present.height = height;
    present.format = D9_FMT_A8R8G8B8;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = FALSE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("Alpha9CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_line("Alpha9", "SKIP-NOT-CLAIMED");
        return 1;
    }

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            0x40ff0000ul, 1.0f, 0ul);
    if (!d9_alpha9_read(device, "Alpha9Clear", 8u, 8u, &raw) ||
        (raw >> 24) != 0x40ul) {
        pass = 0;
    }
    d9_line("Alpha9Clear", pass ? "PASS" : "FAIL");

    d9_alpha9_quad(device, 0x80fffffful, 0ul);
    if (!d9_alpha9_read(device, "Alpha9Draw", 32u, 32u, &raw) ||
        (raw >> 24) < 0x7cul || (raw >> 24) > 0x84ul) {
        d9_line("Alpha9Draw", "FAIL");
        pass = 0;
    } else {
        d9_line("Alpha9Draw", "PASS");
    }

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            0x40ff0000ul, 1.0f, 0ul);
    d9_alpha9_quad(device, 0xff00ff00ul, 1ul);
    if (!d9_alpha9_read(device, "Alpha9Blend", 32u, 32u, &raw) ||
        !d9_matches(raw, 0x00bf4000ul)) {
        d9_line("Alpha9Blend", "FAIL");
        pass = 0;
    } else {
        d9_line("Alpha9Blend", "PASS");
    }

    d9_release(device);
    d9_line("Alpha9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * RTFlip9 ("/rtflip:N" alone): Madagascar's frame on a full-screen flip
 * chain at the desktop's size in X8R8G8B8 (the game's mode), one back
 * buffer, DISCARD, vsync. Each of D9_RTFLIP_FRAMES frames draws a quad
 * into a 256x256 A8R8G8B8 render-
 * target texture, sets the back buffer as the target again, draws a quad
 * there and presents (docs\issues\2026-12-14-hd2500-dx9-render-target-
 * textures.md: on the HD 2500 the game's draws went to the page on
 * screen). The program cannot see where the driver drew; the driver's
 * DrawsIntoPresented counter, read by V9XTRACE before and after, does.
 *
 *   1  the back buffer fetched once and re-set every frame (RenderWare);
 *   2  the back buffer fetched again every frame and re-set;
 *   3  control: no texture target, the back buffer never re-set;
 *   4  as 1, presented at INTERVAL_IMMEDIATE, so a flip can meet the one
 *      still pending (Madagascar's flips arrive without DDFLIP_WAIT).
 *
 * RTFlip9Frames is the count presented; Result PASS when every call
 * succeeded.
 */
#define DEV9_SET_RENDER_TARGET 37
#define TEX9_GET_SURFACE_LEVEL 18
#define D9_SWAPEFFECT_DISCARD 1ul
#define D9_PRESENT_INTERVAL_ONE 0x00000001ul
#define D9_USAGE_RENDERTARGET 0x00000001ul
#define D9_POOL_DEFAULT 0ul
#define D9_RTFLIP_FRAMES 300u
#define D9_RTFLIP_TEXTURE 256u

typedef HRESULT (WINAPI *d9_set_target_fn)(D9_OBJECT *, DWORD, D9_OBJECT *);
typedef HRESULT (WINAPI *d9_surface_level_fn)(D9_OBJECT *, UINT,
                                              D9_OBJECT **);

static int d9_rtflip_quad(D9_OBJECT *device, float side, DWORD colour)
{
    D9_VERTEX v[6];
    HRESULT hr;

    d9_vertex(&v[0], 0.0f, 0.0f, colour);
    d9_vertex(&v[1], side, 0.0f, colour);
    d9_vertex(&v[2], 0.0f, side, colour);
    d9_vertex(&v[3], side, 0.0f, colour);
    d9_vertex(&v[4], side, side, colour);
    d9_vertex(&v[5], 0.0f, side, colour);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    return hr == 0;
}

static int d9_rtflip9(D9_OBJECT *d3d, HWND window, UINT width, UINT height,
                      int variant)
{
    D9_OBJECT *device = 0;
    D9_OBJECT *texture = 0;
    D9_OBJECT *texture_surface = 0;
    D9_OBJECT *back = 0;
    D9_PRESENT present;
    HRESULT hr;
    UINT frame;
    int pass = 1;

    d9_line("Stage", "rtflip9");
    d9_hx("RTFlip9Variant", (DWORD)variant);
    d9_zero(&present, sizeof(present));
    present.width = width;
    present.height = height;
    present.format = D9_FMT_X8R8G8B8;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_DISCARD;
    present.window = window;
    present.windowed = FALSE;
    present.interval = variant == 4 ? D9_PRESENT_INTERVAL_IMMEDIATE
                                    : D9_PRESENT_INTERVAL_ONE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("RTFlip9CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        return 0;
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_LIGHTING, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_CULLMODE, 1ul);

    if (variant != 3) {
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, D9_RTFLIP_TEXTURE, D9_RTFLIP_TEXTURE, 1u,
            D9_USAGE_RENDERTARGET, D9_FMT_A8R8G8B8, D9_POOL_DEFAULT,
            &texture, 0);
        d9_hx("RTFlip9TextureHr", (DWORD)hr);
        if (hr != 0 || texture == 0) {
            d9_release(device);
            return 0;
        }
        hr = ((d9_surface_level_fn)texture->vtbl[TEX9_GET_SURFACE_LEVEL])(
            texture, 0u, &texture_surface);
        d9_hx("RTFlip9LevelHr", (DWORD)hr);
        if (hr != 0 || texture_surface == 0) {
            pass = 0;
        }
    }
    if (pass) {
        hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
            device, 0u, 0u, 0ul, &back);
        d9_hx("RTFlip9BackBufferHr", (DWORD)hr);
        if (hr != 0 || back == 0) {
            pass = 0;
        }
    }

    for (frame = 0u; pass && frame < D9_RTFLIP_FRAMES; ++frame) {
        DWORD colour = (frame & 1u) != 0u ? 0xff00ff00ul : 0xffff0000ul;

        if (variant != 3) {
            hr = ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(
                device, 0ul, texture_surface);
            ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
                device, 0ul, 0, D9_CLEAR_TARGET, 0xff000080ul, 1.0f, 0ul);
            pass = hr == 0 &&
                   d9_rtflip_quad(device, (float)D9_RTFLIP_TEXTURE, colour);
            if (variant == 2) {
                d9_release(back);
                back = 0;
                hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
                    device, 0u, 0u, 0ul, &back);
                pass = pass && hr == 0 && back != 0;
            }
            hr = ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(
                device, 0ul, back);
            pass = pass && hr == 0;
        }
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET,
                                                0xff202020ul, 1.0f, 0ul);
        pass = pass && d9_rtflip_quad(device, (float)height, colour);
        hr = ((d9_present_fn)device->vtbl[DEV9_PRESENT])(device, 0, 0, 0, 0);
        if (hr != 0) {
            d9_hx("RTFlip9PresentHr", (DWORD)hr);
            pass = 0;
        }
    }
    d9_hx("RTFlip9Frames", (DWORD)frame);

    d9_release(back);
    d9_release(texture_surface);
    d9_release(texture);
    d9_release(device);
    d9_line("RTFlip9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * FloatRt9: each float format as a 64 x 64 render-target texture.
 * Cleared to FF408020h, then sampled (ps_2_0 texture shader, times 0.5):
 * the clear's colour halved, a missing channel 1 halved (80h). Then a
 * ps_2_0 constant (2, 0.25, 0.5, 1) drawn into it and sampled the same
 * way: red 2 x 0.5 reads FFh where the target kept the value above 1
 * (80h if it clamped), green 20h, blue 40h, missing channels 80h. A
 * format that does not create as a render target is skipped.
 */
static void d9_floatrt_quad(D9_OBJECT *device)
{
    D9_TEX_VERTEX v[6];
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
    }
    v[0].x = 0.0f;  v[0].y = 0.0f;  v[0].u = 0.0f; v[0].v = 0.0f;
    v[1].x = 64.0f; v[1].y = 0.0f;  v[1].u = 1.0f; v[1].v = 0.0f;
    v[2].x = 0.0f;  v[2].y = 64.0f; v[2].u = 0.0f; v[2].v = 1.0f;
    v[3] = v[1];
    v[4].x = 64.0f; v[4].y = 64.0f; v[4].u = 1.0f; v[4].v = 1.0f;
    v[5] = v[2];
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
}

/*
 * Kill9: ps_2_0 texkill, per pixel inside a 2 x 2 quad. r0 is c29
 * (0, 1, 1, 1) with x replaced by t0.x - 0.42, and texkill drops a pixel
 * when any of its x, y, z is below 0: every pixel left of u 0.42, which
 * falls between pixels 26 and 27 (u 26/64 or 26.5/64 against 27/64 or
 * 27.5/64, either centre convention), the middle of the quad 26-27. The
 * killed pixels keep the clear's blue, the rest are c31 green. Ivy
 * Bridge sends this through the render target write's header
 * (hsw_ps20.c, 2026-12-28); Haswell predicates the write.
 *   dcl t0.xy; mov r0, c29; add r0.x, t0.x, c30.x; texkill r0;
 *   mov oC0, c31
 */
static const DWORD d9_ps_kill[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0xb0030000ul,
    0x02000001ul, 0x800f0000ul, 0xa0e4001dul,
    0x03000002ul, 0x80010000ul, 0xb0000000ul, 0xa000001eul,
    0x01000041ul, 0x800f0000ul,
    0x02000001ul, 0x800f0800ul, 0xa0e4001ful,
    0x0000fffful
};

static int d9_kill9(D9_OBJECT *device)
{
    static const float keep[4] = { 0.0f, 1.0f, 1.0f, 1.0f };
    static const float edge[4] = { -0.42f, 0.0f, 0.0f, 0.0f };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const UINT x[4] = { 8u, 26u, 27u, 56u };
    static const UINT y[4] = { 32u, 32u, 33u, 40u };
    static const DWORD want[4] = { D9_BLUE, D9_BLUE, D9_GREEN, D9_GREEN };
    d9_ps_const_fn constant =
        (d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F];
    D9_OBJECT *shader = 0;
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Kill9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "kill9");
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_kill, &shader);
    d9_hx("Kill9CreateHr", (DWORD)hr);
    if (hr != 0 || shader == 0) {
        d9_line("Kill9", "NO-SHADER");
        return 0;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, shader);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    constant(device, 29u, keep, 1u);
    constant(device, 30u, edge, 1u);
    constant(device, 31u, green, 1u);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    d9_floatrt_quad(device);
    pass = d9_points_are(device, "Kill9", 4ul, x, y, want);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader);
    return pass;
}

/*
 * A float render target of no texture, cleared to FF408020h, then
 * StretchRect into a render-target texture that was cleared to 0, and that
 * sampled as above: want is the clear's colour halved. The pixel read is
 * the middle one, which a copy of four bytes a pixel does not reach in the
 * formats of 16.
 */
#define DEV9_CREATE_RENDER_TARGET 28
#define DEV9_STRETCH_RECT 34
typedef HRESULT (WINAPI *d9_create_rt_fn)(D9_OBJECT *, UINT, UINT, DWORD,
                                          DWORD, DWORD, BOOL, D9_OBJECT **,
                                          HANDLE *);
typedef HRESULT (WINAPI *d9_stretch_fn)(D9_OBJECT *, D9_OBJECT *,
                                        const RECT *, D9_OBJECT *,
                                        const RECT *, DWORD);

static int d9_floatrt_copy(D9_OBJECT *device, D9_OBJECT *back,
                           D9_OBJECT *sample, const char *name, DWORD index,
                           DWORD want)
{
    static const float half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    d9_set_target_fn target =
        (d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET];
    d9_clear_fn clear = (d9_clear_fn)device->vtbl[DEV9_CLEAR];
    D9_OBJECT *from = 0;
    D9_OBJECT *texture = 0;
    D9_OBJECT *level = 0;
    char key[48];
    HRESULT hr;
    int pass = 1;

    wsprintfA(key, "%sCopied", name);
    hr = ((d9_create_rt_fn)device->vtbl[DEV9_CREATE_RENDER_TARGET])(
        device, 64u, 64u, D9_FMT_R16F + index, 0ul, 0ul, FALSE, &from, 0);
    if (hr == 0 && from != 0) {
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, 64u, 64u, 1u, D9_USAGE_RENDERTARGET, D9_FMT_R16F + index,
            D9_POOL_DEFAULT, &texture, 0);
    }
    if (hr == 0 && texture != 0) {
        hr = ((d9_surface_level_fn)texture->vtbl[TEX9_GET_SURFACE_LEVEL])(
            texture, 0u, &level);
    }
    if (hr != 0 || level == 0) {
        d9_line(key, "SKIP-NOT-CREATED");
    } else {
        target(device, 0ul, from);
        clear(device, 0ul, 0, D9_CLEAR_TARGET, 0xff408020ul, 1.0f, 0ul);
        target(device, 0ul, level);
        clear(device, 0ul, 0, D9_CLEAR_TARGET, 0ul, 1.0f, 0ul);
        target(device, 0ul, back);
        hr = ((d9_stretch_fn)device->vtbl[DEV9_STRETCH_RECT])(
            device, from, 0, level, 0, D9_TEXF_NONE);
        wsprintfA(key, "%sCopyHr", name);
        d9_hx(key, (DWORD)hr);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, sample);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, half, 1u);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             texture);
        wsprintfA(key, "%sCopied", name);
        pass = d9_ps_quad(device, key, want);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
    }
    d9_release(level);
    d9_release(texture);
    d9_release(from);
    return pass;
}

/*
 * CopyBack9: the back buffer, just cleared and not yet shown, by StretchRect
 * into a render-target texture, then the texture sampled: a game's last pass
 * over the whole screen (Portal, Episode Two). Into its own format and into
 * A8R8G8B8, by each filter; the runtime itself refuses a conversion or a
 * filter the driver does not claim, and the games do not look. Twice in one
 * frame in different colours, so an older copy shows too. Then a quarter of
 * it stretched over all, whose one colour no filter changes.
 */
static int d9_copyback_one(D9_OBJECT *device, D9_OBJECT *back,
                           D9_OBJECT *sample, const char *name, DWORD format,
                           DWORD filter, LONG side)
{
    static const DWORD colour[2] = { 0xff408020ul, 0xffc02080ul };
    static const DWORD want[2] = { 0xff204010ul, 0xff601040ul };
    static const float half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    D9_OBJECT *texture = 0;
    D9_OBJECT *level = 0;
    RECT from;
    RECT all;
    char key[48];
    HRESULT hr;
    DWORD n;
    int pass = 1;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_SIDE, D9_SIDE, 1u, D9_USAGE_RENDERTARGET, format,
        D9_POOL_DEFAULT, &texture, 0);
    if (hr == 0 && texture != 0) {
        hr = ((d9_surface_level_fn)texture->vtbl[TEX9_GET_SURFACE_LEVEL])(
            texture, 0u, &level);
    }
    if (hr != 0 || level == 0) {
        d9_line(name, "SKIP-NOT-CREATED");
        d9_release(texture);
        return 1;
    }
    all.left = 0;
    all.top = 0;
    all.right = (LONG)D9_SIDE;
    all.bottom = (LONG)D9_SIDE;
    from = all;
    from.right = side;
    from.bottom = side;
    for (n = 0ul; n < 2ul; ++n) {
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, colour[n], 1.0f, 0ul);
        hr = ((d9_stretch_fn)device->vtbl[DEV9_STRETCH_RECT])(
            device, back, &from, level, &all, filter);
        wsprintfA(key, "%s%luHr", name, n);
        d9_hx(key, (DWORD)hr);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, sample);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, half, 1u);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             texture);
        wsprintfA(key, "%s%lu", name, n);
        pass = d9_ps_quad(device, key, want[n]) && hr == 0 && pass;
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
    }
    d9_release(level);
    d9_release(texture);
    return pass;
}

static int d9_copyback9(D9_OBJECT *device, D9_OBJECT *back,
                        D9_OBJECT *sample)
{
    D9_SURFACE_DESC desc;
    int pass;

    d9_zero(&desc, sizeof(desc));
    if (((d9_desc_fn)back->vtbl[SURF9_GET_DESC])(back, &desc) != 0) {
        d9_line("CopyBack9", "NO-DESC");
        return 0;
    }
    pass = d9_copyback_one(device, back, sample, "CopyBack9Same",
                           desc.format, D9_TEXF_NONE, (LONG)D9_SIDE);
    pass = d9_copyback_one(device, back, sample, "CopyBack9Point",
                           desc.format, D9_TEXF_POINT, (LONG)D9_SIDE) && pass;
    pass = d9_copyback_one(device, back, sample, "CopyBack9Linear",
                           desc.format, D9_TEXF_LINEAR, (LONG)D9_SIDE) && pass;
    pass = d9_copyback_one(device, back, sample, "CopyBack9Argb",
                           D9_FMT_A8R8G8B8, D9_TEXF_NONE,
                           (LONG)D9_SIDE) && pass;
    pass = d9_copyback_one(device, back, sample, "CopyBack9ArgbLin",
                           D9_FMT_A8R8G8B8, D9_TEXF_LINEAR,
                           (LONG)D9_SIDE) && pass;
    pass = d9_copyback_one(device, back, sample, "CopyBack9Grown",
                           desc.format, D9_TEXF_LINEAR,
                           (LONG)(D9_SIDE / 2u)) && pass;
    d9_line("CopyBack9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * FlipCopy9 ("/flipcopy" alone): on a full-screen flip chain, each frame's
 * back buffer cleared to a colour of its own, a small texture bound as the
 * target, and only then the back buffer copied by StretchRect into a
 * texture; that drawn back over the buffer has to be this frame's colour.
 * A copy of the page shown last has the frame's before (docs\issues\
 * 2026-12-30-stretchrect-filter-refused.md).
 */
#define D9_FLIPCOPY_FRAMES 6u

static int d9_flipcopy9(D9_OBJECT *d3d, HWND window, UINT width, UINT height)
{
    D9_OBJECT *device = 0;
    D9_OBJECT *texture[2] = { 0, 0 };
    D9_OBJECT *level[2] = { 0, 0 };
    D9_OBJECT *back = 0;
    d9_set_target_fn target;
    D9_PRESENT present;
    RECT all;
    char key[32];
    HRESULT hr;
    UINT n;
    int pass = 1;

    d9_line("Stage", "flipcopy9");
    d9_zero(&present, sizeof(present));
    present.width = width;
    present.height = height;
    present.format = D9_FMT_X8R8G8B8;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_DISCARD;
    present.window = window;
    present.windowed = FALSE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_ONE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("FlipCopy9DeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        return 0;
    }
    target = (d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET];
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_LIGHTING, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_CULLMODE, 1ul);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    for (n = 0u; pass && n < 2u; ++n) {
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, D9_SIDE, D9_SIDE, 1u, D9_USAGE_RENDERTARGET,
            D9_FMT_X8R8G8B8, D9_POOL_DEFAULT, &texture[n], 0);
        if (hr == 0 && texture[n] != 0) {
            hr = ((d9_surface_level_fn)
                      texture[n]->vtbl[TEX9_GET_SURFACE_LEVEL])(
                texture[n], 0u, &level[n]);
        }
        pass = hr == 0 && level[n] != 0;
    }
    if (pass) {
        hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
            device, 0u, 0u, 0ul, &back);
        pass = hr == 0 && back != 0;
    }
    all.left = 0;
    all.top = 0;
    all.right = (LONG)D9_SIDE;
    all.bottom = (LONG)D9_SIDE;
    for (n = 0u; back != 0 && n < D9_FLIPCOPY_FRAMES; ++n) {
        DWORD colour = 0xff200040ul + n * 0x00200800ul;

        target(device, 0ul, back);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, colour, 1.0f,
                                                0ul);
        target(device, 0ul, level[1]);
        hr = ((d9_stretch_fn)device->vtbl[DEV9_STRETCH_RECT])(
            device, back, &all, level[0], &all, D9_TEXF_NONE);
        target(device, 0ul, back);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                             texture[0]);
        wsprintfA(key, "FlipCopy9%u", n);
        pass = d9_ps_quad(device, key, colour) && hr == 0 && pass;
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, colour, 1.0f,
                                                0ul);
        hr = ((d9_present_fn)device->vtbl[DEV9_PRESENT])(device, 0, 0, 0, 0);
        pass = hr == 0 && pass;
    }
    d9_release(back);
    for (n = 0u; n < 2u; ++n) {
        d9_release(level[n]);
        d9_release(texture[n]);
    }
    d9_release(device);
    d9_line("FlipCopy9", pass ? "PASS" : "FAIL");
    return pass;
}

static int d9_floatrt9(D9_OBJECT *device)
{
    static const char *const names[6] = {
        "FloatRt9R16F", "FloatRt9G16R16F", "FloatRt9A16B16G16R16F",
        "FloatRt9R32F", "FloatRt9G32R32F", "FloatRt9A32B32G32R32F"
    };
    static const DWORD cleared[6] = {
        0xff208080ul, 0xff204080ul, 0xff204010ul,
        0xff208080ul, 0xff204080ul, 0xff204010ul
    };
    static const DWORD drawn[6] = {
        0xffff8080ul, 0xffff2080ul, 0xffff2040ul,
        0xffff8080ul, 0xffff2080ul, 0xffff2040ul
    };
    static const float value[4] = { 2.0f, 0.25f, 0.5f, 1.0f };
    static const float half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *constant = 0;
    D9_OBJECT *sample = 0;
    D9_OBJECT *back = 0;
    char key[48];
    HRESULT hr;
    DWORD i;
    int created = 0;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("FloatRt9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "floatrt9");
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &constant);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &sample);
    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &back);
    if (constant == 0 || sample == 0 || hr != 0 || back == 0) {
        d9_line("FloatRt9", "NO-SHADER");
        d9_release(constant);
        d9_release(sample);
        d9_release(back);
        return 0;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    pass = d9_copyback9(device, back, sample);
    for (i = 0ul; i < 6ul; ++i) {
        D9_OBJECT *texture = 0;
        D9_OBJECT *level = 0;
        int step;

        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, 64u, 64u, 1u, D9_USAGE_RENDERTARGET, D9_FMT_R16F + i,
            D9_POOL_DEFAULT, &texture, 0);
        if (hr == 0 && texture != 0) {
            hr = ((d9_surface_level_fn)texture->vtbl[TEX9_GET_SURFACE_LEVEL])(
                texture, 0u, &level);
        }
        if (hr != 0 || texture == 0 || level == 0) {
            d9_line(names[i], "SKIP-NOT-CREATED");
            d9_release(level);
            d9_release(texture);
            continue;
        }
        ++created;
        for (step = 0; step < 2; ++step) {
            hr = ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(
                device, 0ul, level);
            wsprintfA(key, "%s%sSetHr", names[i], step ? "Drawn" : "Cleared");
            d9_hx(key, (DWORD)hr);
            ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
                device, 0ul, 0, D9_CLEAR_TARGET, 0xff408020ul, 1.0f, 0ul);
            if (step) {
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                                    constant);
                ((d9_ps_const_fn)
                     device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
                    device, 31u, value, 1u);
                d9_floatrt_quad(device);
            }
            ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(
                device, 0ul, back);
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                                sample);
            ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
                device, 31u, half, 1u);
            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                                 texture);
            wsprintfA(key, "%s%s", names[i], step ? "Drawn" : "Cleared");
            pass = d9_ps_quad(device, key, step ? drawn[i] : cleared[i]) &&
                   pass;
            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                                 0);
        }
        d9_release(level);
        d9_release(texture);
        pass = d9_floatrt_copy(device, back, sample, names[i], i,
                               cleared[i]) && pass;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(constant);
    d9_release(sample);
    d9_release(back);
    d9_line("FloatRt9", created == 0 ? "SKIP-NOT-CREATED"
                                     : (pass ? "PASS" : "FAIL"));
    return pass;
}

/*
 * Srgb9: D3DSAMP_SRGBTEXTURE and D3DRS_SRGBWRITEENABLE over ps_2_0 quads. A
 * texture of 8040FFh read as sRGB is 370DFFh; the shader's 370DFFh written as
 * sRGB is 8040FFh; read and written so it comes out as it went in; and with
 * both off again it does too. DXT1's nearest colour, 8441FFh, reads 3B0DFFh.
 * The clear, made while the write state is on, keeps its colour. Where the
 * runtime does not say both formats convert, nothing is drawn.
 */
#define D9_SAMP_SRGBTEXTURE 11ul
#define D9_RS_SRGBWRITEENABLE 194ul

/* A 4 x 4 managed texture of one colour, A8R8G8B8 or DXT1. */
static D9_OBJECT *d9_srgb_texture(D9_OBJECT *device, DWORD format)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    HRESULT hr;
    DWORD *row;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, 4u, 4u, 1u, 0ul, format, D9_POOL_MANAGED, &texture, 0);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_release(texture);
        return 0;
    }
    if (format == D9_FMT_DXT1) {
        /* Colour 0 for all sixteen: 5:6:5 of 16, 16, 31. */
        row = (DWORD *)locked.bits;
        row[0] = (16ul << 11) | (16ul << 5) | 31ul;
        row[1] = 0ul;
    } else {
        for (y = 0u; y < 4u; ++y) {
            row = (DWORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);
            for (x = 0u; x < 4u; ++x) {
                row[x] = 0xff8040fful;
            }
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

static int d9_srgb9(D9_OBJECT *device)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const float linear[4] = { 0.21586f, 0.05127f, 1.0f, 1.0f };
    static const struct {
        const char *name;
        DWORD dxt;
        DWORD shaded;       /* the shader's constant, not a texture */
        DWORD read;
        DWORD write;
        DWORD want;
    } cases[7] = {
        { "Srgb9Read", 0ul, 0ul, 1ul, 0ul, 0xff370dfful },
        { "Srgb9ReadDxt1", 1ul, 0ul, 1ul, 0ul, 0xff3b0dfful },
        { "Srgb9Write", 0ul, 1ul, 0ul, 1ul, 0xff8040fful },
        { "Srgb9WriteOff", 0ul, 1ul, 0ul, 0ul, 0xff370dfful },
        { "Srgb9Both", 0ul, 0ul, 1ul, 1ul, 0xff8040fful },
        { "Srgb9BothDxt1", 1ul, 0ul, 1ul, 1ul, 0xff8441fful },
        { "Srgb9Off", 0ul, 0ul, 0ul, 0ul, 0xff8040fful }
    };
    static const UINT at[1] = { 8u };
    static const DWORD cleared[1] = { 0xff8040fful };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    d9_state_fn state = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_OBJECT *constant = 0;
    D9_OBJECT *sample = 0;
    D9_OBJECT *texture[2];
    DWORD i;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0 || !d9_srgb_claimed) {
        d9_line("Srgb9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "srgb9");
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &constant);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &sample);
    texture[0] = d9_srgb_texture(device, D9_FMT_A8R8G8B8);
    texture[1] = d9_srgb_texture(device, D9_FMT_DXT1);
    if (constant == 0 || sample == 0 || texture[0] == 0 || texture[1] == 0) {
        d9_line("Srgb9", "NO-OBJECTS");
        pass = 0;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_LINEAR);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_LINEAR);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    for (i = 0ul; i < 7ul && constant != 0 && sample != 0 &&
                  texture[0] != 0 && texture[1] != 0; ++i) {
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(
            device, cases[i].shaded ? constant : sample);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, cases[i].shaded ? linear : white, 1u);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(
            device, 15ul, texture[cases[i].dxt]);
        set(device, 15ul, D9_SAMP_SRGBTEXTURE, cases[i].read);
        state(device, D9_RS_SRGBWRITEENABLE, cases[i].write);
        pass = d9_ps_quad(device, cases[i].name, cases[i].want) && pass;
    }
    state(device, D9_RS_SRGBWRITEENABLE, 1ul);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            cleared[0], 1.0f, 0ul);
    pass = d9_points_are(device, "Srgb9Clear", 1ul, at, at, cleared) && pass;
    state(device, D9_RS_SRGBWRITEENABLE, 0ul);
    set(device, 15ul, D9_SAMP_SRGBTEXTURE, 0ul);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(texture[0]);
    d9_release(texture[1]);
    d9_release(constant);
    d9_release(sample);
    d9_line("Srgb9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * LockRect9: a rectangle locked in a dynamic texture on the card is its own
 * texels: the address handed out lies left texels and top rows past the whole
 * texture's. DirectDraw works that out from the format's bit count, which L16
 * and the float formats do not have, and put every rectangle at the left edge
 * (Portal's lightmaps, 2026-12-30). A format that does not create is skipped.
 */
#define D9_USAGE_DYNAMIC 0x200ul
#define D9_LOCKRECT_FORMATS 16

static int d9_lockrect9(D9_OBJECT *device)
{
    static const struct {
        const char *name;
        DWORD format;
        DWORD bytes;            /* a pixel, or a block of edge squared */
        DWORD edge;
    } formats[D9_LOCKRECT_FORMATS] = {
        { "LockRect9Argb", D9_FMT_A8R8G8B8, 4ul, 1ul },
        { "LockRect9R5G6B5", 23ul, 2ul, 1ul },
        { "LockRect9Dxt1", D9_FMT_DXT1, 8ul, 4ul },
        { "LockRect9Dxt5", D9_FMT_DXT5, 16ul, 4ul },
        { "LockRect9L16", 81ul, 2ul, 1ul },
        { "LockRect9L8", 50ul, 1ul, 1ul },
        { "LockRect9A8", 28ul, 1ul, 1ul },
        { "LockRect9A8L8", 51ul, 2ul, 1ul },
        { "LockRect9V8U8", 60ul, 2ul, 1ul },
        { "LockRect9Q8W8V8U8", 63ul, 4ul, 1ul },
        { "LockRect9R16F", D9_FMT_R16F, 2ul, 1ul },
        { "LockRect9G16R16F", D9_FMT_R16F + 1ul, 4ul, 1ul },
        { "LockRect9A16B16G16R16F", D9_FMT_R16F + 2ul, 8ul, 1ul },
        { "LockRect9R32F", D9_FMT_R16F + 3ul, 4ul, 1ul },
        { "LockRect9G32R32F", D9_FMT_R16F + 4ul, 8ul, 1ul },
        { "LockRect9A32B32G32R32F", D9_FMT_R16F + 5ul, 16ul, 1ul }
    };
    char key[48];
    DWORD i;
    int pass = 1;

    d9_line("Stage", "lockrect9");
    for (i = 0ul; i < D9_LOCKRECT_FORMATS; ++i) {
        D9_OBJECT *texture = 0;
        D9_LOCKED whole;
        D9_LOCKED part;
        RECT rect;
        DWORD at;
        HRESULT hr;

        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, 64u, 64u, 1u, D9_USAGE_DYNAMIC, formats[i].format,
            D9_POOL_DEFAULT, &texture, 0);
        if (hr != 0 || texture == 0) {
            d9_line(formats[i].name, "SKIP-NOT-CREATED");
            continue;
        }
        d9_zero(&whole, sizeof(whole));
        d9_zero(&part, sizeof(part));
        hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                             &whole, 0, 0ul);
        ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
        rect.left = 24;
        rect.top = 8;
        rect.right = 40;
        rect.bottom = 16;
        if (hr == 0) {
            hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(
                texture, 0u, &part, &rect, 0ul);
            ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
        }
        at = (DWORD)part.bits - (DWORD)whole.bits;
        wsprintfA(key, "%sWhole", formats[i].name);
        d9_hx(key, (DWORD)whole.bits);
        wsprintfA(key, "%sAt", formats[i].name);
        d9_hx(key, at);
        if (hr == 0 && part.pitch == whole.pitch &&
            at == 8ul / formats[i].edge * (DWORD)whole.pitch +
                      24ul / formats[i].edge * formats[i].bytes) {
            d9_line(formats[i].name, "PASS");
        } else {
            d9_line(formats[i].name, "FAIL");
            pass = 0;
        }
        d9_release(texture);
    }
    d9_line("LockRect9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Signed9: the signed formats as managed textures, which the runtime uploads
 * by TEXBLT. They come to the driver as a code with no bit count; until
 * 2027-01-01 every upload was refused and they read 0. Half-Life 2: Episode
 * One normalises its bumped models' light in a Q8W8V8U8 cube, and drew them
 * black. A texture of each, then the cube, each face its own colour: red is U
 * and green minus V, so an unsigned reading fails. V8U8's blue is left out.
 */
#define D9_FMT_V8U8 60ul
#define D9_FMT_Q8W8V8U8 63ul
#define DEV9_CREATE_CUBE_TEXTURE 25
#define CUBE9_LOCK_RECT 19
#define CUBE9_UNLOCK_RECT 20

typedef HRESULT (WINAPI *d9_create_cube_fn)(D9_OBJECT *, UINT, UINT, DWORD,
                                            DWORD, DWORD, D9_OBJECT **,
                                            void *);
typedef HRESULT (WINAPI *d9_cube_lock_fn)(D9_OBJECT *, DWORD, UINT,
                                          D9_LOCKED *, const RECT *, DWORD);
typedef HRESULT (WINAPI *d9_cube_unlock_fn)(D9_OBJECT *, DWORD, UINT);

/* ps_2_0; dcl_cube s15; mov r0, c0; texld r0, r0, s15; mul r0, r0, c31;
 * mov oC0, r0. */
static const DWORD d9_ps_cube[] = {
    0xffff0200ul,
    0x0200001ful, 0x98000000ul, 0xa00f080ful,
    0x02000001ul, 0x800f0000ul, 0xa0e40000ul,
    0x03000042ul, 0x800f0000ul, 0x80e40000ul, 0xa0e4080ful,
    0x03000005ul, 0x800f0000ul, 0x80e40000ul, 0xa0e4001ful,
    0x02000001ul, 0x800f0800ul, 0x80e40000ul,
    0x0000fffful
};

/* Face n's texel: U 16 (n + 1), V minus 16 (6 - n), W 64, Q 127. */
static DWORD d9_signed_texel(DWORD n)
{
    return (16ul * (n + 1ul)) | (((256ul - 16ul * (6ul - n)) & 0xfful) << 8) |
           0x7f400000ul;
}

static DWORD d9_signed_want(DWORD n)
{
    return 0xff000000ul | ((16ul * (n + 1ul) * 255ul / 127ul) << 16) |
           ((16ul * (6ul - n) * 255ul / 127ul) << 8) | (64ul * 255ul / 127ul);
}

static void d9_signed_fill(const D9_LOCKED *locked, DWORD format, DWORD n)
{
    UINT x;
    UINT y;

    for (y = 0u; y < 4u; ++y) {
        BYTE *row = (BYTE *)locked->bits + (INT)y * locked->pitch;

        for (x = 0u; x < 4u; ++x) {
            if (format == D9_FMT_V8U8) {
                ((WORD *)row)[x] = (WORD)d9_signed_texel(n);
            } else {
                ((DWORD *)row)[x] = d9_signed_texel(n);
            }
        }
    }
}

static int d9_signed9(D9_OBJECT *device)
{
    static const float scale[2][4] = {
        { 1.0f, -1.0f, 1.0f, 1.0f }, { 1.0f, -1.0f, 0.0f, 1.0f }
    };
    static const float toward[6][4] = {
        { 1.0f, 0.1f, 0.1f, 0.0f }, { -1.0f, 0.1f, 0.1f, 0.0f },
        { 0.1f, 1.0f, 0.1f, 0.0f }, { 0.1f, -1.0f, 0.1f, 0.0f },
        { 0.1f, 0.1f, 1.0f, 0.0f }, { 0.1f, 0.1f, -1.0f, 0.0f }
    };
    static const char *const names[2] = { "Signed9Q8W8V8U8", "Signed9V8U8" };
    static const DWORD formats[2] = { D9_FMT_Q8W8V8U8, D9_FMT_V8U8 };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *flat = 0;
    D9_OBJECT *cube = 0;
    D9_OBJECT *texture;
    D9_LOCKED locked;
    HRESULT hr;
    char key[32];
    DWORD i;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Signed9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "signed9");
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &flat);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_cube, &cube);
    if (flat == 0 || cube == 0) {
        d9_line("Signed9", "NO-OBJECTS");
        d9_release(flat);
        d9_release(cube);
        return 0;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_LINEAR);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_LINEAR);
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, flat);
    for (i = 0ul; i < 2ul; ++i) {
        texture = 0;
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, 4u, 4u, 1u, 0ul, formats[i], D9_POOL_MANAGED, &texture,
            0);
        if (hr != 0 || texture == 0) {
            d9_line(names[i], "SKIP-NOT-CREATED");
            continue;
        }
        d9_zero(&locked, sizeof(locked));
        hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(
            texture, 0u, &locked, 0, 0ul);
        if (hr == 0 && locked.bits != 0) {
            d9_signed_fill(&locked, formats[i], 1ul);
            ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
        }
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, scale[i], 1u);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             texture);
        pass = d9_ps_quad(device, names[i],
                          d9_signed_want(1ul) &
                              (i == 1ul ? 0xffffff00ul : 0xfffffffful)) &&
               pass;
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
        d9_release(texture);
    }

    texture = 0;
    hr = ((d9_create_cube_fn)device->vtbl[DEV9_CREATE_CUBE_TEXTURE])(
        device, 4u, 1u, 0ul, D9_FMT_Q8W8V8U8, D9_POOL_MANAGED, &texture, 0);
    if (hr != 0 || texture == 0) {
        d9_line("Signed9Cube", "SKIP-NOT-CREATED");
    } else {
        for (i = 0ul; i < 6ul; ++i) {
            d9_zero(&locked, sizeof(locked));
            hr = ((d9_cube_lock_fn)texture->vtbl[CUBE9_LOCK_RECT])(
                texture, i, 0u, &locked, 0, 0ul);
            if (hr == 0 && locked.bits != 0) {
                d9_signed_fill(&locked, D9_FMT_Q8W8V8U8, i);
                ((d9_cube_unlock_fn)texture->vtbl[CUBE9_UNLOCK_RECT])(
                    texture, i, 0u);
            }
        }
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, cube);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 31u, scale[0], 1u);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             texture);
        for (i = 0ul; i < 6ul; ++i) {
            ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
                device, 0u, toward[i], 1u);
            wsprintfA(key, "Signed9Cube%lu", i);
            pass = d9_ps_quad(device, key, d9_signed_want(i)) && pass;
        }
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
        d9_release(texture);
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(flat);
    d9_release(cube);
    d9_line("Signed9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Grey9: L8, A8 and A8L8 as managed textures, which the runtime uploads by
 * TEXBLT, with mip levels and without. Hitman: Blood Money asks for an L8 one
 * of 256 x 256 with nine levels and ends when it gets none (2027-01-01). The
 * texel is luminance 40h and alpha A0h: the colour is read as it is, and the
 * alpha through a shader that puts it in all three.
 */
#define D9_FMT_A8 28ul
#define D9_FMT_L8 50ul
#define D9_FMT_A8L8 51ul

/* ps_2_0; dcl t0.xy; dcl_2d s15; texld r0, t0, s15; mov r1, r0.w;
 * mov oC0, r1. */
static const DWORD d9_ps_texture_alpha[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, 0xb0030000ul,
    0x0200001ful, 0x90000000ul, 0xa00f080ful,
    0x03000042ul, 0x800f0000ul, 0xb0e40000ul, 0xa0e4080ful,
    0x02000001ul, 0x800f0001ul, 0x80ff0000ul,
    0x02000001ul, 0x800f0800ul, 0x80e40001ul,
    0x0000fffful
};

static int d9_grey9(D9_OBJECT *device)
{
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const struct {
        const char *name;
        DWORD format;
        DWORD colour;
        DWORD alpha;
    } cases[3] = {
        { "Grey9L8", D9_FMT_L8, 0xff404040ul, 0xfffffffful },
        { "Grey9A8", D9_FMT_A8, 0xff000000ul, 0xffa0a0a0ul },
        { "Grey9A8L8", D9_FMT_A8L8, 0xff404040ul, 0xffa0a0a0ul }
    };
    d9_sampler_fn set = (d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE];
    D9_OBJECT *shader[2] = { 0, 0 };
    char key[32];
    DWORD i;
    DWORD n;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Grey9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "grey9");
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &shader[0]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture_alpha, &shader[1]);
    if (shader[0] == 0 || shader[1] == 0) {
        d9_line("Grey9", "NO-OBJECTS");
        d9_release(shader[0]);
        d9_release(shader[1]);
        return 0;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    set(device, 15ul, D9_SAMP_MINFILTER, D9_TEXF_LINEAR);
    set(device, 15ul, D9_SAMP_MAGFILTER, D9_TEXF_LINEAR);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 31u, white, 1u);
    for (i = 0ul; i < 6ul; ++i) {
        DWORD format = cases[i / 2ul].format;
        UINT levels = (i & 1ul) != 0ul ? 9u : 1u;
        UINT level;
        D9_OBJECT *texture = 0;
        HRESULT hr;

        wsprintfA(key, "%s%s", cases[i / 2ul].name,
                  levels != 1u ? "Mips" : "");
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, 256u, 256u, levels, 0ul, format, D9_POOL_MANAGED,
            &texture, 0);
        if (hr != 0 || texture == 0) {
            d9_line(key, "SKIP-NOT-CREATED");
            continue;
        }
        for (level = 0u; level < levels; ++level) {
            D9_LOCKED locked;
            UINT x;
            UINT y;

            d9_zero(&locked, sizeof(locked));
            hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(
                texture, level, &locked, 0, 0ul);
            if (hr != 0 || locked.bits == 0) {
                break;
            }
            for (y = 0u; y < 256u >> level; ++y) {
                BYTE *row = (BYTE *)locked.bits + (INT)y * locked.pitch;

                for (x = 0u; x < 256u >> level; ++x) {
                    if (format == D9_FMT_A8L8) {
                        ((WORD *)row)[x] = 0xa040u;
                    } else {
                        row[x] = format == D9_FMT_L8 ? 0x40u : 0xa0u;
                    }
                }
            }
            ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture,
                                                                level);
        }
        set(device, 15ul, D9_SAMP_MIPFILTER,
            levels != 1u ? D9_TEXF_LINEAR : D9_TEXF_NONE);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul,
                                                             texture);
        for (n = 0ul; n < 2ul; ++n) {
            wsprintfA(key, "%s%s%s", cases[i / 2ul].name,
                      levels != 1u ? "Mips" : "", n != 0ul ? "Alpha" : "");
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                                shader[n]);
            pass = d9_ps_quad(device, key,
                              n != 0ul ? cases[i / 2ul].alpha
                                       : cases[i / 2ul].colour) && pass;
        }
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 15ul, 0);
        d9_release(texture);
    }
    set(device, 15ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(shader[0]);
    d9_release(shader[1]);
    d9_line("Grey9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Query9: Direct3D 9's occlusion and event queries. Half-Life 2: Episode One
 * sets its exposure by counting pixels with them and was black with high
 * dynamic range on where the driver had none (2027-01-01). Squares of 32 by 32
 * pixels, 1,024, are counted whole, half behind a nearer one, and with every
 * pixel killed by the alpha test; then a query round nothing, one round
 * another, and one issued again before its answer is fetched, which has to
 * give the second count. Each answer is waited for, two seconds at most:
 * QueryNnnMs is how long, QueryNnnPolls how often GetData said not yet.
 */
#define DEV9_CREATE_QUERY 118
#define QUERY9_GET_DATA_SIZE 5
#define QUERY9_ISSUE 6
#define QUERY9_GET_DATA 7
#define D9_QUERY_EVENT 8ul
#define D9_QUERY_OCCLUSION 9ul
#define D9_ISSUE_END 1ul
#define D9_ISSUE_BEGIN 2ul
#define D9_GETDATA_FLUSH 1ul
#define D9_QUERY_WAIT_MS 2000ul

typedef HRESULT (WINAPI *d9_create_query_fn)(D9_OBJECT *, DWORD,
                                             D9_OBJECT **);
typedef DWORD (WINAPI *d9_query_size_fn)(D9_OBJECT *);
typedef HRESULT (WINAPI *d9_query_issue_fn)(D9_OBJECT *, DWORD);
typedef HRESULT (WINAPI *d9_query_data_fn)(D9_OBJECT *, void *, DWORD, DWORD);

typedef struct d9_query_vertex {
    float x;
    float y;
    float z;
    float w;
    DWORD colour;
} D9_QUERY_VERTEX;

static void d9_query_issue(D9_OBJECT *query, DWORD flags)
{
    ((d9_query_issue_fn)query->vtbl[QUERY9_ISSUE])(query, flags);
}

/* A square of 32 from (x, 16) at depth z. */
static void d9_query_square(D9_OBJECT *device, float x, float z, DWORD colour)
{
    D9_QUERY_VERTEX v[6];
    static const BYTE corner[6] = { 0u, 1u, 2u, 1u, 3u, 2u };
    DWORD i;

    for (i = 0ul; i < 6ul; ++i) {
        v[i].x = x + ((corner[i] & 1u) != 0u ? 32.0f : 0.0f) - 0.5f;
        v[i].y = 16.0f + ((corner[i] & 2u) != 0u ? 32.0f : 0.0f) - 0.5f;
        v[i].z = z;
        v[i].w = 1.0f;
        v[i].colour = colour;
    }
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(v[0]));
}

static int d9_query_is(D9_OBJECT *query, const char *name, DWORD want)
{
    DWORD start = GetTickCount();
    DWORD polls = 0ul;
    DWORD value = 0xdeadbeeful;
    char key[40];
    HRESULT hr;
    int pass;

    for (;;) {
        hr = ((d9_query_data_fn)query->vtbl[QUERY9_GET_DATA])(
            query, &value, sizeof(value), D9_GETDATA_FLUSH);
        if (hr != 1 || GetTickCount() - start > D9_QUERY_WAIT_MS) {
            break;
        }
        ++polls;
        Sleep(0ul);
    }
    wsprintfA(key, "Query9%sHr", name);
    d9_hx(key, (DWORD)hr);
    wsprintfA(key, "Query9%sCount", name);
    d9_hx(key, value);
    wsprintfA(key, "Query9%sPolls", name);
    d9_hx(key, polls);
    wsprintfA(key, "Query9%sMs", name);
    d9_hx(key, GetTickCount() - start);
    pass = hr == 0 && value == want;
    wsprintfA(key, "Query9%s", name);
    d9_line(key, pass ? "PASS" : "FAIL");
    return pass;
}

static int d9_query9(D9_OBJECT *device)
{
    d9_create_query_fn create =
        (d9_create_query_fn)device->vtbl[DEV9_CREATE_QUERY];
    d9_state_fn state = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    D9_OBJECT *outer = 0;
    D9_OBJECT *inner = 0;
    D9_OBJECT *event = 0;
    D9_OBJECT *depth = 0;
    HRESULT hr;
    int pass = 1;

    d9_line("Stage", "query9");
    hr = create(device, D9_QUERY_OCCLUSION, 0);
    d9_hx("Query9OcclusionHr", (DWORD)hr);
    d9_hx("Query9EventHr", (DWORD)create(device, D9_QUERY_EVENT, 0));
    if (hr != 0) {
        d9_line("Query9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    create(device, D9_QUERY_OCCLUSION, &outer);
    create(device, D9_QUERY_OCCLUSION, &inner);
    create(device, D9_QUERY_EVENT, &event);
    if (outer == 0 || inner == 0 || event == 0) {
        d9_line("Query9", "NO-OBJECTS");
        d9_release(outer);
        d9_release(inner);
        d9_release(event);
        return 0;
    }
    /* The device has no depth buffer of its own. */
    ((d9_create_depth_fn)device->vtbl[DEV9_CREATE_DEPTH_STENCIL_SURFACE])(
        device, D9_SIDE, D9_SIDE, D9_FMT_D16, 0ul, 0ul, FALSE, &depth, 0);
    d9_hx("Query9DepthHr", (DWORD)((d9_set_depth_fn)
              device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device, depth));
    d9_hx("Query9Size", ((d9_query_size_fn)
                             outer->vtbl[QUERY9_GET_DATA_SIZE])(outer));
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u, 0);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    state(device, D9_RS_CULLMODE, D9_CULL_NONE);
    state(device, 7ul /* ZENABLE */, 1ul);
    state(device, 14ul /* ZWRITEENABLE */, 1ul);
    state(device, 23ul /* ZFUNC */, 4ul);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
        device, 0ul, 0, D9_CLEAR_TARGET | 2ul /* ZBUFFER */, 0xff000000ul,
        1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);

    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_square(device, 0.0f, 0.5f, 0xfffffffful);
    d9_query_issue(outer, D9_ISSUE_END);
    pass = d9_query_is(outer, "Whole", 1024ul) && pass;

    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_square(device, 16.0f, 0.75f, 0xfffffffful);
    d9_query_issue(outer, D9_ISSUE_END);
    pass = d9_query_is(outer, "Half", 512ul) && pass;

    state(device, 15ul /* ALPHATESTENABLE */, 1ul);
    state(device, 24ul /* ALPHAREF */, 0x80ul);
    state(device, 25ul /* ALPHAFUNC */, 7ul /* GREATEREQUAL */);
    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_square(device, 0.0f, 0.25f, 0x40fffffful);
    d9_query_issue(outer, D9_ISSUE_END);
    pass = d9_query_is(outer, "Killed", 0ul) && pass;
    state(device, 15ul, 0ul);

    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_issue(outer, D9_ISSUE_END);
    pass = d9_query_is(outer, "Nothing", 0ul) && pass;

    state(device, 7ul, 0ul);
    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_square(device, 0.0f, 0.5f, 0xfffffffful);
    d9_query_issue(inner, D9_ISSUE_BEGIN);
    d9_query_square(device, 16.0f, 0.5f, 0xfffffffful);
    d9_query_issue(inner, D9_ISSUE_END);
    d9_query_square(device, 32.0f, 0.5f, 0xfffffffful);
    d9_query_issue(outer, D9_ISSUE_END);
    pass = d9_query_is(inner, "Inner", 1024ul) && pass;
    pass = d9_query_is(outer, "Outer", 3072ul) && pass;

    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_square(device, 0.0f, 0.5f, 0xfffffffful);
    d9_query_issue(outer, D9_ISSUE_END);
    d9_query_issue(outer, D9_ISSUE_BEGIN);
    d9_query_square(device, 0.0f, 0.5f, 0xfffffffful);
    d9_query_square(device, 16.0f, 0.5f, 0xfffffffful);
    d9_query_issue(outer, D9_ISSUE_END);
    pass = d9_query_is(outer, "Again", 2048ul) && pass;

    d9_query_issue(event, D9_ISSUE_END);
    pass = d9_query_is(event, "Event", 1ul) && pass;

    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_set_depth_fn)device->vtbl[DEV9_SET_DEPTH_STENCIL_SURFACE])(device,
                                                                    0);
    d9_release(depth);
    d9_release(outer);
    d9_release(inner);
    d9_release(event);
    d9_line("Query9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Validate9: ValidateDevice under a pixel shader, which takes the texture
 * stages' place: whatever they are left at, the draw is one pass. D3DX asks
 * it of every technique of an effect, and F.E.A.R. draws no material whose
 * technique is refused: its rooms were black (2027-01-01). Every operation
 * in stage 0 beside every one in stage 1 (D3DTOP 1 to 26), with two more
 * stages that modulate and textures in all four, then in none. How many of
 * them are refused without a shader is only noted.
 */
#define DEV9_VALIDATE_DEVICE 70

typedef HRESULT (WINAPI *d9_validate_fn)(D9_OBJECT *, DWORD *);

static int d9_validate9(D9_OBJECT *device)
{
    d9_sampler_fn stage =
        (d9_sampler_fn)device->vtbl[67 /* SetTextureStageState */];
    d9_validate_fn validate =
        (d9_validate_fn)device->vtbl[DEV9_VALIDATE_DEVICE];
    D9_OBJECT *texture;
    D9_OBJECT *shader = 0;
    DWORD passes = 0ul;
    DWORD round;
    DWORD i;
    char key[40];
    HRESULT hr;
    int pass;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Validate9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "validate9");
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &shader);
    texture = d9_srgb_texture(device, D9_FMT_A8R8G8B8);
    pass = shader != 0 && texture != 0;
    for (i = 0ul; i < 4ul; ++i) {
        stage(device, i, 1ul /* COLOROP */, 4ul /* MODULATE */);
        stage(device, i, 2ul /* COLORARG1 */, 2ul /* TEXTURE */);
        stage(device, i, 3ul /* COLORARG2 */, 1ul /* CURRENT */);
    }
    for (round = 0ul; round < 4ul; ++round) {
        DWORD refused = 0ul;
        DWORD first = 0ul;
        DWORD first_hr = 0ul;
        DWORD op;

        for (i = 0ul; i < 4ul; ++i) {
            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(
                device, i, (round & 1ul) == 0ul ? texture : 0);
        }
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(
            device, round < 2ul ? shader : 0);
        for (op = 0ul; op < 26ul * 26ul; ++op) {
            stage(device, 0ul, 1ul, op / 26ul + 1ul);
            stage(device, 1ul, 1ul, op % 26ul + 1ul);
            passes = 0ul;
            hr = validate(device, &passes);
            if (hr != 0 || passes != 1ul) {
                if (refused++ == 0ul) {
                    first = ((op / 26ul + 1ul) << 16) | (op % 26ul + 1ul);
                    first_hr = (DWORD)hr;
                }
            }
        }
        wsprintfA(key, "Validate9%s%sRefused", round < 2ul ? "Shader"
                                                           : "Stages",
                  (round & 1ul) == 0ul ? "" : "Bare");
        d9_hx(key, refused);
        if (refused != 0ul) {
            d9_hx("Validate9FirstOps", first);
            d9_hx("Validate9FirstHr", first_hr);
        }
        if (round < 2ul && refused != 0ul) {
            pass = 0;
        }
    }
    for (i = 0ul; i < 4ul; ++i) {
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, i, 0);
        stage(device, i, 1ul, i == 0ul ? 4ul : 1ul /* DISABLE */);
    }
    d9_release(texture);
    d9_release(shader);
    d9_line("Validate9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Plain9: offscreen plain surfaces. GetFrontBufferData, the usual way to
 * take a screenshot, copies into an A8R8G8B8 one in system memory, whose
 * creation was refused on every card while the driver's format list claimed
 * no format as a plain surface (docs\issues\2027-01-01-dx9-screenshot-
 * surface-refused.md). That one has to be made and hold the screen. Each
 * format's in video memory, where it creates, has to read back a ColorFill
 * and then what UpdateSurface copied from a system memory one.
 */
#define DEV9_GET_DISPLAY_MODE 8
#define DEV9_UPDATE_SURFACE 30
#define DEV9_GET_FRONT_BUFFER_DATA 33
#define DEV9_COLOR_FILL 35
#define DEV9_CREATE_OFFSCREEN_PLAIN 36
#define D9_POOL_SYSTEMMEM 2ul
#define D9_PLAIN_FORMATS 5

typedef HRESULT (WINAPI *d9_create_plain_fn)(D9_OBJECT *, UINT, UINT, DWORD,
                                             DWORD, D9_OBJECT **, HANDLE *);
typedef HRESULT (WINAPI *d9_color_fill_fn)(D9_OBJECT *, D9_OBJECT *,
                                           const RECT *, DWORD);
typedef HRESULT (WINAPI *d9_update_surface_fn)(D9_OBJECT *, D9_OBJECT *,
                                               const RECT *, D9_OBJECT *,
                                               const POINT *);
typedef HRESULT (WINAPI *d9_front_fn)(D9_OBJECT *, UINT, D9_OBJECT *);
typedef HRESULT (WINAPI *d9_display_mode_fn)(D9_OBJECT *, UINT, D9_MODE *);

/* Every pixel of a 32 x 32 surface of 2 or 4 bytes a pixel set to value, or
 * compared with it less its alpha; nonzero when all of them are. */
static int d9_plain_pixels(D9_OBJECT *surface, DWORD bytes, DWORD value,
                           int write)
{
    D9_LOCKED locked;
    UINT x;
    UINT y;
    int same = 1;

    d9_zero(&locked, sizeof(locked));
    if (((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                     0ul) != 0) {
        return 0;
    }
    for (y = 0u; y < 32u; ++y) {
        BYTE *row = (BYTE *)locked.bits + (INT)y * locked.pitch;

        for (x = 0u; x < 32u; ++x) {
            if (write) {
                if (bytes == 2ul) {
                    ((WORD *)row)[x] = (WORD)value;
                } else {
                    ((DWORD *)row)[x] = value;
                }
            } else if (bytes == 2ul ? ((WORD *)row)[x] != (WORD)value
                                    : ((((DWORD *)row)[x] ^ value) &
                                       0x00fffffful) != 0ul) {
                same = 0;
            }
        }
    }
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    return same;
}

/* The window cleared and shown, then the screen copied: its middle has to
 * be the colour, to within a 16-bit desktop's step. */
static int d9_plain_front(D9_OBJECT *device)
{
    D9_OBJECT *copy = 0;
    D9_LOCKED locked;
    D9_MODE mode;
    DWORD pixel = 0ul;
    DWORD shift;
    HRESULT hr;
    int right = 1;

    d9_zero(&mode, sizeof(mode));
    d9_zero(&locked, sizeof(locked));
    (void)((d9_display_mode_fn)device->vtbl[DEV9_GET_DISPLAY_MODE])(
        device, 0u, &mode);
    hr = ((d9_create_plain_fn)device->vtbl[DEV9_CREATE_OFFSCREEN_PLAIN])(
        device, mode.width, mode.height, D9_FMT_A8R8G8B8, D9_POOL_SYSTEMMEM,
        &copy, 0);
    d9_hx("Plain9FrontCreateHr", (DWORD)hr);
    if (hr != 0 || copy == 0) {
        return 0;
    }
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            0xff408020ul, 1.0f, 0ul);
    ((d9_present_fn)device->vtbl[DEV9_PRESENT])(device, 0, 0, 0, 0);
    hr = ((d9_front_fn)device->vtbl[DEV9_GET_FRONT_BUFFER_DATA])(device, 0u,
                                                                 copy);
    d9_hx("Plain9FrontHr", (DWORD)hr);
    if (hr == 0) {
        hr = ((d9_lock_fn)copy->vtbl[SURF9_LOCK_RECT])(copy, &locked, 0, 0ul);
    }
    if (hr == 0) {
        pixel = ((DWORD *)((BYTE *)locked.bits +
                           (INT)(D9_SIDE / 2u) * locked.pitch))[D9_SIDE / 2u];
        ((d9_plain_fn)copy->vtbl[SURF9_UNLOCK_RECT])(copy);
    }
    d9_release(copy);
    d9_hx("Plain9FrontPixel", pixel);
    for (shift = 0ul; shift < 24ul; shift += 8ul) {
        DWORD got = (pixel >> shift) & 0xfful;
        DWORD want = (0x00408020ul >> shift) & 0xfful;

        if (got > want + 8ul || want > got + 8ul) {
            right = 0;
        }
    }
    return hr == 0 && right;
}

static int d9_plain9(D9_OBJECT *device)
{
    /* FF408020h and FFC02080h as each format packs them. */
    static const struct {
        const char *name;
        DWORD format;
        DWORD bytes;
        DWORD fill;
        DWORD copy;
    } formats[D9_PLAIN_FORMATS] = {
        { "Plain9R5G6B5", D9_FMT_R5G6B5, 2ul, 0x4404ul, 0xc110ul },
        { "Plain9A1R5G5B5", 25ul, 2ul, 0xa204ul, 0xe090ul },
        { "Plain9A4R4G4B4", 26ul, 2ul, 0xf482ul, 0xfc28ul },
        { "Plain9X8R8G8B8", D9_FMT_X8R8G8B8, 4ul, 0xff408020ul,
          0xffc02080ul },
        { "Plain9A8R8G8B8", D9_FMT_A8R8G8B8, 4ul, 0xff408020ul,
          0xffc02080ul }
    };
    d9_create_plain_fn create =
        (d9_create_plain_fn)device->vtbl[DEV9_CREATE_OFFSCREEN_PLAIN];
    char key[40];
    DWORD i;
    int pass;

    d9_line("Stage", "plain9");
    pass = d9_plain_front(device);
    d9_line("Plain9Front", pass ? "PASS" : "FAIL");
    for (i = 0ul; i < D9_PLAIN_FORMATS; ++i) {
        D9_OBJECT *system = 0;
        D9_OBJECT *video = 0;
        HRESULT hr;
        int right;

        hr = create(device, 32u, 32u, formats[i].format, D9_POOL_SYSTEMMEM,
                    &system, 0);
        wsprintfA(key, "%sSystemHr", formats[i].name);
        d9_hx(key, (DWORD)hr);
        hr = create(device, 32u, 32u, formats[i].format, D9_POOL_DEFAULT,
                    &video, 0);
        wsprintfA(key, "%sVideoHr", formats[i].name);
        d9_hx(key, (DWORD)hr);
        if (video == 0) {
            d9_line(formats[i].name, "SKIP-NOT-CREATED");
            d9_release(system);
            continue;
        }
        hr = ((d9_color_fill_fn)device->vtbl[DEV9_COLOR_FILL])(
            device, video, 0, 0xff408020ul);
        wsprintfA(key, "%sFillHr", formats[i].name);
        d9_hx(key, (DWORD)hr);
        right = hr == 0 && d9_plain_pixels(video, formats[i].bytes,
                                           formats[i].fill, 0);
        wsprintfA(key, "%sFillRight", formats[i].name);
        d9_hx(key, (DWORD)right);
        if (system != 0) {
            (void)d9_plain_pixels(system, formats[i].bytes, formats[i].copy,
                                  1);
            hr = ((d9_update_surface_fn)device->vtbl[DEV9_UPDATE_SURFACE])(
                device, system, 0, video, 0);
            wsprintfA(key, "%sUpdateHr", formats[i].name);
            d9_hx(key, (DWORD)hr);
            right = hr == 0 && d9_plain_pixels(video, formats[i].bytes,
                                               formats[i].copy, 0) && right;
        }
        d9_line(formats[i].name, right ? "PASS" : "FAIL");
        pass = right && pass;
        d9_release(video);
        d9_release(system);
    }
    d9_line("Plain9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * FloatWide9: an A16B16G16R16F target of 1920 x 1080, what a game with
 * high dynamic range draws its frame in, 16 MB. Cleared to FF408020h, the
 * constant (2, 0.25, 0.5, 1) drawn over its top left 64 x 64, then a
 * second, small target cleared, whose memory must not be the first one's.
 * Sampled whole: the drawn corner, the middle and both lower corners.
 */
#define D9_FMT_A16B16G16R16F 113ul

static int d9_floatwide9(D9_OBJECT *device)
{
    static const UINT x[4] = { 0u, 32u, 4u, 60u };
    static const UINT y[4] = { 0u, 32u, 62u, 62u };
    static const DWORD want[4] = {
        0xffff2040ul, 0xff204010ul, 0xff204010ul, 0xff204010ul
    };
    static const UINT sides[2][2] = { { 1920u, 1080u }, { 64u, 64u } };
    static const float value[4] = { 2.0f, 0.25f, 0.5f, 1.0f };
    static const float half[4] = { 0.5f, 0.5f, 0.5f, 1.0f };
    d9_set_target_fn target =
        (d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET];
    d9_clear_fn clear = (d9_clear_fn)device->vtbl[DEV9_CLEAR];
    d9_set_ps_fn shader = (d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER];
    d9_ps_const_fn set =
        (d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F];
    d9_set_texture_fn bind =
        (d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE];
    D9_OBJECT *texture[2] = { 0, 0 };
    D9_OBJECT *level[2] = { 0, 0 };
    D9_OBJECT *constant = 0;
    D9_OBJECT *sample = 0;
    D9_OBJECT *back = 0;
    HRESULT hr = 0;
    int pass = 1;
    int i;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("FloatWide9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "floatwide9");
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_constant, &constant);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_ps_texture, &sample);
    ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &back);
    for (i = 0; i < 2 && hr == 0; ++i) {
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, sides[i][0], sides[i][1], 1u, D9_USAGE_RENDERTARGET,
            D9_FMT_A16B16G16R16F, D9_POOL_DEFAULT, &texture[i], 0);
        if (hr == 0 && texture[i] != 0) {
            hr = ((d9_surface_level_fn)
                      texture[i]->vtbl[TEX9_GET_SURFACE_LEVEL])(
                texture[i], 0u, &level[i]);
        }
    }
    d9_hx("FloatWide9CreateHr", (DWORD)hr);
    if (constant == 0 || sample == 0 || back == 0 || level[0] == 0 ||
        level[1] == 0) {
        d9_line("FloatWide9", "SKIP-NOT-CREATED");
    } else {
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                                D9_FVF_XYZRHW | D9_FVF_TEX1);
        target(device, 0ul, level[0]);
        clear(device, 0ul, 0, D9_CLEAR_TARGET, 0xff408020ul, 1.0f, 0ul);
        shader(device, constant);
        set(device, 31u, value, 1u);
        d9_floatrt_quad(device);
        target(device, 0ul, level[1]);
        clear(device, 0ul, 0, D9_CLEAR_TARGET, 0xfffffffful, 1.0f, 0ul);
        target(device, 0ul, back);
        clear(device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
        shader(device, sample);
        set(device, 31u, half, 1u);
        bind(device, 15ul, texture[0]);
        d9_floatrt_quad(device);
        pass = d9_points_are(device, "FloatWide9", 4ul, x, y, want);
        bind(device, 15ul, 0);
        shader(device, 0);
    }
    for (i = 0; i < 2; ++i) {
        d9_release(level[i]);
        d9_release(texture[i]);
    }
    d9_release(constant);
    d9_release(sample);
    d9_release(back);
    return pass;
}

/*
 * PoolZ9: a full-screen HAL device at the desktop's size, X8R8G8B8 with
 * one back buffer and a D24S8 depth buffer - 3DMark03's arrangement. On
 * the netbook's 8 MiB, 1024 x 576, the two colour buffers leave no room
 * for the depth in stolen memory, so Gen3 places it in the texture pool
 * (the driver logs depth-in-pool to V9XD7.LOG when it accepts one there;
 * two back buffers were out of video memory before any depth). Cleared to
 * blue at depth 1, with LESS:
 *
 *   Front    red at z 0.5: red.
 *   Behind   then green at z 0.8: still red (the depth test held).
 *   Nearer   then green at z 0.2: green (the depth write had landed).
 *
 * Skipped when the device cannot be made. 1 when right, or skipped.
 */
static void d9_poolz9_quad(D9_OBJECT *device, float z, DWORD colour)
{
    D9_VERTEX v[6];
    int i;

    d9_vertex(&v[0], 0.0f, 0.0f, colour);
    d9_vertex(&v[1], (float)D9_SIDE, 0.0f, colour);
    d9_vertex(&v[2], 0.0f, (float)D9_SIDE, colour);
    d9_vertex(&v[3], (float)D9_SIDE, 0.0f, colour);
    d9_vertex(&v[4], (float)D9_SIDE, (float)D9_SIDE, colour);
    d9_vertex(&v[5], 0.0f, (float)D9_SIDE, colour);
    for (i = 0; i < 6; ++i) {
        v[i].z = z;
    }
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
}

/*
 * `stage` 0 runs the whole row. 1-4 (V9XD9 /poolz:N, alone) stop early,
 * one more use of the pool Z each, to find which one the netbook could
 * not survive (docs\issues\2026-12-07-gen3-depth-in-pool-hang.md):
 * 1 made and released; 2 and the clear; 3 and a quad with the test off;
 * 4 and a quad tested against it, nothing written. 5 is the whole row.
 */
static int d9_poolz9(D9_OBJECT *d3d, HWND window, UINT width, UINT height,
                     int stage)
{
    static const UINT x[1] = { 32u };
    static const UINT y[1] = { 32u };
    static const DWORD red[1] = { D9_RED };
    static const DWORD green[1] = { D9_GREEN };
    static const DWORD blue[1] = { D9_BLUE };
    d9_state_fn set;
    D9_OBJECT *device = 0;
    D9_PRESENT present;
    HRESULT hr;
    int pass;

    d9_line("Stage", "poolz9");
    d9_zero(&present, sizeof(present));
    present.width = width;
    present.height = height;
    present.format = D9_FMT_X8R8G8B8;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = FALSE;
    present.auto_depth = TRUE;
    present.auto_depth_format = D9_FMT_D24S8;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("PoolZ9CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_line("PoolZ9", "SKIP-NO-DEVICE");
        return 1;
    }
    d9_hx("PoolZ9Stage", (DWORD)stage);
    pass = 1;
    if (stage == 1) {
        /* The device and its Z made and released, nothing else. */
        d9_release(device);
        d9_line("PoolZ9", "STAGE-DONE");
        return 1;
    }
    set = (d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE];
    set(device, D9_RS_LIGHTING, 0ul);
    set(device, D9_RS_CULLMODE, 1ul);
    hr = ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
        device, 0ul, 0, D9_CLEAR_TARGET | D9_CLEAR_ZBUFFER, D9_BLUE, 1.0f,
        0ul);
    d9_hx("PoolZ9ClearHr", (DWORD)hr);
    if (stage == 2) {
        pass = d9_points_are(device, "PoolZ9Cleared", 1ul, x, y, blue);
    } else if (stage == 3) {
        /* A quad with the Z buffer bound but its test off. */
        set(device, D9_RS_ZENABLE, 0ul);
        d9_poolz9_quad(device, 0.5f, D9_RED);
        pass = d9_points_are(device, "PoolZ9ZOff", 1ul, x, y, red);
    } else if (stage == 4) {
        /* The test reads the cleared Z; nothing is written to it. */
        set(device, D9_RS_ZENABLE, 1ul);
        set(device, D9_RS_ZWRITEENABLE, 0ul);
        set(device, D9_RS_ZFUNC, D9_CMP_LESS);
        d9_poolz9_quad(device, 0.5f, D9_RED);
        pass = d9_points_are(device, "PoolZ9ReadOnly", 1ul, x, y, red);
    } else {
        set(device, D9_RS_ZENABLE, 1ul);
        set(device, D9_RS_ZWRITEENABLE, 1ul);
        set(device, D9_RS_ZFUNC, D9_CMP_LESS);
        d9_poolz9_quad(device, 0.5f, D9_RED);
        pass = d9_points_are(device, "PoolZ9Front", 1ul, x, y, red);
        d9_poolz9_quad(device, 0.8f, D9_GREEN);
        pass = d9_points_are(device, "PoolZ9Behind", 1ul, x, y, red) && pass;
        d9_poolz9_quad(device, 0.2f, D9_GREEN);
        pass = d9_points_are(device, "PoolZ9Nearer", 1ul, x, y, green) &&
               pass;
    }
    d9_release(device);
    d9_line("PoolZ9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * PoolRT9: a render-target texture in the Gen3 texture pool
 * (docs\plans\gen3-render-targets-in-the-pool.md, phase 3). A full-screen
 * HAL device at the desktop's size, X8R8G8B8, one back buffer and no
 * depth, so only the target is in play. 256 x 256 render-target textures,
 * which the driver places in stolen memory while it has room and in the
 * pool after, are made first (PoolRT9Fillers, ten MiB, more than 8 MiB of
 * stolen memory holds beside the front and back buffers), so the one made
 * next lies in the pool. Offscreen plain surfaces were the first fillers;
 * the 9.0c runtime refused the first with D3DERR_INVALIDCALL on the
 * netbook (boot 486) and the target went to stolen memory. The program
 * cannot see where it went: the
 * driver's TargetPoolPlaced and TargetPoolBound (V9XTRACE) and its
 * target-in-pool line in V9XD7.LOG say.
 *
 * `stage` 0 runs the whole row; 1-3 (V9XD9 /poolrt:N, alone) stop early,
 * one more use of the pool target each, as PoolZ9's stages do, so a run
 * that stops the machine says which use did it:
 *
 *   1  the fillers and the texture made and released;
 *   2  and the texture set as the target and cleared blue (the CPU clear
 *      through the aperture: Gen3's fill does not reach the pool);
 *   3  and a red square drawn over its top-left quarter (the GPU writing
 *      pool pages through the render cache);
 *   4  the whole row: the back buffer set as the target again, and the
 *      texture sampled onto it with point filtering. The top-left quarter
 *      reads red, the rest blue.
 *
 * Stages 2 and 3 end without anything that makes the runtime flush its
 * command buffer, so on the netbook (boot 486) neither the clear nor the
 * draw reached the driver before the device was released; they show the
 * setup and teardown only. Stage 4's back-buffer lock flushes it.
 *
 * Not in the default V9XD9 run until the netbook has passed it with an
 * operator present (the plan's stop rule). Skipped when the device or
 * the texture cannot be made. 1 when right, or skipped.
 */
#define D9_POOLRT_SIDE 256u
#define D9_POOLRT_FILLERS_MAX 40u

static void d9_poolrt9_sample(D9_OBJECT *device, D9_OBJECT *texture)
{
    D9_TEX_VERTEX v[6];
    int i;

    for (i = 0; i < 6; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
    }
    v[0].x = 0.0f;              v[0].y = 0.0f;
    v[0].u = 0.0f;              v[0].v = 0.0f;
    v[1].x = (float)D9_SIDE;    v[1].y = 0.0f;
    v[1].u = 1.0f;              v[1].v = 0.0f;
    v[2].x = 0.0f;              v[2].y = (float)D9_SIDE;
    v[2].u = 0.0f;              v[2].v = 1.0f;
    v[3] = v[1];
    v[4].x = (float)D9_SIDE;    v[4].y = (float)D9_SIDE;
    v[4].u = 1.0f;              v[4].v = 1.0f;
    v[5] = v[2];
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                        texture);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MAGFILTER, D9_TEXF_POINT);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MINFILTER, D9_TEXF_POINT);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MIPFILTER, D9_TEXF_NONE);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_TEX1);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_TEX_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
}

static int d9_poolrt9(D9_OBJECT *d3d, HWND window, UINT width, UINT height,
                      int stage)
{
    /*
     * Inside the 64-pixel quad, which maps the 256-texel target four to a
     * pixel. The red square covers texels 0-127 both ways: (8, 16) reads
     * texel (34, 66), red; (56, 16) texel (226, 66) and (8, 48) texel
     * (34, 194), blue. The first reads were at y 32, texel row 130, just
     * below the square: both blue whatever the GPU did (netbook boot 486).
     */
    static const UINT x[3] = { 8u, 56u, 8u };
    static const UINT y[3] = { 16u, 16u, 48u };
    static const DWORD want[3] = { D9_RED, D9_BLUE, D9_BLUE };
    D9_OBJECT *fillers[D9_POOLRT_FILLERS_MAX];
    D9_OBJECT *device = 0;
    D9_OBJECT *texture = 0;
    D9_OBJECT *level = 0;
    D9_OBJECT *back = 0;
    D9_PRESENT present;
    HRESULT hr;
    UINT count = 0u;
    UINT i;
    int pass = 1;

    d9_line("Stage", "poolrt9");
    d9_zero(&present, sizeof(present));
    present.width = width;
    present.height = height;
    present.format = D9_FMT_X8R8G8B8;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = FALSE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("PoolRT9CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_line("PoolRT9", "SKIP-NO-DEVICE");
        return 1;
    }
    d9_hx("PoolRT9Stage", (DWORD)stage);

    /* Stolen memory, filled with targets like the one under test. */
    while (count < D9_POOLRT_FILLERS_MAX) {
        fillers[count] = 0;
        hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, D9_POOLRT_SIDE, D9_POOLRT_SIDE, 1u, D9_USAGE_RENDERTARGET,
            D9_FMT_X8R8G8B8, D9_POOL_DEFAULT, &fillers[count], 0);
        if (hr != 0 || fillers[count] == 0) {
            d9_hx("PoolRT9FillerStopHr", (DWORD)hr);
            break;
        }
        ++count;
    }
    d9_hx("PoolRT9Fillers", (DWORD)count);

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_POOLRT_SIDE, D9_POOLRT_SIDE, 1u, D9_USAGE_RENDERTARGET,
        D9_FMT_X8R8G8B8, D9_POOL_DEFAULT, &texture, 0);
    d9_hx("PoolRT9TextureHr", (DWORD)hr);
    if (hr != 0 || texture == 0) {
        d9_line("PoolRT9", "SKIP-NO-TEXTURE");
        for (i = 0u; i < count; ++i) {
            d9_release(fillers[i]);
        }
        d9_release(device);
        return 1;
    }
    if (stage == 1) {
        d9_release(texture);
        for (i = 0u; i < count; ++i) {
            d9_release(fillers[i]);
        }
        d9_release(device);
        d9_line("PoolRT9", "STAGE-DONE");
        return 1;
    }

    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_LIGHTING, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_CULLMODE, 1ul);
    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, 0ul, &back);
    d9_hx("PoolRT9BackBufferHr", (DWORD)hr);
    hr = ((d9_surface_level_fn)texture->vtbl[TEX9_GET_SURFACE_LEVEL])(
        texture, 0u, &level);
    d9_hx("PoolRT9LevelHr", (DWORD)hr);
    if (hr != 0 || level == 0 || back == 0) {
        pass = 0;
    }
    if (pass) {
        hr = ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(
            device, 0ul, level);
        d9_hx("PoolRT9SetTargetHr", (DWORD)hr);
        pass = hr == 0;
    }
    if (pass) {
        hr = ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
        d9_hx("PoolRT9ClearHr", (DWORD)hr);
        pass = hr == 0;
    }
    if (pass && stage != 2) {
        /* Red over the left half of the target. */
        pass = d9_rtflip_quad(device, (float)(D9_POOLRT_SIDE / 2u), D9_RED);
        d9_hx("PoolRT9Drawn", (DWORD)pass);
    }
    if (pass && (stage == 2 || stage == 3)) {
        d9_line("PoolRT9", "STAGE-DONE");
    } else if (pass) {
        hr = ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(
            device, 0ul, back);
        d9_hx("PoolRT9BackTargetHr", (DWORD)hr);
        pass = hr == 0;
        if (pass) {
            ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
                device, 0ul, 0, D9_CLEAR_TARGET, 0xff000000ul, 1.0f, 0ul);
            d9_poolrt9_sample(device, texture);
            pass = d9_points_are(device, "PoolRT9Sampled", 3ul, x, y, want);
        }
    }

    d9_release(level);
    d9_release(back);
    d9_release(texture);
    for (i = 0u; i < count; ++i) {
        d9_release(fillers[i]);
    }
    d9_release(device);
    if (pass && (stage == 2 || stage == 3)) {
        return 1;
    }
    d9_line("PoolRT9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * "/gputime": where a frame's time goes, CPU or GPU, on work of known size
 * (docs\decisions\2026-12-21-gcn-3dmark03-profile-after-fetch-and-ps11.md
 * asked it). A 1024x768 back buffer; each test times the draw calls'
 * return (the CPU's submission) and then a read lock of the back buffer,
 * which waits for the GPU to finish everything before it (the GPU's
 * tail). Pre-transformed quads under a ps_2_0, so the in-place path
 * draws them. Times in microseconds from QueryPerformanceCounter.
 */
#define D9_GT_WIDTH        1024u
#define D9_GT_HEIGHT       768u
#define D9_GT_QUADS        30u
#define D9_GT_SMALL_DRAWS  2000u
/* The small-draw tests run this many times over ("/gputime:N" sets it). */
static UINT d9_gt_scale = 1u;
#define D9_GT_MADS         61u
#define D9_FVF_XYZRHW_DIFFUSE 0x00000044ul
#define D9_PT_TRIANGLESTRIP_GT 5ul

typedef struct d9_gt_vertex {
    float x;
    float y;
    float z;
    float rhw;
    DWORD color;
} D9_GT_VERTEX;

static LARGE_INTEGER d9_gt_frequency;

/* Ticks to microseconds through MulDiv's 64-bit intermediate: no runtime
 * library helper (a double conversion needs Watcom's __CHP, which this
 * probe does not link). Spans up to 2^31 ticks, half an hour at the t630's
 * 1193180 Hz. */
static DWORD d9_gt_us(const LARGE_INTEGER *from, const LARGE_INTEGER *to)
{
    DWORD ticks = (DWORD)(to->LowPart - from->LowPart);

    return (DWORD)MulDiv((int)ticks, 1000000, (int)d9_gt_frequency.LowPart);
}

/* Lock and unlock the back buffer: the wait for the GPU. 1 when locked. */
static int d9_gt_finish(D9_OBJECT *device)
{
    D9_OBJECT *surface = 0;
    D9_LOCKED locked;
    HRESULT hr;

    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    if (hr == 0) {
        ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    }
    d9_release(surface);
    return hr == 0;
}

static void d9_gt_quad(D9_GT_VERTEX *v, float x0, float y0, float x1,
                       float y1)
{
    UINT i;

    v[0].x = x0; v[0].y = y0;
    v[1].x = x1; v[1].y = y0;
    v[2].x = x0; v[2].y = y1;
    v[3].x = x1; v[3].y = y1;
    for (i = 0u; i < 4u; ++i) {
        v[i].z = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = 0xff808080ul;
    }
}

/* The full quad as a triangle list: two triangles, six vertices. */
static D9_GT_VERTEX d9_gt_list[6];
static UINT d9_gt_use_list;

/* One test: count strips of the four vertices at v under ps (or, with
 * d9_gt_use_list, the six-vertex list), timed. */
static void d9_gt_run(D9_OBJECT *device, D9_OBJECT *ps, const char *name,
                      UINT count, const D9_GT_VERTEX *v, UINT step)
{
    LARGE_INTEGER start;
    LARGE_INTEGER submitted;
    LARGE_INTEGER finished;
    char key[48];
    char text[24];
    UINT i;
    int ok;

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    /* Settle: everything before is done before the clock starts. */
    (void)d9_gt_finish(device);
    QueryPerformanceCounter(&start);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (i = 0u; i < count; ++i) {
        if (d9_gt_use_list) {
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLELIST, 2u, d9_gt_list,
                sizeof(D9_GT_VERTEX));
        } else {
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLESTRIP_GT, 2u, v + (i % step) * 4u,
                sizeof(D9_GT_VERTEX));
        }
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    QueryPerformanceCounter(&submitted);
    ok = d9_gt_finish(device);
    QueryPerformanceCounter(&finished);

    wsprintfA(key, "Gt%sDraws", name);
    wsprintfA(text, "%lu", (unsigned long)count);
    d9_line(key, text);
    wsprintfA(key, "Gt%sSubmitUs", name);
    wsprintfA(text, "%lu", (unsigned long)d9_gt_us(&start, &submitted));
    d9_line(key, text);
    wsprintfA(key, "Gt%sWaitUs", name);
    wsprintfA(text, "%lu", (unsigned long)d9_gt_us(&submitted, &finished));
    d9_line(key, text);
    wsprintfA(key, "Gt%sFinished", name);
    d9_line(key, ok ? "1" : "0");

    /* Whether the draws drew: the centre of the target for the full
     * quads, the first small square's centre for the small ones. A time
     * means nothing for pixels that were not written. */
    {
        static const UINT full_x[1] = { D9_GT_WIDTH / 2u };
        static const UINT full_y[1] = { D9_GT_HEIGHT / 2u };
        static const UINT small_x[1] = { 14u };
        static const UINT small_y[1] = { 14u };
        DWORD argb[1];

        wsprintfA(key, "Gt%s", name);
        if (d9_read(device, key, 1ul, step == 1u ? full_x : small_x,
                    step == 1u ? full_y : small_y, argb)) {
            wsprintfA(key, "Gt%sPixel", name);
            d9_hx(key, argb[0]);
        }
    }
}

/*
 * Two checks of what the in-place path does on the GPU, under a ps_2_0
 * that writes its colour (dcl v0; mov oC0, v0), one full-target quad each:
 *
 * GtPersp: rhw 1 on the left edge, 0.25 on the right; red 0 left, 255
 * right. Perspective-correct red at the centre is
 * (0.5 x 0 x 1 + 0.5 x 255 x 0.25) / (0.5 x 1 + 0.5 x 0.25) = 51; screen-
 * linear would be 127. PASS within 51 +/- 12.
 *
 * GtZClip: z -0.5 on the left edge, 0.5 on the right, D3DRS_CLIPPING on
 * (the default): the left half lies before the near plane and is cut. The
 * target is cleared blue first; PASS when the left quarter is still blue
 * and the right quarter is the quad's green.
 */
static void d9_gt_check_quad(D9_GT_VERTEX *v, float zl, float zr,
                             float rl, float rr, DWORD cl, DWORD cr)
{
    d9_gt_quad(v, -0.5f, -0.5f, (float)D9_GT_WIDTH - 0.5f,
               (float)D9_GT_HEIGHT - 0.5f);
    /* d9_gt_quad's corners: 0 top-left, 1 top-right, 2 bottom-left,
     * 3 bottom-right (a strip). */
    v[0].z = zl;
    v[2].z = zl;
    v[1].z = zr;
    v[3].z = zr;
    v[0].rhw = rl;
    v[2].rhw = rl;
    v[1].rhw = rr;
    v[3].rhw = rr;
    v[0].color = cl;
    v[2].color = cl;
    v[1].color = cr;
    v[3].color = cr;
}

static void d9_gt_checks(D9_OBJECT *device)
{
    static const DWORD ps_colour[] = {
        0xFFFF0200ul,
        0x0200001Ful, 0x80000000ul, 0x900F0000ul,
        0x02000001ul, 0x800F0800ul, 0x90E40000ul,
        0x0000FFFFul
    };
    static const UINT xs[3] = { D9_GT_WIDTH / 2u, D9_GT_WIDTH / 4u,
                                (3u * D9_GT_WIDTH) / 4u };
    static const UINT ys[3] = { D9_GT_HEIGHT / 2u, D9_GT_HEIGHT / 2u,
                                D9_GT_HEIGHT / 2u };
    D9_GT_VERTEX quad[4];
    D9_OBJECT *ps = 0;
    DWORD argb[3];
    DWORD red;
    HRESULT hr;

    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps_colour, &ps);
    if (hr != 0 || ps == 0) {
        d9_line("GtPersp", "NO-SHADER");
        return;
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);

    d9_gt_check_quad(quad, 0.5f, 0.5f, 1.0f, 0.25f, 0xFF000000ul,
                     0xFFFF0000ul);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLESTRIP_GT, 2u, quad, sizeof(D9_GT_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "GtPersp", 1ul, xs, ys, argb)) {
        d9_hx("GtPerspPixel", argb[0]);
        red = (argb[0] >> 16) & 0xfful;
        d9_line("GtPersp", red >= 39ul && red <= 63ul ? "PASS" : "FAIL");
    }

    d9_gt_check_quad(quad, -0.5f, 0.5f, 1.0f, 1.0f, 0xFF00FF00ul,
                     0xFF00FF00ul);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLESTRIP_GT, 2u, quad, sizeof(D9_GT_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (d9_read(device, "GtZClip", 3ul, xs, ys, argb)) {
        d9_hx("GtZClipLeft", argb[1]);
        d9_hx("GtZClipRight", argb[2]);
        /* 16-bit target: channels compared by their top bits. */
        d9_line("GtZClip",
                (argb[1] & 0x00e0e0e0ul) == 0x000000e0ul &&
                        (argb[2] & 0x00e0e0e0ul) == 0x0000e000ul
                    ? "PASS" : "FAIL");
    }
    /* GtLarge: one list of 4,500 triangles (13,500 vertices, 270 KB, past
     * the in-place path's 256 KiB copy), a 75 x 30 grid over the whole
     * target in green: the core splits it into pieces that fit. PASS when
     * three points across it are green. */
    {
        static D9_GT_VERTEX grid[75u * 30u * 6u];
        UINT cx;
        UINT cy;
        UINT n = 0u;
        float w = (float)D9_GT_WIDTH / 75.0f;
        float h = (float)D9_GT_HEIGHT / 30.0f;

        for (cy = 0u; cy < 30u; ++cy) {
            for (cx = 0u; cx < 75u; ++cx) {
                d9_gt_quad(quad, (float)cx * w - 0.5f, (float)cy * h - 0.5f,
                           (float)(cx + 1u) * w - 0.5f,
                           (float)(cy + 1u) * h - 0.5f);
                quad[0].color = 0xFF00FF00ul;
                quad[1].color = 0xFF00FF00ul;
                quad[2].color = 0xFF00FF00ul;
                quad[3].color = 0xFF00FF00ul;
                grid[n++] = quad[0];
                grid[n++] = quad[1];
                grid[n++] = quad[2];
                grid[n++] = quad[1];
                grid[n++] = quad[3];
                grid[n++] = quad[2];
            }
        }
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, D9_BLUE,
                                                1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, n / 3u, grid, sizeof(D9_GT_VERTEX));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (d9_read(device, "GtLarge", 3ul, xs, ys, argb)) {
            d9_hx("GtLargeLeft", argb[1]);
            d9_hx("GtLargeRight", argb[2]);
            d9_line("GtLarge",
                    (argb[0] & 0x00e0e0e0ul) == 0x0000e000ul &&
                            (argb[1] & 0x00e0e0e0ul) == 0x0000e000ul &&
                            (argb[2] & 0x00e0e0e0ul) == 0x0000e000ul
                        ? "PASS" : "FAIL");
        }
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(ps);
}

static void d9_gputime(D9_OBJECT *d3d, HWND window)
{
    /* ps_2_0: mov oC0, c0. */
    static const DWORD ps_fill[] = {
        0xFFFF0200ul,
        0x02000001ul, 0x800F0800ul, 0xA0E40000ul,
        0x0000FFFFul
    };

    /* The version, mov r0 and mov r1 (3 each), the mads (5 each), mov oC0
     * (3), END. ps_2_0 reads one constant register an instruction, so c2
     * goes through r1. */
    static DWORD ps_alu[1u + 6u + 5u * D9_GT_MADS + 3u + 1u];
    static D9_GT_VERTEX full[4];
    static D9_GT_VERTEX small[64u * 4u];
    static const float constants[12] = {
        0.5f, 0.25f, 0.75f, 1.0f,
        0.99f, 0.98f, 0.97f, 1.0f,
        0.001f, 0.002f, 0.003f, 0.0f
    };
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *fill = 0;
    D9_OBJECT *alu = 0;
    LARGE_INTEGER start;
    LARGE_INTEGER finished;
    char text[24];
    UINT at = 0u;
    UINT i;
    HRESULT hr;

    QueryPerformanceFrequency(&d9_gt_frequency);
    wsprintfA(text, "%lu", (unsigned long)d9_gt_frequency.LowPart);
    d9_line("GtFrequency", text);

    /* ps_2_0: mov r0, c0; mov r1, c2; 61 x mad r0, r0, c1, r1;
     * mov oC0, r0: 64 arithmetic instructions, ps_2_0's limit. */
    ps_alu[at++] = 0xFFFF0200ul;
    ps_alu[at++] = 0x02000001ul;
    ps_alu[at++] = 0x800F0000ul;
    ps_alu[at++] = 0xA0E40000ul;
    ps_alu[at++] = 0x02000001ul;
    ps_alu[at++] = 0x800F0001ul;
    ps_alu[at++] = 0xA0E40002ul;
    for (i = 0u; i < D9_GT_MADS; ++i) {
        ps_alu[at++] = 0x04000004ul;
        ps_alu[at++] = 0x800F0000ul;
        ps_alu[at++] = 0x80E40000ul;
        ps_alu[at++] = 0xA0E40001ul;
        ps_alu[at++] = 0x80E40001ul;
    }
    ps_alu[at++] = 0x02000001ul;
    ps_alu[at++] = 0x800F0800ul;
    ps_alu[at++] = 0x80E40000ul;
    ps_alu[at++] = 0x0000FFFFul;

    d9_gt_quad(full, -0.5f, -0.5f, (float)D9_GT_WIDTH - 0.5f,
               (float)D9_GT_HEIGHT - 0.5f);
    /* 8x8 squares across the target, 64 places. */
    for (i = 0u; i < 64u; ++i) {
        float x = (float)((i % 8u) * 100u + 10u) - 0.5f;
        float y = (float)((i / 8u) * 90u + 10u) - 0.5f;

        d9_gt_quad(small + i * 4u, x, y, x + 8.0f, y + 8.0f);
    }

    d9_line("Stage", "gputime-createdevice");
    d9_zero(&present, sizeof(present));
    present.width = D9_GT_WIDTH;
    present.height = D9_GT_HEIGHT;
    present.format = 0ul;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("GtCreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_line("GpuTime", "NO-DEVICE");
        return;
    }
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps_fill, &fill);
    d9_hx("GtFillPsHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps_alu, &alu);
    d9_hx("GtAluPsHr", (DWORD)hr);
    if (fill == 0 || alu == 0) {
        d9_release(fill);
        d9_release(alu);
        d9_release(device);
        d9_line("GpuTime", "NO-SHADER");
        return;
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device, D9_FVF_XYZRHW_DIFFUSE);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, constants, 3u);

    /* The lock alone: what the wait costs with nothing to wait for. */
    QueryPerformanceCounter(&start);
    for (i = 0u; i < 10u; ++i) {
        (void)d9_gt_finish(device);
    }
    QueryPerformanceCounter(&finished);
    wsprintfA(text, "%lu", (unsigned long)(d9_gt_us(&start, &finished) /
                                           10ul));
    d9_line("GtLockOnlyUs", text);

    /* The same quad as a list first: a strip goes in place as an indexed
     * draw, a list as an auto-indexed one. */
    d9_gt_list[0] = full[0];
    d9_gt_list[1] = full[1];
    d9_gt_list[2] = full[2];
    d9_gt_list[3] = full[1];
    d9_gt_list[4] = full[3];
    d9_gt_list[5] = full[2];
    d9_gt_use_list = 1u;
    d9_gt_run(device, alu, "ListAlu", D9_GT_QUADS, full, 1u);
    d9_gt_run(device, fill, "ListFill", D9_GT_QUADS, full, 1u);
    d9_gt_use_list = 0u;
    d9_gt_run(device, fill, "FullFill", D9_GT_QUADS, full, 1u);
    d9_gt_run(device, alu, "FullAlu", D9_GT_QUADS, full, 1u);
    d9_gt_run(device, fill, "SmallFill", D9_GT_SMALL_DRAWS * d9_gt_scale,
              small, 64u);
    d9_gt_run(device, alu, "SmallAlu", D9_GT_SMALL_DRAWS * d9_gt_scale,
              small, 64u);

    d9_gt_checks(device);

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(alu);
    d9_release(fill);
    d9_release(device);
    d9_line("GpuTime", "DONE");
}

/*
 * "/hwvs": a vs_1_1 run by the driver (step 4 of docs\plans\ati-gcn-
 * hardware-vertex-processing.md), on a device made with hardware vertex
 * processing, which only a HAL that claims vertex shaders allows (the
 * measurement build). Declaration POSITION FLOAT3, COLOR D3DCOLOR; vs_1_1
 * dcl_position v0, dcl_color v1, m4x4 oPos, v0, c0, mov oD0, v1; ps_2_0
 * dcl v0, mov oC0, v0. 1024 x 768, cleared blue before each check:
 *   HwvsFull    c0-c3 the identity, a full-target quad in green: the
 *               centre green.
 *   HwvsScale   x and y halved: the centre green, a point an eighth in
 *               from the left still blue.
 *   HwvsConst   the same through c92-c95, c0-c3 zero: past c63 GCN 1's
 *               scalar load takes its offset from a register, not the
 *               instruction (cik_shader.c).
 *   HwvsCull    one triangle counter-clockwise on screen, CULLMODE CCW:
 *               nothing drawn (its centroid blue); CULLMODE CW: drawn.
 */
#define D9_CREATE_HARDWARE_VP 0x00000040ul
/* Vertex and index buffers and the draws from them (d3d9.h's
 * IDirect3DDevice9 and IDirect3DVertexBuffer9 / IndexBuffer9 orders). */
#define DEV9_CREATE_VERTEX_BUFFER 26
#define DEV9_CREATE_INDEX_BUFFER 27
#define DEV9_DRAW_PRIMITIVE 81
#define DEV9_DRAW_INDEXED_PRIMITIVE 82
#define DEV9_SET_STREAM_SOURCE 100
#define DEV9_SET_INDICES 104
#define BUF9_LOCK 11
#define BUF9_UNLOCK 12
#define D9_PT_TRIANGLEFAN 6ul
#define D9_USAGE_WRITEONLY 0x008ul
#define D9_FMT_INDEX16 101ul
#define D9_LOCK_DISCARD 0x2000ul
#define DEV9_SET_TRANSFORM 44
typedef HRESULT (WINAPI *d9_set_transform_fn)(D9_OBJECT *, DWORD,
                                              const float *);
typedef HRESULT (WINAPI *d9_create_vb_fn)(D9_OBJECT *, UINT, DWORD, DWORD,
                                          DWORD, D9_OBJECT **, void *);
typedef HRESULT (WINAPI *d9_buf_lock_fn)(D9_OBJECT *, UINT, UINT, void **,
                                         DWORD);
typedef HRESULT (WINAPI *d9_set_stream_fn)(D9_OBJECT *, UINT, D9_OBJECT *,
                                           UINT, UINT);
typedef HRESULT (WINAPI *d9_draw_fn)(D9_OBJECT *, DWORD, UINT, UINT);
typedef HRESULT (WINAPI *d9_draw_indexed_fn)(D9_OBJECT *, DWORD, INT, UINT,
                                             UINT, UINT, UINT);

typedef struct d9_hwvs_vertex {
    float x;
    float y;
    float z;
    DWORD color;
} D9_HWVS_VERTEX;

static void d9_hwvs_draw(D9_OBJECT *device, const D9_HWVS_VERTEX *v,
                         UINT triangles)
{
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, triangles, v, sizeof(D9_HWVS_VERTEX));
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
}

/* Whether argb, read from the 16-bit target, is green or blue. */
static int d9_hwvs_green(DWORD argb)
{
    return (argb & 0x00e0e0e0ul) == 0x0000e000ul;
}

static int d9_hwvs_blue(DWORD argb)
{
    return (argb & 0x00e0e0e0ul) == 0x000000e0ul;
}

/*
 * HwvsVbPoints: 20,000 points drawn from vertex 5 of a write-only vertex
 * buffer under the vertex shader and constants set, more than the 8,192
 * the driver draws in one piece. All lie outside the view but four, each
 * a green 16-pixel square: the first, points 8,191 and 8,192 (either side
 * of the first cut) and the last. The fifth place read is blue: nothing
 * is there. HwvsVbPointsUs is the time of 20 such draws and a read of the
 * target, which waits for them.
 */
#define D9_LONG_POINTS       20000u
#define D9_LONG_POINTS_FIRST 5u
#define D9_LONG_POINTS_DRAWS 20u

static void d9_hwvs_vb_points(D9_OBJECT *device)
{
    static const UINT at[4] = { 0u, 8191u, 8192u, D9_LONG_POINTS - 1u };
    static const UINT xs[5] = { 128u, 384u, 640u, 896u, 512u };
    static const UINT ys[5] = { 384u, 384u, 384u, 384u, 192u };
    LARGE_INTEGER start;
    LARGE_INTEGER end;
    D9_HWVS_VERTEX *v = 0;
    D9_OBJECT *vb = 0;
    DWORD argb[5];
    UINT n;
    HRESULT hr;

    hr = ((d9_create_vb_fn)device->vtbl[DEV9_CREATE_VERTEX_BUFFER])(
        device,
        (D9_LONG_POINTS + D9_LONG_POINTS_FIRST) * sizeof(D9_HWVS_VERTEX),
        D9_USAGE_WRITEONLY, 0ul, D9_POOL_DEFAULT, &vb, 0);
    d9_hx("HwvsVbPointsVbHr", (DWORD)hr);
    if (vb == 0 ||
        ((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(vb, 0u, 0u, (void **)&v,
                                              0ul) != 0 || v == 0) {
        d9_release(vb);
        d9_line("HwvsVbPoints", "NO-BUFFER");
        return;
    }
    for (n = 0u; n < D9_LONG_POINTS + D9_LONG_POINTS_FIRST; ++n) {
        v[n].x = 4.0f;
        v[n].y = 4.0f;
        v[n].z = 0.5f;
        v[n].color = 0xffff0000ul;
    }
    for (n = 0u; n < 4u; ++n) {
        v[D9_LONG_POINTS_FIRST + at[n]].x =
            (float)(long)xs[n] / 512.0f - 1.0f;
        v[D9_LONG_POINTS_FIRST + at[n]].y = 0.0f;
        v[D9_LONG_POINTS_FIRST + at[n]].color = 0xff00ff00ul;
    }
    ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);

    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_POINTSIZE, d9_float_bits(16.0f));
    ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
        device, 0u, vb, 0u, sizeof(D9_HWVS_VERTEX));
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    QueryPerformanceFrequency(&d9_gt_frequency);
    QueryPerformanceCounter(&start);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (n = 0u; n < D9_LONG_POINTS_DRAWS; ++n) {
        hr = ((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
            device, D9_PT_POINTLIST, D9_LONG_POINTS_FIRST, D9_LONG_POINTS);
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    d9_hx("HwvsVbPointsDrawHr", (DWORD)hr);
    if (d9_read(device, "HwvsVbPoints", 5ul, xs, ys, argb)) {
        QueryPerformanceCounter(&end);
        d9_hx("HwvsVbPointsUs", d9_gt_us(&start, &end));
        d9_hx("HwvsVbPoints0", argb[0]);
        d9_hx("HwvsVbPoints8191", argb[1]);
        d9_hx("HwvsVbPoints8192", argb[2]);
        d9_hx("HwvsVbPointsLast", argb[3]);
        d9_hx("HwvsVbPointsNone", argb[4]);
        d9_line("HwvsVbPoints",
                d9_hwvs_green(argb[0]) && d9_hwvs_green(argb[1]) &&
                        d9_hwvs_green(argb[2]) && d9_hwvs_green(argb[3]) &&
                        d9_hwvs_blue(argb[4])
                    ? "PASS" : "FAIL");
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_POINTSIZE, d9_float_bits(1.0f));
    ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(device, 0u, 0,
                                                             0u, 0u);
    d9_release(vb);
}

/*
 * HwvsVbTl, HwvsVbTlPs: pre-transformed vertices from a dynamic write-only
 * vertex buffer, 2,048 triangles in a 32 x 32 grid of tiles over the whole
 * target, filled and drawn 20 times with a DISCARD lock each, red but for
 * the last, which is green. The driver converts such vertices with the CPU,
 * so this times how fast it can read a buffer it placed; Ps is under a
 * ps_1_1. The Us rows are the 20 rounds and a read of the target.
 * HwvsVbTlFf: the same buffer then drawn three times, a DISCARD lock each,
 * by fixed-function vertex work the GPU does in place: the last is green.
 */
#define D9_TL_GRID   32u
#define D9_TL_ROUNDS 20u
#define D9_TL_VERTICES (D9_TL_GRID * D9_TL_GRID * 6u)

static int d9_hwvs_tl_check(D9_OBJECT *device, const char *key, DWORD *argb)
{
    static const UINT xs[5] = { 4u, 1020u, 512u, 4u, 1020u };
    static const UINT ys[5] = { 4u, 4u, 384u, 764u, 764u };
    UINT n;

    if (!d9_read(device, key, 5ul, xs, ys, argb)) {
        return 0;
    }
    for (n = 0u; n < 5u; ++n) {
        if (!d9_hwvs_green(argb[n])) {
            return 0;
        }
    }
    return 1;
}

static void d9_hwvs_vb_tl(D9_OBJECT *device)
{
    static const DWORD ps11[] = {
        0xffff0101ul,
        0x00000001ul, 0x800f0000ul, 0x90e40000ul,   /* mov r0, v0 */
        0x0000fffful
    };
    static const char *const keys[2] = { "HwvsVbTl", "HwvsVbTlPs" };
    static const char *const times[2] = { "HwvsVbTlUs", "HwvsVbTlPsUs" };
    /* The corners of a tile's two triangles. */
    static const UINT cx[6] = { 0u, 1u, 0u, 1u, 1u, 0u };
    static const UINT cy[6] = { 0u, 0u, 1u, 0u, 1u, 1u };
    static const float fx[6] = { -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f };
    static const float fy[6] = { 1.0f, 1.0f, -1.0f, 1.0f, -1.0f, -1.0f };
    LARGE_INTEGER start;
    LARGE_INTEGER end;
    D9_OBJECT *vb = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[5];
    DWORD failed;
    UINT mode;
    UINT round;
    UINT n;
    int good;

    (void)((d9_create_vb_fn)device->vtbl[DEV9_CREATE_VERTEX_BUFFER])(
        device, D9_TL_VERTICES * sizeof(D9_VERTEX),
        D9_USAGE_WRITEONLY | D9_USAGE_DYNAMIC, 0ul, D9_POOL_DEFAULT, &vb, 0);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps11, &ps);
    if (vb == 0 || ps == 0) {
        d9_release(vb);
        d9_release(ps);
        d9_line("HwvsVbTl", "NO-BUFFER");
        return;
    }
    QueryPerformanceFrequency(&d9_gt_frequency);
    for (mode = 0u; mode < 2u; ++mode) {
        failed = 0ul;
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(
            device, mode != 0u ? ps : 0);
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                                D9_FVF_XYZRHW_DIFFUSE);
        ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
            device, 0u, vb, 0u, sizeof(D9_VERTEX));
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        QueryPerformanceCounter(&start);
        for (round = 0u; round < D9_TL_ROUNDS; ++round) {
            D9_VERTEX *v = 0;

            if (((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(
                    vb, 0u, 0u, (void **)&v, D9_LOCK_DISCARD) != 0 ||
                v == 0) {
                ++failed;
                continue;
            }
            for (n = 0u; n < D9_TL_VERTICES; ++n) {
                UINT tile = n / 6u;

                v[n].x = (float)(long)((tile % D9_TL_GRID + cx[n % 6u]) *
                                       32u);
                v[n].y = (float)(long)((tile / D9_TL_GRID + cy[n % 6u]) *
                                       24u);
                v[n].z = 0.5f;
                v[n].rhw = 1.0f;
                v[n].colour = round + 1u == D9_TL_ROUNDS ? 0xff00ff00ul
                                                         : 0xffff0000ul;
            }
            ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
            if (((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
                    device, D9_PT_TRIANGLELIST, 0u,
                    D9_TL_VERTICES / 3u) != 0) {
                ++failed;
            }
        }
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        good = d9_hwvs_tl_check(device, keys[mode], argb);
        QueryPerformanceCounter(&end);
        d9_hx(times[mode], d9_gt_us(&start, &end));
        d9_line(keys[mode], good && failed == 0ul ? "PASS" : "FAIL");
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZ | D9_FVF_DIFFUSE);
    ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
        device, 0u, vb, 0u, sizeof(D9_HWVS_VERTEX));
    failed = 0ul;
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (round = 0u; round < 3u; ++round) {
        D9_HWVS_VERTEX *v = 0;

        if (((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(
                vb, 0u, 0u, (void **)&v, D9_LOCK_DISCARD) != 0 || v == 0) {
            ++failed;
            continue;
        }
        for (n = 0u; n < 6u; ++n) {
            v[n].x = fx[n];
            v[n].y = fy[n];
            v[n].z = 0.5f;
            v[n].color = round == 2u ? 0xff00ff00ul : 0xffff0000ul;
        }
        ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
        if (((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
                device, D9_PT_TRIANGLELIST, 0u, 2u) != 0) {
            ++failed;
        }
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    good = d9_hwvs_tl_check(device, "HwvsVbTlFf", argb);
    d9_line("HwvsVbTlFf", good && failed == 0ul ? "PASS" : "FAIL");

    ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(device, 0u, 0,
                                                             0u, 0u);
    d9_release(vb);
    d9_release(ps);
}

static void d9_hwvs(D9_OBJECT *d3d, HWND window)
{
    /* D3DVERTEXELEMENT9 as WORDs: POSITION FLOAT3 at 0, COLOR D3DCOLOR
     * (type 4, usage 10) at 12, D3DDECL_END. */
    static const WORD elements[12] = {
        0u, 0u, 2u, 0u,
        0u, 12u, 4u, 10u,
        0xffu, 0u, 17u, 0u
    };
    static const DWORD vs11[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,   /* dcl_position v0 */
        0x0000001ful, 0x8000000aul, 0x900f0001ul,   /* dcl_color v1 */
        0x00000014ul, 0xc00f0000ul, 0x90e40000ul, 0xa0e40000ul, /* m4x4 */
        0x00000001ul, 0xd00f0000ul, 0x90e40001ul,   /* mov oD0, v1 */
        0x0000fffful
    };
    static const DWORD vs11_high[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,   /* dcl_position v0 */
        0x0000001ful, 0x8000000aul, 0x900f0001ul,   /* dcl_color v1 */
        0x00000014ul, 0xc00f0000ul, 0x90e40000ul, 0xa0e4005cul, /* c92 */
        0x00000001ul, 0xd00f0000ul, 0x90e40001ul,   /* mov oD0, v1 */
        0x0000fffful
    };
    static const DWORD ps20[] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0x900f0000ul,
        0x02000001ul, 0x800f0800ul, 0x90e40000ul,
        0x0000fffful
    };
    static const float zero[16] = { 0.0f };
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    static const float half[16] = {
        0.5f, 0.0f, 0.0f, 0.0f,  0.0f, 0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    /* The full quad, clockwise on screen (y up in clip space). */
    static const D9_HWVS_VERTEX quad[6] = {
        { -1.0f,  1.0f, 0.5f, 0xff00ff00ul },
        {  1.0f,  1.0f, 0.5f, 0xff00ff00ul },
        { -1.0f, -1.0f, 0.5f, 0xff00ff00ul },
        {  1.0f,  1.0f, 0.5f, 0xff00ff00ul },
        {  1.0f, -1.0f, 0.5f, 0xff00ff00ul },
        { -1.0f, -1.0f, 0.5f, 0xff00ff00ul }
    };
    /* Counter-clockwise on screen: top-left, bottom-left, top-right. */
    static const D9_HWVS_VERTEX ccw[3] = {
        { -1.0f,  1.0f, 0.5f, 0xff00ff00ul },
        { -1.0f, -1.0f, 0.5f, 0xff00ff00ul },
        {  1.0f,  1.0f, 0.5f, 0xff00ff00ul }
    };
    static const UINT xs[3] = { 512u, 128u, 256u };
    static const UINT ys[3] = { 384u, 384u, 192u };
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *vs_high = 0;
    D9_OBJECT *ps = 0;
    DWORD argb[3];
    HRESULT hr;

    d9_line("Stage", "hwvs-createdevice");
    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_HARDWARE_VP, &present,
        &device);
    d9_hx("HwvsCreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_line("Hwvs", "NO-DEVICE");
        return;
    }
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    d9_hx("HwvsDeclHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, vs11, &vs);
    d9_hx("HwvsVsHr", (DWORD)hr);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps20, &ps);
    d9_hx("HwvsPsHr", (DWORD)hr);
    if (decl == 0 || vs == 0 || ps == 0) {
        d9_release(decl);
        d9_release(vs);
        d9_release(ps);
        d9_release(device);
        d9_line("Hwvs", "NO-SHADER");
        return;
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);

    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    d9_hwvs_draw(device, quad, 2u);
    if (d9_read(device, "HwvsFull", 1ul, xs, ys, argb)) {
        d9_hx("HwvsFullPixel", argb[0]);
        d9_line("HwvsFull", d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
    }

    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, half, 4u);
    d9_hwvs_draw(device, quad, 2u);
    if (d9_read(device, "HwvsScale", 2ul, xs, ys, argb)) {
        d9_hx("HwvsScaleCentre", argb[0]);
        d9_hx("HwvsScaleEdge", argb[1]);
        d9_line("HwvsScale", d9_hwvs_green(argb[0]) && d9_hwvs_blue(argb[1])
                                 ? "PASS" : "FAIL");
    }

    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, vs11_high, &vs_high);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, zero, 4u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 92u, half, 4u);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs_high);
    d9_hwvs_draw(device, quad, 2u);
    if (d9_read(device, "HwvsConst", 2ul, xs, ys, argb)) {
        d9_hx("HwvsConstCentre", argb[0]);
        d9_hx("HwvsConstEdge", argb[1]);
        d9_line("HwvsConst", vs_high != 0 && d9_hwvs_green(argb[0]) &&
                                     d9_hwvs_blue(argb[1])
                                 ? "PASS" : "FAIL");
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    d9_release(vs_high);

    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, identity, 4u);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_CCW);
    d9_hwvs_draw(device, ccw, 1u);
    if (d9_read(device, "HwvsCullCcw", 3ul, xs, ys, argb)) {
        d9_hx("HwvsCullCcwPixel", argb[2]);
        d9_line("HwvsCullCcw", d9_hwvs_blue(argb[2]) ? "PASS" : "FAIL");
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_CW);
    d9_hwvs_draw(device, ccw, 1u);
    if (d9_read(device, "HwvsCullCw", 3ul, xs, ys, argb)) {
        d9_hx("HwvsCullCwPixel", argb[2]);
        d9_line("HwvsCullCw", d9_hwvs_green(argb[2]) ? "PASS" : "FAIL");
    }
    d9_hwvs_vb_points(device);

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);

    /* HwvsTl: on the same hardware vertex processing device, with no
     * shader, pre-transformed vertices (XYZRHW, DIFFUSE) over the whole
     * target in green, as 3DMark03's loading screen and HUD draw: under
     * the GPU path those frames came out black on the t630 where the
     * software path showed them (docs\decisions\2026-12-21-gcn-hwvp-
     * claim-first-3dmark03.md). HwvsFf: untransformed XYZ and DIFFUSE
     * under fixed function, transforms the identity, lighting off, the
     * same quad in green. */
    {
        static const D9_VERTEX tl[6] = {
            {    0.0f,   0.0f, 0.5f, 1.0f, 0xff00ff00ul },
            { 1024.0f,   0.0f, 0.5f, 1.0f, 0xff00ff00ul },
            {    0.0f, 768.0f, 0.5f, 1.0f, 0xff00ff00ul },
            { 1024.0f,   0.0f, 0.5f, 1.0f, 0xff00ff00ul },
            { 1024.0f, 768.0f, 0.5f, 1.0f, 0xff00ff00ul },
            {    0.0f, 768.0f, 0.5f, 1.0f, 0xff00ff00ul }
        };

        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_CULLMODE, D9_CULL_NONE);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_LIGHTING, 0ul);
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
            device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, D9_BLUE,
                                                1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, tl, sizeof(D9_VERTEX));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (d9_read(device, "HwvsTl", 1ul, xs, ys, argb)) {
            d9_hx("HwvsTlPixel", argb[0]);
            d9_line("HwvsTl", d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
        }

        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
            device, D9_FVF_XYZ | D9_FVF_DIFFUSE);
        d9_hwvs_draw(device, quad, 2u);
        if (d9_read(device, "HwvsFf", 1ul, xs, ys, argb)) {
            d9_hx("HwvsFfPixel", argb[0]);
            d9_line("HwvsFf", d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
        }
        d9_hwvs_vb_tl(device);
    }

    /* Textured, as the loading screen and HUD are (still black and
     * missing after HwvsFf passed): a green texture on stage 0 under the
     * default stages, no diffuse in the vertex (white). HwvsTlTex
     * pre-transformed (XYZRHW, TEX1); HwvsFfTex untransformed (XYZ,
     * TEX1) under the identity transforms. */
    {
        static const D9_TEX_VERTEX tl[6] = {
            {    0.0f,   0.0f, 0.5f, 1.0f, 0.0f, 0.0f },
            { 1024.0f,   0.0f, 0.5f, 1.0f, 1.0f, 0.0f },
            {    0.0f, 768.0f, 0.5f, 1.0f, 0.0f, 1.0f },
            { 1024.0f,   0.0f, 0.5f, 1.0f, 1.0f, 0.0f },
            { 1024.0f, 768.0f, 0.5f, 1.0f, 1.0f, 1.0f },
            {    0.0f, 768.0f, 0.5f, 1.0f, 0.0f, 1.0f }
        };
        static const float ff[6][5] = {
            { -1.0f,  1.0f, 0.5f, 0.0f, 0.0f },
            {  1.0f,  1.0f, 0.5f, 1.0f, 0.0f },
            { -1.0f, -1.0f, 0.5f, 0.0f, 1.0f },
            {  1.0f,  1.0f, 0.5f, 1.0f, 0.0f },
            {  1.0f, -1.0f, 0.5f, 1.0f, 1.0f },
            { -1.0f, -1.0f, 0.5f, 0.0f, 1.0f }
        };
        D9_OBJECT *green = d9_texture(device, 0xff00ff00ul,
                                      "HwvsTexCreateHr");

        if (green == 0) {
            d9_line("HwvsTlTex", "NO-TEXTURE");
        } else {
            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u,
                                                                green);
            ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
                device, D9_FVF_XYZRHW | D9_FVF_TEX1);
            ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                    D9_CLEAR_TARGET, D9_BLUE,
                                                    1.0f, 0ul);
            ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLELIST, 2u, tl, sizeof(D9_TEX_VERTEX));
            ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
            if (d9_read(device, "HwvsTlTex", 1ul, xs, ys, argb)) {
                d9_hx("HwvsTlTexPixel", argb[0]);
                d9_line("HwvsTlTex",
                        d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
            }

            ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
                device, D9_FVF_XYZ | D9_FVF_TEX1);
            ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                    D9_CLEAR_TARGET, D9_BLUE,
                                                    1.0f, 0ul);
            ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLELIST, 2u, ff, sizeof(ff[0]));
            ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
            if (d9_read(device, "HwvsFfTex", 1ul, xs, ys, argb)) {
                d9_hx("HwvsFfTexPixel", argb[0]);
                d9_line("HwvsFfTex",
                        d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
            }
            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u,
                                                                0);
            d9_release(green);
        }

        /* 3DMark03's loading picture: 1024 x 1024, X8R8G8B8, one level,
         * under SELECTARG1(TEXTURE) (the V9XD9TR trace, 2026-12-22). The
         * same in A8R8G8B8 tells format from size. */
        {
            static const DWORD formats[2] = { D9_FMT_X8R8G8B8,
                                              D9_FMT_A8R8G8B8 };
            static const char *const keys[2] = { "HwvsFfTexX8k",
                                                 "HwvsFfTexA8k" };
            UINT f;

            ((d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE])(
                device, 0ul, 1ul, 2ul);     /* COLOROP SELECTARG1 */
            ((d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE])(
                device, 0ul, 4ul, 2ul);     /* ALPHAOP SELECTARG1 */
            for (f = 0u; f < 2u; ++f) {
                D9_OBJECT *big = 0;
                D9_LOCKED locked;
                HRESULT hr2;
                UINT x;
                UINT y;

                hr2 = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
                    device, 1024u, 1024u, 1u, 0ul, formats[f],
                    D9_POOL_MANAGED, &big, 0);
                if (hr2 != 0 || big == 0) {
                    d9_line(keys[f], "NO-TEXTURE");
                    continue;
                }
                d9_zero(&locked, sizeof(locked));
                hr2 = ((d9_tex_lock_fn)big->vtbl[TEX9_LOCK_RECT])(
                    big, 0u, &locked, 0, 0ul);
                if (hr2 == 0 && locked.bits != 0) {
                    for (y = 0u; y < 1024u; ++y) {
                        DWORD *row = (DWORD *)((BYTE *)locked.bits +
                                               (INT)y * locked.pitch);

                        for (x = 0u; x < 1024u; ++x) {
                            row[x] = 0xff00ff00ul;
                        }
                    }
                    ((d9_tex_unlock_fn)big->vtbl[TEX9_UNLOCK_RECT])(big, 0u);
                }
                ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device,
                                                                    0u, big);
                ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
                    device, D9_FVF_XYZ | D9_FVF_TEX1);
                ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                        D9_CLEAR_TARGET,
                                                        D9_BLUE, 1.0f, 0ul);
                ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
                ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                    device, D9_PT_TRIANGLELIST, 2u, ff, sizeof(ff[0]));
                ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
                if (d9_read(device, keys[f], 1ul, xs, ys, argb)) {
                    char key[32];

                    wsprintfA(key, "%sPixel", keys[f]);
                    d9_hx(key, argb[0]);
                    d9_line(keys[f],
                            d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
                }
                ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device,
                                                                    0u, 0);
                d9_release(big);
            }
        }

        /* As 3DMark03's loading frames draw (the trace): a fan, and an
         * indexed list from a dynamic vertex buffer at base vertex 12,
         * the stream's stride 20 (XYZ, TEX1). Under the green texture,
         * SELECTARG1 as above, CULLMODE CCW as 3DMark sets it (both
         * quads are clockwise on screen). */
        {
            /* Clockwise on screen: top left, top right, bottom right,
             * bottom left. */
            static const float fan[4][5] = {
                { -1.0f,  1.0f, 0.5f, 0.0f, 0.0f },
                {  1.0f,  1.0f, 0.5f, 1.0f, 0.0f },
                {  1.0f, -1.0f, 0.5f, 1.0f, 1.0f },
                { -1.0f, -1.0f, 0.5f, 0.0f, 1.0f }
            };
            static const WORD indices[6] = { 0u, 1u, 3u, 1u, 2u, 3u };
            D9_OBJECT *tex = d9_texture(device, 0xff00ff00ul,
                                        "HwvsFanTexHr");
            D9_OBJECT *vb = 0;
            D9_OBJECT *ib = 0;
            void *bits = 0;
            HRESULT hr2;

            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u,
                                                                tex);
            ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
                device, D9_FVF_XYZ | D9_FVF_TEX1);
            ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
                device, D9_RS_CULLMODE, D9_CULL_CCW);

            ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                    D9_CLEAR_TARGET, D9_BLUE,
                                                    1.0f, 0ul);
            ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLEFAN, 2u, fan, sizeof(fan[0]));
            ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
            if (d9_read(device, "HwvsFfFan", 1ul, xs, ys, argb)) {
                d9_hx("HwvsFfFanPixel", argb[0]);
                d9_line("HwvsFfFan", d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
            }

            hr2 = ((d9_create_vb_fn)device->vtbl[DEV9_CREATE_VERTEX_BUFFER])(
                device, 16u * 20u, D9_USAGE_WRITEONLY | D9_USAGE_DYNAMIC,
                0ul, D9_POOL_DEFAULT, &vb, 0);
            d9_hx("HwvsVbHr", (DWORD)hr2);
            hr2 = ((d9_create_vb_fn)device->vtbl[DEV9_CREATE_INDEX_BUFFER])(
                device, sizeof(indices), D9_USAGE_WRITEONLY, D9_FMT_INDEX16,
                D9_POOL_MANAGED, &ib, 0);
            d9_hx("HwvsIbHr", (DWORD)hr2);
            if (vb != 0 && ib != 0 &&
                ((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(vb, 0u, 0u, &bits,
                                                      0ul) == 0 &&
                bits != 0) {
                float *v = (float *)bits;
                UINT n;

                for (n = 0u; n < 16u * 5u; ++n) {
                    v[n] = 0.0f;
                }
                for (n = 0u; n < 4u; ++n) {
                    UINT k;

                    for (k = 0u; k < 5u; ++k) {
                        v[(12u + n) * 5u + k] = fan[n][k];
                    }
                }
                ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
                if (((d9_buf_lock_fn)ib->vtbl[BUF9_LOCK])(ib, 0u, 0u, &bits,
                                                          0ul) == 0 &&
                    bits != 0) {
                    WORD *w = (WORD *)bits;

                    for (n = 0u; n < 6u; ++n) {
                        w[n] = indices[n];
                    }
                    ((d9_plain_fn)ib->vtbl[BUF9_UNLOCK])(ib);
                }
                ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
                    device, 0u, vb, 0u, 20u);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_INDICES])(device, ib);
                ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                        D9_CLEAR_TARGET,
                                                        D9_BLUE, 1.0f, 0ul);
                ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
                hr2 = ((d9_draw_indexed_fn)
                           device->vtbl[DEV9_DRAW_INDEXED_PRIMITIVE])(
                    device, D9_PT_TRIANGLELIST, 12, 0u, 4u, 0u, 2u);
                d9_hx("HwvsFfVbIdxDrawHr", (DWORD)hr2);
                ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
                if (d9_read(device, "HwvsFfVbIdx", 1ul, xs, ys, argb)) {
                    d9_hx("HwvsFfVbIdxPixel", argb[0]);
                    d9_line("HwvsFfVbIdx",
                            d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
                }

                /* The fan from the same buffer, as DrawPrimitive. */
                ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                        D9_CLEAR_TARGET,
                                                        D9_BLUE, 1.0f, 0ul);
                ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
                hr2 = ((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
                    device, D9_PT_TRIANGLEFAN, 12u, 2u);
                d9_hx("HwvsFfVbFanDrawHr", (DWORD)hr2);
                ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
                if (d9_read(device, "HwvsFfVbFan", 1ul, xs, ys, argb)) {
                    d9_hx("HwvsFfVbFanPixel", argb[0]);
                    d9_line("HwvsFfVbFan",
                            d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
                }
                /* HwvsFfVbDiscard: the buffer drawn once holding nothing
                 * (every vertex 0), then locked with DISCARD, as a dynamic
                 * buffer is each frame, and the quad written and drawn: a
                 * driver reading the buffer's old memory draws nothing. */
                {
                    float *v = 0;

                    if (((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(
                            vb, 0u, 0u, (void **)&v, D9_LOCK_DISCARD) == 0 &&
                        v != 0) {
                        for (n = 0u; n < 16u * 5u; ++n) {
                            v[n] = 0.0f;
                        }
                        ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
                    }
                    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
                    (void)((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
                        device, D9_PT_TRIANGLEFAN, 12u, 2u);
                    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
                    v = 0;
                    if (((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(
                            vb, 0u, 0u, (void **)&v, D9_LOCK_DISCARD) == 0 &&
                        v != 0) {
                        UINT k;

                        for (n = 0u; n < 16u * 5u; ++n) {
                            v[n] = 0.0f;
                        }
                        for (n = 0u; n < 4u; ++n) {
                            for (k = 0u; k < 5u; ++k) {
                                v[(12u + n) * 5u + k] = fan[n][k];
                            }
                        }
                        ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
                    }
                    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
                        device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
                    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
                    (void)((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
                        device, D9_PT_TRIANGLEFAN, 12u, 2u);
                    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
                    if (d9_read(device, "HwvsFfVbDiscard", 1ul, xs, ys,
                                argb)) {
                        d9_hx("HwvsFfVbDiscardPixel", argb[0]);
                        d9_line("HwvsFfVbDiscard",
                                d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
                    }
                }
                /* HwvsFfOrtho: 3DMark03's loading draw as the trace has
                 * it: a declaration of POSITION FLOAT3 and TEXCOORD0
                 * FLOAT2, vertices in pixels, world and view the
                 * identity, the projection its pixel-to-clip matrix
                 * (rows 1/512 0 0 0, 0 -1/384 0 0, 0 0 1 0, -1 1 0 1),
                 * indexed at base 12. */
                {
                    static const WORD ortho_elements[12] = {
                        0u, 0u, 2u, 0u,
                        0u, 12u, 1u, 5u,
                        0xffu, 0u, 17u, 0u
                    };
                    static const float pixels[4][5] = {
                        {    0.0f,   0.0f, 0.5f, 0.0f, 0.0f },
                        { 1024.0f,   0.0f, 0.5f, 1.0f, 0.0f },
                        { 1024.0f, 768.0f, 0.5f, 1.0f, 1.0f },
                        {    0.0f, 768.0f, 0.5f, 0.0f, 1.0f }
                    };
                    static const float projection[16] = {
                        1.0f / 512.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, -1.0f / 384.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 1.0f, 0.0f,
                        -1.0f, 1.0f, 0.0f, 1.0f
                    };
                    static const float identity4[16] = {
                        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
                    };
                    D9_OBJECT *odecl = 0;
                    float *v = 0;

                    ((d9_create_ps_fn)device->vtbl[
                        DEV9_CREATE_VERTEX_DECLARATION])(
                        device, (const DWORD *)ortho_elements, &odecl);
                    if (((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(
                            vb, 0u, 0u, (void **)&v, D9_LOCK_DISCARD) == 0 &&
                        v != 0) {
                        UINT k;

                        for (n = 0u; n < 16u * 5u; ++n) {
                            v[n] = 0.0f;
                        }
                        for (n = 0u; n < 4u; ++n) {
                            for (k = 0u; k < 5u; ++k) {
                                v[(12u + n) * 5u + k] = pixels[n][k];
                            }
                        }
                        ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
                    }
                    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
                        device, 256ul, identity4);
                    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
                        device, 2ul, identity4);
                    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
                        device, 3ul, projection);
                    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(
                        device, odecl);
                    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
                        device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
                    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
                    (void)((d9_draw_indexed_fn)
                               device->vtbl[DEV9_DRAW_INDEXED_PRIMITIVE])(
                        device, D9_PT_TRIANGLELIST, 12, 0u, 4u, 0u, 2u);
                    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
                    if (d9_read(device, "HwvsFfOrtho", 1ul, xs, ys, argb)) {
                        d9_hx("HwvsFfOrthoPixel", argb[0]);
                        d9_line("HwvsFfOrtho",
                                d9_hwvs_green(argb[0]) ? "PASS" : "FAIL");
                    }
                    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
                        device, 3ul, identity4);
                    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(
                        device, 0);
                    d9_release(odecl);
                }
                ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
                    device, 0u, 0, 0u, 0u);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_INDICES])(device, 0);
            } else {
                d9_line("HwvsFfVbIdx", "NO-BUFFER");
            }
            ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
                device, D9_RS_CULLMODE, D9_CULL_NONE);
            ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u,
                                                                0);
            d9_release(vb);
            d9_release(ib);
            d9_release(tex);
        }
    }

    d9_release(decl);
    d9_release(vs);
    d9_release(ps);
    d9_release(device);
    d9_line("Hwvs", "DONE");
}

/*
 * "/lost": draws that go missing. V9XD9's Sampler9PsAniso once read its
 * clear colour on the Oland, its draw not there, and passed in every run
 * after (docs\decisions\2026-12-24-oland-hardware-vertex-processing.md),
 * so this counts instead of asking once:
 *   LostOne   clear blue, one small quad with DrawPrimitiveUP, read a
 *             pixel of it, D9_LOST_ONE times: a V9XD9 row's own pattern;
 *   LostGrid  12,288 quads of 8 x 8, a DrawPrimitiveUP each, and the
 *             whole target read once, D9_LOST_GRIDS times: draws following
 *             each other through one vertex buffer while the GPU runs.
 * Each on a software and a hardware vertex processing device (Sw, Hw), the
 * vertices pre-transformed. The colour changes every pass, so an earlier
 * pass's pixel counts as wrong, not as drawn. Missing: still the clear
 * colour. The first miss's number is kept, to show whether they repeat.
 */
#define D9_LOST_ONE    2000u
#define D9_LOST_GRIDS  6u
#define D9_LOST_COLUMNS 128u
#define D9_LOST_ROWS   96u

static void d9_lost_count(const char *name, const char *what, DWORD value)
{
    char key[40];
    char text[16];

    wsprintfA(key, "%s%s", name, what);
    wsprintfA(text, "%lu", (unsigned long)value);
    d9_line(key, text);
}

/* The back buffer read at columns x rows cells' centres: how many are the
 * clear colour (*missing) and how many neither that nor expected. 0 when
 * it cannot be locked. */
static int d9_lost_read(D9_OBJECT *device, UINT columns, UINT rows,
                        DWORD bytes, int red, DWORD *missing, DWORD *wrong,
                        DWORD *first)
{
    D9_OBJECT *surface = 0;
    D9_LOCKED locked;
    HRESULT hr;
    UINT x;
    UINT y;

    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    if (hr != 0) {
        d9_release(surface);
        return 0;
    }
    for (y = 0u; y < rows; ++y) {
        const BYTE *row = (const BYTE *)locked.bits +
                          (LONG)(y * 8u + 4u) * locked.pitch;

        for (x = 0u; x < columns; ++x) {
            const BYTE *p = row + (x * 8u + 4u) * bytes;
            DWORD value = bytes == 2ul ? *(const WORD *)p
                                       : *(const DWORD *)p & 0xfffffful;
            DWORD blue = bytes == 2ul ? 0x001ful : 0x0000fful;
            DWORD want = bytes == 2ul ? (red ? 0xf800ul : 0x07e0ul)
                                      : (red ? 0xff0000ul : 0x00ff00ul);

            if (value == blue) {
                if (*missing == 0ul) {
                    *first = y * columns + x;
                }
                ++*missing;
            } else if (value != want) {
                ++*wrong;
            }
        }
    }
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    return 1;
}

static void d9_lost_draw(D9_OBJECT *device, UINT column, UINT row, int red)
{
    D9_GT_VERTEX v[4];
    float x = (float)(column * 8u) - 0.5f;
    float y = (float)(row * 8u) - 0.5f;
    UINT i;

    d9_gt_quad(v, x, y, x + 8.0f, y + 8.0f);
    for (i = 0u; i < 4u; ++i) {
        v[i].color = red ? 0xffff0000ul : 0xff00ff00ul;
    }
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLESTRIP_GT, 2u, v, sizeof(D9_GT_VERTEX));
}

static void d9_lost(D9_OBJECT *d3d, HWND window, int hardware, DWORD format)
{
    static const DWORD ps20[] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0x900f0000ul,
        0x02000001ul, 0x800f0800ul, 0x90e40000ul,
        0x0000fffful
    };
    const char *one = hardware ? "LostOneHw" : "LostOneSw";
    const char *grid = hardware ? "LostGridHw" : "LostGridSw";
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *ps = 0;
    DWORD bytes = format == 0x17ul ? 2ul : 4ul;
    DWORD missing = 0ul;
    DWORD wrong = 0ul;
    DWORD first = 0ul;
    DWORD first_pass = 0ul;
    UINT pass;
    UINT x;
    UINT y;
    HRESULT hr;

    d9_zero(&present, sizeof(present));
    present.width = D9_GT_WIDTH;
    present.height = D9_GT_HEIGHT;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window,
        hardware ? D9_CREATE_HARDWARE_VP
                 : D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    if (hr != 0 || device == 0) {
        d9_line(one, "NO-DEVICE");
        return;
    }
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps20, &ps);
    if (ps == 0) {
        d9_line(one, "NO-SHADER");
        d9_release(device);
        return;
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device, D9_FVF_XYZRHW_DIFFUSE);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);

    d9_line("Stage", one);
    for (pass = 0u; pass < D9_LOST_ONE; ++pass) {
        DWORD before = missing;

        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, D9_BLUE,
                                                1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        d9_lost_draw(device, 0u, 0u, (int)(pass & 1u));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (!d9_lost_read(device, 1u, 1u, bytes, (int)(pass & 1u), &missing,
                          &wrong, &first)) {
            break;
        }
        if (before == 0ul && missing != 0ul) {
            first_pass = pass;
        }
    }
    d9_lost_count(one, "Passes", pass);
    d9_lost_count(one, "Missing", missing);
    d9_lost_count(one, "Wrong", wrong);
    d9_lost_count(one, "FirstPass", first_pass);
    d9_line(one, pass == D9_LOST_ONE && missing == 0ul && wrong == 0ul
                     ? "PASS" : "FAIL");

    d9_line("Stage", grid);
    missing = 0ul;
    wrong = 0ul;
    for (pass = 0u; pass < D9_LOST_GRIDS; ++pass) {
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                D9_CLEAR_TARGET, D9_BLUE,
                                                1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        for (y = 0u; y < D9_LOST_ROWS; ++y) {
            for (x = 0u; x < D9_LOST_COLUMNS; ++x) {
                d9_lost_draw(device, x, y, (int)(pass & 1u));
            }
        }
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (!d9_lost_read(device, D9_LOST_COLUMNS, D9_LOST_ROWS, bytes,
                          (int)(pass & 1u), &missing, &wrong, &first)) {
            break;
        }
    }
    d9_lost_count(grid, "Passes", pass);
    d9_lost_count(grid, "Missing", missing);
    d9_lost_count(grid, "Wrong", wrong);
    d9_lost_count(grid, "FirstCell", first);
    d9_line(grid, pass == D9_LOST_GRIDS && missing == 0ul && wrong == 0ul
                      ? "PASS" : "FAIL");

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    d9_release(ps);
    d9_release(device);
}

/*
 * "/hwvs", second half: a green texture under a vs_1_1 or fixed function
 * with no pixel shader, 50 units from the eye, under each kind of fog, the
 * fog colour red. Run on a hardware vertex processing device (Hwvs...) and,
 * as the control, a software one (Swvs...), where the runtime runs the
 * shader and the driver sees transformed vertices.
 *   Plain      no fog: green.
 *   VtxFull    no table mode, the shader's oFog 0: red.
 *   TabNear    linear table 100-200, oFog 0: the table replaces oFog, and
 *              50 is nearer than its start: green. A driver that takes
 *              oFog draws it red, as GTA San Andreas's characters looked
 *              on the Cezanne (docs\issues\2026-12-23-cezanne-gta-sa-
 *              characters-untextured.md).
 *   TabMid     linear table 10-110, no oFog written: 0.6 green.
 *   TabFar     linear table 10-20, oFog 1: red.
 *   TabZ       linear table 0-1, so device z, 0.5: half and half.
 *   TabExp     exponential table, density 0.01: exp(-0.5), 0.607 green.
 *   TabExp2    squared, density 0.02: exp(-1), 0.368 green.
 *   Skin       the position's matrix read as c[a0.x + n] by a D3DCOLOR
 *              blend index, table fog as TabNear: green. UBYTE4 and the
 *              other types of DeclTypes are d9_hwvs_types's.
 *   FfNear, FfMid   TabNear and TabMid under fixed function.
 */
typedef struct d9_fog_vertex {
    float x;
    float y;
    float z;
    float u;
    float v;
    DWORD index;
} D9_FOG_VERTEX;

typedef struct d9_fog_row {
    const char *name;
    UINT shader;            /* 0 fixed function, else d9_hwvs_fog's vs[] */
    DWORD enable;
    DWORD mode;
    float start;
    float end;
    float density;
    float ofog;
    DWORD green;            /* the green expected, of 255; red the rest */
    DWORD vertex_mode;      /* D3DRS_FOGVERTEXMODE */
} D9_FOG_ROW;

#define D9_CREATE_SOFTWARE_VP 0x00000020ul
#define D9_RS_FOG_ENABLE      28ul
#define D9_RS_FOG_COLOR       34ul
#define D9_RS_FOG_TABLEMODE   35ul
#define D9_RS_FOG_START       36ul
#define D9_RS_FOG_END         37ul
#define D9_RS_FOG_DENSITY     38ul
#define D9_RS_FOG_VERTEXMODE  140ul
#define D9_FOG_NEAR_ENOUGH    16l

static DWORD d9_fog_bits(float value)
{
    union {
        float f;
        DWORD d;
    } u;

    u.f = value;
    return u.d;
}

static void d9_hwvs_fog(D9_OBJECT *d3d, HWND window, int hardware)
{
    /* POSITION FLOAT3, TEXCOORD0 FLOAT2; and with BLENDINDICES
     * D3DCOLOR. */
    static const WORD plain_elements[12] = {
        0u, 0u, 2u, 0u,
        0u, 12u, 1u, 5u,
        0xffu, 0u, 17u, 0u
    };
    static const WORD skin_elements[16] = {
        0u, 0u, 2u, 0u,
        0u, 12u, 1u, 5u,
        0u, 20u, 4u, 2u,
        0xffu, 0u, 17u, 0u
    };
    /* dcl_position v0, dcl_texcoord v1; m4x4 oPos, v0, c0; mov oT0, v1;
     * mov oD0, c5; and mov oFog, c6.x. */
    static const DWORD vs_ofog[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x0000001ful, 0x80000005ul, 0x900f0001ul,
        0x00000014ul, 0xc00f0000ul, 0x90e40000ul, 0xa0e40000ul,
        0x00000001ul, 0xe00f0000ul, 0x90e40001ul,
        0x00000001ul, 0xd00f0000ul, 0xa0e40005ul,
        0x00000001ul, 0xc00f0001ul, 0xa0000006ul,
        0x0000fffful
    };
    /* The same with no oFog. */
    static const DWORD vs_none[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x0000001ful, 0x80000005ul, 0x900f0001ul,
        0x00000014ul, 0xc00f0000ul, 0x90e40000ul, 0xa0e40000ul,
        0x00000001ul, 0xe00f0000ul, 0x90e40001ul,
        0x00000001ul, 0xd00f0000ul, 0xa0e40005ul,
        0x0000fffful
    };
    /* dcl_blendindices v2 too; mul r0, v2, c7; mov a0.x, r0.x; four
     * dp4s of v0 and c[a0.x + 8..11]; oFog as the first. The index is
     * the colour's red, 4, scaled back by c7's 255.01: c12-c15. */
    static const DWORD vs_skin[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x0000001ful, 0x80000005ul, 0x900f0001ul,
        0x0000001ful, 0x80000002ul, 0x900f0002ul,
        0x00000005ul, 0x800f0000ul, 0x90e40002ul, 0xa0e40007ul,
        0x00000001ul, 0xb0010000ul, 0x80000000ul,
        0x00000009ul, 0xc0010000ul, 0x90e40000ul, 0xa0e42008ul,
        0x00000009ul, 0xc0020000ul, 0x90e40000ul, 0xa0e42009ul,
        0x00000009ul, 0xc0040000ul, 0x90e40000ul, 0xa0e4200aul,
        0x00000009ul, 0xc0080000ul, 0x90e40000ul, 0xa0e4200bul,
        0x00000001ul, 0xe00f0000ul, 0x90e40001ul,
        0x00000001ul, 0xd00f0000ul, 0xa0e40005ul,
        0x00000001ul, 0xc00f0001ul, 0xa0000006ul,
        0x0000fffful
    };
    static const DWORD *const code[3] = { vs_ofog, vs_none, vs_skin };
    /* x and y by 50, z 25, w 50: the screen-filling quad 50 away, device
     * z 0.5. As the shader's rows, and transposed as a projection. */
    static const float rows[16] = {
        50.0f, 0.0f, 0.0f, 0.0f,  0.0f, 50.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 25.0f,  0.0f, 0.0f, 0.0f, 50.0f
    };
    static const float projection[16] = {
        50.0f, 0.0f, 0.0f, 0.0f,  0.0f, 50.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f,   0.0f, 0.0f, 25.0f, 50.0f
    };
    static const float nothing[16];
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    static const float scale[4] = { 255.01f, 255.01f, 255.01f, 255.01f };
    static const D9_FOG_VERTEX quad[4] = {
        { -1.0f,  1.0f, 0.0f, 0.0f, 0.0f, 0x00040000ul },
        {  1.0f,  1.0f, 0.0f, 1.0f, 0.0f, 0x00040000ul },
        {  1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 0x00040000ul },
        { -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0x00040000ul }
    };
    static const D9_FOG_ROW table[] = {
        { "Plain",   1u, 0ul, 0ul, 0.0f, 1.0f, 1.0f, 0.0f, 255ul, 0ul },
        { "VtxFull", 1u, 1ul, 0ul, 0.0f, 1.0f, 1.0f, 0.0f, 0ul, 0ul },
        { "TabNear", 1u, 1ul, 3ul, 100.0f, 200.0f, 1.0f, 0.0f, 255ul, 0ul },
        { "TabMid",  2u, 1ul, 3ul, 10.0f, 110.0f, 1.0f, 0.0f, 153ul, 0ul },
        { "TabFar",  1u, 1ul, 3ul, 10.0f, 20.0f, 1.0f, 1.0f, 0ul, 0ul },
        { "TabZ",    2u, 1ul, 3ul, 0.0f, 1.0f, 1.0f, 0.0f, 128ul, 0ul },
        { "TabExp",  2u, 1ul, 1ul, 0.0f, 1.0f, 0.01f, 0.0f, 155ul, 0ul },
        { "TabExp2", 2u, 1ul, 2ul, 0.0f, 1.0f, 0.02f, 0.0f, 94ul, 0ul },
        { "Skin",    3u, 1ul, 3ul, 100.0f, 200.0f, 1.0f, 0.0f, 255ul, 0ul },
        { "FfNear",  0u, 1ul, 3ul, 100.0f, 200.0f, 1.0f, 0.0f, 255ul, 0ul },
        { "FfMid",   0u, 1ul, 3ul, 10.0f, 110.0f, 1.0f, 0.0f, 153ul, 0ul },
        { "VmFull",  1u, 1ul, 0ul, 10.0f, 110.0f, 1.0f, 0.0f, 0ul, 3ul },
        { "VmNone",  1u, 1ul, 0ul, 10.0f, 110.0f, 1.0f, 1.0f, 255ul, 3ul },
        { "VmHalf",  1u, 1ul, 0ul, 10.0f, 110.0f, 1.0f, 0.25f, 64ul, 3ul },
        { "VmNoFog", 2u, 1ul, 0ul, 10.0f, 110.0f, 1.0f, 0.0f, 255ul, 3ul },
        { "VmFf",    0u, 1ul, 0ul, -50.0f, 50.0f, 1.0f, 0.0f, 128ul, 3ul }
    };
    static const UINT xs[1] = { 512u };
    static const UINT ys[1] = { 384u };
    const char *prefix = hardware ? "HwvsFog" : "SwvsFog";
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *plain = 0;
    D9_OBJECT *skin = 0;
    D9_OBJECT *vs[3];
    D9_OBJECT *green;
    char key[40];
    HRESULT hr;
    UINT n;

    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window,
        hardware ? D9_CREATE_HARDWARE_VP : D9_CREATE_SOFTWARE_VP, &present,
        &device);
    wsprintfA(key, "%sDeviceHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || device == 0) {
        return;
    }
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)plain_elements, &plain);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)skin_elements, &skin);
    for (n = 0u; n < 3u; ++n) {
        vs[n] = 0;
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
            device, code[n], &vs[n]);
        if (hr != 0) {
            wsprintfA(key, "%sVs%uHr", prefix, n);
            d9_hx(key, (DWORD)hr);
        }
    }
    wsprintfA(key, "%sTexHr", prefix);
    green = d9_texture(device, 0xff00ff00ul, key);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_LIGHTING,
                                                       0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u, green);
    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(device, 3ul,
                                                            projection);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, rows, 4u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 5u, white, 1u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 7u, scale, 1u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 8u, nothing, 4u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 12u, rows, 4u);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_FOG_COLOR, 0x00ff0000ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_FOG_VERTEXMODE, 0ul);

    for (n = 0u; n < sizeof(table) / sizeof(table[0]); ++n) {
        const D9_FOG_ROW *row = &table[n];
        float ofog[4];
        DWORD argb[1];
        LONG red;
        LONG level;

        ofog[0] = row->ofog;
        ofog[1] = row->ofog;
        ofog[2] = row->ofog;
        ofog[3] = row->ofog;
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
            device, 6u, ofog, 1u);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(
            device, row->shader == 3u ? skin : plain);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(
            device, row->shader != 0u ? vs[row->shader - 1u] : 0);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_ENABLE, row->enable);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_TABLEMODE, row->mode);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_VERTEXMODE, row->vertex_mode);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_START, d9_fog_bits(row->start));
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_END, d9_fog_bits(row->end));
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_DENSITY, d9_fog_bits(row->density));
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLEFAN, 2u, quad, sizeof(quad[0]));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        wsprintfA(key, "%s%s", prefix, row->name);
        if (!d9_read(device, key, 1ul, xs, ys, argb)) {
            continue;
        }
        red = (LONG)((argb[0] >> 16) & 0xfful) - (255l - (LONG)row->green);
        level = (LONG)((argb[0] >> 8) & 0xfful) - (LONG)row->green;
        d9_line(key, red <= D9_FOG_NEAR_ENOUGH && red >= -D9_FOG_NEAR_ENOUGH &&
                             level <= D9_FOG_NEAR_ENOUGH &&
                             level >= -D9_FOG_NEAR_ENOUGH &&
                             (argb[0] & 0xfful) <= (DWORD)D9_FOG_NEAR_ENOUGH
                         ? "PASS" : "FAIL");
        wsprintfA(key, "%s%sPixel", prefix, row->name);
        d9_hx(key, argb[0]);
    }

    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    d9_release(green);
    for (n = 0u; n < 3u; ++n) {
        d9_release(vs[n]);
    }
    d9_release(plain);
    d9_release(skin);
    d9_release(device);
}

/*
 * "/hwvs": a vertex shader's oD0, oD1 and oFog written outside 0..1, on a
 * hardware vertex processing device (HwvsRange) and on a software one
 * (SwvsRange), where Direct3D runs the program itself: that second set
 * says what the rule is. The pixel shader draws v# x c0 + c1, so what
 * reaches it unheld shows (3DMark03's Mother Nature adds an oD0 of about
 * -13 to a rock's textures; docs\issues\
 * 2026-12-24-gcn-hwvp-colour-not-clamped.md).
 *   D0P1, D1P1        (3, -3, 0, 1) in oD0, oD1, under a ps_1_1.
 *   D0P2, D1P2        the same under a ps_2_0.
 *   FogOver, FogUnder oFog 3 and -3, towards grey.
 */
typedef struct d9_range_row {
    const char *name;
    UINT shader;            /* d9_hwvs_range's ps[] */
    DWORD fog;
    float ofog;
    float red;              /* the colours' red and green, both of them */
    float green;
    DWORD want;             /* 0x00rrggbb */
} D9_RANGE_ROW;

static void d9_hwvs_range(D9_OBJECT *d3d, HWND window, int hardware)
{
    static const WORD elements[8] = {
        0u, 0u, 2u, 0u,
        0xffu, 0u, 17u, 0u
    };
    /* dcl_position v0; mov oPos, v0; mov oD0, c5; mov oD1, c5;
     * mov oFog, c6.x. */
    static const DWORD vs_code[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x00000001ul, 0xc00f0000ul, 0x90e40000ul,
        0x00000001ul, 0xd00f0000ul, 0xa0e40005ul,
        0x00000001ul, 0xd00f0001ul, 0xa0e40005ul,
        0x00000001ul, 0xc00f0001ul, 0xa0000006ul,
        0x0000fffful
    };
    /* mad r0, v#, c0, c1; under 2.0 a mul and an add (the runtime
     * refused a mad of two constants). */
    static const DWORD ps11_v0[] = {
        0xffff0101ul,
        0x00000004ul, 0x800f0000ul, 0x90e40000ul, 0xa0e40000ul, 0xa0e40001ul,
        0x0000fffful
    };
    static const DWORD ps11_v1[] = {
        0xffff0101ul,
        0x00000004ul, 0x800f0000ul, 0x90e40001ul, 0xa0e40000ul, 0xa0e40001ul,
        0x0000fffful
    };
    static const DWORD ps20_v0[] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0x900f0000ul,
        0x03000005ul, 0x800f0000ul, 0x90e40000ul, 0xa0e40000ul,
        0x03000002ul, 0x800f0000ul, 0x80e40000ul, 0xa0e40001ul,
        0x02000001ul, 0x800f0800ul, 0x80e40000ul,
        0x0000fffful
    };
    static const DWORD ps20_v1[] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0x900f0001ul,
        0x03000005ul, 0x800f0000ul, 0x90e40001ul, 0xa0e40000ul,
        0x03000002ul, 0x800f0000ul, 0x80e40000ul, 0xa0e40001ul,
        0x02000001ul, 0x800f0800ul, 0x80e40000ul,
        0x0000fffful
    };
    static const DWORD *const code[4] = { ps11_v0, ps11_v1, ps20_v0,
                                          ps20_v1 };
    static const float ps_c[8] = { 0.25f, 1.0f, 0.0f, 0.0f,
                                   0.0f, 1.0f, 0.0f, 1.0f };
    static const float quad[12] = {
        -1.0f,  1.0f, 0.5f,   1.0f,  1.0f, 0.5f,
         1.0f, -1.0f, 0.5f,  -1.0f, -1.0f, 0.5f
    };
    /* Held: red a quarter of 1, green 0 + 1. Not held: red three
     * quarters, green 1 - 3. */
    static const D9_RANGE_ROW table[] = {
        { "D0P1", 0u, 0ul, 1.0f, 3.0f, -3.0f, 0x0040ff00ul },
        { "D1P1", 1u, 0ul, 1.0f, 3.0f, -3.0f, 0x0040ff00ul },
        { "D0P2", 2u, 0ul, 1.0f, 3.0f, -3.0f, 0x0040ff00ul },
        { "D1P2", 3u, 0ul, 1.0f, 3.0f, -3.0f, 0x0040ff00ul },
        { "FogOver", 0u, 1ul, 3.0f, 1.0f, 0.0f, 0x0040ff00ul },
        { "FogUnder", 0u, 1ul, -3.0f, 1.0f, 0.0f, 0x00808080ul }
    };
    static const UINT xs[1] = { 512u };
    static const UINT ys[1] = { 384u };
    const char *prefix = hardware ? "HwvsRange" : "SwvsRange";
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps[4];
    char key[40];
    HRESULT hr;
    UINT n;

    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window,
        hardware ? D9_CREATE_HARDWARE_VP : D9_CREATE_SOFTWARE_VP, &present,
        &device);
    wsprintfA(key, "%sDeviceHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || device == 0) {
        return;
    }
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, vs_code, &vs);
    wsprintfA(key, "%sVsHr", prefix);
    d9_hx(key, (DWORD)hr);
    for (n = 0u; n < 4u; ++n) {
        ps[n] = 0;
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, code[n], &ps[n]);
        if (hr != 0) {
            wsprintfA(key, "%sPs%uHr", prefix, n);
            d9_hx(key, (DWORD)hr);
        }
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_FOG_COLOR, 0x00808080ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_FOG_TABLEMODE, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_FOG_VERTEXMODE, 0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, decl);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
        device, 0u, ps_c, 2u);

    for (n = 0u; n < sizeof(table) / sizeof(table[0]); ++n) {
        const D9_RANGE_ROW *row = &table[n];
        float vs_c[8];
        DWORD argb[1];
        DWORD shift;
        int pass = 1;

        vs_c[0] = row->red;
        vs_c[1] = row->green;
        vs_c[2] = 0.0f;
        vs_c[3] = 1.0f;
        vs_c[4] = row->ofog;
        vs_c[5] = row->ofog;
        vs_c[6] = row->ofog;
        vs_c[7] = row->ofog;
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
            device, 5u, vs_c, 2u);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                            ps[row->shader]);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOG_ENABLE, row->fog);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLEFAN, 2u, quad, 3u * sizeof(quad[0]));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        wsprintfA(key, "%s%s", prefix, row->name);
        if (!d9_read(device, key, 1ul, xs, ys, argb)) {
            continue;
        }
        for (shift = 0ul; shift < 24ul; shift += 8ul) {
            LONG off = (LONG)((argb[0] >> shift) & 0xfful) -
                       (LONG)((row->want >> shift) & 0xfful);

            if (off > D9_FOG_NEAR_ENOUGH || off < -D9_FOG_NEAR_ENOUGH) {
                pass = 0;
            }
        }
        d9_line(key, pass ? "PASS" : "FAIL");
        wsprintfA(key, "%s%sPixel", prefix, row->name);
        d9_hx(key, argb[0]);
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    for (n = 0u; n < 4u; ++n) {
        d9_release(ps[n]);
    }
    d9_release(vs);
    d9_release(decl);
    d9_release(device);
}

/*
 * "/hwvs": the vertex types a driver has to name in DeclTypes, each as a
 * texture coordinate whose four numbers a vs_1_1 scales into a colour.
 * Hitman: Blood Money makes a declaration with a UBYTE4; refused, it drew with
 * none and d3d9.dll faulted (docs\issues\2027-01-01-blood-money-quits-no-
 * l8.md). Red is from a negative number where the type has a sign, and blue
 * is 0 where it has two numbers only. A declaration that is refused fails.
 */
typedef struct d9_type_row {
    const char *name;
    WORD type;              /* D3DDECLTYPE */
    DWORD data[2];
    float red;              /* what the first number is scaled by */
    float rest;
    DWORD want;
} D9_TYPE_ROW;

typedef struct d9_type_vertex {
    float x;
    float y;
    float z;
    DWORD data[2];
} D9_TYPE_VERTEX;

#define D9_TYPE_NEAR_ENOUGH 3l

static void d9_hwvs_types(D9_OBJECT *d3d, HWND window)
{
    /* dcl_position v0; dcl_texcoord v1; mov oPos, v0; mul oD0, v1, c5. */
    static const DWORD vs_code[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x0000001ful, 0x80000005ul, 0x900f0001ul,
        0x00000001ul, 0xc00f0000ul, 0x90e40000ul,
        0x00000005ul, 0xd00f0000ul, 0x90e40001ul, 0xa0e40005ul,
        0x0000fffful
    };
    /* mov r0, v0. */
    static const DWORD ps_code[] = {
        0xffff0101ul, 0x00000001ul, 0x800f0000ul, 0x90e40000ul, 0x0000fffful
    };
    static const D9_TYPE_ROW table[] = {
        { "Ubyte4", 5u, { 0xff208040ul, 0ul }, 1.0f / 255.0f, 1.0f / 255.0f,
          0x00408020ul },
        { "Short2", 6u, { 0x0080ffc0ul, 0ul }, -1.0f / 255.0f,
          1.0f / 255.0f, 0x00408000ul },
        { "Short4", 7u, { 0x0080ffc0ul, 0x00010020ul }, -1.0f / 255.0f,
          1.0f / 255.0f, 0x00408020ul },
        { "Ubyte4n", 8u, { 0xff208040ul, 0ul }, 1.0f, 1.0f, 0x00408020ul },
        { "Short2n", 9u, { 0x4040dfe0ul, 0ul }, -1.0f, 1.0f, 0x00408000ul },
        { "Short4n", 10u, { 0x4040dfe0ul, 0x7fff1010ul }, -1.0f, 1.0f,
          0x00408020ul },
        { "Ushort2n", 11u, { 0x80804040ul, 0ul }, 1.0f, 1.0f, 0x00408000ul },
        { "Ushort4n", 12u, { 0x80804040ul, 0xffff2020ul }, 1.0f, 1.0f,
          0x00408020ul },
        { "Float16x2", 15u, { 0x3800b400ul, 0ul }, -1.0f, 1.0f,
          0x00408000ul },
        { "Float16x4", 16u, { 0x3800b400ul, 0x3c003000ul }, -1.0f, 1.0f,
          0x00408020ul }
    };
    static const float corner[8] = { -1.0f, 1.0f, 1.0f, 1.0f,
                                     1.0f, -1.0f, -1.0f, -1.0f };
    static const UINT xs[1] = { 512u };
    static const UINT ys[1] = { 384u };
    WORD elements[12] = {
        0u, 0u, 2u, 0u,
        0u, 12u, 0u, 5u,
        0xffu, 0u, 17u, 0u
    };
    D9_TYPE_VERTEX quad[4];
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    char key[40];
    HRESULT hr;
    UINT n;
    UINT i;

    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_HARDWARE_VP, &present,
        &device);
    d9_hx("HwvsTypesDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        return;
    }
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, vs_code, &vs);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps_code, &ps);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);

    for (n = 0u; n < sizeof(table) / sizeof(table[0]); ++n) {
        const D9_TYPE_ROW *row = &table[n];
        D9_OBJECT *decl = 0;
        float scale[4];
        DWORD argb[1];
        DWORD shift;
        int pass = 1;

        elements[6] = row->type;
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
            device, (const DWORD *)elements, &decl);
        if (hr != 0 || decl == 0) {
            wsprintfA(key, "HwvsTypes%sHr", row->name);
            d9_hx(key, (DWORD)hr);
            wsprintfA(key, "HwvsTypes%s", row->name);
            d9_line(key, "FAIL");
            continue;
        }
        for (i = 0u; i < 4u; ++i) {
            quad[i].x = corner[2u * i];
            quad[i].y = corner[2u * i + 1u];
            quad[i].z = 0.5f;
            quad[i].data[0] = row->data[0];
            quad[i].data[1] = row->data[1];
        }
        scale[0] = row->red;
        scale[1] = row->rest;
        scale[2] = row->rest;
        scale[3] = row->rest;
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
            device, 5u, scale, 1u);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device,
                                                                  decl);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, D9_BLUE, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLEFAN, 2u, quad, sizeof(quad[0]));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        wsprintfA(key, "HwvsTypes%s", row->name);
        if (!d9_read(device, key, 1ul, xs, ys, argb)) {
            pass = 0;
            argb[0] = 0ul;
        }
        for (shift = 0ul; shift < 24ul; shift += 8ul) {
            LONG off = (LONG)((argb[0] >> shift) & 0xfful) -
                       (LONG)((row->want >> shift) & 0xfful);

            if (off > D9_TYPE_NEAR_ENOUGH || off < -D9_TYPE_NEAR_ENOUGH) {
                pass = 0;
            }
        }
        d9_line(key, pass ? "PASS" : "FAIL");
        wsprintfA(key, "HwvsTypes%sPixel", row->name);
        d9_hx(key, argb[0]);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
        d9_release(decl);
    }

    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    d9_release(ps);
    d9_release(vs);
    d9_release(device);
}

/*
 * "/hwvs", third part: a texture drawn into and sampled at once, 64 times
 * a frame, as GTA San Andreas makes a character's shadow (a 128x128
 * target, then quads reading it; docs\issues\2026-12-23-cezanne-gta-sa-
 * shadows-squares.md). Each pass covers the target D9_RTT_LAYERS deep in
 * one draw under a 64-instruction ps_2_0, green and red by turns, and the
 * next draw copies it to a tile of the back buffer with nothing between
 * the two that waits for the GPU. A copy that reads before the pass is
 * finished shows the pass before it, the other colour.
 *   RttVs   the target drawn under a vs_1_1.
 *   RttTl   the same quads pre-transformed, the CPU path.
 * Wrong counts the points that hold another colour, of two a tile.
 */
#define D9_RTT_SIDE   128u
#define D9_RTT_TILE   64u
#define D9_RTT_ACROSS 8u
#define D9_RTT_TILES  64u
#define D9_RTT_LAYERS 256u

static void d9_hwvs_rtt_case(D9_OBJECT *device, const char *key,
                             D9_OBJECT *level, D9_OBJECT *back,
                             D9_OBJECT *texture, D9_OBJECT *decl,
                             D9_OBJECT *vs, D9_OBJECT *ps)
{
    static const float corners[6][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
        { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f }
    };
    static const float green[12] = {
        0.0f, 1.0f, 0.0f, 1.0f,  1.0f, 1.0f, 1.0f, 1.0f,
        0.0f, 0.0f, 0.0f, 0.0f
    };
    static const float red[12] = {
        1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f, 1.0f, 1.0f,
        0.0f, 0.0f, 0.0f, 0.0f
    };
    static D9_HWVS_VERTEX clip[6u * D9_RTT_LAYERS];
    static D9_VERTEX flat[6u * D9_RTT_LAYERS];
    static UINT xs[2u * D9_RTT_TILES];
    static UINT ys[2u * D9_RTT_TILES];
    static DWORD argb[2u * D9_RTT_TILES];
    D9_TEX_VERTEX copy[6];
    char text[40];
    DWORD wrong = 0ul;
    UINT tile;
    UINT i;

    for (i = 0u; i < 6u * D9_RTT_LAYERS; ++i) {
        clip[i].x = corners[i % 6u][0] * 2.0f - 1.0f;
        clip[i].y = 1.0f - corners[i % 6u][1] * 2.0f;
        clip[i].z = 0.5f;
        clip[i].color = 0xfffffffful;
        d9_vertex(&flat[i], corners[i % 6u][0] * (float)D9_RTT_SIDE - 0.5f,
                  corners[i % 6u][1] * (float)D9_RTT_SIDE - 0.5f,
                  0xfffffffful);
    }
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (tile = 0u; tile < D9_RTT_TILES; ++tile) {
        float left = (float)((tile % D9_RTT_ACROSS) * D9_RTT_TILE) - 0.5f;
        float top = (float)((tile / D9_RTT_ACROSS) * D9_RTT_TILE) - 0.5f;

        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
        ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(device, 0ul,
                                                                 level);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 0u, (tile & 1u) != 0u ? red : green, 3u);
        if (vs != 0) {
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device,
                                                                      decl);
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLELIST, 2u * D9_RTT_LAYERS, clip,
                sizeof(D9_HWVS_VERTEX));
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
        } else {
            ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
                device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
            ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                device, D9_PT_TRIANGLELIST, 2u * D9_RTT_LAYERS, flat,
                sizeof(D9_VERTEX));
        }

        for (i = 0u; i < 6u; ++i) {
            copy[i].x = left + corners[i][0] * (float)D9_RTT_TILE;
            copy[i].y = top + corners[i][1] * (float)D9_RTT_TILE;
            copy[i].z = 0.5f;
            copy[i].rhw = 1.0f;
            copy[i].u = corners[i][0];
            copy[i].v = corners[i][1];
        }
        ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(device, 0ul,
                                                                 back);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                            texture);
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
            device, D9_FVF_XYZRHW | D9_FVF_TEX1);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, copy, sizeof(D9_TEX_VERTEX));

        xs[2u * tile] = (tile % D9_RTT_ACROSS) * D9_RTT_TILE + 8u;
        ys[2u * tile] = (tile / D9_RTT_ACROSS) * D9_RTT_TILE + 8u;
        xs[2u * tile + 1u] = xs[2u * tile] + 48u;
        ys[2u * tile + 1u] = ys[2u * tile] + 48u;
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);

    if (!d9_read(device, key, 2ul * D9_RTT_TILES, xs, ys, argb)) {
        d9_line(key, "NO-READ");
        return;
    }
    for (i = 0u; i < 2u * D9_RTT_TILES; ++i) {
        if (!d9_matches(argb[i], ((i / 2u) & 1u) != 0u ? 0xffff0000ul
                                                       : 0xff00ff00ul)) {
            ++wrong;
        }
    }
    wsprintfA(text, "%sWrong", key);
    d9_hx(text, wrong);
    d9_line(key, wrong == 0ul ? "PASS" : "FAIL");
}

static void d9_hwvs_rtt(D9_OBJECT *d3d, HWND window)
{
    static const WORD elements[12] = {
        0u, 0u, 2u, 0u,
        0u, 12u, 4u, 10u,
        0xffu, 0u, 17u, 0u
    };
    /* dcl_position v0; mov oPos, v0 (its w reads 1). */
    static const DWORD vs11[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x00000001ul, 0xc00f0000ul, 0x90e40000ul,
        0x0000fffful
    };
    /* /gputime's: mov r0, c0; mov r1, c2; 61 x mad r0, r0, c1, r1;
     * mov oC0, r0. With c1 one and c2 zero it writes c0. */
    static DWORD ps_long[1u + 6u + 5u * D9_GT_MADS + 3u + 1u];
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    D9_OBJECT *texture = 0;
    D9_OBJECT *level = 0;
    D9_OBJECT *back = 0;
    UINT at = 0u;
    UINT i;
    HRESULT hr;

    ps_long[at++] = 0xffff0200ul;
    ps_long[at++] = 0x02000001ul;
    ps_long[at++] = 0x800f0000ul;
    ps_long[at++] = 0xa0e40000ul;
    ps_long[at++] = 0x02000001ul;
    ps_long[at++] = 0x800f0001ul;
    ps_long[at++] = 0xa0e40002ul;
    for (i = 0u; i < D9_GT_MADS; ++i) {
        ps_long[at++] = 0x04000004ul;
        ps_long[at++] = 0x800f0000ul;
        ps_long[at++] = 0x80e40000ul;
        ps_long[at++] = 0xa0e40001ul;
        ps_long[at++] = 0x80e40001ul;
    }
    ps_long[at++] = 0x02000001ul;
    ps_long[at++] = 0x800f0800ul;
    ps_long[at++] = 0x80e40000ul;
    ps_long[at++] = 0x0000fffful;

    d9_line("Stage", "hwvs-rtt");
    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_HARDWARE_VP, &present,
        &device);
    d9_hx("RttDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        return;
    }
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, vs11, &vs);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps_long, &ps);
    (void)((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_RTT_SIDE, D9_RTT_SIDE, 1u, D9_USAGE_RENDERTARGET,
        D9_FMT_X8R8G8B8, D9_POOL_DEFAULT, &texture, 0);
    if (texture == 0) {
        /* A 16-bit desktop takes no 32-bit target. */
        (void)((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, D9_RTT_SIDE, D9_RTT_SIDE, 1u, D9_USAGE_RENDERTARGET,
            D9_FMT_R5G6B5, D9_POOL_DEFAULT, &texture, 0);
    }
    (void)((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, 0ul, &back);
    if (texture != 0) {
        (void)((d9_surface_level_fn)texture->vtbl[TEX9_GET_SURFACE_LEVEL])(
            texture, 0u, &level);
    }
    if (decl != 0 && vs != 0 && ps != 0 && level != 0 && back != 0) {
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ZENABLE, 0ul);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_CULLMODE, D9_CULL_NONE);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_LIGHTING, 0ul);
        d9_hwvs_rtt_case(device, "RttVs", level, back, texture, decl, vs,
                         ps);
        d9_hwvs_rtt_case(device, "RttTl", level, back, texture, decl, 0,
                         ps);
    } else {
        d9_line("Rtt", "NO-OBJECTS");
        d9_hx("RttMissing", (decl == 0 ? 1ul : 0ul) | (vs == 0 ? 2ul : 0ul) |
                                (ps == 0 ? 4ul : 0ul) |
                                (texture == 0 ? 8ul : 0ul) |
                                (level == 0 ? 16ul : 0ul) |
                                (back == 0 ? 32ul : 0ul));
    }
    d9_release(level);
    d9_release(back);
    d9_release(texture);
    d9_release(ps);
    d9_release(vs);
    d9_release(decl);
    d9_release(device);
}

/*
 * "/hwvs", fourth part: a character's shadow as GTA San Andreas makes one,
 * step by step from the Cezanne's draw log (docs\issues\2026-12-23-
 * cezanne-gta-sa-shadows-squares.md): a 128x128 target cleared white; the
 * body drawn black by the game's own four-bone vs_2_0, indexed from
 * buffers; the target inverted in place; copied to a 64x64 one and back
 * and forth between two, six times; multiplied by a texture black at its
 * rim; a black line around the edge; and the result laid over grey under
 * fixed function, one less the source's colour, its coordinates running
 * past the texture and clamped, which is what the black edge is for.
 *   Body    the first target: white in the body, black outside.
 *   Small   the last: white in the middle, black in the corner.
 *   Ground  black in the middle, the grey untouched past the edge.
 * Each word's digit pairs count the frames, of D9_SHADOW_FRAMES, whose
 * point was wrong: inside, then outside.
 */
#define D9_SHADOW_FRAMES 8u
#define D9_SHADOW_BIG    128u
#define D9_SHADOW_SMALL  64u
#define D9_BLEND_SRCCOLOR    3ul
#define D9_BLEND_INVSRCCOLOR 4ul
#define D9_BLEND_INVDESTCOLOR 10ul
#define D9_PT_LINESTRIP_SHADOW 3ul
#define D9_SHADOW_GREY 0xff808080ul

typedef struct d9_body_vertex {
    float x;
    float y;
    float z;
    DWORD weights;
    short bones[4];
    float u;
    float v;
} D9_BODY_VERTEX;

typedef struct d9_quad_vertex {
    float x;
    float y;
    float z;
    float rhw;
    DWORD colour;
    float u;
    float v;
} D9_QUAD_VERTEX;

typedef struct d9_ground_vertex {
    float x;
    float y;
    float z;
    DWORD colour;
    float u;
    float v;
} D9_GROUND_VERTEX;

static void d9_shadow_target(D9_OBJECT *device, D9_OBJECT *level)
{
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    ((d9_set_target_fn)device->vtbl[DEV9_SET_RENDER_TARGET])(device, 0ul,
                                                             level);
}

/* A strip over the square at (x, y), side pixels, texture whole. */
static void d9_shadow_quad(D9_OBJECT *device, D9_OBJECT *texture, float x,
                           float y, float side, DWORD src, DWORD dst)
{
    D9_QUAD_VERTEX v[4];
    UINT i;

    for (i = 0u; i < 4u; ++i) {
        v[i].x = x + ((i & 1u) != 0u ? side : 0.0f);
        v[i].y = y + ((i & 2u) != 0u ? side : 0.0f);
        v[i].z = 0.0f;
        v[i].rhw = 1.0f;
        v[i].colour = 0xfffffffful;
        v[i].u = (i & 1u) != 0u ? 1.0f : 0.0f;
        v[i].v = (i & 2u) != 0u ? 1.0f : 0.0f;
    }
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_ALPHABLENDENABLE, 1ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_SRCBLEND, src);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device,
                                                       D9_RS_DESTBLEND, dst);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                        texture);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE | D9_FVF_TEX1);
    ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLESTRIP_GT, 2u, v, sizeof(v[0]));
}

static void d9_hwvs_shadow(D9_OBJECT *d3d, HWND window, int hardware)
{
    static const WORD elements[24] = {
        0u, 0u, 2u, 0u,         /* POSITION FLOAT3 */
        0u, 12u, 4u, 1u,        /* BLENDWEIGHT D3DCOLOR */
        0u, 16u, 7u, 2u,        /* BLENDINDICES SHORT4 */
        0u, 24u, 1u, 5u,        /* TEXCOORD FLOAT2 */
        0xffu, 0u, 17u, 0u,
        0u, 0u, 0u, 0u
    };
    /* The game's, serial 216287 of cezanne-boot309-gta-V9XVSLOG.BIN. */
    static const DWORD skin[] = {
        0xfffe0200ul,
        0x0200001ful, 0x80000000ul, 0x900f0000ul,
        0x0200001ful, 0x80000001ul, 0x900f0001ul,
        0x0200001ful, 0x80000002ul, 0x900f0002ul,
        0x0200001ful, 0x80000005ul, 0x900f0005ul,
        0x0200002eul, 0xb00f0000ul, 0x90e40002ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0000000ul,
        0x03000005ul, 0x80070003ul, 0x90000001ul, 0x80a40005ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0550000ul,
        0x04000004ul, 0x80070003ul, 0x90550001ul, 0x80a40005ul, 0x80a40003ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0aa0000ul,
        0x04000004ul, 0x80070003ul, 0x90aa0001ul, 0x80a40005ul, 0x80a40003ul,
        0x04000015ul, 0x80070005ul, 0x90e40000ul, 0xa0e42005ul, 0xb0ff0000ul,
        0x04000004ul, 0x80070003ul, 0x90ff0001ul, 0x80a40005ul, 0x80a40003ul,
        0x02000001ul, 0x80080003ul, 0x90ff0000ul,
        0x03000014ul, 0xc00f0000ul, 0x80e40003ul, 0xa0e40000ul,
        0x02000001ul, 0xd00f0000ul, 0xa0e40004ul,
        0x02000001ul, 0xe0030000ul, 0x90e40005ul,
        0x0000fffful
    };
    static const short bones[4] = { 6, 72, 84, 33 };
    static const float camera[20] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.5f, 0.5f,  0.0f, 0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    static const float bone[12] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    };
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    /* Inside and outside of Body, Small and Ground on the back buffer. */
    static const UINT xs[6] = { 64u, 8u, 232u, 204u, 640u, 526u };
    static const UINT ys[6] = { 64u, 8u, 32u, 4u, 384u, 270u };
    static const DWORD want[6] = {
        0xfffffffful, 0xff000000ul, 0xfffffffful, 0xff000000ul,
        0xff000000ul, D9_SHADOW_GREY
    };
    static const char *const names[3] = { "Body", "Small", "Ground" };
    const char *prefix = hardware ? "HwvsShadow" : "SwvsShadow";
    D9_PRESENT present;
    D9_OBJECT *device = 0;
    D9_OBJECT *decl = 0;
    D9_OBJECT *vs = 0;
    D9_OBJECT *vb = 0;
    D9_OBJECT *ib = 0;
    D9_OBJECT *rim = 0;
    D9_OBJECT *back = 0;
    D9_OBJECT *texture[3];
    D9_OBJECT *level[3];
    D9_BODY_VERTEX *body = 0;
    WORD *index = 0;
    D9_LOCKED locked;
    DWORD wrong[6];
    DWORD argb[6];
    DWORD last[6];
    char key[48];
    UINT frame;
    UINT i;
    UINT x;
    HRESULT hr;

    d9_line("Stage", prefix);
    for (i = 0u; i < 3u; ++i) {
        texture[i] = 0;
        level[i] = 0;
    }
    for (i = 0u; i < 6u; ++i) {
        wrong[i] = 0ul;
        last[i] = 0ul;
    }
    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.format = D9_FMT_X8R8G8B8;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = FALSE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window,
        hardware ? D9_CREATE_HARDWARE_VP : D9_CREATE_SOFTWARE_VP, &present,
        &device);
    wsprintfA(key, "%sDeviceHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || device == 0) {
        return;
    }
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)elements, &decl);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, skin, &vs);
    (void)((d9_create_vb_fn)device->vtbl[DEV9_CREATE_VERTEX_BUFFER])(
        device, 4u * sizeof(D9_BODY_VERTEX), D9_USAGE_WRITEONLY, 0ul,
        D9_POOL_MANAGED, &vb, 0);
    (void)((d9_create_vb_fn)device->vtbl[DEV9_CREATE_INDEX_BUFFER])(
        device, 4u * sizeof(WORD), D9_USAGE_WRITEONLY, D9_FMT_INDEX16,
        D9_POOL_MANAGED, &ib, 0);
    for (i = 0u; i < 3u; ++i) {
        UINT side = i == 0u ? D9_SHADOW_BIG : D9_SHADOW_SMALL;

        (void)((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
            device, side, side, 1u, D9_USAGE_RENDERTARGET, D9_FMT_X8R8G8B8,
            D9_POOL_DEFAULT, &texture[i], 0);
        if (texture[i] != 0) {
            (void)((d9_surface_level_fn)
                       texture[i]->vtbl[TEX9_GET_SURFACE_LEVEL])(
                texture[i], 0u, &level[i]);
        }
    }
    (void)((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, D9_SHADOW_SMALL, D9_SHADOW_SMALL, 1u, 0ul, D9_FMT_A8R8G8B8,
        D9_POOL_MANAGED, &rim, 0);
    (void)((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, 0ul, &back);
    if (vb != 0) {
        (void)((d9_buf_lock_fn)vb->vtbl[BUF9_LOCK])(vb, 0u, 0u,
                                                    (void **)&body, 0ul);
    }
    if (ib != 0) {
        (void)((d9_buf_lock_fn)ib->vtbl[BUF9_LOCK])(ib, 0u, 0u,
                                                    (void **)&index, 0ul);
    }
    d9_zero(&locked, sizeof(locked));
    if (rim != 0) {
        (void)((d9_tex_lock_fn)rim->vtbl[TEX9_LOCK_RECT])(rim, 0u, &locked, 0,
                                                          0ul);
    }
    if (decl == 0 || vs == 0 || body == 0 || index == 0 ||
        locked.bits == 0 || level[0] == 0 || level[1] == 0 ||
        level[2] == 0 || back == 0) {
        d9_line(prefix, "NO-OBJECTS");
        goto done;
    }
    for (i = 0u; i < 4u; ++i) {
        body[i].x = (i & 1u) != 0u ? 0.5f : -0.5f;
        body[i].y = (i & 2u) != 0u ? -0.8f : 0.8f;
        body[i].z = 0.0f;
        body[i].weights = 0x40404040ul;
        for (x = 0u; x < 4u; ++x) {
            body[i].bones[x] = bones[x];
        }
        body[i].u = 0.0f;
        body[i].v = 0.0f;
        index[i] = (WORD)i;
    }
    ((d9_plain_fn)vb->vtbl[BUF9_UNLOCK])(vb);
    ((d9_plain_fn)ib->vtbl[BUF9_UNLOCK])(ib);
    for (i = 0u; i < D9_SHADOW_SMALL; ++i) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + (INT)i * locked.pitch);

        for (x = 0u; x < D9_SHADOW_SMALL; ++x) {
            row[x] = x < 4u || i < 4u || x >= D9_SHADOW_SMALL - 4u ||
                             i >= D9_SHADOW_SMALL - 4u
                         ? 0xff000000ul : 0xfffffffful;
        }
    }
    ((d9_tex_unlock_fn)rim->vtbl[TEX9_UNLOCK_RECT])(rim, 0u);

    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_LIGHTING,
                                                       0ul);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MAGFILTER, D9_TEXF_LINEAR);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_MINFILTER, D9_TEXF_LINEAR);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_ADDRESSU, D9_TADDRESS_CLAMP);
    ((d9_sampler_fn)device->vtbl[DEV9_SET_SAMPLER_STATE])(
        device, 0ul, D9_SAMP_ADDRESSV, D9_TADDRESS_CLAMP);
    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(device, 256ul,
                                                            identity);
    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(device, 2ul,
                                                            identity);
    ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(device, 3ul,
                                                            identity);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, camera, 5u);
    for (i = 0u; i < 4u; ++i) {
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
            device, 5u + (UINT)bones[i], bone, 3u);
    }

    for (frame = 0u; frame < D9_SHADOW_FRAMES; ++frame) {
        D9_QUAD_VERTEX edge[5];
        D9_GROUND_VERTEX ground[4];

        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        /* The body, black on white. */
        d9_shadow_target(device, level[0]);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, 0x00fffffful, 1.0f, 0ul);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ALPHABLENDENABLE, 0ul);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device,
                                                                  decl);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
        ((d9_set_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
            device, 0u, vb, 0u, sizeof(D9_BODY_VERTEX));
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_INDICES])(device, ib);
        ((d9_draw_indexed_fn)device->vtbl[DEV9_DRAW_INDEXED_PRIMITIVE])(
            device, D9_PT_TRIANGLESTRIP_GT, 0, 0u, 4u, 0u, 2u);
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);

        /* Inverted, shrunk, passed back and forth, its rim blacked. */
        d9_shadow_quad(device, 0, 0.0f, 0.0f, (float)D9_SHADOW_BIG,
                       D9_BLEND_INVDESTCOLOR, D9_BLEND_ZERO);
        d9_shadow_target(device, level[1]);
        d9_shadow_quad(device, texture[0], 0.0f, 0.0f,
                       (float)D9_SHADOW_SMALL, D9_BLEND_ONE, D9_BLEND_ZERO);
        for (i = 0u; i < 6u; ++i) {
            d9_shadow_target(device, level[(i & 1u) != 0u ? 1u : 2u]);
            d9_shadow_quad(device, texture[(i & 1u) != 0u ? 2u : 1u], 0.0f,
                           0.0f, (float)D9_SHADOW_SMALL, D9_BLEND_ONE,
                           D9_BLEND_ZERO);
        }
        d9_shadow_quad(device, rim, 0.0f, 0.0f, (float)D9_SHADOW_SMALL,
                       D9_BLEND_ZERO, D9_BLEND_SRCCOLOR);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ALPHABLENDENABLE, 0ul);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
        for (i = 0u; i < 5u; ++i) {
            edge[i].x = i == 1u || i == 2u ? 63.0f : 0.0f;
            edge[i].y = i == 2u || i == 3u ? 63.0f : 0.0f;
            edge[i].z = 0.0f;
            edge[i].rhw = 1.0f;
            edge[i].colour = 0xff000000ul;
            edge[i].u = 0.0f;
            edge[i].v = 0.0f;
        }
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_LINESTRIP_SHADOW, 4u, edge, sizeof(edge[0]));

        /* Over grey, under fixed function: the square (512, 256) to (768,
         * 512), coordinates -0.5 to 1.5. */
        d9_shadow_target(device, back);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, D9_SHADOW_GREY, 1.0f, 0ul);
        for (i = 0u; i < 4u; ++i) {
            ground[i].x = (i & 1u) != 0u ? 0.5f : 0.0f;
            ground[i].y = (i & 2u) != 0u ? -1.0f / 3.0f : 1.0f / 3.0f;
            ground[i].z = 0.5f;
            ground[i].colour = 0xfffffffful;
            ground[i].u = (i & 1u) != 0u ? 1.5f : -0.5f;
            ground[i].v = (i & 2u) != 0u ? 1.5f : -0.5f;
        }
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_ALPHABLENDENABLE, 1ul);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_SRCBLEND, D9_BLEND_ZERO);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_DESTBLEND, D9_BLEND_INVSRCCOLOR);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                            texture[1]);
        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
            device, D9_FVF_XYZ | D9_FVF_DIFFUSE | D9_FVF_TEX1);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLESTRIP_GT, 2u, ground, sizeof(ground[0]));
        /* The two textures as they stand. */
        d9_shadow_quad(device, texture[0], 0.0f, 0.0f, (float)D9_SHADOW_BIG,
                       D9_BLEND_ONE, D9_BLEND_ZERO);
        d9_shadow_quad(device, texture[1], 200.0f, 0.0f,
                       (float)D9_SHADOW_SMALL, D9_BLEND_ONE, D9_BLEND_ZERO);
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);

        if (!d9_read(device, prefix, 6ul, xs, ys, argb)) {
            d9_line(prefix, "NO-READ");
            break;
        }
        for (i = 0u; i < 6u; ++i) {
            last[i] = argb[i];
            if (!d9_matches(argb[i], want[i])) {
                ++wrong[i];
            }
        }
    }
    for (i = 0u; i < 3u; ++i) {
        wsprintfA(key, "%s%s", prefix, names[i]);
        d9_line(key, wrong[2u * i] == 0ul && wrong[2u * i + 1u] == 0ul
                         ? "PASS" : "FAIL");
        wsprintfA(key, "%s%sWrong", prefix, names[i]);
        d9_hx(key, (wrong[2u * i] << 8) | wrong[2u * i + 1u]);
        wsprintfA(key, "%s%sIn", prefix, names[i]);
        d9_hx(key, last[2u * i]);
        wsprintfA(key, "%s%sOut", prefix, names[i]);
        d9_hx(key, last[2u * i + 1u]);
    }

done:
    for (i = 0u; i < 3u; ++i) {
        d9_release(level[i]);
        d9_release(texture[i]);
    }
    d9_release(back);
    d9_release(rim);
    d9_release(ib);
    d9_release(vb);
    d9_release(vs);
    d9_release(decl);
    d9_release(device);
}

/*
 * "/hwvs", fifth part: what the Far Cry demo asked of card-shaded vertices
 * (docs\decisions\2026-12-30-hd5450-far-cry-demo.md), on a device with
 * hardware vertex processing (hardware 1, Hwvs...) and with the runtime's
 * own (0, Swvs..., the control). A quad over the screen, under a texture
 * whose quarters are red and green over blue and white, its vertices
 * XYZ | NORMAL | TEX2: set 0 the same point in every vertex, in the green
 * quarter, and set 1 the texture laid once over the quad. So a stage state
 * that does not arrive reads green in all four places.
 *   TexGenPos     coordinates from the eye position, through a matrix
 *   TexGenNormal  from the eye normal, which is the position, the same
 *   TexGenSet     TEXCOORDINDEX 1: set 1 as it is
 *   TexGenMatrix  set 1 through a matrix whose third row mirrors it: red
 *                 and green, and blue and white, change places
 *   TexGenOff     the states put back: set 0, green everywhere
 * PsMany: 320 pixel shaders alive at once, more than the 256 the driver
 * once held, each a constant colour over its own cell. PsManyWrong is how
 * many cells do not have theirs; PsManyFirstWrong the first.
 * ConstRun: the same cells with nothing read between them, one vs_1_1 and one
 * ps_2_0 whose constants alone change, c0 the cell's place and c0 its colour.
 * Each draw covers all that is right of and below its cell too, so that it
 * is still being drawn when the next one's constants are set.
 */
#define D9_FVF_XYZ_NORMAL_TEX2 0x212ul
#define D9_TS_TEXTURE0         16ul
#define D9_TSS_TEXCOORDINDEX   11ul
#define D9_TCI_NORMAL          0x00010000ul
#define D9_TCI_POSITION        0x00020000ul
#define D9_TTFF_COUNT2         2ul
#define D9_MANY_SHADERS        320u
#define D9_MANY_COLUMNS        20u
#define D9_MANY_CELL           32u

static void d9_hwvs_many_ps(D9_OBJECT *device, const char *prefix)
{
    static D9_OBJECT *shader[D9_MANY_SHADERS];
    static UINT xs[D9_MANY_SHADERS];
    static UINT ys[D9_MANY_SHADERS];
    static DWORD argb[D9_MANY_SHADERS];
    /* ps_2_0; def c0, r, g, b, 1; mov oC0, c0. */
    DWORD code[11];
    D9_VERTEX v[6];
    char key[40];
    HRESULT hr;
    UINT made = 0u;
    UINT wrong = 0u;
    UINT first = D9_MANY_SHADERS;
    UINT n;
    UINT i;

    code[0] = 0xffff0200ul;
    code[1] = 0x05000051ul;
    code[2] = 0xa00f0000ul;
    code[6] = 0x3f800000ul;
    code[7] = 0x02000001ul;
    code[8] = 0x800f0800ul;
    code[9] = 0xa0e40000ul;
    code[10] = 0x0000fffful;
    for (n = 0u; n < D9_MANY_SHADERS; ++n) {
        code[3] = (n & 1u) != 0u ? 0x3f800000ul : 0ul;
        code[4] = (n & 2u) != 0u ? 0x3f800000ul : 0ul;
        code[5] = (n & 4u) != 0u ? 0x3f800000ul : 0ul;
        shader[n] = 0;
        hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, code, &shader[n]);
        if (hr == 0 && shader[n] != 0) {
            ++made;
        }
    }
    wsprintfA(key, "%sPsManyMade", prefix);
    d9_hx(key, made);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    /* Grey, which no shader writes. */
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            0xff808080ul, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (n = 0u; n < D9_MANY_SHADERS; ++n) {
        float left = (float)((n % D9_MANY_COLUMNS) * D9_MANY_CELL);
        float top = (float)((n / D9_MANY_COLUMNS) * D9_MANY_CELL);

        xs[n] = (n % D9_MANY_COLUMNS) * D9_MANY_CELL + D9_MANY_CELL / 2u;
        ys[n] = (n / D9_MANY_COLUMNS) * D9_MANY_CELL + D9_MANY_CELL / 2u;
        for (i = 0u; i < 6u; ++i) {
            /* Corners top-left, top-right, bottom-left, then the rest. */
            int right = i == 1u || i == 3u || i == 4u;
            int low = i == 2u || i == 4u || i == 5u;

            d9_vertex(&v[i], left + (right ? 32.0f : 0.0f),
                      top + (low ? 32.0f : 0.0f), 0xff808080ul);
        }
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                            shader[n]);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    wsprintfA(key, "%sPsMany", prefix);
    if (d9_read(device, key, D9_MANY_SHADERS, xs, ys, argb)) {
        for (n = 0u; n < D9_MANY_SHADERS; ++n) {
            DWORD want = 0xff000000ul |
                         ((n & 1u) != 0u ? 0x00ff0000ul : 0ul) |
                         ((n & 2u) != 0u ? 0x0000ff00ul : 0ul) |
                         ((n & 4u) != 0u ? 0x000000fful : 0ul);

            if (!d9_matches(argb[n], want)) {
                if (wrong == 0u) {
                    first = n;
                }
                ++wrong;
            }
        }
        wsprintfA(key, "%sPsManyWrong", prefix);
        d9_hx(key, wrong);
        wsprintfA(key, "%sPsManyFirstWrong", prefix);
        d9_hx(key, first);
        wsprintfA(key, "%sPsMany", prefix);
        d9_line(key, wrong == 0u && made == D9_MANY_SHADERS ? "PASS"
                                                            : "FAIL");
    }
    for (n = 0u; n < D9_MANY_SHADERS; ++n) {
        d9_release(shader[n]);
    }
}

static void d9_hwvs_const_run(D9_OBJECT *device, const char *prefix)
{
    /* dcl_position v0; add oPos, v0, c0. */
    static const DWORD vs11[] = {
        0xfffe0101ul,
        0x0000001ful, 0x80000000ul, 0x900f0000ul,
        0x00000002ul, 0xc00f0000ul, 0x90e40000ul, 0xa0e40000ul,
        0x0000fffful
    };
    /* mov oC0, c0. */
    static const DWORD ps20[] = {
        0xffff0200ul,
        0x02000001ul, 0x800f0800ul, 0xa0e40000ul,
        0x0000fffful
    };
    /* From a cell's top left corner past the target's far one, clip space,
     * clockwise: the draws after it go over what is not its own cell. */
    static const float cell[6][3] = {
        { 0.0f, 0.0f, 0.5f }, { 2.0f, 0.0f, 0.5f },
        { 0.0f, -2.0f, 0.5f }, { 2.0f, 0.0f, 0.5f },
        { 2.0f, -2.0f, 0.5f }, { 0.0f, -2.0f, 0.5f }
    };
    static UINT xs[D9_MANY_SHADERS];
    static UINT ys[D9_MANY_SHADERS];
    static DWORD argb[D9_MANY_SHADERS];
    D9_OBJECT *vs = 0;
    D9_OBJECT *ps = 0;
    float place[4];
    float colour[4];
    char key[40];
    UINT wrong = 0u;
    UINT first = D9_MANY_SHADERS;
    UINT n;

    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, vs11, &vs);
    (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, ps20, &ps);
    wsprintfA(key, "%sConstRun", prefix);
    if (vs == 0 || ps == 0) {
        d9_line(key, "NO-SHADER");
        d9_release(vs);
        d9_release(ps);
        return;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device, D9_FVF_XYZ);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, vs);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, ps);
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            0xff808080ul, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (n = 0u; n < D9_MANY_SHADERS; ++n) {
        UINT left = (n % D9_MANY_COLUMNS) * D9_MANY_CELL;
        UINT top = (n / D9_MANY_COLUMNS) * D9_MANY_CELL;

        xs[n] = left + D9_MANY_CELL / 2u;
        ys[n] = top + D9_MANY_CELL / 2u;
        place[0] = (float)left / 512.0f - 1.0f;
        place[1] = 1.0f - (float)top / 384.0f;
        place[2] = 0.0f;
        place[3] = 0.0f;
        colour[0] = (n & 1u) != 0u ? 1.0f : 0.0f;
        colour[1] = (n & 2u) != 0u ? 1.0f : 0.0f;
        colour[2] = (n & 4u) != 0u ? 1.0f : 0.0f;
        colour[3] = 1.0f;
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
            device, 0u, place, 1u);
        ((d9_ps_const_fn)device->vtbl[DEV9_SET_PIXEL_SHADER_CONSTANT_F])(
            device, 0u, colour, 1u);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, cell, sizeof(cell[0]));
    }
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    if (d9_read(device, key, D9_MANY_SHADERS, xs, ys, argb)) {
        for (n = 0u; n < D9_MANY_SHADERS; ++n) {
            DWORD want = 0xff000000ul |
                         ((n & 1u) != 0u ? 0x00ff0000ul : 0ul) |
                         ((n & 2u) != 0u ? 0x0000ff00ul : 0ul) |
                         ((n & 4u) != 0u ? 0x000000fful : 0ul);

            if (!d9_matches(argb[n], want)) {
                first = wrong == 0u ? n : first;
                ++wrong;
            }
        }
        wsprintfA(key, "%sConstRunWrong", prefix);
        d9_hx(key, wrong);
        wsprintfA(key, "%sConstRunFirstWrong", prefix);
        d9_hx(key, first);
        wsprintfA(key, "%sConstRun", prefix);
        d9_line(key, wrong == 0u ? "PASS" : "FAIL");
    }
    d9_release(vs);
    d9_release(ps);
}

static void d9_hwvs_texgen(D9_OBJECT *d3d, HWND window, int hardware)
{
    typedef struct d9_gen_row {
        const char *name;
        DWORD index;
        DWORD flags;
        const float *matrix;
        DWORD want[4];
    } D9_GEN_ROW;
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    /* u = x / 2 + 1 / 2, v = 1 / 2 - y / 2, by the fourth row: three
     * components take a 1 after them. */
    static const float from_clip[16] = {
        0.5f, 0.0f, 0.0f, 0.0f,  0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f,  0.5f, 0.5f, 0.0f, 0.0f
    };
    /* u = 1 - u, by the third row: two components take a 1 after them. */
    static const float mirror[16] = {
        -1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 0.0f,   0.0f, 0.0f, 0.0f, 0.0f
    };
    static const D9_GEN_ROW rows[5] = {
        { "TexGenPos", D9_TCI_POSITION, D9_TTFF_COUNT2, from_clip,
          { D9_RED, D9_GREEN, D9_BLUE, 0xfffffffful } },
        { "TexGenNormal", D9_TCI_NORMAL, D9_TTFF_COUNT2, from_clip,
          { D9_RED, D9_GREEN, D9_BLUE, 0xfffffffful } },
        { "TexGenSet", 1ul, 0ul, identity,
          { D9_RED, D9_GREEN, D9_BLUE, 0xfffffffful } },
        { "TexGenMatrix", 1ul, D9_TTFF_COUNT2, mirror,
          { D9_GREEN, D9_RED, 0xfffffffful, D9_BLUE } },
        { "TexGenOff", 0ul, 0ul, identity,
          { D9_GREEN, D9_GREEN, D9_GREEN, D9_GREEN } }
    };
    /* Position, normal, set 0, set 1. */
    static const float quad[6][10] = {
        { -1.0f,  1.0f, 0.5f, -1.0f,  1.0f, 0.5f, 0.75f, 0.25f, 0.0f, 0.0f },
        {  1.0f,  1.0f, 0.5f,  1.0f,  1.0f, 0.5f, 0.75f, 0.25f, 1.0f, 0.0f },
        { -1.0f, -1.0f, 0.5f, -1.0f, -1.0f, 0.5f, 0.75f, 0.25f, 0.0f, 1.0f },
        {  1.0f,  1.0f, 0.5f,  1.0f,  1.0f, 0.5f, 0.75f, 0.25f, 1.0f, 0.0f },
        {  1.0f, -1.0f, 0.5f,  1.0f, -1.0f, 0.5f, 0.75f, 0.25f, 1.0f, 1.0f },
        { -1.0f, -1.0f, 0.5f, -1.0f, -1.0f, 0.5f, 0.75f, 0.25f, 0.0f, 1.0f }
    };
    static const UINT xs[4] = { 256u, 768u, 256u, 768u };
    static const UINT ys[4] = { 192u, 192u, 576u, 576u };
    const char *prefix = hardware ? "Hwvs" : "Swvs";
    D9_PRESENT present;
    D9_LOCKED locked;
    D9_OBJECT *device = 0;
    D9_OBJECT *texture = 0;
    DWORD argb[4];
    char key[48];
    HRESULT hr;
    UINT n;
    UINT x;
    UINT y;

    d9_zero(&present, sizeof(present));
    present.width = 1024u;
    present.height = 768u;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window,
        hardware ? D9_CREATE_HARDWARE_VP : D9_CREATE_SOFTWARE_VP, &present,
        &device);
    wsprintfA(key, "%sTexGenDeviceHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || device == 0) {
        return;
    }
    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, 64u, 64u, 1u, 0ul, D9_FMT_A8R8G8B8, D9_POOL_MANAGED,
        &texture, 0);
    d9_zero(&locked, sizeof(locked));
    if (hr == 0 && texture != 0) {
        hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(
            texture, 0u, &locked, 0, 0ul);
    }
    if (hr != 0 || locked.bits == 0) {
        wsprintfA(key, "%sTexGen", prefix);
        d9_line(key, "NO-TEXTURE");
        d9_release(texture);
        d9_release(device);
        return;
    }
    for (y = 0u; y < 64u; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + y * locked.pitch);

        for (x = 0u; x < 64u; ++x) {
            row[x] = y < 32u ? (x < 32u ? D9_RED : D9_GREEN)
                             : (x < 32u ? D9_BLUE : 0xfffffffful);
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);

    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_ZENABLE,
                                                       0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_LIGHTING,
                                                       0ul);
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u, texture);
    for (n = 0u; n < 5u; ++n) {
        int pass = 1;
        UINT i;

        ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                                D9_FVF_XYZ_NORMAL_TEX2);
        ((d9_set_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
            device, D9_TS_TEXTURE0, rows[n].matrix);
        ((d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE])(
            device, 0ul, D9_TSS_TEXCOORDINDEX, rows[n].index);
        ((d9_tss_fn)device->vtbl[DEV9_SET_TEXTURE_STAGE_STATE])(
            device, 0ul, D9_TSS_TEXTURETRANSFORMFLAGS, rows[n].flags);
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, 0xff000000ul, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u, quad, sizeof(quad[0]));
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        wsprintfA(key, "%s%s", prefix, rows[n].name);
        if (!d9_read(device, key, 4ul, xs, ys, argb)) {
            d9_line(key, "NO-READ");
            continue;
        }
        for (i = 0u; i < 4u; ++i) {
            wsprintfA(key, "%s%s%u", prefix, rows[n].name, i);
            d9_hx(key, argb[i]);
            pass = pass && d9_matches(argb[i], rows[n].want[i]);
        }
        wsprintfA(key, "%s%s", prefix, rows[n].name);
        d9_line(key, pass ? "PASS" : "FAIL");
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0u, 0);
    d9_hwvs_many_ps(device, prefix);
    d9_hwvs_const_run(device, prefix);
    d9_release(texture);
    d9_release(device);
}


/*
 * HwVs9 (2026-12-21): hardware vertex processing, where the HAL claims a
 * vertex shader version. The same scenes are drawn on two devices, one on
 * the runtime's software vertex processing and one on the driver's, and
 * every pixel compared: the runtime's picture is the answer. A quad whose
 * w varies, so an attribute not divided right shows.
 *
 *   0  vs_1_1, no pixel shader (the stages: diffuse)
 *   1  vs_1_1 and ps_2_0 reading v0, t0 and t5; c5 is the shader's def
 *   2  vs_1_1 and ps_1_4
 *   3  the fixed function's transforms and ps_2_0
 *   4  vs_1_1 over two vertex buffers, both at an offset, indexed, ps_2_0
 *   5  as 1, with a user clip plane; left out where none is claimed
 *   6  as 1, with fog from oFog
 *   7  the fixed function over two vertex buffers, no pixel shader
 *   8  a shader without the def after one with it: c5 is the program's
 *   9  vs_1_1 under SetFVF, ps_2_0
 *  10  vs_2_0 with a rep of i0, an if on b0 and sincos, ps_2_0
 *  11  the same after i0 and b0 change
 *  12  vs_2_0 reading a constant by a0, ps_2_0
 *  13  a line list under vs_1_1 and ps_2_0: three rows and three
 *      columns on pixel centres, which a one-pixel line and the
 *      driver's one-pixel quad cover alike
 *  14  the same lines under vs_1_1 and the fixed-function stages
 *  15  the same lines under vs_1_1 and ps_1_1
 *  16  as 12, the constants c201 and c202: past the 128 a vertex kernel
 *      is handed, so the driver's kernel reads them from memory
 *  17  vs_3_0 and ps_3_0: an if_gt on the vertex's u, setp and a
 *      predicated add, a loop each vertex breaks at its own turn; left
 *      out below vertex shader 3.0. Until 2026-12-28 its shader not being
 *      made ended the whole test, so on the GCN cards (2.0) nothing was
 *      drawn and the FAIL said nothing
 *  18  as 1, cut by user planes 0, 2 and 5 at once, 1 set and left off;
 *      this and 19 left out where six are not claimed
 *  19  as 3, cut by the same planes, given in the world, under a view
 *      that turns and moves them
 *
 * HwVs9CaseN is the number of pixels that differ by more than 8 in a
 * channel; an edge may round to another pixel, so up to
 * D9_HW9_EDGE of the 4096 pass.
 */
#define D9_CREATE_HARDWARE_VERTEXPROCESSING 0x00000040ul
#define D9_TS_PROJECTION 3ul
#define D9_RS_FOGENABLE 28ul
#define D9_RS_FOGCOLOR 34ul
#define D9_HW9_CASES 20ul
#define D9_HW9_CASE_VS30 17ul
#define D9_HW9_CASE_PLANE 5ul
#define D9_HW9_CASE_PLANES 18ul
#define D9_HW9_CASE_PLANES_FF 19ul
#define D9_VS_3_0 0xfffe0300ul

/* A case asking for what the HAL does not claim tests nothing. */
static int d9_hw9_left_out(DWORD c)
{
    return (c == D9_HW9_CASE_VS30 && d9_vs_version < D9_VS_3_0) ||
           (c == D9_HW9_CASE_PLANE && d9_clip_planes == 0ul) ||
           (c >= D9_HW9_CASE_PLANES && d9_clip_planes < 6ul);
}
#define DEV9_SET_VERTEX_SHADER_CONSTANT_I 96
#define DEV9_SET_VERTEX_SHADER_CONSTANT_B 98
#define D9_HW9_EDGE 40ul
#define D9_HW9_PIXELS ((DWORD)D9_SIDE * (DWORD)D9_SIDE)
/* The vertex buffers' offsets into their streams. */
#define D9_HW9_OFFSET0 48u
#define D9_HW9_OFFSET1 16u

typedef HRESULT (WINAPI *d9_create_buffer_fn)(D9_OBJECT *, UINT, DWORD,
                                              DWORD, DWORD, D9_OBJECT **,
                                              void *);
typedef HRESULT (WINAPI *d9_buffer_lock_fn)(D9_OBJECT *, UINT, UINT, void **,
                                            DWORD);
typedef HRESULT (WINAPI *d9_transform_fn)(D9_OBJECT *, DWORD, const float *);
typedef HRESULT (WINAPI *d9_clip_plane_fn)(D9_OBJECT *, DWORD, const float *);
typedef HRESULT (WINAPI *d9_stream_fn)(D9_OBJECT *, UINT, D9_OBJECT *, UINT,
                                       UINT);
typedef HRESULT (WINAPI *d9_draw_indexed_fn)(D9_OBJECT *, DWORD, INT, UINT,
                                             UINT, UINT, UINT);

typedef struct d9_hw9_vertex {
    float x;
    float y;
    float z;
    DWORD colour;
    float u;
    float v;
} D9_HW9_VERTEX;

static const D9_HW9_VERTEX d9_hw9_quad[4] = {
    { -0.8f,  0.8f, 0.0f, 0xff40c080ul, 0.1f, 0.2f },
    {  0.9f,  0.7f, 0.9f, 0xffc04020ul, 0.6f, 0.1f },
    { -0.9f, -0.8f, 0.2f, 0xff2060e0ul, 0.0f, 0.5f },
    {  0.8f, -0.9f, 0.6f, 0xff80a040ul, 0.5f, 0.4f }
};
static const WORD d9_hw9_list[6] = { 0u, 1u, 2u, 1u, 3u, 2u };

/* A register of a vs_1_1 or ps_2_0 token: file, number, mask or swizzle. */
#define D9_DST(file, n, mask) \
    (0x80000000ul | ((file) << 28) | ((mask) << 16) | (n))
#define D9_SRC(file, n) (0x80e40000ul | ((file) << 28) | (n))
#define D9_SRC_X(file, n) (0x80000000ul | ((file) << 28) | (n))
#define D9_F_1 0x3f800000ul
#define D9_F_HALF 0x3f000000ul
#define D9_F_QUARTER 0x3e800000ul

/* vs_1_1; dcl_position v0; dcl_color v1; dcl_texcoord v2; def c5;
 * m4x4 oPos, v0, c0; mul oD0, v1, c4; mov oT0, v2; mov oT5, c5;
 * mov oFog, v2.x. */
static const DWORD d9_hw9_vs[] = {
    0xfffe0101ul,
    31ul, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    31ul, 0x8000000aul, D9_DST(1ul, 1ul, 15ul),
    31ul, 0x80000005ul, D9_DST(1ul, 2ul, 15ul),
    81ul, D9_DST(2ul, 5ul, 15ul), D9_F_QUARTER, D9_F_HALF, D9_F_1, D9_F_1,
    20ul, D9_DST(4ul, 0ul, 15ul), D9_SRC(1ul, 0ul), D9_SRC(2ul, 0ul),
    5ul, D9_DST(5ul, 0ul, 15ul), D9_SRC(1ul, 1ul), D9_SRC(2ul, 4ul),
    1ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    1ul, D9_DST(6ul, 5ul, 15ul), D9_SRC(2ul, 5ul),
    1ul, D9_DST(4ul, 1ul, 15ul), D9_SRC_X(1ul, 2ul),
    0x0000fffful
};
/* The same without the def. */
static const DWORD d9_hw9_vs_plain[] = {
    0xfffe0101ul,
    31ul, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    31ul, 0x8000000aul, D9_DST(1ul, 1ul, 15ul),
    31ul, 0x80000005ul, D9_DST(1ul, 2ul, 15ul),
    20ul, D9_DST(4ul, 0ul, 15ul), D9_SRC(1ul, 0ul), D9_SRC(2ul, 0ul),
    5ul, D9_DST(5ul, 0ul, 15ul), D9_SRC(1ul, 1ul), D9_SRC(2ul, 4ul),
    1ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    1ul, D9_DST(6ul, 5ul, 15ul), D9_SRC(2ul, 5ul),
    0x0000fffful
};
/* vs_2_0; the dcls; m4x4 oPos, v0, c0; mov r0, v1; rep i0; add r0, r0, c6;
 * endrep; mul oD0, r0, c4; if b0; mov oT0, v2; else; mov oT0, c6; endif;
 * mov r1, c5; sincos r1.xy, v2.x, c8, c9; mov oT5, r1. */
static const DWORD d9_hw9_vs20[] = {
    0xfffe0200ul,
    0x0200001ful, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x8000000aul, D9_DST(1ul, 1ul, 15ul),
    0x0200001ful, 0x80000005ul, D9_DST(1ul, 2ul, 15ul),
    0x03000014ul, D9_DST(4ul, 0ul, 15ul), D9_SRC(1ul, 0ul), D9_SRC(2ul, 0ul),
    0x02000001ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(1ul, 1ul),
    0x01000026ul, D9_SRC(7ul, 0ul),
    0x03000002ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(2ul, 6ul),
    0x00000027ul,
    0x03000005ul, D9_DST(5ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(2ul, 4ul),
    0x01000028ul, 0xe0e40800ul,
    0x02000001ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    0x0000002aul,
    0x02000001ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(2ul, 6ul),
    0x0000002bul,
    0x02000001ul, D9_DST(0ul, 1ul, 15ul), D9_SRC(2ul, 5ul),
    0x04000025ul, D9_DST(0ul, 1ul, 3ul), D9_SRC_X(1ul, 2ul),
    D9_SRC(2ul, 8ul), D9_SRC(2ul, 9ul),
    0x02000001ul, D9_DST(6ul, 5ul, 15ul), D9_SRC(0ul, 1ul),
    0x0000fffful
};
/* vs_2_0; the dcls; m4x4 oPos, v0, c0; mova a0.x, c7.x (1);
 * mul oD0, v1, c[a0.x + 3]; mov oT0, v2; mov oT5, c[a0.x + 4]. */
static const DWORD d9_hw9_vs20_a0[] = {
    0xfffe0200ul,
    0x0200001ful, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x8000000aul, D9_DST(1ul, 1ul, 15ul),
    0x0200001ful, 0x80000005ul, D9_DST(1ul, 2ul, 15ul),
    0x03000014ul, D9_DST(4ul, 0ul, 15ul), D9_SRC(1ul, 0ul), D9_SRC(2ul, 0ul),
    0x0200002eul, D9_DST(3ul, 0ul, 1ul), D9_SRC_X(2ul, 7ul),
    0x04000005ul, D9_DST(5ul, 0ul, 15ul), D9_SRC(1ul, 1ul),
    D9_SRC(2ul, 3ul) | 0x2000ul, D9_SRC_X(3ul, 0ul),
    0x02000001ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    0x03000001ul, D9_DST(6ul, 5ul, 15ul), D9_SRC(2ul, 4ul) | 0x2000ul,
    D9_SRC_X(3ul, 0ul),
    0x0000fffful
};
/* The same reading c[a0.x + 200] and c[a0.x + 201]: c201 and c202. */
static const DWORD d9_hw9_vs20_far[] = {
    0xfffe0200ul,
    0x0200001ful, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x8000000aul, D9_DST(1ul, 1ul, 15ul),
    0x0200001ful, 0x80000005ul, D9_DST(1ul, 2ul, 15ul),
    0x03000014ul, D9_DST(4ul, 0ul, 15ul), D9_SRC(1ul, 0ul), D9_SRC(2ul, 0ul),
    0x0200002eul, D9_DST(3ul, 0ul, 1ul), D9_SRC_X(2ul, 7ul),
    0x04000005ul, D9_DST(5ul, 0ul, 15ul), D9_SRC(1ul, 1ul),
    D9_SRC(2ul, 200ul) | 0x2000ul, D9_SRC_X(3ul, 0ul),
    0x02000001ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    0x03000001ul, D9_DST(6ul, 5ul, 15ul), D9_SRC(2ul, 201ul) | 0x2000ul,
    D9_SRC_X(3ul, 0ul),
    0x0000fffful
};
/* A register of any file, high bits at 12:11 (vs_3_0's p0, aL, i#). */
#define D9_REG3(file, n, field) \
    (0x80000000ul | (((file) & 7ul) << 28) | (((file) >> 3) << 11) | \
     ((field) << 16) | (n))
/* vs_3_0: position, colour, texcoord0 and texcoord5 out; defi i0 3 0 1;
 * m4x4 o0, v0, c0; mov r0, v1; if_gt v2.x, c13.x; mul r0, r0, c4; else;
 * add r0, r0, c6; endif; mov o1, r0; setp_lt p0, v2, c13; mov o2, v2;
 * (p0) add o2, v2, c5; mov r1, c6; loop aL, i0; add r1, r1, c13;
 * break_gt r1.x, v2.y; endloop; mov o3, r1. */
static const DWORD d9_hw9_vs30[] = {
    0xfffe0300ul,
    0x0200001ful, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x8000000aul, D9_DST(1ul, 1ul, 15ul),
    0x0200001ful, 0x80000005ul, D9_DST(1ul, 2ul, 15ul),
    0x0200001ful, 0x80000000ul, D9_DST(6ul, 0ul, 15ul),
    0x0200001ful, 0x8000000aul, D9_DST(6ul, 1ul, 15ul),
    0x0200001ful, 0x80000005ul, D9_DST(6ul, 2ul, 15ul),
    0x0200001ful, 0x80050005ul, D9_DST(6ul, 3ul, 15ul),
    0x05000030ul, D9_DST(7ul, 0ul, 15ul), 3ul, 0ul, 1ul, 0ul,
    0x03000014ul, D9_DST(6ul, 0ul, 15ul), D9_SRC(1ul, 0ul), D9_SRC(2ul, 0ul),
    0x02000001ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(1ul, 1ul),
    0x02010029ul, D9_SRC_X(1ul, 2ul), D9_SRC_X(2ul, 13ul),
    0x03000005ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(2ul, 4ul),
    0x0000002aul,
    0x03000002ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(2ul, 6ul),
    0x0000002bul,
    0x02000001ul, D9_DST(6ul, 1ul, 15ul), D9_SRC(0ul, 0ul),
    0x0304005eul, D9_REG3(19ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    D9_SRC(2ul, 13ul),
    0x02000001ul, D9_DST(6ul, 2ul, 15ul), D9_SRC(1ul, 2ul),
    0x14000002ul, D9_DST(6ul, 2ul, 15ul), D9_REG3(19ul, 0ul, 0xe4ul),
    D9_SRC(1ul, 2ul), D9_SRC(2ul, 5ul),
    0x02000001ul, D9_DST(0ul, 1ul, 15ul), D9_SRC(2ul, 6ul),
    0x0200001bul, D9_REG3(15ul, 0ul, 0xe4ul), D9_REG3(7ul, 0ul, 0xe4ul),
    0x03000002ul, D9_DST(0ul, 1ul, 15ul), D9_SRC(0ul, 1ul),
    D9_SRC(2ul, 13ul),
    0x0201002dul, D9_SRC_X(0ul, 1ul), D9_REG3(1ul, 2ul, 0x55ul),
    0x0000001dul,
    0x02000001ul, D9_DST(6ul, 3ul, 15ul), D9_SRC(0ul, 1ul),
    0x0000fffful
};
/* ps_3_0; dcl_color0 v0; dcl_texcoord0 v1; dcl_texcoord5 v2;
 * mov r0, v2; mul r0, r0, v0; add r0, r0, v1; mov oC0, r0. */
static const DWORD d9_hw9_ps30[] = {
    0xffff0300ul,
    0x0200001ful, 0x8000000aul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x80000005ul, D9_DST(1ul, 1ul, 15ul),
    0x0200001ful, 0x80050005ul, D9_DST(1ul, 2ul, 15ul),
    0x02000001ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(1ul, 2ul),
    0x03000005ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(1ul, 0ul),
    0x03000002ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(1ul, 1ul),
    0x02000001ul, 0x800f0800ul, D9_SRC(0ul, 0ul),
    0x0000fffful
};
/* ps_2_0; dcl v0; dcl t0; dcl t5; mov r0, t5; mul r0, r0, v0;
 * add r0, r0, t0; mov oC0, r0 (a t and a v in one mul is refused). */
static const DWORD d9_hw9_ps20[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x80000000ul, D9_DST(3ul, 0ul, 15ul),
    0x0200001ful, 0x80000000ul, D9_DST(3ul, 5ul, 15ul),
    0x02000001ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(3ul, 5ul),
    0x03000005ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(1ul, 0ul),
    0x03000002ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(0ul, 0ul), D9_SRC(3ul, 0ul),
    0x02000001ul, 0x800f0800ul, D9_SRC(0ul, 0ul),
    0x0000fffful
};
/* ps_2_0 for the fixed function, which writes no set 5: v0 + t0. */
static const DWORD d9_hw9_ps20_t0[] = {
    0xffff0200ul,
    0x0200001ful, 0x80000000ul, D9_DST(1ul, 0ul, 15ul),
    0x0200001ful, 0x80000000ul, D9_DST(3ul, 0ul, 3ul),
    0x02000001ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(1ul, 0ul),
    0x03000002ul, D9_DST(0ul, 0ul, 3ul), D9_SRC(0ul, 0ul), D9_SRC(3ul, 0ul),
    0x02000001ul, 0x800f0800ul, D9_SRC(0ul, 0ul),
    0x0000fffful
};
/* ps_1_1; mov r0, v0. */
static const DWORD d9_hw9_ps11[] = {
    0xffff0101ul, 1ul, D9_DST(0ul, 0ul, 15ul), D9_SRC(1ul, 0ul), 0x0000fffful
};
/* ps_1_4; texcrd r0.rgb, t0; add r0.rgb, r0, v0; mov r0.a, v0.a. */
static const DWORD d9_hw9_ps14[] = {
    0xffff0104ul,
    64ul, D9_DST(0ul, 0ul, 7ul), D9_SRC(3ul, 0ul),
    2ul, D9_DST(0ul, 0ul, 7ul), D9_SRC(0ul, 0ul), D9_SRC(1ul, 0ul),
    1ul, D9_DST(0ul, 0ul, 8ul), 0x80ff0000ul | (1ul << 28),
    0x0000fffful
};

/* The devices' pictures: [0] the runtime's vertices, [1] the driver's. */
static DWORD d9_hw9_seen[2][D9_HW9_CASES][D9_SIDE * D9_SIDE];

/* The whole back buffer into argb; 0 when it cannot be read. */
static int d9_hw9_grab(D9_OBJECT *device, DWORD *argb)
{
    D9_OBJECT *surface = 0;
    D9_SURFACE_DESC desc;
    D9_LOCKED locked;
    UINT x;
    UINT y;
    int known = 1;

    if (((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
            device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface) != 0 ||
        surface == 0) {
        return 0;
    }
    d9_zero(&desc, sizeof(desc));
    ((d9_desc_fn)surface->vtbl[SURF9_GET_DESC])(surface, &desc);
    d9_zero(&locked, sizeof(locked));
    if (((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(
            surface, &locked, 0, D9_LOCK_READONLY) != 0 || locked.bits == 0) {
        d9_release(surface);
        return 0;
    }
    for (y = 0u; y < D9_SIDE; ++y) {
        for (x = 0u; x < D9_SIDE; ++x) {
            int k;

            argb[y * D9_SIDE + x] = d9_pixel(&locked, desc.format, x, y, &k);
            known = known && k;
        }
    }
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    return known;
}

/* A buffer of `bytes` zeros, `data` at `offset`. */
static D9_OBJECT *d9_hw9_buffer(D9_OBJECT *device, int slot, DWORD format,
                                UINT offset, const void *data, UINT bytes)
{
    D9_OBJECT *buffer = 0;
    BYTE *to = 0;
    UINT i;

    if (((d9_create_buffer_fn)device->vtbl[slot])(
            device, offset + bytes, D9_USAGE_WRITEONLY, format, 0ul, &buffer,
            0) != 0 || buffer == 0) {
        return 0;
    }
    if (((d9_buffer_lock_fn)buffer->vtbl[BUF9_LOCK])(
            buffer, 0u, offset + bytes, (void **)&to, 0ul) != 0 || to == 0) {
        d9_release(buffer);
        return 0;
    }
    for (i = 0u; i < offset; ++i) {
        to[i] = 0u;
    }
    for (i = 0u; i < bytes; ++i) {
        to[offset + i] = ((const BYTE *)data)[i];
    }
    ((d9_plain_fn)buffer->vtbl[BUF9_UNLOCK])(buffer);
    return buffer;
}

/* Every case on one device; a bit set for one that could not be drawn. */
static DWORD d9_hw9_scenes(D9_OBJECT *device,
                           DWORD seen[D9_HW9_CASES][D9_SIDE * D9_SIDE])
{
    /* Position, colour and set 0 in one stream; the colour and set in a
     * second one. WORDs: stream, offset, type | method << 8, usage |
     * index << 8. */
    static const WORD one[16] = {
        0u, 0u, 2u, 0u,   0u, 12u, 4u, 10u,   0u, 16u, 1u, 5u,
        0xffu, 0u, 17u, 0u
    };
    static const WORD two[16] = {
        0u, 0u, 2u, 0u,   1u, 0u, 4u, 10u,   1u, 4u, 1u, 5u,
        0xffu, 0u, 17u, 0u
    };
    /* c0-c3 are oPos's rows: w = 0.5 z + 1; c4 a tint, c5 the program's
     * own beside the def. */
    static const float constants[40] = {
        1.0f, 0.0f, 0.0f, 0.0f,    0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.5f, 0.25f,   0.0f, 0.0f, 0.5f, 1.0f,
        1.0f, 0.5f, 0.75f, 1.0f,   0.9f, 0.1f, 0.3f, 1.0f,
        0.06f, 0.1f, 0.04f, 0.0f,  1.0f, 0.0f, 0.0f, 0.0f,
        /* D3DSINCOSCONST1 and 2 (d3dx9math's and the SDK's). */
        -1.5500992e-006f, -2.1701389e-005f, 0.0026041667f, 0.00026041668f,
        -0.020833334f, -0.125f, 1.0f, 0.5f
    };
    static const float threshold[4] = { 0.3f, 0.3f, 0.3f, 0.3f };
    static const float distant[8] = {
        0.3f, 0.8f, 0.6f, 1.0f,    0.2f, 0.05f, 0.15f, 1.0f
    };
    static const int turns[2][4] = { { 3, 0, 0, 0 }, { 1, 0, 0, 0 } };
    static const BOOL choice[2] = { TRUE, FALSE };
    static const float projection[16] = {   /* the same, for row vectors */
        1.0f, 0.0f, 0.0f, 0.0f,    0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.5f, 0.5f,    0.0f, 0.0f, 0.25f, 1.0f
    };
    static const float plane[4] = { 1.0f, 0.5f, 0.0f, 0.1f };
    /* Planes 0, 2 and 5, with 1 set and left off: in clip space under the
     * shader, in the world for the fixed function, whose view turns and
     * moves them. */
    static const DWORD plane_at[4] = { 0ul, 1ul, 2ul, 5ul };
    static const float planes[4][4] = {
        { 1.0f, 0.5f, 0.0f, 0.5f },    { 0.0f, 0.0f, 0.0f, -1.0f },
        { 0.2f, -1.0f, 0.3f, 0.4f },   { -1.0f, 0.1f, -0.2f, 0.6f }
    };
    static const float view[2][16] = {
        { 0.8f, 0.6f, 0.0f, 0.0f,    -0.6f, 0.8f, 0.0f, 0.0f,
          0.0f, 0.0f, 1.0f, 0.0f,    0.1f, -0.05f, 0.0f, 1.0f },
        { 1.0f, 0.0f, 0.0f, 0.0f,    0.0f, 1.0f, 0.0f, 0.0f,
          0.0f, 0.0f, 1.0f, 0.0f,    0.0f, 0.0f, 0.0f, 1.0f }
    };
    float positions[12];
    DWORD rest[12];
    D9_HW9_VERTEX list[6];
    /* Rows 12, 20 and 33 and columns 16, 40 and 50: x = (ndc + 1) 32,
     * y = (1 - ndc) 32 on the 64-pixel target, w 1 (z 0). */
    static const float ends[12][2] = {
        { -0.75f, 0.625f }, { 0.75f, 0.625f },
        { -0.75f, 0.375f }, { 0.75f, 0.375f },
        { -0.75f, -0.03125f }, { 0.75f, -0.03125f },
        { -0.5f, 0.8125f }, { -0.5f, -0.8125f },
        { 0.25f, 0.8125f }, { 0.25f, -0.8125f },
        { 0.5625f, 0.8125f }, { 0.5625f, -0.8125f }
    };
    D9_HW9_VERTEX lines[12];
    D9_OBJECT *decl[2] = { 0, 0 };
    D9_OBJECT *vs[6] = { 0, 0, 0, 0, 0, 0 };
    D9_OBJECT *ps[5] = { 0, 0, 0, 0, 0 };
    D9_OBJECT *buffer[3];
    DWORD failed = 0ul;
    DWORD c;
    DWORD i;

    for (i = 0ul; i < 4ul; ++i) {
        positions[i * 3ul] = d9_hw9_quad[i].x;
        positions[i * 3ul + 1ul] = d9_hw9_quad[i].y;
        positions[i * 3ul + 2ul] = d9_hw9_quad[i].z;
        rest[i * 3ul] = d9_hw9_quad[i].colour;
        *(float *)&rest[i * 3ul + 1ul] = d9_hw9_quad[i].u;
        *(float *)&rest[i * 3ul + 2ul] = d9_hw9_quad[i].v;
    }
    for (i = 0ul; i < 6ul; ++i) {
        list[i] = d9_hw9_quad[d9_hw9_list[i]];
    }
    for (i = 0ul; i < 12ul; ++i) {
        lines[i] = d9_hw9_quad[i & 3ul];
        lines[i].x = ends[i][0];
        lines[i].y = ends[i][1];
        lines[i].z = 0.0f;
    }
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)one, &decl[0]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
        device, (const DWORD *)two, &decl[1]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_hw9_vs, &vs[0]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_hw9_vs_plain, &vs[1]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_hw9_vs20, &vs[2]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_hw9_vs20_a0, &vs[3]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_hw9_vs20_far, &vs[4]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
        device, d9_hw9_vs30, &vs[5]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_hw9_ps30, &ps[4]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_hw9_ps20, &ps[0]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_hw9_ps14, &ps[1]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_hw9_ps20_t0, &ps[2]);
    ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
        device, d9_hw9_ps11, &ps[3]);
    buffer[0] = d9_hw9_buffer(device, DEV9_CREATE_VERTEX_BUFFER, 0ul,
                              D9_HW9_OFFSET0, positions, sizeof(positions));
    buffer[1] = d9_hw9_buffer(device, DEV9_CREATE_VERTEX_BUFFER, 0ul,
                              D9_HW9_OFFSET1, rest, sizeof(rest));
    buffer[2] = d9_hw9_buffer(device, DEV9_CREATE_INDEX_BUFFER,
                              D9_FMT_INDEX16, 0u, d9_hw9_list,
                              sizeof(d9_hw9_list));
    if (decl[0] == 0 || decl[1] == 0 || vs[0] == 0 || vs[1] == 0 ||
        vs[2] == 0 || vs[3] == 0 || vs[4] == 0 ||
        (d9_vs_version >= D9_VS_3_0 && (vs[5] == 0 || ps[4] == 0)) ||
        ps[0] == 0 || ps[1] == 0 || ps[2] == 0 || ps[3] == 0 || buffer[0] == 0 ||
        buffer[1] == 0 || buffer[2] == 0) {
        failed = 0xfffffffful;
        /* A bit an object made: declarations, vertex and pixel shaders,
         * buffers. */
        d9_hx("HwVs9Made",
              (DWORD)(decl[0] != 0) | (DWORD)(decl[1] != 0) << 1 |
                  (DWORD)(vs[0] != 0) << 4 | (DWORD)(vs[1] != 0) << 5 |
                  (DWORD)(vs[2] != 0) << 6 | (DWORD)(vs[3] != 0) << 7 |
                  (DWORD)(vs[4] != 0) << 3 | (DWORD)(vs[5] != 0) << 2 |
                  (DWORD)(ps[4] != 0) << 11 |
                  (DWORD)(ps[0] != 0) << 8 | (DWORD)(ps[1] != 0) << 9 |
                  (DWORD)(ps[2] != 0) << 10 | (DWORD)(buffer[0] != 0) << 12 |
                  (DWORD)(buffer[1] != 0) << 13 |
                  (DWORD)(buffer[2] != 0) << 14);
    }

    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_LIGHTING,
                                                       0ul);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 0u, constants, 10u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 201u, distant, 2u);
    ((d9_ps_const_fn)device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_F])(
        device, 13u, threshold, 1u);
    ((d9_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
        device, D9_TS_PROJECTION, projection);
    for (c = 0ul; failed != 0xfffffffful && c < D9_HW9_CASES; ++c) {
        int buffers = c == 4ul || c == 7ul;
        int fixed = c == 3ul || c == 7ul || c == D9_HW9_CASE_PLANES_FF;
        HRESULT hr;

        if (d9_hw9_left_out(c)) {
            continue;
        }
        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, 0xff103050ul, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        if (c == 3ul || c == 9ul || c == D9_HW9_CASE_PLANES_FF) {
            ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
                device, D9_FVF_XYZ | D9_FVF_DIFFUSE | D9_FVF_TEX1);
        } else {
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(
                device, decl[buffers ? 1 : 0]);
        }
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(
            device, fixed ? 0 : vs[c == 8ul ? 1 : c == 12ul ? 3
                                   : c == 16ul ? 4 : c == 17ul ? 5
                                   : c == D9_HW9_CASE_PLANES ? 0
                                   : c >= 10ul ? 2 : 0]);
        if (c == 10ul || c == 11ul) {
            ((d9_ps_const_i_fn)
                 device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_I])(
                device, 0u, turns[c - 10ul], 1u);
            ((d9_ps_const_b_fn)
                 device->vtbl[DEV9_SET_VERTEX_SHADER_CONSTANT_B])(
                device, 0u, &choice[c - 10ul], 1u);
        }
        ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(
            device, c == 0ul || c == 7ul || c == 14ul ? 0
                    : c == 2ul ? ps[1]
                    : c == 3ul || c == D9_HW9_CASE_PLANES_FF ? ps[2]
                    : c == 15ul ? ps[3] : c == 17ul ? ps[4] : ps[0]);
        if (c == 5ul) {
            ((d9_clip_plane_fn)device->vtbl[DEV9_SET_CLIP_PLANE])(device, 0ul,
                                                                  plane);
            ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
                device, D9_RS_CLIPPLANEENABLE, 1ul);
        }
        if (c >= D9_HW9_CASE_PLANES) {
            for (i = 0ul; i < 4ul; ++i) {
                ((d9_clip_plane_fn)device->vtbl[DEV9_SET_CLIP_PLANE])(
                    device, plane_at[i], planes[i]);
            }
            ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
                device, D9_RS_CLIPPLANEENABLE, 0x25ul);
            if (fixed) {
                ((d9_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
                    device, 2ul /* D3DTS_VIEW */, view[0]);
            }
        }
        if (c == 6ul) {
            ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
                device, D9_RS_FOGCOLOR, 0x00f0e010ul);
            ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
                device, D9_RS_FOGENABLE, 1ul);
        }
        if (buffers) {
            ((d9_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
                device, 0u, buffer[0], D9_HW9_OFFSET0, 12u);
            ((d9_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
                device, 1u, buffer[1], D9_HW9_OFFSET1, 12u);
            ((d9_set_ps_fn)device->vtbl[DEV9_SET_INDICES])(device, buffer[2]);
            hr = ((d9_draw_indexed_fn)
                      device->vtbl[DEV9_DRAW_INDEXED_PRIMITIVE])(
                device, D9_PT_TRIANGLELIST, 0, 0u, 4u, 0u, 2u);
            ((d9_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(device, 1u,
                                                                 0, 0u, 0u);
        } else {
            hr = c >= 13ul && c <= 15ul
                ? ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                      device, D9_PT_LINELIST, 6u, lines, sizeof(lines[0]))
                : ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
                      device, D9_PT_TRIANGLELIST, 2u, list, sizeof(list[0]));
        }
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_CLIPPLANEENABLE, 0ul);
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
            device, D9_RS_FOGENABLE, 0ul);
        if (c == D9_HW9_CASE_PLANES_FF) {
            ((d9_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
                device, 2ul /* D3DTS_VIEW */, view[1]);
        }
        if (hr != 0 || !d9_hw9_grab(device, seen[c])) {
            failed |= 1ul << c;
        }
    }
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_INDICES])(device, 0);
    ((d9_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(device, 0u, 0, 0u,
                                                         0u);
    for (i = 0ul; i < 3ul; ++i) {
        d9_release(ps[i]);
        d9_release(buffer[i]);
    }
    d9_release(ps[3]);
    d9_release(ps[4]);
    d9_release(vs[4]);
    d9_release(vs[5]);
    for (i = 0ul; i < 2ul; ++i) {
        d9_release(decl[i]);
        d9_release(vs[i]);
        d9_release(vs[2ul + i]);
    }
    return failed;
}

/*
 * Technique9: ID3DXEffect::ValidateTechnique's calls in their order, as
 * d3dx9_27.dll makes them (read from its code, 2027-01-01): a layout of a
 * position and eight coordinate sets; a state block of that layout with no
 * shaders; the block captured; then each pass's own shaders and
 * ValidateDevice. A vertex shader that reads a normal or a tangent meets a
 * layout without one, and the answer must be one pass all the same:
 * F.E.A.R. gives a material whose technique is refused nothing to draw
 * with. On a software, a hardware and a mixed device, which is the game's.
 */
#define D9_TECHNIQUE_ROWS 6u
#define DEV9_BEGIN_STATE_BLOCK 60
#define DEV9_END_STATE_BLOCK 61
#define D9_BLOCK_CAPTURE 4
#define D9_BLOCK_APPLY 5
#define D9_CREATE_MIXED_VP 0x00000080ul

static int d9_technique9(D9_OBJECT *d3d, HWND window,
                         const D9_PRESENT *present)
{
    /* Each shader's inputs after the position, D3DDECLUSAGE | index << 16. */
    static const DWORD inputs[D9_TECHNIQUE_ROWS][5] = {
        { 1ul, 5ul, 0ul, 0ul, 0ul },                   /* a coordinate set */
        { 1ul, 3ul, 0ul, 0ul, 0ul },                   /* normal */
        { 4ul, 5ul, 3ul, 6ul, 7ul },                   /* and tangent, binormal */
        { 2ul, 1ul, 2ul, 0ul, 0ul },                   /* weights, indices */
        { 1ul, 10ul, 0ul, 0ul, 0ul },                  /* colour */
        { 4ul, 5ul, 0x10005ul, 0x20005ul, 0x70005ul }  /* four sets */
    };
    static const DWORD kinds[3] = {
        D9_CREATE_SOFTWARE_VP, D9_CREATE_HARDWARE_VP, D9_CREATE_MIXED_VP
    };
    static const char *const names[3] = { "Sw", "Hw", "Mixed" };
    DWORD kind;
    int pass = 1;

    if (d9_ps_version < D9_PS_2_0) {
        d9_line("Technique9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "technique9");
    for (kind = 0ul; kind < 3ul; ++kind) {
        D9_PRESENT own = *present;
        D9_OBJECT *device = 0;
        D9_OBJECT *layout = 0;
        D9_OBJECT *ps = 0;
        WORD elements[40];
        DWORD version;
        DWORD row;
        char key[48];
        HRESULT hr;
        UINT i;

        hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
            d3d, 0u, D9_DEVTYPE_HAL, window, kinds[kind], &own, &device);
        if (hr != 0 || device == 0) {
            wsprintfA(key, "Technique9%sDeviceHr", names[kind]);
            d9_hx(key, (DWORD)hr);
            continue;
        }
        for (i = 0u; i < 9u; ++i) {
            elements[i * 4u] = 0u;
            elements[i * 4u + 1u] =
                (WORD)(i == 0u ? 0u : 12u + (i - 1u) * 16u);
            elements[i * 4u + 2u] = (WORD)(i == 0u ? 2u : 3u);
            elements[i * 4u + 3u] =
                (WORD)(i == 0u ? 0u : 5u | ((i - 1u) << 8));
        }
        elements[36] = 0xffu;
        elements[37] = 0u;
        elements[38] = 17u;
        elements[39] = 0u;
        (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_DECLARATION])(
            device, (const DWORD *)elements, &layout);
        (void)((d9_create_ps_fn)device->vtbl[DEV9_CREATE_PIXEL_SHADER])(
            device, d9_ps_constant, &ps);
        /* D3DRS_DITHERENABLE, as F.E.A.R. leaves it: the runtime refuses
         * every technique under it, E_FAIL, for a card that does not claim
         * D3DPRASTERCAPS_DITHER, and the driver is not asked. */
        ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, 26ul, 1ul);
        for (version = 0ul; version < 2ul; ++version) {
            for (row = 0ul; row < D9_TECHNIQUE_ROWS; ++row) {
                DWORD code[40];
                D9_OBJECT *vs = 0;
                D9_OBJECT *block = 0;
                DWORD passes = 0ul;
                DWORD n = 0ul;
                DWORD r;
                HRESULT block_hr;

                /* vs_1_1 or vs_2_0: dcl the position and the inputs; mov
                 * oPos, v0; mov oT0, v1 and so on. A 2.0 instruction says
                 * its length. */
                code[n++] = version == 0ul ? 0xfffe0101ul : 0xfffe0200ul;
                for (r = 0ul; r <= inputs[row][0]; ++r) {
                    code[n++] = version == 0ul ? 0x0000001ful : 0x0200001ful;
                    code[n++] = 0x80000000ul |
                                (r == 0ul ? 0ul : inputs[row][r]);
                    code[n++] = 0x900f0000ul | r;
                }
                for (r = 0ul; r <= inputs[row][0]; ++r) {
                    code[n++] = version == 0ul ? 0x00000001ul : 0x02000001ul;
                    code[n++] = r == 0ul ? 0xc00f0000ul
                                         : 0xe00f0000ul | (r - 1ul);
                    code[n++] = 0x90e40000ul | r;
                }
                code[n++] = 0x0000fffful;
                hr = ((d9_create_ps_fn)device->vtbl[DEV9_CREATE_VERTEX_SHADER])(
                    device, code, &vs);
                if (hr != 0 || vs == 0) {
                    wsprintfA(key, "Technique9%sVs%lu%luHr", names[kind],
                              version + 1ul, row);
                    d9_hx(key, (DWORD)hr);
                    pass = 0;
                    continue;
                }
                (void)((d9_plain_fn)device->vtbl[DEV9_BEGIN_STATE_BLOCK])(
                    device);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(
                    device, layout);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
                block_hr = ((HRESULT (WINAPI *)(D9_OBJECT *, D9_OBJECT **))
                            device->vtbl[DEV9_END_STATE_BLOCK])(device,
                                                                &block);
                if (block != 0) {
                    block_hr |= ((d9_plain_fn)block->vtbl[D9_BLOCK_CAPTURE])(
                        block);
                }
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_DECLARATION])(
                    device, layout);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device,
                                                                     vs);
                ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device,
                                                                    ps);
                hr = ((d9_validate_fn)device->vtbl[DEV9_VALIDATE_DEVICE])(
                    device, &passes);
                if (hr != 0 || passes != 1ul || block_hr != 0) {
                    wsprintfA(key, "Technique9%sV%lu%lu", names[kind],
                              version + 1ul, row);
                    d9_hx(key, (DWORD)hr);
                    if (block_hr != 0) {
                        d9_hx("Technique9BlockHr", (DWORD)block_hr);
                    }
                    /* Software vertices: Direct3D refuses a vs_1_1 whose
                     * input the layout has not (D3DERR_INVALIDCALL), by a
                     * rule of its own. Noted, not judged. */
                    if (kind != 0ul) {
                        pass = 0;
                    }
                }
                if (block != 0) {
                    (void)((d9_plain_fn)block->vtbl[D9_BLOCK_APPLY])(block);
                }
                d9_release(block);
                d9_release(vs);
            }
        }
        d9_release(ps);
        d9_release(layout);
        wsprintfA(key, "Technique9%sLeft", names[kind]);
        d9_hx(key, (DWORD)((d9_release_fn)device->vtbl[COM_RELEASE])(device));
    }
    d9_line("Technique9", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * Dyn9 (2026-12-27): one dynamic write-only vertex buffer, filled and
 * drawn sixteen times a frame, a quad of its own colour in each cell of a
 * 4 x 4 grid - as 3DMark03 fills its buffers. The driver keeps such a
 * buffer in the texture pool, read in place, and renames it at a
 * discarding lock while the GPU still reads it. Pass 0 discards at every
 * lock, pass 1 appends with NOOVERWRITE after one discard, pass 2 locks
 * with no flags (the driver waits). Each cell's centre must be its own
 * quad's colour; Dyn9Pointers is how many addresses the locks returned.
 */
#define D9_LOCK_NOOVERWRITE 0x00001000ul
#define D9_TS_WORLD 256ul
#define D9_TS_VIEW 2ul
#define D9_DYN9_QUADS 16ul

typedef HRESULT (WINAPI *d9_draw_fn)(D9_OBJECT *, DWORD, UINT, UINT);

typedef struct d9_dyn9_vertex {
    float x;
    float y;
    float z;
    DWORD colour;
} D9_DYN9_VERTEX;

static DWORD d9_dyn9_colour(DWORD pass, DWORD q)
{
    return 0xff000000ul | ((q * 16ul + 8ul) << 16) |
           (((15ul - q) * 16ul) << 8) | (0x30ul + pass * 0x50ul);
}

static int d9_dyn9(D9_OBJECT *device)
{
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,  0.0f, 0.0f, 0.0f, 1.0f
    };
    static DWORD seen[D9_SIDE * D9_SIDE];
    D9_OBJECT *buffer = 0;
    DWORD pointers[3 * D9_DYN9_QUADS];
    DWORD distinct = 0ul;
    DWORD pass;
    DWORD q;
    DWORD i;
    char key[32];
    HRESULT hr;
    int ok = 1;

    d9_line("Stage", "dyn9");
    hr = ((d9_create_buffer_fn)device->vtbl[DEV9_CREATE_VERTEX_BUFFER])(
        device, 8192u, D9_USAGE_DYNAMIC | D9_USAGE_WRITEONLY,
        D9_FVF_XYZ | D9_FVF_DIFFUSE, D9_POOL_DEFAULT, &buffer, 0);
    d9_hx("Dyn9CreateHr", (DWORD)hr);
    if (hr != 0 || buffer == 0) {
        d9_line("Dyn9", "FAIL");
        return 0;
    }
    ((d9_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(device, D9_TS_WORLD,
                                                        identity);
    ((d9_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(device, D9_TS_VIEW,
                                                        identity);
    ((d9_transform_fn)device->vtbl[DEV9_SET_TRANSFORM])(
        device, D9_TS_PROJECTION, identity);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_CULLMODE,
                                                       D9_CULL_NONE);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(device, D9_RS_LIGHTING,
                                                       0ul);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_PIXEL_SHADER])(device, 0);
    ((d9_set_ps_fn)device->vtbl[DEV9_SET_VERTEX_SHADER])(device, 0);
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(device,
                                            D9_FVF_XYZ | D9_FVF_DIFFUSE);
    for (pass = 0ul; pass < 3ul; ++pass) {
        DWORD bad = 0ul;

        ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(
            device, 0ul, 0, D9_CLEAR_TARGET, 0xff000000ul, 1.0f, 0ul);
        ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
        for (q = 0ul; q < D9_DYN9_QUADS; ++q) {
            static const BYTE corner[6] = { 0u, 1u, 2u, 1u, 3u, 2u };
            D9_DYN9_VERTEX *v = 0;
            float x0 = -1.0f + 0.5f * (float)(q & 3ul) + 0.05f;
            float y0 = 1.0f - 0.5f * (float)(q >> 2) - 0.05f;
            UINT at = pass == 1ul ? (UINT)(q * 6ul * sizeof(*v)) : 0u;
            DWORD flags = pass == 0ul ? D9_LOCK_DISCARD
                          : pass == 1ul ? (q == 0ul ? D9_LOCK_DISCARD
                                                    : D9_LOCK_NOOVERWRITE)
                          : 0ul;
            DWORD c;

            hr = ((d9_buffer_lock_fn)buffer->vtbl[BUF9_LOCK])(
                buffer, at, (UINT)(6ul * sizeof(*v)), (void **)&v, flags);
            if (hr != 0 || v == 0) {
                ok = 0;
                break;
            }
            pointers[pass * D9_DYN9_QUADS + q] = (DWORD)v - at;
            for (c = 0ul; c < 6ul; ++c) {
                v[c].x = x0 + ((corner[c] & 1u) != 0u ? 0.4f : 0.0f);
                v[c].y = y0 - ((corner[c] & 2u) != 0u ? 0.4f : 0.0f);
                v[c].z = 0.5f;
                v[c].colour = d9_dyn9_colour(pass, q);
            }
            ((d9_plain_fn)buffer->vtbl[BUF9_UNLOCK])(buffer);
            ((d9_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(
                device, 0u, buffer, 0u, (UINT)sizeof(*v));
            hr = ((d9_draw_fn)device->vtbl[DEV9_DRAW_PRIMITIVE])(
                device, 4ul /* D3DPT_TRIANGLELIST */,
                pass == 1ul ? (UINT)(q * 6ul) : 0u, 2u);
            if (hr != 0) {
                ok = 0;
            }
        }
        ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
        if (!d9_hw9_grab(device, seen)) {
            ok = 0;
            continue;
        }
        for (q = 0ul; q < D9_DYN9_QUADS; ++q) {
            DWORD x = (q & 3ul) * 16ul + 8ul;
            DWORD y = (q >> 2) * 16ul + 8ul;
            DWORD got = seen[y * D9_SIDE + x];

            if (!d9_matches(got, d9_dyn9_colour(pass, q))) {
                if (bad == 0ul) {
                    wsprintfA(key, "Dyn9Pass%luCell%luGot", pass, q);
                    d9_hx(key, got);
                    wsprintfA(key, "Dyn9Pass%luCell%luWant", pass, q);
                    d9_hx(key, d9_dyn9_colour(pass, q));
                }
                ++bad;
            }
        }
        wsprintfA(key, "Dyn9Pass%luBad", pass);
        d9_hx(key, bad);
        if (bad != 0ul) {
            ok = 0;
        }
    }
    for (i = 0ul; i < 3ul * D9_DYN9_QUADS; ++i) {
        DWORD j;

        for (j = 0ul; j < i && pointers[j] != pointers[i]; ++j) {
        }
        if (j == i) {
            ++distinct;
        }
    }
    d9_hx("Dyn9Pointers", distinct);
    d9_hx("Dyn9First", pointers[0]);
    ((d9_stream_fn)device->vtbl[DEV9_SET_STREAM_SOURCE])(device, 0u, 0, 0u,
                                                         0u);
    d9_release(buffer);
    d9_line("Dyn9", ok ? "PASS" : "FAIL");
    return ok;
}

static int d9_hw9(D9_OBJECT *d3d, HWND window, D9_PRESENT *present)
{
    DWORD c;
    DWORD i;
    int pass = 1;

    if (d9_vs_version <= 0xfffe0000ul || d9_ps_version < D9_PS_2_0) {
        d9_line("HwVs9", "SKIP-NOT-CLAIMED");
        return 1;
    }
    for (i = 0ul; i < 2ul; ++i) {
        D9_OBJECT *device = 0;
        D9_PRESENT own = *present;
        DWORD failed;
        HRESULT hr;

        d9_line("Stage", i == 0ul ? "hwvs9-software" : "hwvs9-hardware");
        hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
            d3d, 0u, D9_DEVTYPE_HAL, window,
            i == 0ul ? D9_CREATE_SOFTWARE_VERTEXPROCESSING
                     : D9_CREATE_HARDWARE_VERTEXPROCESSING, &own, &device);
        d9_hx(i == 0ul ? "HwVs9SoftwareHr" : "HwVs9HardwareHr", (DWORD)hr);
        if (hr != 0 || device == 0) {
            d9_line("HwVs9", "NO-DEVICE");
            return 0;
        }
        failed = d9_hw9_scenes(device, d9_hw9_seen[i]);
        d9_hx(i == 0ul ? "HwVs9SoftwareFailed" : "HwVs9HardwareFailed",
              failed);
        if (i == 1ul && !d9_dyn9(device)) {
            pass = 0;
        }
        d9_release(device);
        if (failed != 0ul) {
            pass = 0;
        }
    }
    for (c = 0ul; c < D9_HW9_CASES; ++c) {
        DWORD differ = 0ul;
        DWORD drawn = 0ul;
        DWORD first = 0xfffffffful;
        char key[32];

        if (d9_hw9_left_out(c)) {
            continue;
        }
        for (i = 0ul; i < D9_HW9_PIXELS; ++i) {
            if (d9_hw9_seen[0][c][i] != d9_hw9_seen[0][c][0]) {
                ++drawn;
            }
            if (!d9_matches(d9_hw9_seen[1][c][i], d9_hw9_seen[0][c][i])) {
                if (first == 0xfffffffful) {
                    first = i;
                }
                ++differ;
            }
        }
        wsprintfA(key, "HwVs9Case%lu", c);
        d9_hx(key, differ);
        /* A case the software device left blank tests nothing. */
        if (differ > D9_HW9_EDGE ||
            drawn < (c >= 13ul && c <= 15ul ? 200ul : D9_HW9_PIXELS / 8ul)) {
            i = D9_HW9_PIXELS / 2ul + D9_SIDE / 2u;
            wsprintfA(key, "HwVs9Case%luDrawn", c);
            d9_hx(key, drawn);
            wsprintfA(key, "HwVs9Case%luWant", c);
            d9_hx(key, d9_hw9_seen[0][c][i]);
            wsprintfA(key, "HwVs9Case%luGot", c);
            d9_hx(key, d9_hw9_seen[1][c][i]);
            wsprintfA(key, "HwVs9Case%luFirst", c);
            d9_hx(key, first);
            pass = 0;
        }
    }
    d9_line("HwVs9", pass ? "PASS" : "FAIL");
    return pass;
}


/*
 * "/textures": more managed textures than a driver table or its video
 * memory holds, each drawn and read back. GTA San Andreas's buildings and
 * streets turn black after half an hour on M-VEYK4N, faster when driving,
 * and come back after the menu (docs\issues\2026-12-28-cezanne-gta-sa-
 * buildings-black.md).
 *   Many     5,000 of 16x16, all live: past the 4,096 texture records.
 *   Heap     640 of 256x256, 160 MiB: past the t630's 128 MiB heap, so
 *            the runtime must evict; drawn twice.
 *   Churn    12,000 of 16x16 made, drawn and released 64 at a time: a
 *            record or a block lost with each would run out.
 * Every texture has one colour, never black, by its number; 64 a frame,
 * each in its own 8x8 cell. ...Bad counts the cells that read wrong, and
 * ...Black those of them that read black. "/textures:N" runs stage N
 * (1 Many, 2 Churn, 3 Heap) alone, on a device of its own; 4 is Many with
 * hardware vertex processing and untransformed vertices, GTA's path.
 */
#define D9_PRESS_MAX   5000u
#define D9_PRESS_BATCH 64u

static D9_OBJECT *d9_press_textures[D9_PRESS_MAX];
/* What the first wrong cell of a stage read. */
static DWORD d9_press_first_pixel;
/* Stage 4: XYZ vertices on a hardware vertex processing device. */
static int d9_press_hardware;

#define D9_PRESS_HARDWARE_VP 0x00000040ul
#define D9_PRESS_FVF_XYZ     0x00000002ul
#define D9_PRESS_RS_LIGHTING 137ul

static DWORD d9_press_colour(UINT index)
{
    return 0xff000000ul | (((index & 7ul) * 32ul + 16ul) << 16) |
           ((((index >> 3) & 7ul) * 32ul + 16ul) << 8) |
           (((index >> 6) & 7ul) * 32ul + 16ul);
}

static D9_OBJECT *d9_press_texture(D9_OBJECT *device, UINT side, UINT index)
{
    D9_OBJECT *texture = 0;
    D9_LOCKED locked;
    DWORD colour = d9_press_colour(index);
    HRESULT hr;
    UINT x;
    UINT y;

    hr = ((d9_create_texture_fn)device->vtbl[DEV9_CREATE_TEXTURE])(
        device, side, side, 1u, 0ul, D9_FMT_A8R8G8B8, D9_POOL_MANAGED,
        &texture, 0);
    if (hr != 0 || texture == 0) {
        return 0;
    }
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_tex_lock_fn)texture->vtbl[TEX9_LOCK_RECT])(texture, 0u,
                                                         &locked, 0, 0ul);
    if (hr != 0 || locked.bits == 0) {
        d9_release(texture);
        return 0;
    }
    for (y = 0u; y < side; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);

        for (x = 0u; x < side; ++x) {
            row[x] = colour;
        }
    }
    ((d9_tex_unlock_fn)texture->vtbl[TEX9_UNLOCK_RECT])(texture, 0u);
    return texture;
}

/* Textures first..first + count - 1 (count up to 64) drawn and read; the
 * wrong ones added to *bad, the black ones to *black, and the first wrong
 * index kept in *first_bad. 0 when a draw failed or nothing was read. */
static int d9_press_batch(D9_OBJECT *device, D9_OBJECT *const *textures,
                          UINT first, UINT count, DWORD *bad, DWORD *black,
                          DWORD *first_bad)
{
    D9_OBJECT *surface = 0;
    D9_SURFACE_DESC desc;
    D9_LOCKED locked;
    HRESULT hr;
    UINT i;
    int k;
    int ok = 1;

    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    for (i = 0u; i < count; ++i) {
        float x0 = (float)((i & 7u) * 8u);
        float y0 = (float)((i >> 3) * 8u);
        D9_TEX_VERTEX v[6];
        float clip[6][5];

        for (k = 0; k < 6; ++k) {
            v[k].z = 0.5f;
            v[k].rhw = 1.0f;
            v[k].u = 0.5f;
            v[k].v = 0.5f;
        }
        v[0].x = x0;        v[0].y = y0;
        v[1].x = x0 + 8.0f; v[1].y = y0;
        v[2].x = x0;        v[2].y = y0 + 8.0f;
        v[3] = v[1];
        v[4].x = x0 + 8.0f; v[4].y = y0 + 8.0f;
        v[5] = v[2];
        ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul,
                                                            textures[i]);
        /* The default transforms are identity: clip space. */
        for (k = 0; k < 6; ++k) {
            clip[k][0] = v[k].x / 32.0f - 1.0f;
            clip[k][1] = 1.0f - v[k].y / 32.0f;
            clip[k][2] = 0.5f;
            clip[k][3] = 0.5f;
            clip[k][4] = 0.5f;
        }
        hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
            device, D9_PT_TRIANGLELIST, 2u,
            d9_press_hardware ? (const void *)clip : (const void *)v,
            d9_press_hardware ? sizeof(clip[0]) : sizeof(D9_TEX_VERTEX));
        ok = ok && hr == 0;
    }
    ((d9_set_texture_fn)device->vtbl[DEV9_SET_TEXTURE])(device, 0ul, 0);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);

    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&desc, sizeof(desc));
    ((d9_desc_fn)surface->vtbl[SURF9_GET_DESC])(surface, &desc);
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    if (hr != 0 || locked.bits == 0) {
        d9_release(surface);
        return 0;
    }
    for (i = 0u; i < count; ++i) {
        DWORD got = d9_pixel(&locked, desc.format, (i & 7u) * 8u + 4u,
                             (i >> 3) * 8u + 4u, &k);

        ok = ok && k;
        if (!d9_matches(got, d9_press_colour(first + i))) {
            if (*bad == 0ul) {
                *first_bad = first + i;
                d9_press_first_pixel = got;
            }
            ++*bad;
            if ((got & 0x00fffffful) == 0ul) {
                ++*black;
            }
        }
    }
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    return ok;
}

static int d9_press_report(const char *name, UINT made, UINT wanted, int ok,
                           DWORD bad, DWORD black, DWORD first_bad,
                           DWORD start)
{
    char key[40];
    int pass = ok && made == wanted && bad == 0ul;

    wsprintfA(key, "%sMade", name);
    d9_hx(key, made);
    wsprintfA(key, "%sBad", name);
    d9_hx(key, bad);
    wsprintfA(key, "%sBlack", name);
    d9_hx(key, black);
    wsprintfA(key, "%sFirstBad", name);
    d9_hx(key, first_bad);
    wsprintfA(key, "%sFirstPixel", name);
    d9_hx(key, d9_press_first_pixel);
    d9_press_first_pixel = 0ul;
    wsprintfA(key, "%sMs", name);
    d9_hx(key, GetTickCount() - start);
    d9_line(name, pass ? "PASS" : "FAIL");
    return pass;
}

/* wanted textures live at once, drawn rounds times over. */
static int d9_press_live(D9_OBJECT *device, const char *name, UINT side,
                         UINT wanted, UINT rounds)
{
    DWORD start = GetTickCount();
    DWORD bad = 0ul;
    DWORD black = 0ul;
    DWORD first_bad = 0xfffffffful;
    UINT made;
    UINT at;
    UINT round;
    int ok = 1;

    d9_line("Stage", name);
    for (made = 0u; made < wanted; ++made) {
        d9_press_textures[made] = d9_press_texture(device, side, made);
        if (d9_press_textures[made] == 0) {
            break;
        }
    }
    for (round = 0u; round < rounds; ++round) {
        for (at = 0u; at < made; at += D9_PRESS_BATCH) {
            UINT count = made - at < D9_PRESS_BATCH ? made - at
                                                    : D9_PRESS_BATCH;

            ok = d9_press_batch(device, &d9_press_textures[at], at, count,
                                &bad, &black, &first_bad) && ok;
        }
    }
    for (at = 0u; at < made; ++at) {
        d9_release(d9_press_textures[at]);
        d9_press_textures[at] = 0;
    }
    return d9_press_report(name, made, wanted, ok, bad, black, first_bad,
                           start);
}

static int d9_press_churn(D9_OBJECT *device, UINT wanted)
{
    DWORD start = GetTickCount();
    DWORD bad = 0ul;
    DWORD black = 0ul;
    DWORD first_bad = 0xfffffffful;
    UINT made = 0u;
    int ok = 1;

    d9_line("Stage", "Churn");
    while (ok && made < wanted) {
        UINT first = made;
        UINT n;
        UINT i;

        for (n = 0u; n < D9_PRESS_BATCH && made < wanted; ++n) {
            d9_press_textures[n] = d9_press_texture(device, 16u, made);
            if (d9_press_textures[n] == 0) {
                ok = 0;
                break;
            }
            ++made;
        }
        ok = d9_press_batch(device, d9_press_textures, first, n, &bad,
                            &black, &first_bad) && ok;
        for (i = 0u; i < n; ++i) {
            d9_release(d9_press_textures[i]);
            d9_press_textures[i] = 0;
        }
    }
    return d9_press_report("Churn", made, wanted, ok, bad, black, first_bad,
                           start);
}

static int d9_pressure(D9_OBJECT *d3d, HWND window, int stage)
{
    D9_OBJECT *device = 0;
    D9_PRESENT present;
    HRESULT hr;
    int pass = 1;

    d9_press_hardware = stage == 4;
    d9_zero(&present, sizeof(present));
    present.width = D9_SIDE;
    present.height = D9_SIDE;
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window,
        d9_press_hardware ? D9_PRESS_HARDWARE_VP
                          : D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        return 0;
    }
    ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, (d9_press_hardware ? D9_PRESS_FVF_XYZ : D9_FVF_XYZRHW) |
                    D9_FVF_TEX1);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_PRESS_RS_LIGHTING, 0ul);
    if (stage == 0 || stage == 1 || stage == 4) {
        pass = d9_press_live(device, "Many", 16u, D9_PRESS_MAX, 1u);
    }
    if (stage == 0 || stage == 2) {
        pass = d9_press_churn(device, 12000u) && pass;
    }
    if (stage == 0 || stage == 3) {
        pass = d9_press_live(device, "Heap", 256u, 640u, 2u) && pass;
    }
    d9_release(device);
    return pass;
}

void __stdcall V9xD3d9ProbeEntry(void)
{
    HMODULE module;
    d9_create_fn create;
    D9_OBJECT *d3d;
    D9_OBJECT *device = 0;
    D9_MODE mode;
    D9_PRESENT present;
    WNDCLASSA window_class;
    HWND window;
    HRESULT hr;
    int pass;

    CreateDirectoryA("C:\\V9XDIAG", 0);
    d9_file = CreateFileA(D9_TEXT_PATH, GENERIC_WRITE, FILE_SHARE_READ, 0,
                          CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, 0);
    d9_line("[V9xD3d9]Build", V9X_BUILD_ID);
    if (!v9x_probe_lock_take()) {
        d9_finish("BUSY", 3u);
    }

    d9_line("Stage", "direct3dcreate9");
    module = LoadLibraryA("D3D9.DLL");
    create = module != 0
        ? (d9_create_fn)GetProcAddress(module, "Direct3DCreate9") : 0;
    if (create == 0) {
        d9_finish("NO-D3D9", 2u);
    }
    d3d = create(D9_SDK_VERSION);
    d9_hx("Created", d3d != 0);
    if (d3d == 0) {
        d9_finish("NO-D3D9", 2u);
    }
    d9_zero(&mode, sizeof(mode));
    hr = ((d9_mode_fn)d3d->vtbl[D3D9_GET_ADAPTER_DISPLAY_MODE])(d3d, 0u,
                                                                &mode);
    d9_hx("ModeHr", (DWORD)hr);
    d9_hx("ModeWidth", mode.width);
    d9_hx("ModeHeight", mode.height);
    d9_hx("ModeFormat", mode.format);
    d9_caps(d3d);
    d9_formats(d3d, mode.format);

    d9_line("Stage", "window");
    d9_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = d9_window_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "Velocity9xD3d9ProbeWindow";
    RegisterClassA(&window_class);
    window = CreateWindowExA(0ul, window_class.lpszClassName,
                             "Velocity9x Direct3D 9 probe", WS_POPUP, 0, 0,
                             D9_SIDE, D9_SIDE, 0, 0, window_class.hInstance,
                             0);
    if (window == 0) {
        d9_release(d3d);
        d9_finish("NO-WINDOW", 2u);
    }
    ShowWindow(window, SW_SHOWNORMAL);

    /* "/poolz:N": PoolZ9's stage N alone, no other row. */
    {
        const char *line = GetCommandLineA();

        while (line != 0 && *line != '\0') {
            if (line[0] == '/' && line[1] == 'p' && line[2] == 'o' &&
                line[3] == 'o' && line[4] == 'l' && line[5] == 'z' &&
                line[6] == ':' && line[7] >= '1' && line[7] <= '5') {
                pass = d9_poolz9(d3d, window, mode.width, mode.height,
                                 line[7] - '0');
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
            }
            /* "/poolrt:N": PoolRT9's stage N alone, no other row; 4 is the
             * whole row. */
            if (line[0] == '/' && line[1] == 'p' && line[2] == 'o' &&
                line[3] == 'o' && line[4] == 'l' && line[5] == 'r' &&
                line[6] == 't' && line[7] == ':' && line[8] >= '1' &&
                line[8] <= '4') {
                pass = d9_poolrt9(d3d, window, mode.width, mode.height,
                                  line[8] - '0');
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
            }
            /* "/hwvs": a vs_1_1 on the driver (measurement build). */
            if (line[0] == '/' && line[1] == 'h' && line[2] == 'w' &&
                line[3] == 'v' && line[4] == 's') {
                d9_hwvs(d3d, window);
                d9_hwvs_fog(d3d, window, 1);
                d9_hwvs_fog(d3d, window, 0);
                d9_hwvs_range(d3d, window, 1);
                d9_hwvs_range(d3d, window, 0);
                d9_hwvs_types(d3d, window);
                d9_hwvs_rtt(d3d, window);
                d9_hwvs_shadow(d3d, window, 1);
                d9_hwvs_shadow(d3d, window, 0);
                d9_hwvs_texgen(d3d, window, 1);
                d9_hwvs_texgen(d3d, window, 0);
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish("DONE", 0u);
            }
            /* "/textures": more textures than the driver holds. */
            if (line[0] == '/' && line[1] == 't' && line[2] == 'e' &&
                line[3] == 'x' && line[4] == 't') {
                pass = d9_pressure(
                    d3d, window,
                    line[9] == ':' && line[10] >= '1' && line[10] <= '4'
                        ? line[10] - '0' : 0);
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
            }
            /* "/lost": draws that go missing, counted. */
            if (line[0] == '/' && line[1] == 'l' && line[2] == 'o' &&
                line[3] == 's' && line[4] == 't') {
                d9_lost(d3d, window, 0, mode.format);
                d9_lost(d3d, window, 1, mode.format);
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish("DONE", 0u);
            }
            /* "/gputime": CPU against GPU time on known work. */
            if (line[0] == '/' && line[1] == 'g' && line[2] == 'p' &&
                line[3] == 'u' && line[4] == 't') {
                /* "/gputime:N" runs the small-draw tests 10 x N times
                 * longer, enough samples for V9XPROF to split a draw. */
                if (line[8] == ':' && line[9] >= '1' && line[9] <= '9') {
                    d9_gt_scale = 10u * (UINT)(line[9] - '0');
                }
                d9_gputime(d3d, window);
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish("DONE", 0u);
            }
            if (line[0] == '/' && line[1] == 'f' && line[2] == 'l' &&
                line[3] == 'i' && line[4] == 'p' && line[5] == 'c') {
                /* "/flipcopy": FlipCopy9 alone. */
                pass = d9_flipcopy9(d3d, window, mode.width, mode.height);
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
            }
            /* "/rtflip:N": RTFlip9's variant N alone. */
            if (line[0] == '/' && line[1] == 'r' && line[2] == 't' &&
                line[3] == 'f' && line[4] == 'l' && line[5] == 'i' &&
                line[6] == 'p' && line[7] == ':' && line[8] >= '1' &&
                line[8] <= '4') {
                pass = d9_rtflip9(d3d, window, mode.width, mode.height,
                                  line[8] - '0');
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
            }
            ++line;
        }
    }

    d9_line("Stage", "createdevice");
    d9_zero(&present, sizeof(present));
    present.width = D9_SIDE;
    present.height = D9_SIDE;
    present.format = 0ul;               /* D3DFMT_UNKNOWN: the desktop's */
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_release(d3d);
        d9_finish("NO-DEVICE", 1u);
    }

    /* "/biasunit": the depth biases' units, no other row. */
    {
        const char *line = GetCommandLineA();

        while (line != 0 && *line != '\0') {
            if (line[0] == '/' && line[1] == 'b' && line[2] == 'i' &&
                line[3] == 'a' && line[4] == 's') {
                d9_bias_units(device);
                d9_release(device);
                d9_release(d3d);
                DestroyWindow(window);
                d9_finish("DONE", 0u);
            }
            ++line;
        }
    }

    pass = d9_draw(device);
    pass = d9_scissor(device) && pass;
    pass = d9_ps20(device) && pass;
    pass = d9_ps14(device) && pass;
    pass = d9_ps13(device) && pass;
    pass = d9_sets9(device) && pass;
    pass = d9_ps20_math(device) && pass;
    pass = d9_ps20_bias(device) && pass;
    pass = d9_cull9(device) && pass;
    pass = d9_blend9(device) && pass;
    pass = d9_texalpha9(device) && pass;
    pass = d9_depth(device) && pass;
    pass = d9_bias9(device) && pass;
    pass = d9_sampler9(device) && pass;
    pass = d9_size9(device) && pass;
    pass = d9_stencil9(device) && pass;
    pass = d9_volume9(device) && pass;
    pass = d9_float9(device) && pass;
    pass = d9_point9(device, d3d) && pass;
    pass = d9_line9(device) && pass;
    pass = d9_mip9(device) && pass;
    pass = d9_npot9(device) && pass;
    pass = d9_contexts(d3d, device) && pass;
    pass = d9_vs20_outputs(device) && pass;
    pass = d9_sm3_outputs(device) && pass;
    pass = d9_sm3_flow(device) && pass;
    pass = d9_sm3_vpos_vface(device) && pass;
    pass = d9_sm3_lod_deriv(device) && pass;
    pass = d9_sm3_constants(device) && pass;
    pass = d9_sm3_temps(device) && pass;
    pass = d9_sm3_long(device) && pass;
    pass = d9_sm3_limits(device) && pass;
    pass = d9_floatrt9(device) && pass;
    pass = d9_floatwide9(device) && pass;
    pass = d9_srgb9(device) && pass;
    pass = d9_lockrect9(device) && pass;
    pass = d9_signed9(device) && pass;
    pass = d9_grey9(device) && pass;
    pass = d9_query9(device) && pass;
    pass = d9_validate9(device) && pass;
    pass = d9_plain9(device) && pass;
    pass = d9_kill9(device) && pass;

    d9_line("Stage", "present");
    hr = ((d9_present_fn)device->vtbl[DEV9_PRESENT])(device, 0, 0, 0, 0);
    d9_hx("PresentHr", (DWORD)hr);

    d9_line("Stage", "release");
    d9_release(device);
    pass = d9_technique9(d3d, window, &present) && pass;
    pass = d9_hw9(d3d, window, &present) && pass;
    pass = d9_alpha9(d3d, window, mode.width, mode.height) && pass;
    pass = d9_poolz9(d3d, window, mode.width, mode.height, 0) && pass;
    d9_release(d3d);
    DestroyWindow(window);
    d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
}
