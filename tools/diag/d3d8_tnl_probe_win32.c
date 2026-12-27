#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "probe_lock.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

/*
 * V9XTNLP.EXE: the Direct3D 8 T&L conformance probe (2026-12-18).
 *
 * The same scenes are drawn twice: on a HAL device with software vertex
 * processing, where the runtime transforms, lights and clips and sends
 * pre-transformed vertices, and on one with hardware vertex processing,
 * where this driver's T&L device (vertex kernels, or its CPU path) does.
 * Each scene's 128x128 back buffer is read at a 16x16 grid of pixel
 * centres and the two compared; a scene passes when no more than
 * TNLP_ALLOWED samples differ by more than TNLP_TOLERANCE in a channel
 * (edges clipped by different clippers may land a pixel apart).
 *
 * Scenes: an 8x8 grid of quads, rotated and pushed into a perspective,
 *   Base       unlit, texture times diffuse
 *   Lit        a directional and a point light, specular
 *   Ttf2       stage 0 through a COUNT2 matrix (scale, row 2 translation)
 *   TwoStage   stage 1 on set 1 through its own matrix, modulated
 *   GenNormal  camera-space normal, COUNT2
 *   GenPos     camera-space position, COUNT2
 *   GenRefl    camera-space reflection vector, COUNT2, local viewer
 *   Projected  camera-space position, COUNT3 | PROJECTED
 *   Fog        linear vertex fog to red
 *   Blend      XYZB1, two world matrices, VERTEXBLEND 1WEIGHTS
 *   NearClip   the grid through the near plane
 *   Shader     a ps.1.1 (tex t0, mov r0, t0) over object-space vertices
 *   ...
 *   IndexBlend XYZB2 | LASTBETA_UBYTE4, one weight, two world matrices
 *              a vertex picked by index among five (5 to 7, 40, 41), lit
 *   IndexRow   XYZB1 | LASTBETA_UBYTE4, 0WEIGHTS, matrix 40 or 41 by row
 *   IndexCol   0WEIGHTS, matrix 5 to 7 by column
 *   VsBase     a vs.1.1: m4x4 to oPos, diffuse and both sets through
 *   VsLit      a vs.1.1 lighting the diffuse by one direction
 *   VsSkin     a vs.1.1 choosing one of two matrices, and a colour past
 *              c[a0.x + 31], by a0 from the texture coordinate
 *   VsMath     a vs.1.1's frc, expp, logp, lit, sge, slt, rcp, rsq, min
 *              into the colours
 *   VsDefault  a vs.1.1 writing oD0.xyz alone, drawn with the diffuse's
 *              alpha blending and specular on: the defaults of oD0.w and
 *              oD1 as each device has them
 *   VsAlt      the matrix (two equal copies, c18 and c22) and the colour
 *              (c40, c44) by a0 alternating vertex by vertex (column
 *              parity), so a thread's two vertices differ; copies that
 *              differed would fold the grid over itself
 *   VsHigh     the same from c70 up: constants past the first 64
 *   VsAltCol   VsAlt's a0 for the colour alone, the position direct
 *   VsColHigh  the same, its colours at c80 and c84 (push constant GRFs
 *              past 32)
 *   VsColImm   a0 40 or 44, the colour c[a0.x + 1]: an address immediate
 *              under two vertices' different a0
 *   VsBones    two-bone skinning as 3DMark 2001 SE's Lobby writes it: a0
 *              from the vertex's FLOAT4 indices twice, three rows each
 *              for position and normal, weighted, lit
 *   VsBone1    its first bone alone, position only
 *   VsBone1T   the same, a0 from a temporary
 *   VsBoneCol  a0 as VsBones' first bone, the colour its first row
 *              (c50, c53, c56 coloured), the position direct
 *   VsBoneCol2 the same, the colour half rows 1 and 2, all three read
 *   VsBoneCol3 the colour row 1 alone, c[a0.x + 1]
 *   VsBoneCol4 the colour row 2 alone, c[a0.x + 2]
 *   VsPs       VsBase under Shader's ps.1.1 (tex t0, mov r0, t0)
 *   VsPsTci    the same, stage 0 reading set 1 (TEXCOORDINDEX 1)
 *   (these only where the hardware device runs vertex shaders 1.1)
 *
 * Pixel shader pairs (2026-12-20, where PixelShaderVersion is 1.2 or
 * more): the software device draws a program of the first instructions,
 * the hardware device one of 1.1's texreg2 and texm3x2 or 1.2's that
 * must give the same picture. Stages 1 to 3 read constant coordinates
 * through a texture matrix (row 2 of a 2D set), every stage the same
 * texture, whose texels are (u, v, (u + v) / 2, 1). The software
 * device's texbem reads set 1 zeroed in the vertices instead: the
 * runtime's software vertex processing transforms only the stages before
 * the first whose COLOROP is DISABLE, pixel shader or not, and stage 1's
 * is (PsTexMat below; docs\plans\hd4600-tnl-gaps.md).
 *   PsDp4Cmp   dp4 and cmp against dp3 + mad and lrp
 *   PsReg2Rgb  texreg2rgb against texbem (identity matrix, coords 0)
 *   PsM3x2Tex  texm3x2pad/tex on rows (1,0,0), (0,1,0) against texbem
 *   PsDp3Tex   texdp3tex on (1,0,0) against texbem's (r, 0)
 *   PsM3x3     texm3x3 on the identity rows against tex t0
 *   PsDp3      texdp3 on (1,0,0) against dp3 with c0 (1,0,0)
 *
 * Vertex shader points (2026-12-20), the grid's vertices as a point list
 * through a vs.1.1, judged by the pixels they light as Points:
 *   VsPoints   oPts.x 4 (c9.y), coloured by the diffuse
 *   VsSprites  the same as sprites, textured
 *   VsPtsState VsBase, which writes no oPts: POINTSIZE 3, clamped to
 *              POINTSIZE_MAX 2.5
 *
 * A vertex shader over two streams (2026-12-20): the position from
 * stream 0, the diffuse and set 0 from stream 1, from vertex and index
 * buffers:
 *   VsStream2   coloured and textured, the stages' modulate
 *   VsStream2Ps the same under Shader's ps.1.1
 *   FfStream2   the declaration alone, no function: fixed-function
 *               vertex processing over the two streams
 *
 * A vertex shader under user clip planes (2026-12-20), which it gets in
 * clip space: x >= -0.2 w and y <= 0.5 w:
 *   VsClip      VsBase
 *   VsClipPs    VsBase under Shader's ps.1.1
 *
 * A stage's texture matrix under a pixel shader (2026-12-20), one ps.1.1
 * on both devices (tex t0, texbem t1, t0, mov r0, t1), stage 1's COLOROP
 * MODULATE: with it DISABLE the runtime's software vertex processing left
 * stage 1's set untransformed, the raw set 1 (both scenes failed), where
 * the T&L device transforms every stage a shader may read:
 *   PsTexMat    stage 1 from set 1 through a COUNT3 matrix, constant
 *               (row 2 only)
 *   PsTexMat2   stage 1 from set 0 through a COUNT2 matrix, scaled and
 *               moved
 *
 * texm3x2depth (2026-12-20, where PixelShaderVersion is 1.3), the depth
 * buffer (D16, every scene's) cleared to 0.5 and tested LESS against the
 * shader's depth u, against texkill at u over 0.5 with no depth test:
 *   PsDepth     the depth on the hardware device
 *   PsDepthSw   the depth on the software device
 *
 * Writes C:\V9XDIAG\V9XTNLP.TXT. Imports KERNEL32 and USER32 only.
 */

#define TNLP_TEXT_PATH "C:\\V9XDIAG\\V9XTNLP.TXT"

#define COM_RELEASE 2
#define D3D8_GET_ADAPTER_DISPLAY_MODE 8
#define D3D8_GET_DEVICE_CAPS 13
#define D3D8_CREATE_DEVICE 15
#define DEV8_GET_BACK_BUFFER 16
#define DEV8_CREATE_TEXTURE 20
#define DEV8_BEGIN_SCENE 34
#define DEV8_END_SCENE 35
#define DEV8_CLEAR 36
#define DEV8_SET_TRANSFORM 37
#define DEV8_SET_MATERIAL 42
#define DEV8_SET_LIGHT 44
#define DEV8_LIGHT_ENABLE 46
#define DEV8_SET_CLIP_PLANE 48
#define DEV8_SET_RENDER_STATE 50
#define DEV8_SET_TEXTURE 61
#define DEV8_SET_TSS 63
#define DEV8_CREATE_VERTEX_BUFFER 23
#define DEV8_CREATE_INDEX_BUFFER 24
#define DEV8_DRAW_PRIMITIVE 70
#define DEV8_DRAW_INDEXED 71
#define DEV8_SET_STREAM_SOURCE 83
#define DEV8_SET_INDICES 85
#define BUF8_LOCK 11
#define BUF8_UNLOCK 12
#define DEV8_DRAW_UP 72
#define DEV8_DRAW_INDEXED_UP 73
#define DEV8_SET_VERTEX_SHADER 76
#define DEV8_CREATE_PIXEL_SHADER 87
#define DEV8_SET_PIXEL_SHADER 88
#define DEV8_DELETE_PIXEL_SHADER 90
#define TEX8_LOCK_RECT 16
#define TEX8_UNLOCK_RECT 17
#define SURF8_LOCK_RECT 9
#define SURF8_UNLOCK_RECT 10

#define TNLP_SIDE 128u
#define TNLP_GRID 16u
#define TNLP_SAMPLES (TNLP_GRID * TNLP_GRID)
#define TNLP_TOLERANCE 24ul
#define TNLP_ALLOWED 8ul
#define TNLP_N 8u                       /* quads a side */
#define TNLP_VERTS ((TNLP_N + 1u) * (TNLP_N + 1u))
#define TNLP_INDICES (TNLP_N * TNLP_N * 6u)
#define TNLP_SCENES 77u
#define TNLP_DEPTH_FIRST 75ul
#define TNLP_VSPTS_FIRST 65ul
#define TNLP_VS2_FIRST 68ul
#define TNLP_CLIP_FIRST 71ul
/* Spread: the mesh's vertex v at 100 v, so each triangle's corners lie
 * a thousand vertices apart. */
#define TNLP_SPREAD 100u
#define TNLP_BACKGROUND 0x202040ul

#define FMT_X8R8G8B8 22ul
#define FMT_A8R8G8B8 21ul
#define FMT_R5G6B5 23ul
#define FMT_INDEX16 101ul
#define POOL_DEFAULT 0ul
#define POOL_MANAGED 1ul
#define SWAP_COPY 3ul
#define PRESENT_LOCKABLE 1ul
#define CREATE_SWVP 0x20ul
#define CREATE_HWVP 0x40ul
#define LOCK_READONLY 0x10ul

#define TS_VIEW 2ul
#define TS_PROJECTION 3ul
#define TS_TEXTURE0 16ul
#define TS_WORLD 256ul

#define RS_ZENABLE 7ul
#define RS_CULLMODE 22ul
#define RS_DITHERENABLE 26ul
#define RS_FOGENABLE 28ul
#define RS_SPECULARENABLE 29ul
#define RS_FOGCOLOR 34ul
#define RS_FOGTABLEMODE 35ul
#define RS_FOGSTART 36ul
#define RS_FOGEND 37ul
#define RS_LIGHTING 137ul
#define RS_AMBIENT 139ul
#define RS_FOGVERTEXMODE 140ul
#define RS_COLORVERTEX 141ul
#define RS_LOCALVIEWER 142ul
#define RS_NORMALIZENORMALS 143ul
#define RS_VERTEXBLEND 151ul

#define TSS_COLOROP 1ul
#define TSS_COLORARG1 2ul
#define TSS_COLORARG2 3ul
#define TSS_ALPHAOP 4ul
#define TSS_ALPHAARG1 5ul
#define TSS_TCI 11ul
#define TSS_ADDRESSU 13ul
#define TSS_ADDRESSV 14ul
#define TSS_MAGFILTER 16ul
#define TSS_MINFILTER 17ul
#define TSS_MIPFILTER 18ul
#define TSS_TTF 24ul

#define TOP_DISABLE 1ul
#define TOP_SELECTARG1 2ul
#define TOP_MODULATE 4ul
#define TA_DIFFUSE 0ul
#define TA_CURRENT 1ul
#define TA_TEXTURE 2ul

#define FVF_PLAIN 0x0252ul   /* XYZ | NORMAL | DIFFUSE | TEX2: 44 bytes */
#define FVF_BLEND 0x0256ul   /* XYZB1 | NORMAL | DIFFUSE | TEX2: 48 bytes */

typedef struct tnlp_object {
    void **vtbl;
} TNLP_OBJECT;

typedef ULONG (WINAPI *tnlp_release_fn)(TNLP_OBJECT *);
typedef TNLP_OBJECT *(WINAPI *tnlp_create_fn)(UINT);

typedef struct tnlp_mode {
    UINT width;
    UINT height;
    UINT refresh;
    DWORD format;
} TNLP_MODE;

typedef struct tnlp_present {
    UINT width;
    UINT height;
    DWORD format;
    UINT count;
    DWORD multisample;
    DWORD swap;
    HWND window;
    BOOL windowed;
    BOOL auto_depth;
    DWORD depth_format;
    DWORD flags;
    UINT refresh;
    UINT interval;
} TNLP_PRESENT;

typedef struct tnlp_locked {
    INT pitch;
    void *bits;
} TNLP_LOCKED;

typedef struct tnlp_light {
    DWORD type;
    float diffuse[4];
    float specular[4];
    float ambient[4];
    float position[3];
    float direction[3];
    float range;
    float falloff;
    float attenuation[3];
    float theta;
    float phi;
} TNLP_LIGHT;

typedef struct tnlp_material {
    float diffuse[4];
    float ambient[4];
    float specular[4];
    float emissive[4];
    float power;
} TNLP_MATERIAL;

/* The blend layout; the plain one is the same without weight. */
typedef struct tnlp_vertex {
    float x, y, z;
    float weight;
    float nx, ny, nz;
    DWORD color;
    float u0, v0;
    float u1, v1;
} TNLP_VERTEX;

typedef HRESULT (WINAPI *tnlp_mode_fn)(TNLP_OBJECT *, UINT, TNLP_MODE *);
typedef HRESULT (WINAPI *tnlp_caps_fn)(TNLP_OBJECT *, UINT, DWORD, DWORD *);
typedef HRESULT (WINAPI *tnlp_device_fn)(TNLP_OBJECT *, UINT, DWORD, HWND,
                                         DWORD, TNLP_PRESENT *,
                                         TNLP_OBJECT **);
typedef HRESULT (WINAPI *tnlp_back_fn)(TNLP_OBJECT *, UINT, DWORD,
                                       TNLP_OBJECT **);
typedef HRESULT (WINAPI *tnlp_texture_fn)(TNLP_OBJECT *, UINT, UINT, UINT,
                                          DWORD, DWORD, DWORD,
                                          TNLP_OBJECT **);
typedef HRESULT (WINAPI *tnlp_void_fn)(TNLP_OBJECT *);
typedef HRESULT (WINAPI *tnlp_clear_fn)(TNLP_OBJECT *, DWORD, const void *,
                                        DWORD, DWORD, float, DWORD);
typedef HRESULT (WINAPI *tnlp_transform_fn)(TNLP_OBJECT *, DWORD,
                                            const float *);
typedef HRESULT (WINAPI *tnlp_material_fn)(TNLP_OBJECT *,
                                           const TNLP_MATERIAL *);
typedef HRESULT (WINAPI *tnlp_light_fn)(TNLP_OBJECT *, DWORD,
                                        const TNLP_LIGHT *);
typedef HRESULT (WINAPI *tnlp_enable_fn)(TNLP_OBJECT *, DWORD, BOOL);
typedef HRESULT (WINAPI *tnlp_rs_fn)(TNLP_OBJECT *, DWORD, DWORD);
typedef HRESULT (WINAPI *tnlp_set_texture_fn)(TNLP_OBJECT *, DWORD,
                                              TNLP_OBJECT *);
typedef HRESULT (WINAPI *tnlp_tss_fn)(TNLP_OBJECT *, DWORD, DWORD, DWORD);
typedef HRESULT (WINAPI *tnlp_indexed_up_fn)(TNLP_OBJECT *, DWORD, UINT,
                                             UINT, UINT, const void *,
                                             DWORD, const void *, UINT);
typedef HRESULT (WINAPI *tnlp_dword_fn)(TNLP_OBJECT *, DWORD);
typedef HRESULT (WINAPI *tnlp_clip_plane_fn)(TNLP_OBJECT *, DWORD,
                                             const float *);
typedef HRESULT (WINAPI *tnlp_draw_up_fn)(TNLP_OBJECT *, DWORD, UINT,
                                          const void *, UINT);
typedef HRESULT (WINAPI *tnlp_create_vb_fn)(TNLP_OBJECT *, UINT, DWORD,
                                            DWORD, DWORD, TNLP_OBJECT **);
typedef HRESULT (WINAPI *tnlp_create_ib_fn)(TNLP_OBJECT *, UINT, DWORD,
                                            DWORD, DWORD, TNLP_OBJECT **);
typedef HRESULT (WINAPI *tnlp_buf_lock_fn)(TNLP_OBJECT *, UINT, UINT,
                                           BYTE **, DWORD);
typedef HRESULT (WINAPI *tnlp_stream_fn)(TNLP_OBJECT *, UINT, TNLP_OBJECT *,
                                         UINT);
typedef HRESULT (WINAPI *tnlp_indices_fn)(TNLP_OBJECT *, TNLP_OBJECT *,
                                          UINT);
typedef HRESULT (WINAPI *tnlp_draw_fn)(TNLP_OBJECT *, DWORD, UINT, UINT);
typedef HRESULT (WINAPI *tnlp_draw_indexed_fn)(TNLP_OBJECT *, DWORD, UINT,
                                               UINT, UINT, UINT);
typedef HRESULT (WINAPI *tnlp_create_ps_fn)(TNLP_OBJECT *, const DWORD *,
                                            DWORD *);
typedef HRESULT (WINAPI *tnlp_tex_lock_fn)(TNLP_OBJECT *, UINT,
                                           TNLP_LOCKED *, const RECT *,
                                           DWORD);
typedef HRESULT (WINAPI *tnlp_tex_unlock_fn)(TNLP_OBJECT *, UINT);
typedef HRESULT (WINAPI *tnlp_surf_lock_fn)(TNLP_OBJECT *, TNLP_LOCKED *,
                                            const RECT *, DWORD);

static const char *const tnlp_names[TNLP_SCENES] = {
    "Base", "Lit", "Ttf2", "TwoStage", "GenNormal", "GenPos", "GenRefl",
    "Projected", "Fog", "Blend", "NearClip", "Shader", "BaseList",
    "Reversed", "Lower", "Down", "Left", "Right", "BaseAgain", "Row0",
    "Flat", "NoTex", "Clamp", "Turned", "Small", "Pushed",
    "VbBase", "VbStrip", "UpStrip", "UpFan", "PerRow", "PerRowLit",
    "Spread", "Lines", "Points", "ClipPlane", "Sprites", "IndexBlend",
    "IndexRow", "IndexCol", "VsBase", "VsLit", "VsSkin", "VsMath",
    "VsDefault", "VsAlt", "VsHigh", "VsAltCol",
    "VsColHigh", "VsColImm", "VsBones",
    "VsBone1", "VsBone1T", "VsBoneCol", "VsBoneCol2",
    "VsBoneCol3", "VsBoneCol4", "VsPs", "VsPsTci",
    "PsDp4Cmp", "PsReg2Rgb", "PsM3x2Tex", "PsDp3Tex", "PsM3x3", "PsDp3",
    "VsPoints", "VsSprites", "VsPtsState", "VsStream2", "VsStream2Ps",
    "FfStream2", "VsClip", "VsClipPs", "PsTexMat", "PsTexMat2",
    "PsDepth", "PsDepthSw"
};
/* Every pixel not the background, and their channels' sum, per scene and
 * device: lines and points fall between the grid's samples. */
static DWORD tnlp_lit[2][TNLP_SCENES];
static DWORD tnlp_sum[2][TNLP_SCENES];
static BYTE tnlp_edges[TNLP_INDICES * 2u * 44u];
static BYTE tnlp_spread[TNLP_VERTS * TNLP_SPREAD * 44u];
static WORD tnlp_spread_indices[TNLP_INDICES];
static WORD tnlp_reversed[TNLP_INDICES];
static BYTE tnlp_list[TNLP_INDICES * 44u];

static HANDLE tnlp_file = INVALID_HANDLE_VALUE;
static DWORD tnlp_pixels[2][TNLP_SCENES][TNLP_SAMPLES];
static DWORD tnlp_drawn[2][TNLP_SCENES];
static TNLP_VERTEX tnlp_vertices[TNLP_VERTS];
static WORD tnlp_indices[TNLP_INDICES];
static DWORD tnlp_has_ps;
static DWORD tnlp_blend_index;   /* MaxVertexBlendMatrixIndex */
static DWORD tnlp_vs_version;    /* VertexShaderVersion */
static DWORD tnlp_ps_version;    /* PixelShaderVersion */
/* The device being drawn (0 software, 1 hardware), its texture, and the
 * pixel shader pairs' programs on it, 0 where not made. */
static DWORD tnlp_pass;
static struct tnlp_object *tnlp_texture_now;
#define TNLP_PAIRS 6ul
#define TNLP_PAIR_FIRST 59ul
static DWORD tnlp_pair[TNLP_PAIRS];
static int tnlp_zero_set1;      /* the scene's set 1 zero in its vertices */
/* PsTexMat's texbem program, the same on both devices, 0 where not made. */
static DWORD tnlp_tm_ps;
/* PsDepth's programs on this device: [0] texkill, [1] texm3x2depth. */
static DWORD tnlp_depth_ps[2];
static void tnlp_zero(void *memory, DWORD bytes);
static void tnlp_identity(float *m);
static void tnlp_multiply(float *out, const float *a, const float *b);
static void tnlp_world(float *m, float ay, float ax, float tx, float ty,
                       float tz);
/* The scenes' vertex shaders on the device being drawn, 0 for none. */
static DWORD tnlp_vs[20];
static DWORD tnlp_vs_now;

#define DEV8_CREATE_VERTEX_SHADER 75
#define DEV8_DELETE_VERTEX_SHADER 78
#define DEV8_SET_VS_CONST 79
typedef HRESULT (WINAPI *tnlp_create_vs_fn)(TNLP_OBJECT *, const DWORD *,
                                            const DWORD *, DWORD *, DWORD);
typedef HRESULT (WINAPI *tnlp_vs_const_fn)(TNLP_OBJECT *, DWORD,
                                           const void *, DWORD);

/* vs.1.1 tokens. */
#define VS_OP(op) ((DWORD)(op))
#define VS_D(file, n, mask) (0x80000000ul | ((DWORD)(file) << 28) | \
                             ((DWORD)(mask) << 16) | (DWORD)(n))
#define VS_S(file, n, sw) (0x80000000ul | ((DWORD)(file) << 28) | \
                           ((DWORD)(sw) << 16) | (DWORD)(n))
#define VS_NEG 0x01000000ul
#define VS_REL 0x00002000ul
#define VS_XYZW 0xe4ul
#define VS_XXXX 0x00ul
#define VS_YYYY 0x55ul
#define VS_ZZZZ 0xaaul
#define VS_WWWW 0xfful
#define VS_XYXY 0x44ul
#define VR 0ul
#define VV 1ul
#define VC 2ul
#define VA 3ul
#define VO 4ul
#define VD 5ul
#define VT 6ul

/* The plain vertex: v0 position, v3 normal, v5 diffuse, v7 and v8 sets. */
static const DWORD tnlp_vs_decl[] = {
    0x20000000ul,
    0x40000000ul | (2ul << 16) | 0ul,
    0x40000000ul | (2ul << 16) | 3ul,
    0x40000000ul | (4ul << 16) | 5ul,
    0x40000000ul | (1ul << 16) | 7ul,
    0x40000000ul | (1ul << 16) | 8ul,
    0xfffffffful
};

static const DWORD tnlp_vs_base[] = {
    0xfffe0101ul,
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VV, 5, VS_XYZW),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    VS_OP(1), VS_D(VT, 1, 3), VS_S(VV, 8, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_lit[] = {
    0xfffe0101ul,
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(23), VS_D(VR, 0, 7), VS_S(VV, 3, VS_XYZW), VS_S(VC, 4, VS_XYZW),
    VS_OP(8), VS_D(VR, 1, 1), VS_S(VR, 0, VS_XYZW), VS_S(VC, 7, VS_XYZW),
    VS_OP(11), VS_D(VR, 1, 1), VS_S(VR, 1, VS_XXXX), VS_S(VC, 8, VS_XXXX),
    VS_OP(2), VS_D(VR, 1, 1), VS_S(VR, 1, VS_XXXX), VS_S(VC, 8, VS_YYYY),
    VS_OP(5), VS_D(VD, 0, 7), VS_S(VV, 5, VS_XYZW), VS_S(VR, 1, VS_XXXX),
    VS_OP(1), VS_D(VD, 0, 8), VS_S(VC, 8, VS_ZZZZ),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_skin[] = {
    0xfffe0101ul,
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VV, 7, VS_XXXX), VS_S(VC, 9, VS_XXXX),
    VS_OP(19), VS_D(VR, 0, 2), VS_S(VR, 0, VS_XXXX),
    VS_OP(2), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX),
    VS_S(VR, 0, VS_YYYY) | VS_NEG,
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX), VS_S(VC, 9, VS_YYYY),
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VR, 0, VS_XXXX),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW),
    VS_S(VC, 10, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, 40, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_math[] = {
    0xfffe0101ul,
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(5), VS_D(VR, 0, 15), VS_S(VV, 7, VS_XYXY), VS_S(VC, 9, VS_ZZZZ),
    VS_OP(19), VS_D(VR, 1, 3), VS_S(VR, 0, VS_XYZW),
    VS_OP(78), VS_D(VR, 2, 15), VS_S(VR, 0, VS_XXXX),
    VS_OP(79), VS_D(VR, 3, 15), VS_S(VR, 0, VS_YYYY),
    VS_OP(16), VS_D(VR, 4, 15), VS_S(VC, 12, VS_XYZW),
    VS_OP(13), VS_D(VR, 5, 15), VS_S(VR, 0, VS_XYZW), VS_S(VC, 9, VS_WWWW),
    VS_OP(6), VS_D(VR, 6, 1), VS_S(VR, 0, VS_YYYY),
    VS_OP(7), VS_D(VR, 6, 2), VS_S(VR, 0, VS_XXXX) | VS_NEG,
    VS_OP(10), VS_D(VR, 6, 4), VS_S(VR, 6, VS_XXXX), VS_S(VR, 6, VS_YYYY),
    VS_OP(1), VS_D(VD, 0, 1), VS_S(VR, 1, VS_XXXX),
    VS_OP(1), VS_D(VD, 0, 2), VS_S(VR, 2, VS_YYYY),
    VS_OP(5), VS_D(VD, 0, 4), VS_S(VR, 3, VS_YYYY), VS_S(VR, 4, VS_ZZZZ),
    VS_OP(1), VS_D(VD, 0, 8), VS_S(VC, 8, VS_ZZZZ),
    VS_OP(12), VS_D(VD, 1, 3), VS_S(VR, 0, VS_XYZW), VS_S(VC, 9, VS_WWWW),
    VS_OP(5), VS_D(VD, 1, 4), VS_S(VR, 6, VS_ZZZZ), VS_S(VC, 8, VS_WWWW),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_default[] = {
    0xfffe0101ul,
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 7), VS_S(VC, 8, VS_ZZZZ),
    0x0000fffful
};

/* a0 = 4 * (column & 1): r0.x = 4u = column / 2, r0.y = frc(r0.x) (0 or
 * 0.5), r0.x = 4 r0.y doubled; then the matrix and colour from base and
 * colour, or 4 past them. */
#define TNLP_VS_ALT(base, colour) \
    0xfffe0101ul, \
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VV, 7, VS_XXXX), VS_S(VC, 9, VS_YYYY), \
    VS_OP(19), VS_D(VR, 0, 2), VS_S(VR, 0, VS_XXXX), \
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VR, 0, VS_YYYY), VS_S(VC, 9, VS_YYYY), \
    VS_OP(2), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX), VS_S(VR, 0, VS_XXXX), \
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VR, 0, VS_XXXX), \
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), \
    VS_S(VC, (base), VS_XYZW) | VS_REL, \
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, (colour), VS_XYZW) | VS_REL, \
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW), \
    0x0000fffful

static const DWORD tnlp_vs_alt[] = { TNLP_VS_ALT(18, 40) };
static const DWORD tnlp_vs_high[] = { TNLP_VS_ALT(70, 80) };

static const DWORD tnlp_vs_altcol[] = {
    0xfffe0101ul,
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VV, 7, VS_XXXX), VS_S(VC, 9, VS_YYYY),
    VS_OP(19), VS_D(VR, 0, 2), VS_S(VR, 0, VS_XXXX),
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VR, 0, VS_YYYY), VS_S(VC, 9, VS_YYYY),
    VS_OP(2), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX), VS_S(VR, 0, VS_XXXX),
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VR, 0, VS_XXXX),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, 40, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_colhigh[] = {
    0xfffe0101ul,
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VV, 7, VS_XXXX), VS_S(VC, 9, VS_YYYY),
    VS_OP(19), VS_D(VR, 0, 2), VS_S(VR, 0, VS_XXXX),
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VR, 0, VS_YYYY), VS_S(VC, 9, VS_YYYY),
    VS_OP(2), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX), VS_S(VR, 0, VS_XXXX),
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VR, 0, VS_XXXX),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, 80, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_colimm[] = {
    0xfffe0101ul,
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VV, 7, VS_XXXX), VS_S(VC, 9, VS_YYYY),
    VS_OP(19), VS_D(VR, 0, 2), VS_S(VR, 0, VS_XXXX),
    VS_OP(5), VS_D(VR, 0, 1), VS_S(VR, 0, VS_YYYY), VS_S(VC, 9, VS_YYYY),
    VS_OP(2), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX), VS_S(VR, 0, VS_XXXX),
    VS_OP(2), VS_D(VR, 0, 1), VS_S(VR, 0, VS_XXXX), VS_S(VC, 46, VS_XXXX),
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VR, 0, VS_XXXX),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, 1, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

/* v0 position, v1 normal, v2 set 0, v3 (bone, bone, weight, weight). */
static const DWORD tnlp_vs_bones_decl[] = {
    0x20000000ul,
    0x40000000ul | (2ul << 16) | 0ul,
    0x40000000ul | (2ul << 16) | 1ul,
    0x40000000ul | (1ul << 16) | 2ul,
    0x40000000ul | (3ul << 16) | 3ul,
    0xfffffffful
};

#define VS_ROWS3(dst, src, mask0) \
    VS_OP(9), VS_D(VR, dst, 1), VS_S(VC, 0, VS_XYZW) | VS_REL, \
    VS_S(VV, src, VS_XYZW), \
    VS_OP(9), VS_D(VR, dst, 2), VS_S(VC, 1, VS_XYZW) | VS_REL, \
    VS_S(VV, src, VS_XYZW), \
    VS_OP(9), VS_D(VR, dst, 4), VS_S(VC, 2, VS_XYZW) | VS_REL, \
    VS_S(VV, src, VS_XYZW)

static const DWORD tnlp_vs_bones[] = {
    0xfffe0101ul,
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VV, 3, VS_XXXX),
    VS_ROWS3(0, 0, 0), VS_ROWS3(4, 1, 0),
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VV, 3, VS_YYYY),
    VS_ROWS3(1, 0, 0), VS_ROWS3(5, 1, 0),
    VS_OP(5), VS_D(VR, 0, 7), VS_S(VR, 0, VS_XYZW), VS_S(VV, 3, VS_ZZZZ),
    VS_OP(4), VS_D(VR, 0, 7), VS_S(VR, 1, VS_XYZW), VS_S(VV, 3, VS_WWWW),
    VS_S(VR, 0, VS_XYZW),
    VS_OP(1), VS_D(VR, 0, 8), VS_S(VV, 0, VS_WWWW),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VR, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(5), VS_D(VR, 4, 7), VS_S(VR, 4, VS_XYZW), VS_S(VV, 3, VS_ZZZZ),
    VS_OP(4), VS_D(VR, 4, 7), VS_S(VR, 5, VS_XYZW), VS_S(VV, 3, VS_WWWW),
    VS_S(VR, 4, VS_XYZW),
    VS_OP(8), VS_D(VR, 5, 1), VS_S(VR, 4, VS_XYZW), VS_S(VC, 7, VS_XYZW),
    VS_OP(11), VS_D(VR, 5, 1), VS_S(VR, 5, VS_XXXX), VS_S(VC, 8, VS_XXXX),
    VS_OP(2), VS_D(VD, 0, 7), VS_S(VR, 5, VS_XXXX), VS_S(VC, 8, VS_YYYY),
    VS_OP(1), VS_D(VD, 0, 8), VS_S(VC, 8, VS_ZZZZ),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 2, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_bone1[] = {
    0xfffe0101ul,
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VV, 3, VS_XXXX),
    VS_ROWS3(0, 0, 0),
    VS_OP(1), VS_D(VR, 0, 8), VS_S(VV, 0, VS_WWWW),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VR, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VV, 3, VS_ZZZZ),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 2, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_bone1t[] = {
    0xfffe0101ul,
    VS_OP(1), VS_D(VR, 9, 1), VS_S(VV, 3, VS_XXXX),
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VR, 9, VS_XXXX),
    VS_ROWS3(0, 0, 0),
    VS_OP(1), VS_D(VR, 0, 8), VS_S(VV, 0, VS_WWWW),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VR, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VV, 3, VS_ZZZZ),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 2, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_bonecol[] = {
    0xfffe0101ul,
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VV, 3, VS_XXXX),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, 0, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 2, VS_XYZW),
    0x0000fffful
};

static const DWORD tnlp_vs_bonecol2[] = {
    0xfffe0101ul,
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VV, 3, VS_XXXX),
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VR, 1, 15), VS_S(VC, 0, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VR, 2, 15), VS_S(VC, 1, VS_XYZW) | VS_REL,
    VS_OP(1), VS_D(VR, 3, 15), VS_S(VC, 2, VS_XYZW) | VS_REL,
    VS_OP(5), VS_D(VR, 4, 15), VS_S(VR, 2, VS_XYZW), VS_S(VC, 8, VS_WWWW),
    VS_OP(4), VS_D(VD, 0, 15), VS_S(VR, 3, VS_XYZW), VS_S(VC, 8, VS_WWWW),
    VS_S(VR, 4, VS_XYZW),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 2, VS_XYZW),
    0x0000fffful
};

#define TNLP_VS_BONECOLN(n) \
    0xfffe0101ul, \
    VS_OP(1), VS_D(VA, 0, 1), VS_S(VV, 3, VS_XXXX), \
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW), \
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VC, (n), VS_XYZW) | VS_REL, \
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 2, VS_XYZW), \
    0x0000fffful

static const DWORD tnlp_vs_bonecol3[] = { TNLP_VS_BONECOLN(1) };
static const DWORD tnlp_vs_bonecol4[] = { TNLP_VS_BONECOLN(2) };

/* VsBase writing oPts.x from c9.y (4): the vertex shader points. */
static const DWORD tnlp_vs_pts[] = {
    0xfffe0101ul,
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VV, 5, VS_XYZW),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    VS_OP(1), VS_D(VO, 2, 1), VS_S(VC, 9, 0x55ul),
    0x0000fffful
};

/* Two streams: v0 the position from stream 0; v5 the diffuse and v7
 * set 0 from stream 1. */
static const DWORD tnlp_vs_two_decl[] = {
    0x20000000ul,
    0x40000000ul | (2ul << 16) | 0ul,
    0x20000001ul,
    0x40000000ul | (4ul << 16) | 5ul,
    0x40000000ul | (1ul << 16) | 7ul,
    0xfffffffful
};

static const DWORD tnlp_vs_two[] = {
    0xfffe0101ul,
    VS_OP(20), VS_D(VO, 0, 15), VS_S(VV, 0, VS_XYZW), VS_S(VC, 0, VS_XYZW),
    VS_OP(1), VS_D(VD, 0, 15), VS_S(VV, 5, VS_XYZW),
    VS_OP(1), VS_D(VT, 0, 3), VS_S(VV, 7, VS_XYZW),
    0x0000fffful
};

static const DWORD *const tnlp_vs_code[20] = {
    tnlp_vs_base, tnlp_vs_lit, tnlp_vs_skin, tnlp_vs_math, tnlp_vs_default,
    tnlp_vs_alt, tnlp_vs_high, tnlp_vs_altcol, tnlp_vs_colhigh,
    tnlp_vs_colimm, tnlp_vs_bones, tnlp_vs_bone1, tnlp_vs_bone1t,
    tnlp_vs_bonecol, tnlp_vs_bonecol2, tnlp_vs_bonecol3, tnlp_vs_bonecol4,
    tnlp_vs_pts, tnlp_vs_two, 0
};

/* c0-c3 the world-view-projection, as m4x4 reads it (each register a
 * column of the row-vector matrix); c4-c6 the world's upper rows, the
 * same way; c7 the light; c8 (0, 0.2, 1, 0.5); c9 (1.99, 4, 3.5, 1.5);
 * c10-c13 the matrix and c14-c17 it moved; c12 lit's input after the skin
 * scene's rows (it does not read it); c40 and c44 two colours. */
static void tnlp_vs_constants(TNLP_OBJECT *d, DWORD scene)
{
    float world[16];
    float view[16];
    float projection[16];
    float wv[16];
    float wvp[16];
    float c[96][4];
    DWORD i;
    DWORD j;

    tnlp_zero(c, sizeof(c));
    tnlp_world(world, 0.5f, 0.35f, 0.0f, 0.0f, 3.0f);
    tnlp_identity(view);
    tnlp_zero(projection, sizeof(projection));
    projection[0] = 1.6f;
    projection[5] = 1.6f;
    projection[10] = 20.0f / 19.0f;
    projection[11] = 1.0f;
    projection[14] = -20.0f / 19.0f;
    tnlp_multiply(wv, world, view);
    tnlp_multiply(wvp, wv, projection);
    for (i = 0ul; i < 4ul; ++i) {
        for (j = 0ul; j < 4ul; ++j) {
            c[i][j] = wvp[j * 4ul + i];
            c[10ul + i][j] = wvp[j * 4ul + i];
            c[14ul + i][j] = wvp[j * 4ul + i];
        }
    }
    /* The second matrix: x moved by 0.4 w. */
    for (j = 0ul; j < 4ul; ++j) {
        c[14][j] += 0.4f * c[17][j];
    }
    for (i = 0ul; i < 3ul; ++i) {
        for (j = 0ul; j < 3ul; ++j) {
            c[4ul + i][j] = world[j * 4ul + i];
        }
    }
    c[7][0] = 0.48f; c[7][1] = 0.6f; c[7][2] = -0.64f;
    c[8][1] = 0.2f; c[8][2] = 1.0f; c[8][3] = 0.5f;
    c[9][0] = 1.99f; c[9][1] = 4.0f; c[9][2] = 3.5f; c[9][3] = 1.5f;
    if (scene == 43ul) {
        c[12][0] = 0.5f; c[12][1] = 0.8f; c[12][2] = 0.0f; c[12][3] = 4.0f;
    }
    c[40][0] = 1.0f; c[40][1] = 0.3f; c[40][2] = 0.2f; c[40][3] = 1.0f;
    c[44][0] = 0.2f; c[44][1] = 0.4f; c[44][2] = 1.0f; c[44][3] = 1.0f;
    /* VsAlt's two equal matrices at c18 and c22, VsHigh's at c70 and
     * c74; VsHigh's colours at c80 and c84. */
    for (i = 0ul; i < 4ul; ++i) {
        for (j = 0ul; j < 4ul; ++j) {
            c[18ul + i][j] = wvp[j * 4ul + i];
            c[22ul + i][j] = wvp[j * 4ul + i];
            c[70ul + i][j] = wvp[j * 4ul + i];
            c[74ul + i][j] = wvp[j * 4ul + i];
        }
    }
    for (j = 0ul; j < 4ul; ++j) {
        c[80][j] = c[40][j];
        c[84][j] = c[44][j];
    }
    /* VsBones: three bones' rows at c50, c53 and c56: the identity, a
     * turn about z with a lift, and a lean with a push away. */
    if (scene >= 50ul) {
        for (i = 0ul; i < 9ul; ++i) {
            for (j = 0ul; j < 4ul; ++j) {
                c[50ul + i][j] = (i % 3ul) == j ? 1.0f : 0.0f;
            }
        }
        c[53][0] = 0.8f; c[53][1] = -0.6f; c[53][3] = 0.1f;
        c[54][0] = 0.6f; c[54][1] = 0.8f; c[54][3] = 0.3f;
        c[56][2] = 0.3f; c[57][3] = -0.2f; c[58][3] = 0.5f;
        if (scene >= 53ul) {
            /* Each row its own colour: rows 0 of the bones red, green,
             * blue; rows 1 and 2 dimmer, by bone. */
            for (i = 0ul; i < 9ul; ++i) {
                for (j = 0ul; j < 4ul; ++j) {
                    c[50ul + i][j] = 0.0f;
                }
                c[50ul + i][3] = 1.0f;
                c[50ul + i][i / 3ul] = 1.0f - 0.3f * (float)(i % 3ul);
            }
        }
    }
    /* VsColImm: a0's 40, and its colours at c41 and c45. */
    c[46][0] = 40.0f;
    c[41][0] = 0.1f; c[41][1] = 0.9f; c[41][2] = 0.2f; c[41][3] = 1.0f;
    c[45][0] = 0.9f; c[45][1] = 0.8f; c[45][2] = 0.1f; c[45][3] = 1.0f;
    ((tnlp_vs_const_fn)d->vtbl[DEV8_SET_VS_CONST])(d, 0ul, c, 96ul);
}

static void tnlp_hex(char *text, DWORD value)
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

static void tnlp_line(const char *key, const char *value)
{
    DWORD written;

    if (tnlp_file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(tnlp_file, key, (DWORD)lstrlenA(key), &written, 0);
    WriteFile(tnlp_file, "=", 1ul, &written, 0);
    WriteFile(tnlp_file, value, (DWORD)lstrlenA(value), &written, 0);
    WriteFile(tnlp_file, "\r\n", 2ul, &written, 0);
    FlushFileBuffers(tnlp_file);
}

static void tnlp_hx(const char *key, DWORD value)
{
    char text[11];

    tnlp_hex(text, value);
    tnlp_line(key, text);
}

static void tnlp_finish(const char *result, UINT code)
{
    tnlp_line("Result", result);
    if (tnlp_file != INVALID_HANDLE_VALUE) {
        CloseHandle(tnlp_file);
    }
    ExitProcess(code);
}

static void tnlp_release(TNLP_OBJECT *object)
{
    if (object != 0) {
        ((tnlp_release_fn)object->vtbl[COM_RELEASE])(object);
    }
}

static void tnlp_zero(void *memory, DWORD bytes)
{
    BYTE *at = (BYTE *)memory;

    while (bytes-- != 0ul) {
        *at++ = 0u;
    }
}

static LRESULT CALLBACK tnlp_window_proc(HWND window, UINT message,
                                         WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

static DWORD tnlp_float_bits(float value)
{
    union {
        float value;
        DWORD bits;
    } u;

    u.value = value;
    return u.bits;
}

/* sin and cos of small angles by series, enough for fixed rotations. */
static float tnlp_sin(float x)
{
    float x2 = x * x;

    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f *
                                    (1.0f - x2 / 42.0f)));
}

static float tnlp_cos(float x)
{
    float x2 = x * x;

    return 1.0f - x2 / 2.0f * (1.0f - x2 / 12.0f * (1.0f - x2 / 30.0f));
}

static void tnlp_identity(float *m)
{
    DWORD i;

    for (i = 0ul; i < 16ul; ++i) {
        m[i] = (i % 5ul) == 0ul ? 1.0f : 0.0f;
    }
}

/* out = a b, row-major 4x4, Direct3D's row vectors. */
static void tnlp_multiply(float *out, const float *a, const float *b)
{
    float t[16];
    DWORD r;
    DWORD c;
    DWORD k;

    for (r = 0ul; r < 4ul; ++r) {
        for (c = 0ul; c < 4ul; ++c) {
            float sum = 0.0f;

            for (k = 0ul; k < 4ul; ++k) {
                sum += a[r * 4ul + k] * b[k * 4ul + c];
            }
            t[r * 4ul + c] = sum;
        }
    }
    for (r = 0ul; r < 16ul; ++r) {
        out[r] = t[r];
    }
}

/* Rotation about y by ay, then x by ax, then a translation. */
static void tnlp_world(float *m, float ay, float ax, float tx, float ty,
                       float tz)
{
    float ry[16];
    float rx[16];

    tnlp_identity(ry);
    ry[0] = tnlp_cos(ay);
    ry[2] = -tnlp_sin(ay);
    ry[8] = tnlp_sin(ay);
    ry[10] = tnlp_cos(ay);
    tnlp_identity(rx);
    rx[5] = tnlp_cos(ax);
    rx[6] = tnlp_sin(ax);
    rx[9] = -tnlp_sin(ax);
    rx[10] = tnlp_cos(ax);
    tnlp_multiply(m, ry, rx);
    m[12] = tx;
    m[13] = ty;
    m[14] = tz;
}

static void tnlp_rs(TNLP_OBJECT *d, DWORD state, DWORD value)
{
    ((tnlp_rs_fn)d->vtbl[DEV8_SET_RENDER_STATE])(d, state, value);
}

static void tnlp_tss(TNLP_OBJECT *d, DWORD stage, DWORD state, DWORD value)
{
    ((tnlp_tss_fn)d->vtbl[DEV8_SET_TSS])(d, stage, state, value);
}

static void tnlp_transform(TNLP_OBJECT *d, DWORD type, const float *m)
{
    ((tnlp_transform_fn)d->vtbl[DEV8_SET_TRANSFORM])(d, type, m);
}

/* The grid: positions in [-1, 1], a bulge in z so normals vary, colours
 * and two coordinate sets that differ; the weight runs across x. */
static void tnlp_mesh(void)
{
    DWORD i;
    DWORD j;
    DWORD k = 0ul;

    for (j = 0ul; j <= TNLP_N; ++j) {
        for (i = 0ul; i <= TNLP_N; ++i) {
            TNLP_VERTEX *v = &tnlp_vertices[j * (TNLP_N + 1u) + i];
            float x = (float)(long)i / (float)TNLP_N * 2.0f - 1.0f;
            float y = (float)(long)j / (float)TNLP_N * 2.0f - 1.0f;
            float nx = 0.3f * x;
            float ny = 0.3f * y;

            v->x = x;
            v->y = y;
            v->z = -0.15f * (x * x + y * y);
            v->weight = (x + 1.0f) * 0.5f;
            v->nx = nx;
            v->ny = ny;
            v->nz = -1.0f;
            v->color = 0xff000000ul | ((0x40ul + i * 0x18ul) << 16) |
                       ((0xf0ul - j * 0x14ul) << 8) | 0x80ul;
            v->u0 = (x + 1.0f) * 0.5f;
            v->v0 = (1.0f - y) * 0.5f;
            v->u1 = (y + 1.0f) * 0.75f;
            v->v1 = (x + 1.0f) * 0.25f;
        }
    }
    for (j = 0ul; j < TNLP_N; ++j) {
        for (i = 0ul; i < TNLP_N; ++i) {
            WORD a = (WORD)(j * (TNLP_N + 1u) + i);
            WORD b = (WORD)(a + 1u);
            WORD c = (WORD)(a + TNLP_N + 1u);
            WORD e = (WORD)(c + 1u);

            tnlp_indices[k++] = a;
            tnlp_indices[k++] = b;
            tnlp_indices[k++] = c;
            tnlp_indices[k++] = b;
            tnlp_indices[k++] = e;
            tnlp_indices[k++] = c;
        }
    }
}

/* A 64x64 texture: red across, green down, blue along the diagonal -
 * smooth, so a coordinate a hair apart reads a colour a hair apart. */
static HRESULT tnlp_texture(TNLP_OBJECT *device, TNLP_OBJECT **texture)
{
    TNLP_LOCKED locked;
    HRESULT hr;
    DWORD x;
    DWORD y;

    *texture = 0;
    hr = ((tnlp_texture_fn)device->vtbl[DEV8_CREATE_TEXTURE])(
        device, 64u, 64u, 1u, 0ul, FMT_X8R8G8B8, POOL_MANAGED, texture);
    if (hr != 0) {
        return hr;
    }
    hr = ((tnlp_tex_lock_fn)(*texture)->vtbl[TEX8_LOCK_RECT])(
        *texture, 0u, &locked, 0, 0ul);
    if (hr != 0) {
        return hr;
    }
    for (y = 0ul; y < 64ul; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.bits + y * (DWORD)locked.pitch);

        for (x = 0ul; x < 64ul; ++x) {
            row[x] = 0xff000000ul | ((x * 4ul) << 16) | ((y * 4ul) << 8) |
                     (x + y) * 2ul;
        }
    }
    return ((tnlp_tex_unlock_fn)(*texture)->vtbl[TEX8_UNLOCK_RECT])(
        *texture, 0u);
}

/* Everything a scene may change, back to the base scene's. */
static void tnlp_defaults(TNLP_OBJECT *d)
{
    float m[16];
    float view[16];
    float projection[16];
    DWORD s;

    tnlp_world(m, 0.5f, 0.35f, 0.0f, 0.0f, 3.0f);
    tnlp_transform(d, TS_WORLD, m);
    tnlp_transform(d, TS_WORLD + 1ul, m);
    tnlp_identity(view);
    tnlp_transform(d, TS_VIEW, view);
    /* zn 1, zf 20, 60-ish degrees. */
    tnlp_zero(projection, sizeof(projection));
    projection[0] = 1.6f;
    projection[5] = 1.6f;
    projection[10] = 20.0f / 19.0f;
    projection[11] = 1.0f;
    projection[14] = -20.0f / 19.0f;
    tnlp_transform(d, TS_PROJECTION, projection);
    for (s = 0ul; s < 2ul; ++s) {
        tnlp_identity(m);
        tnlp_transform(d, TS_TEXTURE0 + s, m);
        tnlp_tss(d, s, TSS_TCI, s);
        tnlp_tss(d, s, TSS_TTF, 0ul);
        tnlp_tss(d, s, TSS_MAGFILTER, 2ul);
        tnlp_tss(d, s, TSS_MINFILTER, 2ul);
        tnlp_tss(d, s, TSS_MIPFILTER, 0ul);
        tnlp_tss(d, s, TSS_ADDRESSU, 1ul);
        tnlp_tss(d, s, TSS_ADDRESSV, 1ul);
    }
    tnlp_tss(d, 0ul, TSS_COLOROP, TOP_MODULATE);
    tnlp_tss(d, 0ul, TSS_COLORARG1, TA_TEXTURE);
    tnlp_tss(d, 0ul, TSS_COLORARG2, TA_DIFFUSE);
    tnlp_tss(d, 0ul, TSS_ALPHAOP, TOP_SELECTARG1);
    tnlp_tss(d, 0ul, TSS_ALPHAARG1, TA_DIFFUSE);
    tnlp_tss(d, 1ul, TSS_COLOROP, TOP_DISABLE);
    tnlp_tss(d, 1ul, TSS_ALPHAOP, TOP_DISABLE);
    /* The pixel shader pairs' stages 2 and 3, and stage 1's bump
     * matrix. */
    for (s = 2ul; s < 4ul; ++s) {
        tnlp_tss(d, s, TSS_TCI, s);
        tnlp_tss(d, s, TSS_TTF, 0ul);
        ((tnlp_set_texture_fn)d->vtbl[DEV8_SET_TEXTURE])(d, s, 0);
    }
    for (s = 7ul; s <= 10ul; ++s) {
        tnlp_tss(d, 1ul, s, 0ul);
    }
    tnlp_rs(d, RS_ZENABLE, 0ul);
    tnlp_rs(d, RS_CULLMODE, 1ul);
    tnlp_rs(d, RS_DITHERENABLE, 0ul);
    tnlp_rs(d, RS_LIGHTING, 0ul);
    tnlp_rs(d, RS_SPECULARENABLE, 0ul);
    tnlp_rs(d, RS_FOGENABLE, 0ul);
    tnlp_rs(d, RS_FOGTABLEMODE, 0ul);
    tnlp_rs(d, RS_FOGVERTEXMODE, 0ul);
    tnlp_rs(d, RS_COLORVERTEX, 1ul);
    tnlp_rs(d, RS_LOCALVIEWER, 1ul);
    tnlp_rs(d, RS_NORMALIZENORMALS, 1ul);
    tnlp_rs(d, RS_AMBIENT, 0x00303030ul);
    tnlp_rs(d, RS_VERTEXBLEND, 0ul);
    tnlp_rs(d, 167ul, 0ul);           /* INDEXEDVERTEXBLENDENABLE */
    tnlp_rs(d, 27ul, 0ul);            /* ALPHABLENDENABLE */
    tnlp_rs(d, 152ul, 0ul);           /* CLIPPLANEENABLE */
    tnlp_rs(d, 156ul, 0ul);           /* POINTSPRITEENABLE */
    tnlp_rs(d, 157ul, 0ul);           /* POINTSCALEENABLE */
    tnlp_rs(d, 154ul, tnlp_float_bits(1.0f));
    tnlp_rs(d, 166ul, tnlp_float_bits(64.0f));    /* POINTSIZE_MAX */
    ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, 0ul);
}

/* A texture matrix: rows given as 16 floats. */
static void tnlp_texmat(TNLP_OBJECT *d, DWORD stage, float a, float b,
                        float c, float e, float f, float g)
{
    float m[16];

    tnlp_identity(m);
    m[0] = a;
    m[5] = b;
    m[8] = c;      /* row 2: a 2D set's translation */
    m[9] = e;
    m[12] = f;     /* row 3: a generated set's translation */
    m[13] = g;
    tnlp_transform(d, TS_TEXTURE0 + stage, m);
}

/* Stage's coordinates the constant (x, y, z) whatever the 2D set says:
 * a texture matrix zero but row 2, COUNT3, from set 0. */
static void tnlp_texconst(TNLP_OBJECT *d, DWORD stage, float x, float y,
                          float z)
{
    float m[16];

    tnlp_zero(m, sizeof(m));
    m[8] = x;
    m[9] = y;
    m[10] = z;
    tnlp_transform(d, TS_TEXTURE0 + stage, m);
    tnlp_tss(d, stage, TSS_TCI, stage == 1ul ? 1ul : 0ul);
    tnlp_tss(d, stage, TSS_TTF, 3ul);
    ((tnlp_set_texture_fn)d->vtbl[DEV8_SET_TEXTURE])(d, stage,
                                                     tnlp_texture_now);
}

/* Stage 1's bump matrix (texbem). */
static void tnlp_bump(TNLP_OBJECT *d, float m00, float m01, float m10,
                      float m11)
{
    tnlp_tss(d, 1ul, 7ul, tnlp_float_bits(m00));
    tnlp_tss(d, 1ul, 8ul, tnlp_float_bits(m01));
    tnlp_tss(d, 1ul, 9ul, tnlp_float_bits(m10));
    tnlp_tss(d, 1ul, 10ul, tnlp_float_bits(m11));
}

/* The pixel shader pairs' programs: [pair][0] the software device's, of
 * the first instructions, [pair][1] the hardware device's. */
#define PS_V11 0xffff0101ul
#define PS_V12 0xffff0102ul
#define PS_END 0x0000fffful
#define PS_T(n)  (0xb00f0000ul | (n))     /* dst tN */
#define PS_R(n)  (0x800f0000ul | (n))     /* dst rN */
#define PS_C(n)  (0xa00f0000ul | (n))     /* def cN */
#define PS_ST(n) (0xb0e40000ul | (n))     /* src tN */
#define PS_SR(n) (0x80e40000ul | (n))
#define PS_SC(n) (0xa0e40000ul | (n))
#define PS_F1    0x3f800000ul
#define PS_FM1   0xbf800000ul
#define PS_FQ    0x3e800000ul             /* 0.25 */
static const DWORD tnlp_ps_dp4_ref[] = {
    PS_V11, 0x51ul, PS_C(0), PS_FQ, PS_FQ, PS_FQ, PS_FQ,
    0x51ul, PS_C(2), PS_F1, 0ul, PS_F1, 0ul,
    0x42ul, PS_T(0),
    0x08ul, PS_R(1), PS_ST(0), PS_SC(0),
    0x04ul, PS_R(1), 0xb0ff0000ul, 0xa0ff0000ul, PS_SR(1),
    0x12ul, PS_R(0), PS_SC(2), PS_SR(1), PS_ST(0),
    PS_END
};
static const DWORD tnlp_ps_dp4[] = {
    PS_V12, 0x51ul, PS_C(0), PS_FQ, PS_FQ, PS_FQ, PS_FQ,
    0x51ul, PS_C(1), PS_F1, PS_FM1, PS_F1, PS_FM1,
    0x42ul, PS_T(0),
    0x09ul, PS_R(1), PS_ST(0), PS_SC(0),
    0x58ul, PS_R(0), PS_SC(1), PS_SR(1), PS_ST(0),
    PS_END
};
static const DWORD tnlp_ps_bem[] = {
    PS_V11, 0x42ul, PS_T(0), 0x43ul, PS_T(1), PS_ST(0),
    0x01ul, PS_R(0), PS_ST(1), PS_END
};
static const DWORD tnlp_ps_reg2rgb[] = {
    PS_V12, 0x42ul, PS_T(0), 0x52ul, PS_T(1), PS_ST(0),
    0x01ul, PS_R(0), PS_ST(1), PS_END
};
static const DWORD tnlp_ps_m3x2[] = {
    PS_V11, 0x42ul, PS_T(0), 0x47ul, PS_T(1), PS_ST(0),
    0x48ul, PS_T(2), PS_ST(0), 0x01ul, PS_R(0), PS_ST(2), PS_END
};
static const DWORD tnlp_ps_dp3tex[] = {
    PS_V12, 0x42ul, PS_T(0), 0x53ul, PS_T(1), PS_ST(0),
    0x01ul, PS_R(0), PS_ST(1), PS_END
};
static const DWORD tnlp_ps_tex[] = {
    PS_V11, 0x42ul, PS_T(0), 0x01ul, PS_R(0), PS_ST(0), PS_END
};
static const DWORD tnlp_ps_m3x3[] = {
    PS_V12, 0x42ul, PS_T(0), 0x49ul, PS_T(1), PS_ST(0),
    0x49ul, PS_T(2), PS_ST(0), 0x56ul, PS_T(3), PS_ST(0),
    0x01ul, PS_R(0), PS_ST(3), PS_END
};
static const DWORD tnlp_ps_dp3_ref[] = {
    PS_V11, 0x51ul, PS_C(0), PS_F1, 0ul, 0ul, 0ul,
    0x42ul, PS_T(0), 0x08ul, PS_R(0), PS_ST(0), PS_SC(0), PS_END
};
static const DWORD tnlp_ps_dp3[] = {
    PS_V12, 0x42ul, PS_T(0), 0x55ul, PS_T(1), PS_ST(0),
    0x01ul, PS_R(0), PS_ST(1), PS_END
};
static const DWORD *const tnlp_pair_code[TNLP_PAIRS][2] = {
    { tnlp_ps_dp4_ref, tnlp_ps_dp4 },
    { tnlp_ps_bem, tnlp_ps_reg2rgb },
    { tnlp_ps_bem, tnlp_ps_m3x2 },
    { tnlp_ps_bem, tnlp_ps_dp3tex },
    { tnlp_ps_tex, tnlp_ps_m3x3 },
    { tnlp_ps_dp3_ref, tnlp_ps_dp3 }
};

/* A pair scene's stages, by the program this device draws. */
static void tnlp_pair_states(TNLP_OBJECT *d, DWORD pair)
{
    int hw = tnlp_pass != 0ul;

    switch (pair) {
    case 1ul:   /* texbem (r, g) / texreg2rgb */
        if (!hw) {
            tnlp_zero_set1 = 1;
            tnlp_bump(d, 1.0f, 0.0f, 0.0f, 1.0f);
        }
        break;
    case 2ul:   /* texbem (r, g) / texm3x2 (r, g) */
        if (!hw) {
            tnlp_zero_set1 = 1;
            tnlp_bump(d, 1.0f, 0.0f, 0.0f, 1.0f);
        } else {
            tnlp_texconst(d, 1ul, 1.0f, 0.0f, 0.0f);
            tnlp_texconst(d, 2ul, 0.0f, 1.0f, 0.0f);
        }
        break;
    case 3ul:   /* texbem (r, 0) / texdp3tex */
        if (!hw) {
            tnlp_zero_set1 = 1;
            tnlp_bump(d, 1.0f, 0.0f, 0.0f, 0.0f);
        } else {
            tnlp_texconst(d, 1ul, 1.0f, 0.0f, 0.0f);
        }
        break;
    case 4ul:   /* tex / texm3x3 on the identity */
        tnlp_texconst(d, 1ul, 1.0f, 0.0f, 0.0f);
        tnlp_texconst(d, 2ul, 0.0f, 1.0f, 0.0f);
        tnlp_texconst(d, 3ul, 0.0f, 0.0f, 1.0f);
        break;
    case 5ul:   /* dp3 / texdp3 */
        tnlp_texconst(d, 1ul, 1.0f, 0.0f, 0.0f);
        break;
    default:
        break;
    }
}

/* One scene's own states; 0 when it is not drawn on this device. */
static int tnlp_scene(TNLP_OBJECT *d, DWORD scene, DWORD shader)
{
    TNLP_MATERIAL material;
    TNLP_LIGHT light;
    float m[16];

    switch (scene) {
    case 1ul:
        tnlp_rs(d, RS_LIGHTING, 1ul);
        tnlp_rs(d, RS_SPECULARENABLE, 1ul);
        tnlp_zero(&material, sizeof(material));
        material.diffuse[0] = 0.9f;
        material.diffuse[1] = 0.8f;
        material.diffuse[2] = 0.7f;
        material.diffuse[3] = 1.0f;
        material.ambient[0] = material.ambient[1] = material.ambient[2] =
            1.0f;
        material.specular[0] = material.specular[1] = material.specular[2] =
            0.7f;
        material.power = 12.0f;
        ((tnlp_material_fn)d->vtbl[DEV8_SET_MATERIAL])(d, &material);
        tnlp_rs(d, 145ul, 0ul);      /* DIFFUSEMATERIALSOURCE: material */
        tnlp_zero(&light, sizeof(light));
        light.type = 3ul;
        light.diffuse[0] = 1.0f;
        light.diffuse[1] = 0.6f;
        light.diffuse[2] = 0.3f;
        light.specular[0] = light.specular[1] = light.specular[2] = 1.0f;
        light.direction[0] = 0.3f;
        light.direction[1] = -0.4f;
        light.direction[2] = 1.0f;
        light.range = 100.0f;
        light.attenuation[0] = 1.0f;
        ((tnlp_light_fn)d->vtbl[DEV8_SET_LIGHT])(d, 0ul, &light);
        ((tnlp_enable_fn)d->vtbl[DEV8_LIGHT_ENABLE])(d, 0ul, TRUE);
        light.type = 1ul;
        light.diffuse[0] = 0.2f;
        light.diffuse[1] = 0.5f;
        light.diffuse[2] = 1.0f;
        light.position[0] = -1.0f;
        light.position[1] = 1.0f;
        light.position[2] = 1.5f;
        light.attenuation[0] = 0.5f;
        light.attenuation[1] = 0.3f;
        ((tnlp_light_fn)d->vtbl[DEV8_SET_LIGHT])(d, 1ul, &light);
        ((tnlp_enable_fn)d->vtbl[DEV8_LIGHT_ENABLE])(d, 1ul, TRUE);
        return 1;
    case 2ul:
        tnlp_texmat(d, 0ul, 2.0f, 1.5f, 0.25f, 0.1f, 0.0f, 0.0f);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        return 1;
    case 3ul:
        tnlp_texmat(d, 1ul, 0.5f, 3.0f, 0.3f, -0.2f, 0.0f, 0.0f);
        tnlp_tss(d, 1ul, TSS_TTF, 2ul);
        tnlp_tss(d, 1ul, TSS_COLOROP, TOP_MODULATE);
        tnlp_tss(d, 1ul, TSS_COLORARG1, TA_TEXTURE);
        tnlp_tss(d, 1ul, TSS_COLORARG2, TA_CURRENT);
        tnlp_tss(d, 1ul, TSS_ALPHAOP, TOP_SELECTARG1);
        tnlp_tss(d, 1ul, TSS_ALPHAARG1, TA_CURRENT);
        return 1;
    case 4ul:
        tnlp_texmat(d, 0ul, 0.5f, -0.5f, 0.0f, 0.0f, 0.5f, 0.5f);
        tnlp_tss(d, 0ul, TSS_TCI, 0x10000ul);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        return 1;
    case 5ul:
        tnlp_texmat(d, 0ul, 0.4f, -0.4f, 0.0f, 0.0f, 0.5f, 0.5f);
        tnlp_tss(d, 0ul, TSS_TCI, 0x20000ul);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        return 1;
    case 6ul:
        tnlp_texmat(d, 0ul, 0.5f, -0.5f, 0.0f, 0.0f, 0.5f, 0.5f);
        tnlp_tss(d, 0ul, TSS_TCI, 0x30000ul);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        return 1;
    case 7ul:
        /* u = (x + 0.4 z) / z, v = (-y + 0.4 z) / z. */
        tnlp_identity(m);
        m[0] = 1.0f;
        m[5] = -1.0f;
        m[8] = 0.4f;
        m[9] = 0.4f;
        m[10] = 1.0f;
        tnlp_transform(d, TS_TEXTURE0, m);
        tnlp_tss(d, 0ul, TSS_TCI, 0x20000ul);
        tnlp_tss(d, 0ul, TSS_TTF, 0x103ul);
        return 1;
    case 8ul:
        tnlp_rs(d, RS_FOGENABLE, 1ul);
        tnlp_rs(d, RS_FOGCOLOR, 0x00ff0000ul);
        tnlp_rs(d, RS_FOGVERTEXMODE, 3ul);
        tnlp_rs(d, RS_FOGSTART, tnlp_float_bits(2.2f));
        tnlp_rs(d, RS_FOGEND, tnlp_float_bits(3.8f));
        return 1;
    case 9ul:
        tnlp_world(m, -0.6f, 0.2f, 0.3f, -0.2f, 3.5f);
        tnlp_transform(d, TS_WORLD + 1ul, m);
        tnlp_rs(d, RS_VERTEXBLEND, 1ul);
        return 1;
    case 10ul:
        tnlp_world(m, 0.9f, 0.2f, 0.0f, 0.0f, 1.3f);
        tnlp_transform(d, TS_WORLD, m);
        return 1;
    case 14ul:
        /* The base mesh moved up a quarter of the screen. */
        tnlp_world(m, 0.5f, 0.35f, 0.0f, 0.8f, 3.0f);
        tnlp_transform(d, TS_WORLD, m);
        return 1;
    case 23ul:
        /* Base turned half round about the view axis: row 0 on top. */
        tnlp_world(m, 0.5f, 0.35f, 0.0f, 0.0f, 3.0f);
        m[0] = -m[0]; m[1] = -m[1]; m[2] = -m[2];
        m[4] = -m[4]; m[5] = -m[5]; m[6] = -m[6];
        tnlp_transform(d, TS_WORLD, m);
        return 1;
    case 24ul:
        /* Base at 0.9 of its size. */
        tnlp_world(m, 0.5f, 0.35f, 0.0f, 0.0f, 3.0f);
        {
            DWORD k;

            for (k = 0ul; k < 12ul; ++k) {
                m[k] *= 0.9f;
            }
        }
        tnlp_transform(d, TS_WORLD, m);
        return 1;
    case 25ul:
        /* Base a little further away. */
        tnlp_world(m, 0.5f, 0.35f, 0.0f, 0.0f, 3.3f);
        tnlp_transform(d, TS_WORLD, m);
        return 1;
    case 35ul:
        {
            /* World x + 0.3 y >= 0.1: about half the mesh. */
            static const float plane[4] = { 1.0f, 0.3f, 0.0f, -0.1f };

            ((tnlp_clip_plane_fn)d->vtbl[DEV8_SET_CLIP_PLANE])(d, 0ul,
                                                               plane);
            tnlp_rs(d, 152ul, 1ul);   /* CLIPPLANEENABLE */
        }
        return 1;
    case 36ul:
        tnlp_rs(d, 156ul, 1ul);       /* POINTSPRITEENABLE */
        tnlp_rs(d, 157ul, 1ul);       /* POINTSCALEENABLE */
        tnlp_rs(d, 154ul, tnlp_float_bits(0.12f));
        tnlp_rs(d, 158ul, tnlp_float_bits(0.0f));
        tnlp_rs(d, 159ul, tnlp_float_bits(0.0f));
        tnlp_rs(d, 160ul, tnlp_float_bits(1.0f));
        return 1;
    case 31ul:
        tnlp_scene(d, 1ul, shader);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        return 1;
    case 21ul:
        /* The vertex colour alone. */
        tnlp_tss(d, 0ul, TSS_COLOROP, TOP_SELECTARG1);
        tnlp_tss(d, 0ul, TSS_COLORARG1, TA_DIFFUSE);
        return 1;
    case 22ul:
        tnlp_tss(d, 0ul, TSS_ADDRESSU, 3ul);
        tnlp_tss(d, 0ul, TSS_ADDRESSV, 3ul);
        return 1;
    case 15ul:
    case 16ul:
    case 17ul:
        /* Moved down, left and right. */
        tnlp_world(m, 0.5f, 0.35f,
                   scene == 16ul ? -0.9f : scene == 17ul ? 0.9f : 0.0f,
                   scene == 15ul ? -0.6f : 0.0f, 3.0f);
        tnlp_transform(d, TS_WORLD, m);
        return 1;
    case 37ul:
        /* Lit as Lit is; the five matrices each a little apart. Skipped
         * where the hardware device does not blend by index. */
        if (tnlp_blend_index < 41ul) {
            return 0;
        }
        tnlp_scene(d, 1ul, shader);
        tnlp_world(m, 0.5f, 0.35f, 0.0f, 0.0f, 3.0f);
        tnlp_transform(d, TS_WORLD + 5ul, m);
        tnlp_world(m, 0.7f, 0.25f, 0.2f, 0.1f, 3.2f);
        tnlp_transform(d, TS_WORLD + 6ul, m);
        tnlp_world(m, 0.3f, 0.45f, -0.2f, 0.0f, 2.9f);
        tnlp_transform(d, TS_WORLD + 7ul, m);
        tnlp_world(m, -0.6f, 0.2f, 0.3f, -0.2f, 3.5f);
        tnlp_transform(d, TS_WORLD + 40ul, m);
        tnlp_world(m, 0.5f, 0.6f, 0.0f, 0.3f, 3.3f);
        tnlp_transform(d, TS_WORLD + 41ul, m);
        tnlp_rs(d, RS_VERTEXBLEND, 1ul);
        tnlp_rs(d, 167ul, 1ul);
        return 1;
    case 40ul:
    case 41ul:
    case 42ul:
    case 43ul:
    case 44ul:
    case 45ul:
    case 46ul:
    case 47ul:
    case 48ul:
    case 49ul:
    case 50ul:
    case 51ul:
    case 52ul:
    case 53ul:
    case 54ul:
    case 55ul:
    case 56ul:
        if (tnlp_vs[scene - 40ul] == 0ul) {
            return 0;
        }
        if (scene >= 47ul) {
            tnlp_tss(d, 0ul, TSS_COLOROP, TOP_SELECTARG1);
            tnlp_tss(d, 0ul, TSS_COLORARG1, TA_DIFFUSE);
        }
        if (scene == 44ul) {
            tnlp_rs(d, 27ul, 1ul);          /* ALPHABLENDENABLE */
            tnlp_rs(d, 19ul, 5ul);          /* SRCALPHA */
            tnlp_rs(d, 20ul, 6ul);          /* INVSRCALPHA */
            tnlp_rs(d, RS_SPECULARENABLE, 1ul);
            tnlp_tss(d, 0ul, TSS_COLOROP, TOP_SELECTARG1);
            tnlp_tss(d, 0ul, TSS_COLORARG1, TA_DIFFUSE);
            tnlp_tss(d, 0ul, TSS_ALPHAOP, TOP_SELECTARG1);
            tnlp_tss(d, 0ul, TSS_ALPHAARG1, TA_DIFFUSE);
        }
        tnlp_vs_constants(d, scene);
        tnlp_vs_now = tnlp_vs[scene - 40ul];
        return 1;
    case 38ul:
    case 39ul:
        if (!tnlp_scene(d, 37ul, shader)) {
            return 0;
        }
        tnlp_rs(d, RS_VERTEXBLEND, 256ul);
        return 1;
    case 57ul:
    case 58ul:
        if (!tnlp_has_ps || shader == 0ul || tnlp_vs[0] == 0ul) {
            return 0;
        }
        tnlp_vs_constants(d, scene);
        tnlp_vs_now = tnlp_vs[0];
        if (scene == 58ul) {
            tnlp_tss(d, 0ul, TSS_TCI, 1ul);
        }
        ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, shader);
        return 1;
    case 11ul:
        if (!tnlp_has_ps || shader == 0ul) {
            return 0;
        }
        tnlp_texmat(d, 0ul, 2.0f, 2.0f, 0.1f, 0.2f, 0.0f, 0.0f);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, shader);
        return 1;
    case 73ul:
    case 74ul:
        /* A stage's texture matrix under a pixel shader, the same program
         * on both devices: texbem on stage 1, whose coordinates come
         * through a COUNT3 matrix from set 1 (constant, row 2) or a
         * COUNT2 one from set 0 (scaled, moved). */
        if (tnlp_tm_ps == 0ul) {
            return 0;
        }
        tnlp_bump(d, 1.0f, 0.0f, 0.0f, 1.0f);
        tnlp_tss(d, 1ul, TSS_COLOROP, TOP_MODULATE);
        tnlp_tss(d, 1ul, TSS_COLORARG1, TA_TEXTURE);
        tnlp_tss(d, 1ul, TSS_COLORARG2, TA_CURRENT);
        if (scene == 73ul) {
            tnlp_texconst(d, 1ul, 0.25f, 0.5f, 0.0f);
        } else {
            tnlp_texmat(d, 1ul, 0.5f, 0.5f, 0.25f, 0.125f, 0.0f, 0.0f);
            tnlp_tss(d, 1ul, TSS_TCI, 0ul);
            tnlp_tss(d, 1ul, TSS_TTF, 2ul);
            ((tnlp_set_texture_fn)d->vtbl[DEV8_SET_TEXTURE])(
                d, 1ul, tnlp_texture_now);
        }
        ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, tnlp_tm_ps);
        return 1;
    case 75ul:
    case 76ul:
    {
        /* texm3x2depth (PS 1.3) against texkill: the depth buffer cleared
         * to 0.5 and the test LESS, the depth u (set 0's), so the pixels
         * with u below 0.5 are drawn; the other program kills those with
         * u over 0.5 with no depth test. PsDepth draws the depth on the
         * T&L device (vertex kernel), PsDepthSw on the software one
         * (pre-transformed vertices). Every stage's COLOROP on, so the
         * runtime transforms each set (PsTexMat). */
        int depth = (scene == 75ul) == (tnlp_pass != 0ul);
        DWORD s;

        if (tnlp_depth_ps[0] == 0ul || tnlp_depth_ps[1] == 0ul) {
            return 0;
        }
        for (s = 1ul; s < 3ul; ++s) {
            tnlp_tss(d, s, TSS_COLOROP, TOP_MODULATE);
            tnlp_tss(d, s, TSS_COLORARG1, TA_TEXTURE);
            tnlp_tss(d, s, TSS_COLORARG2, TA_CURRENT);
        }
        if (depth) {
            /* t0 = (u, v, 1); z = (1, 0, 0) . t0, w = (0, 0, 1) . t0. */
            tnlp_texmat(d, 0ul, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            tnlp_tss(d, 0ul, TSS_TTF, 3ul);
            tnlp_texconst(d, 1ul, 1.0f, 0.0f, 0.0f);
            tnlp_texconst(d, 2ul, 0.0f, 0.0f, 1.0f);
            tnlp_rs(d, RS_ZENABLE, 1ul);
            tnlp_rs(d, 23ul, 2ul);        /* ZFUNC LESS */
        } else {
            /* (0.5 - u, v): killed where u is over 0.5. */
            tnlp_texmat(d, 0ul, -1.0f, 1.0f, 0.5f, 0.0f, 0.0f, 0.0f);
            tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        }
        ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(
            d, tnlp_depth_ps[depth ? 1 : 0]);
        return 1;
    }
    case 71ul:
    case 72ul:
        if (tnlp_vs[0] == 0ul || (scene == 72ul && shader == 0ul)) {
            return 0;
        }
        {
            static const float plane0[4] = { 1.0f, 0.0f, 0.0f, 0.2f };
            static const float plane1[4] = { 0.0f, -1.0f, 0.0f, 0.5f };

            ((tnlp_clip_plane_fn)d->vtbl[DEV8_SET_CLIP_PLANE])(d, 0ul,
                                                               plane0);
            ((tnlp_clip_plane_fn)d->vtbl[DEV8_SET_CLIP_PLANE])(d, 1ul,
                                                               plane1);
            tnlp_rs(d, 152ul, 3ul);   /* CLIPPLANEENABLE */
        }
        if (scene == 72ul) {
            ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, shader);
        }
        tnlp_vs_constants(d, 40ul);
        tnlp_vs_now = tnlp_vs[0];
        return 1;
    case 70ul:
        if (tnlp_vs[19] == 0ul) {
            return 0;
        }
        tnlp_vs_now = tnlp_vs[19];
        return 1;
    case 68ul:
    case 69ul:
        if (tnlp_vs[18] == 0ul || (scene == 69ul && shader == 0ul)) {
            return 0;
        }
        if (scene == 69ul) {
            ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, shader);
        }
        tnlp_vs_constants(d, 40ul);
        tnlp_vs_now = tnlp_vs[18];
        return 1;
    case 65ul:
    case 66ul:
    case 67ul:
        /* The vertex shader points: the grid's vertices, coloured. */
        if (tnlp_vs[scene == 67ul ? 0ul : 17ul] == 0ul) {
            return 0;
        }
        tnlp_tss(d, 0ul, TSS_COLOROP, TOP_SELECTARG1);
        tnlp_tss(d, 0ul, TSS_COLORARG1, TA_DIFFUSE);
        if (scene == 66ul) {
            tnlp_rs(d, 156ul, 1ul);       /* POINTSPRITEENABLE */
            tnlp_tss(d, 0ul, TSS_COLOROP, TOP_MODULATE);
            tnlp_tss(d, 0ul, TSS_COLORARG1, TA_TEXTURE);
            tnlp_tss(d, 0ul, TSS_COLORARG2, TA_DIFFUSE);
        }
        if (scene == 67ul) {
            tnlp_rs(d, 154ul, tnlp_float_bits(3.0f));     /* POINTSIZE */
            tnlp_rs(d, 166ul, tnlp_float_bits(2.5f));     /* _MAX */
        }
        tnlp_vs_constants(d, 40ul);
        tnlp_vs_now = tnlp_vs[scene == 67ul ? 0ul : 17ul];
        return 1;
    default:
        if (scene >= TNLP_PAIR_FIRST &&
            scene < TNLP_PAIR_FIRST + TNLP_PAIRS) {
            DWORD pair = scene - TNLP_PAIR_FIRST;

            if (tnlp_pair[pair] == 0ul) {
                return 0;
            }
            tnlp_pair_states(d, pair);
            ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d,
                                                            tnlp_pair[pair]);
        }
        return 1;
    }
}

/*
 * The draws the later scenes make, each in many calls or from buffers:
 *   26 VbBase    a vertex and an index buffer, the mesh after 10 other
 *                vertices and 30 other indices: SetIndices' base vertex
 *                and DrawIndexedPrimitive's start index
 *   27 VbStrip   the same buffers, one indexed strip a row
 *   28 UpStrip   one DrawPrimitiveUP strip a row
 *   29 UpFan     one DrawPrimitiveUP fan a quad
 *   30 PerRow    one indexed list a row, the world moved a little each
 *   31 PerRowLit the same lit, each row's texture matrix its own
 */
/* The grid from two streams (VsStream2): positions in one vertex buffer,
 * diffuse and set 0 in another, the indices in an index buffer. */
static HRESULT tnlp_two_streams(TNLP_OBJECT *d, const BYTE *plain)
{
    TNLP_OBJECT *vb0 = 0;
    TNLP_OBJECT *vb1 = 0;
    TNLP_OBJECT *ib = 0;
    BYTE *at;
    HRESULT hr;
    DWORD v;
    DWORD b;

    hr = ((tnlp_create_vb_fn)d->vtbl[DEV8_CREATE_VERTEX_BUFFER])(
        d, TNLP_VERTS * 12u, 8ul, 0ul, POOL_MANAGED, &vb0);
    if (hr == 0) {
        hr = ((tnlp_create_vb_fn)d->vtbl[DEV8_CREATE_VERTEX_BUFFER])(
            d, TNLP_VERTS * 12u, 8ul, 0ul, POOL_MANAGED, &vb1);
    }
    if (hr == 0) {
        hr = ((tnlp_create_ib_fn)d->vtbl[DEV8_CREATE_INDEX_BUFFER])(
            d, TNLP_INDICES * 2u, 8ul, FMT_INDEX16, POOL_MANAGED, &ib);
    }
    if (hr == 0 &&
        ((tnlp_buf_lock_fn)vb0->vtbl[BUF8_LOCK])(vb0, 0u, 0u, &at, 0ul) ==
            0) {
        for (v = 0ul; v < TNLP_VERTS; ++v) {
            for (b = 0ul; b < 12ul; ++b) {
                at[v * 12ul + b] = plain[v * 44ul + b];
            }
        }
        ((tnlp_void_fn)vb0->vtbl[BUF8_UNLOCK])(vb0);
    }
    if (hr == 0 &&
        ((tnlp_buf_lock_fn)vb1->vtbl[BUF8_LOCK])(vb1, 0u, 0u, &at, 0ul) ==
            0) {
        /* The plain vertex's diffuse at 24, set 0 at 28. */
        for (v = 0ul; v < TNLP_VERTS; ++v) {
            for (b = 0ul; b < 12ul; ++b) {
                at[v * 12ul + b] = plain[v * 44ul + 24ul + b];
            }
        }
        ((tnlp_void_fn)vb1->vtbl[BUF8_UNLOCK])(vb1);
    }
    if (hr == 0 &&
        ((tnlp_buf_lock_fn)ib->vtbl[BUF8_LOCK])(ib, 0u, 0u, &at, 0ul) == 0) {
        for (v = 0ul; v < TNLP_INDICES; ++v) {
            ((WORD *)at)[v] = tnlp_indices[v];
        }
        ((tnlp_void_fn)ib->vtbl[BUF8_UNLOCK])(ib);
    }
    if (hr == 0) {
        ((tnlp_stream_fn)d->vtbl[DEV8_SET_STREAM_SOURCE])(d, 0u, vb0, 12u);
        ((tnlp_stream_fn)d->vtbl[DEV8_SET_STREAM_SOURCE])(d, 1u, vb1, 12u);
        ((tnlp_indices_fn)d->vtbl[DEV8_SET_INDICES])(d, ib, 0u);
        hr = ((tnlp_draw_indexed_fn)d->vtbl[DEV8_DRAW_INDEXED])(
            d, 4ul, 0u, TNLP_VERTS, 0u, TNLP_INDICES / 3u);
        ((tnlp_stream_fn)d->vtbl[DEV8_SET_STREAM_SOURCE])(d, 0u, 0, 0u);
        ((tnlp_stream_fn)d->vtbl[DEV8_SET_STREAM_SOURCE])(d, 1u, 0, 0u);
        ((tnlp_indices_fn)d->vtbl[DEV8_SET_INDICES])(d, 0, 0u);
    }
    if (ib != 0) {
        tnlp_release(ib);
    }
    if (vb1 != 0) {
        tnlp_release(vb1);
    }
    if (vb0 != 0) {
        tnlp_release(vb0);
    }
    return hr;
}

static HRESULT tnlp_many(TNLP_OBJECT *d, DWORD scene, const BYTE *plain)
{
    static WORD strip[TNLP_N][(TNLP_N + 1u) * 2u];
    static BYTE vertices[(TNLP_N + 1u) * 2u * 44u];
    TNLP_OBJECT *vb = 0;
    TNLP_OBJECT *ib = 0;
    BYTE *at;
    HRESULT hr = 0;
    DWORD row;
    DWORD i;
    DWORD b;

    for (row = 0ul; row < TNLP_N; ++row) {
        for (i = 0ul; i <= TNLP_N; ++i) {
            strip[row][i * 2ul] = (WORD)(row * (TNLP_N + 1u) + i);
            strip[row][i * 2ul + 1ul] = (WORD)((row + 1ul) * (TNLP_N + 1u) +
                                               i);
        }
    }
    if (scene == 26ul || scene == 27ul) {
        /* VbStrip's buffers in the default pool: a driver that allocates
         * vertex buffers (HWVERTEXBUFFER) holds them; VbBase's managed. */
        hr = ((tnlp_create_vb_fn)d->vtbl[DEV8_CREATE_VERTEX_BUFFER])(
            d, (TNLP_VERTS + 10u) * 44u, 8ul, FVF_PLAIN,
            scene == 27ul ? POOL_DEFAULT : POOL_MANAGED, &vb);
        if (hr != 0) {
            return hr;
        }
        hr = ((tnlp_create_ib_fn)d->vtbl[DEV8_CREATE_INDEX_BUFFER])(
            d, (TNLP_INDICES + 30u + sizeof(strip) / 2u) * 2u, 8ul,
            FMT_INDEX16, scene == 27ul ? POOL_DEFAULT : POOL_MANAGED, &ib);
        if (hr != 0) {
            tnlp_release(vb);
            return hr;
        }
        hr = ((tnlp_buf_lock_fn)vb->vtbl[BUF8_LOCK])(vb, 0u, 0u, &at, 0ul);
        if (hr == 0) {
            for (b = 0ul; b < 10ul * 44ul; ++b) {
                at[b] = 0x7fu;          /* not a vertex anything names */
            }
            for (b = 0ul; b < TNLP_VERTS * 44ul; ++b) {
                at[10ul * 44ul + b] = plain[b];
            }
            ((tnlp_void_fn)vb->vtbl[BUF8_UNLOCK])(vb);
        }
        hr = ((tnlp_buf_lock_fn)ib->vtbl[BUF8_LOCK])(ib, 0u, 0u, &at, 0ul);
        if (hr == 0) {
            WORD *words = (WORD *)at;

            for (i = 0ul; i < 30ul; ++i) {
                words[i] = 0u;
            }
            for (i = 0ul; i < TNLP_INDICES; ++i) {
                words[30ul + i] = tnlp_indices[i];
            }
            for (i = 0ul; i < sizeof(strip) / 2u; ++i) {
                words[30ul + TNLP_INDICES + i] = (&strip[0][0])[i];
            }
            ((tnlp_void_fn)ib->vtbl[BUF8_UNLOCK])(ib);
        }
        ((tnlp_stream_fn)d->vtbl[DEV8_SET_STREAM_SOURCE])(d, 0u, vb, 44u);
        ((tnlp_indices_fn)d->vtbl[DEV8_SET_INDICES])(d, ib, 10u);
        if (scene == 26ul) {
            hr = ((tnlp_draw_indexed_fn)d->vtbl[DEV8_DRAW_INDEXED])(
                d, 4ul, 0u, TNLP_VERTS, 30u, TNLP_INDICES / 3u);
        } else {
            for (row = 0ul; row < TNLP_N && hr == 0; ++row) {
                hr = ((tnlp_draw_indexed_fn)d->vtbl[DEV8_DRAW_INDEXED])(
                    d, 5ul, 0u, TNLP_VERTS,
                    30u + TNLP_INDICES + row * (TNLP_N + 1u) * 2u,
                    TNLP_N * 2u);
            }
        }
        ((tnlp_stream_fn)d->vtbl[DEV8_SET_STREAM_SOURCE])(d, 0u, 0, 0u);
        ((tnlp_indices_fn)d->vtbl[DEV8_SET_INDICES])(d, 0, 0u);
        tnlp_release(ib);
        tnlp_release(vb);
        return hr;
    }
    if (scene == 28ul) {
        for (row = 0ul; row < TNLP_N && hr == 0; ++row) {
            for (i = 0ul; i < (TNLP_N + 1u) * 2u; ++i) {
                for (b = 0ul; b < 44ul; ++b) {
                    vertices[i * 44ul + b] =
                        plain[(DWORD)strip[row][i] * 44ul + b];
                }
            }
            hr = ((tnlp_draw_up_fn)d->vtbl[DEV8_DRAW_UP])(
                d, 5ul, TNLP_N * 2u, vertices, 44u);
        }
        return hr;
    }
    if (scene == 29ul) {
        for (row = 0ul; row < TNLP_N && hr == 0; ++row) {
            for (i = 0ul; i < TNLP_N && hr == 0; ++i) {
                static const DWORD corner[4][2] = {
                    { 0ul, 0ul }, { 0ul, 1ul }, { 1ul, 1ul }, { 1ul, 0ul }
                };
                DWORD k;

                for (k = 0ul; k < 4ul; ++k) {
                    DWORD v = (row + corner[k][0]) * (TNLP_N + 1u) + i +
                              corner[k][1];

                    for (b = 0ul; b < 44ul; ++b) {
                        vertices[k * 44ul + b] = plain[v * 44ul + b];
                    }
                }
                hr = ((tnlp_draw_up_fn)d->vtbl[DEV8_DRAW_UP])(
                    d, 6ul, 2u, vertices, 44u);
            }
        }
        return hr;
    }
    if (scene == 32ul) {
        for (i = 0ul; i < TNLP_VERTS; ++i) {
            for (b = 0ul; b < 44ul; ++b) {
                tnlp_spread[(i * TNLP_SPREAD) * 44ul + b] = plain[i * 44ul + b];
            }
        }
        for (i = 0ul; i < TNLP_INDICES; ++i) {
            tnlp_spread_indices[i] = (WORD)(tnlp_indices[i] * TNLP_SPREAD);
        }
        return ((tnlp_indexed_up_fn)d->vtbl[DEV8_DRAW_INDEXED_UP])(
            d, 4ul, 0u, TNLP_VERTS * TNLP_SPREAD, TNLP_INDICES / 3u,
            tnlp_spread_indices, FMT_INDEX16, tnlp_spread, 44u);
    }
    if (scene == 33ul) {
        /* Each triangle's first two edges as lines. */
        DWORD t;

        for (t = 0ul; t < TNLP_INDICES / 3u; ++t) {
            static const DWORD ends[4] = { 0ul, 1ul, 1ul, 2ul };
            DWORD e;

            for (e = 0ul; e < 4ul; ++e) {
                DWORD v = tnlp_indices[t * 3ul + ends[e]];

                for (b = 0ul; b < 44ul; ++b) {
                    tnlp_edges[(t * 4ul + e) * 44ul + b] = plain[v * 44ul + b];
                }
            }
        }
        return ((tnlp_draw_up_fn)d->vtbl[DEV8_DRAW_UP])(
            d, 2ul, TNLP_INDICES / 3u * 2u, tnlp_edges, 44u);
    }
    if (scene == 34ul || scene == 36ul) {
        return ((tnlp_draw_up_fn)d->vtbl[DEV8_DRAW_UP])(
            d, 1ul, TNLP_VERTS, plain, 44u);
    }
    /* 30 and 31: a row a call, each under its own world (and for 31 its
     * own texture matrix). */
    for (row = 0ul; row < TNLP_N && hr == 0; ++row) {
        float m[16];

        tnlp_world(m, 0.5f, 0.35f, 0.02f * (float)(long)row, 0.0f, 3.0f);
        tnlp_transform(d, TS_WORLD, m);
        if (scene == 31ul) {
            tnlp_texmat(d, 0ul, 1.0f + 0.25f * (float)(long)row, 1.0f,
                        0.05f * (float)(long)row, 0.0f, 0.0f, 0.0f);
        }
        hr = ((tnlp_indexed_up_fn)d->vtbl[DEV8_DRAW_INDEXED_UP])(
            d, 4ul, 0u, TNLP_VERTS, TNLP_N * 2u,
            tnlp_indices + row * TNLP_N * 6u, FMT_INDEX16, plain, 44u);
    }
    return hr;
}

/* Every scene on one device into tnlp_pixels[pass]. */
static DWORD tnlp_device(TNLP_OBJECT *d3d, HWND window, DWORD format,
                         DWORD pass)
{
    /* ps.1.1: tex t0; mov r0, t0. */
    static const DWORD program[] = {
        0xffff0101ul, 0x00000042ul, 0xb00f0000ul, 0x00000001ul,
        0x800f0000ul, 0xb0e40000ul, 0x0000fffful
    };
    TNLP_PRESENT present;
    TNLP_OBJECT *device = 0;
    TNLP_OBJECT *texture = 0;
    TNLP_OBJECT *back = 0;
    TNLP_LOCKED locked;
    DWORD shader = 0ul;
    DWORD scene;
    DWORD sample;
    HRESULT hr;
    char key[32];

    tnlp_zero(&present, sizeof(present));
    present.width = TNLP_SIDE;
    present.height = TNLP_SIDE;
    present.format = format;
    present.count = 1u;
    present.swap = SWAP_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = PRESENT_LOCKABLE;
    /* A 16-bit depth buffer, for PsDepth; ZENABLE is off elsewhere. */
    present.auto_depth = TRUE;
    present.depth_format = 80ul;          /* D3DFMT_D16 */
    hr = ((tnlp_device_fn)d3d->vtbl[D3D8_CREATE_DEVICE])(
        d3d, 0u, 1ul, window, pass == 0ul ? CREATE_SWVP : CREATE_HWVP,
        &present, &device);
    wsprintfA(key, "Device%luHr", pass);
    tnlp_hx(key, (DWORD)hr);
    if (hr != 0 || device == 0) {
        return 0ul;
    }
    hr = tnlp_texture(device, &texture);
    tnlp_hx("TextureHr", (DWORD)hr);
    if (hr != 0) {
        tnlp_release(texture);
        tnlp_release(device);
        return 0ul;
    }
    ((tnlp_set_texture_fn)device->vtbl[DEV8_SET_TEXTURE])(device, 0ul,
                                                          texture);
    ((tnlp_set_texture_fn)device->vtbl[DEV8_SET_TEXTURE])(device, 1ul,
                                                          texture);
    if (tnlp_has_ps) {
        hr = ((tnlp_create_ps_fn)device->vtbl[DEV8_CREATE_PIXEL_SHADER])(
            device, program, &shader);
        tnlp_hx("ShaderHr", (DWORD)hr);
        if (hr != 0) {
            shader = 0ul;
        }
    }
    /* The pixel shader pairs: this device's half of each. */
    tnlp_pass = pass;
    tnlp_texture_now = texture;
    {
        DWORD k;

        for (k = 0ul; k < TNLP_PAIRS; ++k) {
            tnlp_pair[k] = 0ul;
            if ((tnlp_ps_version & 0xfffful) < 0x0102ul) {
                continue;
            }
            hr = ((tnlp_create_ps_fn)device->vtbl[
                DEV8_CREATE_PIXEL_SHADER])(device,
                                           tnlp_pair_code[k][pass != 0ul],
                                           &tnlp_pair[k]);
            if (hr != 0) {
                wsprintfA(key, "Pair%lu%luHr", k, pass);
                tnlp_hx(key, (DWORD)hr);
                tnlp_pair[k] = 0ul;
            }
        }
    }

    {
        /* ps.1.1: texkill t0; mov r0, v0. ps.1.3: texcoord t0;
         * texm3x2pad t1, t0; texm3x2depth t2, t0; mov r0, v0. */
        static const DWORD kill[] = {
            0xffff0101ul, 0x41ul, PS_T(0), 0x01ul, PS_R(0), 0x90e40000ul,
            PS_END
        };
        static const DWORD depth[] = {
            0xffff0103ul, 0x40ul, PS_T(0), 0x47ul, PS_T(1), PS_ST(0),
            0x54ul, PS_T(2), PS_ST(0), 0x01ul, PS_R(0), 0x90e40000ul,
            PS_END
        };
        DWORD k;

        for (k = 0ul; k < 2ul; ++k) {
            tnlp_depth_ps[k] = 0ul;
            if ((tnlp_ps_version & 0xfffful) < 0x0103ul) {
                continue;
            }
            hr = ((tnlp_create_ps_fn)device->vtbl[
                DEV8_CREATE_PIXEL_SHADER])(device, k == 0ul ? kill : depth,
                                           &tnlp_depth_ps[k]);
            if (hr != 0) {
                wsprintfA(key, "Depth%lu%luHr", k, pass);
                tnlp_hx(key, (DWORD)hr);
                tnlp_depth_ps[k] = 0ul;
            }
        }
    }
    tnlp_tm_ps = 0ul;
    if (tnlp_has_ps) {
        hr = ((tnlp_create_ps_fn)device->vtbl[DEV8_CREATE_PIXEL_SHADER])(
            device, tnlp_ps_bem, &tnlp_tm_ps);
        if (hr != 0) {
            wsprintfA(key, "TexMat%luHr", pass);
            tnlp_hx(key, (DWORD)hr);
            tnlp_tm_ps = 0ul;
        }
    }

    /* The vertex shaders, where the hardware device runs them. */
    {
        DWORD k;

        for (k = 0ul; k < 20ul; ++k) {
            tnlp_vs[k] = 0ul;
            if ((tnlp_vs_version & 0xfffful) >= 0x0101ul) {
                hr = ((tnlp_create_vs_fn)device->vtbl[
                    DEV8_CREATE_VERTEX_SHADER])(device,
                                                k >= 18ul ? tnlp_vs_two_decl
                                                : k >= 10ul && k < 17ul
                                                    ? tnlp_vs_bones_decl
                                                    : tnlp_vs_decl,
                                                tnlp_vs_code[k], &tnlp_vs[k],
                                                0ul);
                if (hr != 0) {
                    wsprintfA(key, "Vs%lu%luHr", k, pass);
                    tnlp_hx(key, (DWORD)hr);
                    tnlp_vs[k] = 0ul;
                }
            }
        }
    }

    for (scene = 0ul; scene < TNLP_SCENES; ++scene) {
        int blend = scene == 9ul;
        int by_index = scene >= 37ul && scene <= 39ul;
        const BYTE *first = (const BYTE *)tnlp_vertices;
        static BYTE plain[TNLP_VERTS * 44u];
        static BYTE indexed[TNLP_VERTS * 52u];

        tnlp_drawn[pass][scene] = 0ul;
        tnlp_vs_now = 0ul;
        tnlp_zero_set1 = 0;
        tnlp_defaults(device);
        if (!tnlp_scene(device, scene, shader)) {
            continue;
        }
        /* The plain layout: the blend vertex without its weight. */
        if (!blend) {
            DWORD v;

            for (v = 0ul; v < TNLP_VERTS; ++v) {
                const BYTE *from = (const BYTE *)&tnlp_vertices[v];
                BYTE *to = plain + v * 44ul;
                DWORD b;

                for (b = 0ul; b < 12ul; ++b) {
                    to[b] = from[b];
                }
                for (b = 12ul; b < 44ul; ++b) {
                    to[b] = from[b + 4ul];
                }
            }
            first = plain;
            /* Set 1 zero (the pixel shader pairs' texbem). */
            if (tnlp_zero_set1) {
                for (v = 0ul; v < TNLP_VERTS; ++v) {
                    float *set1 = (float *)(plain + v * 44ul + 36ul);

                    set1[0] = 0.0f;
                    set1[1] = 0.0f;
                }
            }
        }
        /* By index: the weight (IndexBlend only: the others are XYZB1,
         * no weight), then indices 5 to 7 by column and 40 or 41 by row,
         * then the rest. */
        if (by_index) {
            DWORD v;
            DWORD w = scene == 37ul ? 4ul : 0ul;

            for (v = 0ul; v < TNLP_VERTS; ++v) {
                const BYTE *from = (const BYTE *)&tnlp_vertices[v];
                BYTE *to = indexed + v * (48ul + w);
                DWORD b;

                for (b = 0ul; b < 12ul + w; ++b) {
                    to[b] = from[b];
                }
                to[12ul + w] = (BYTE)(5ul + (v % (TNLP_N + 1u)) % 3ul);
                to[13ul + w] = (BYTE)(40ul + (v / (TNLP_N + 1u)) % 2ul);
                if (scene == 38ul) {
                    to[12ul + w] = to[13ul + w];
                }
                to[14ul + w] = 0u;
                to[15ul + w] = 0u;
                for (b = 16ul + w; b < 48ul + w; ++b) {
                    to[b] = from[b - w];
                }
            }
            first = indexed;
        }
        /* VsBones' own vertices: position, normal, set 0, then bones by
         * column and row (50, 53 or 56 each) and weights by column. */
        if (scene >= 50ul && scene < TNLP_PAIR_FIRST) {
            static BYTE bones[TNLP_VERTS * 48u];
            DWORD v;

            for (v = 0ul; v < TNLP_VERTS; ++v) {
                const TNLP_VERTEX *t = &tnlp_vertices[v];
                float *to = (float *)(bones + v * 48ul);
                DWORD col = v % (TNLP_N + 1u);
                DWORD row = v / (TNLP_N + 1u);

                to[0] = t->x; to[1] = t->y; to[2] = t->z;
                to[3] = t->nx; to[4] = t->ny; to[5] = t->nz;
                to[6] = t->u0; to[7] = t->v0;
                to[8] = (float)(50ul + 3ul * (col % 3ul));
                to[9] = (float)(50ul + 3ul * (row % 3ul));
                to[10] = t->u0;
                to[11] = 1.0f - t->u0;
            }
            first = bones;
        }
        ((tnlp_dword_fn)device->vtbl[DEV8_SET_VERTEX_SHADER])(
            device, tnlp_vs_now != 0ul ? tnlp_vs_now
                    : !by_index ? (blend ? FVF_BLEND : FVF_PLAIN)
                    : scene == 37ul ? 0x1258ul : 0x1256ul);
        ((tnlp_clear_fn)device->vtbl[DEV8_CLEAR])(
            device, 0ul, 0, 3ul, 0xff202040ul,
            scene >= TNLP_DEPTH_FIRST ? 0.5f : 1.0f, 0ul);
        ((tnlp_void_fn)device->vtbl[DEV8_BEGIN_SCENE])(device);
        if (scene >= TNLP_VS2_FIRST && scene < TNLP_CLIP_FIRST) {
            hr = tnlp_two_streams(device, plain);
        } else if (scene >= TNLP_VSPTS_FIRST && scene < TNLP_VS2_FIRST) {
            hr = ((tnlp_draw_up_fn)device->vtbl[DEV8_DRAW_UP])(
                device, 1ul, TNLP_VERTS, plain, 44u);
        } else if (scene >= 26ul && scene != 35ul && !by_index &&
            tnlp_vs_now == 0ul && scene < TNLP_PAIR_FIRST) {
            hr = tnlp_many(device, scene, plain);
        } else if (scene == 12ul) {
            /* The list expanded: the walker's triangles, no indices. */
            DWORD k;
            DWORD b;

            for (k = 0ul; k < TNLP_INDICES; ++k) {
                for (b = 0ul; b < 44ul; ++b) {
                    tnlp_list[k * 44ul + b] =
                        plain[(DWORD)tnlp_indices[k] * 44ul + b];
                }
            }
            hr = ((tnlp_draw_up_fn)device->vtbl[DEV8_DRAW_UP])(
                device, 4ul, TNLP_INDICES / 3u, tnlp_list, 44u);
        } else {
            const WORD *indices = tnlp_indices;

            DWORD triangles = TNLP_INDICES / 3u;

            /* Row0: the first row of quads alone. */
            if (scene == 19ul) {
                triangles = TNLP_N * 2u;
            }
            /* Flat: every z 0. */
            if (scene == 20ul) {
                DWORD v;

                for (v = 0ul; v < TNLP_VERTS; ++v) {
                    plain[v * 44ul + 8ul] = 0u;
                    plain[v * 44ul + 9ul] = 0u;
                    plain[v * 44ul + 10ul] = 0u;
                    plain[v * 44ul + 11ul] = 0u;
                }
            }
            /* The triangles last to first. */
            if (scene == 13ul) {
                DWORD k;

                for (k = 0ul; k < TNLP_INDICES; ++k) {
                    tnlp_reversed[k] = tnlp_indices[TNLP_INDICES - 1ul - k];
                }
                indices = tnlp_reversed;
            }
            hr = ((tnlp_indexed_up_fn)device->vtbl[DEV8_DRAW_INDEXED_UP])(
                device, 4ul, 0u, TNLP_VERTS, triangles,
                indices, FMT_INDEX16, first,
                scene == 37ul ? 52u
                : blend || by_index ||
                  (scene >= 50ul && scene < TNLP_PAIR_FIRST) ? 48u : 44u);
        }
        ((tnlp_void_fn)device->vtbl[DEV8_END_SCENE])(device);
        if (hr != 0) {
            wsprintfA(key, "%s%luDrawHr", tnlp_names[scene], pass);
            tnlp_hx(key, (DWORD)hr);
            continue;
        }
        hr = ((tnlp_back_fn)device->vtbl[DEV8_GET_BACK_BUFFER])(
            device, 0u, 0ul, &back);
        if (hr != 0 || back == 0) {
            continue;
        }
        hr = ((tnlp_surf_lock_fn)back->vtbl[SURF8_LOCK_RECT])(
            back, &locked, 0, LOCK_READONLY);
        if (hr == 0) {
            /* The whole picture of every scene, for a look: TNLPssp.RAW,
             * 128 rows of 128 X8R8G8B8 pixels. */
            if (format != FMT_R5G6B5) {
                char path[40];
                HANDLE file;
                DWORD written;
                DWORD y;

                wsprintfA(path, "C:\\V9XDIAG\\TNLP%02lu%lu.RAW", scene,
                          pass);
                file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, 0);
                tnlp_lit[pass][scene] = 0ul;
                tnlp_sum[pass][scene] = 0ul;
                for (y = 0ul; y < TNLP_SIDE; ++y) {
                    const DWORD *row = (const DWORD *)(
                        (const BYTE *)locked.bits + y * (DWORD)locked.pitch);
                    DWORD x;

                    for (x = 0ul; x < TNLP_SIDE; ++x) {
                        DWORD p = row[x] & 0x00fffffful;

                        if (p != TNLP_BACKGROUND) {
                            ++tnlp_lit[pass][scene];
                            tnlp_sum[pass][scene] += (p & 0xfful) +
                                                     ((p >> 8) & 0xfful) +
                                                     ((p >> 16) & 0xfful);
                        }
                    }
                }
                if (file != INVALID_HANDLE_VALUE) {
                    for (y = 0ul; y < TNLP_SIDE; ++y) {
                        WriteFile(file, (const BYTE *)locked.bits +
                                            y * (DWORD)locked.pitch,
                                  TNLP_SIDE * 4ul, &written, 0);
                    }
                    CloseHandle(file);
                }
            }
            for (sample = 0ul; sample < TNLP_SAMPLES; ++sample) {
                DWORD x = 4ul + 8ul * (sample % TNLP_GRID);
                DWORD y = 4ul + 8ul * (sample / TNLP_GRID);
                const BYTE *row = (const BYTE *)locked.bits +
                                  y * (DWORD)locked.pitch;
                DWORD value;

                if (format == FMT_R5G6B5) {
                    DWORD p = ((const WORD *)row)[x];

                    value = ((p >> 11) << 19) | (((p >> 5) & 63ul) << 10) |
                            ((p & 31ul) << 3);
                } else {
                    value = ((const DWORD *)row)[x] & 0x00fffffful;
                }
                tnlp_pixels[pass][scene][sample] = value;
            }
            ((tnlp_void_fn)back->vtbl[SURF8_UNLOCK_RECT])(back);
            tnlp_drawn[pass][scene] = 1ul;
        }
        tnlp_release(back);
        back = 0;
    }
    if (shader != 0ul) {
        ((tnlp_dword_fn)device->vtbl[DEV8_DELETE_PIXEL_SHADER])(device,
                                                                shader);
    }
    {
        DWORD k;

        for (k = 0ul; k < TNLP_PAIRS; ++k) {
            if (tnlp_pair[k] != 0ul) {
                ((tnlp_dword_fn)device->vtbl[DEV8_DELETE_PIXEL_SHADER])(
                    device, tnlp_pair[k]);
                tnlp_pair[k] = 0ul;
            }
        }
    }
    tnlp_texture_now = 0;
    tnlp_release(texture);
    tnlp_release(device);
    return 1ul;
}

static DWORD tnlp_channel(DWORD a, DWORD b, DWORD shift)
{
    long x = (long)((a >> shift) & 0xfful);
    long y = (long)((b >> shift) & 0xfful);

    return (DWORD)(x > y ? x - y : y - x);
}

void __stdcall V9xTnlProbeEntry(void)
{
    HMODULE module;
    tnlp_create_fn create;
    TNLP_OBJECT *d3d;
    TNLP_MODE mode;
    WNDCLASSA window_class;
    HWND window;
    DWORD caps[128];
    DWORD failures = 0ul;
    DWORD scene;
    HRESULT hr;
    char key[40];
    char value[80];

    CreateDirectoryA("C:\\V9XDIAG", 0);
    tnlp_file = CreateFileA(TNLP_TEXT_PATH, GENERIC_WRITE, FILE_SHARE_READ,
                            0, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
                            0);
    tnlp_line("[V9xTnlProbe]Build", V9X_BUILD_ID);
    if (!v9x_probe_lock_take()) {
        tnlp_finish("BUSY", 3u);
    }
    module = LoadLibraryA("D3D8.DLL");
    create = module != 0
        ? (tnlp_create_fn)GetProcAddress(module, "Direct3DCreate8") : 0;
    d3d = create != 0 ? create(220u) : 0;
    if (d3d == 0) {
        tnlp_finish("NO-D3D8", 2u);
    }
    tnlp_zero(caps, sizeof(caps));
    hr = ((tnlp_caps_fn)d3d->vtbl[D3D8_GET_DEVICE_CAPS])(d3d, 0u, 1ul, caps);
    tnlp_hx("CapsHr", (DWORD)hr);
    /* DevCaps is dword 7; HWTRANSFORMANDLIGHT 0x10000. PixelShaderVersion
     * dword 51. */
    tnlp_hx("DevCaps", caps[7]);
    tnlp_hx("PixelShaderVersion", caps[51]);
    tnlp_hx("BlendMatrices", caps[42]);
    tnlp_hx("BlendMatrixIndex", caps[43]);
    tnlp_blend_index = caps[43];
    tnlp_vs_version = caps[49];
    tnlp_hx("VertexShaderVersion", caps[49]);
    tnlp_has_ps = (caps[51] & 0xfffful) >= 0x0101ul ? 1ul : 0ul;
    tnlp_ps_version = caps[51];
    if ((caps[7] & 0x00010000ul) == 0ul) {
        tnlp_release(d3d);
        tnlp_finish("SKIP-NO-TNL", 0u);
    }
    tnlp_zero(&mode, sizeof(mode));
    ((tnlp_mode_fn)d3d->vtbl[D3D8_GET_ADAPTER_DISPLAY_MODE])(d3d, 0u, &mode);
    tnlp_hx("DisplayFormat", mode.format);

    tnlp_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = tnlp_window_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "Velocity9xTnlProbeWindow";
    RegisterClassA(&window_class);
    window = CreateWindowExA(0ul, window_class.lpszClassName,
                             "Velocity9x T&L probe", WS_POPUP, 0, 0,
                             (int)TNLP_SIDE, (int)TNLP_SIDE, 0, 0,
                             window_class.hInstance, 0);
    if (window == 0) {
        tnlp_finish("NO-WINDOW", 2u);
    }
    ShowWindow(window, SW_SHOWNORMAL);

    tnlp_mesh();
    tnlp_line("Stage", "software");
    if (!tnlp_device(d3d, window, mode.format, 0ul)) {
        tnlp_finish("NO-SW-DEVICE", 2u);
    }
    tnlp_line("Stage", "hardware");
    if (!tnlp_device(d3d, window, mode.format, 1ul)) {
        tnlp_finish("NO-HW-DEVICE", 2u);
    }

    for (scene = 0ul; scene < TNLP_SCENES; ++scene) {
        DWORD off = 0ul;
        DWORD missing = 0ul;
        DWORD extra = 0ul;
        DWORD worst = 0ul;
        DWORD first = 0xfffffffful;
        DWORD sample;

        if (!tnlp_drawn[0][scene] || !tnlp_drawn[1][scene]) {
            wsprintfA(key, "%s", tnlp_names[scene]);
            tnlp_line(key, tnlp_drawn[0][scene] != tnlp_drawn[1][scene]
                               ? "FAIL one-device-only" : "SKIPPED");
            if (tnlp_drawn[0][scene] != tnlp_drawn[1][scene]) {
                ++failures;
            }
            continue;
        }
        for (sample = 0ul; sample < TNLP_SAMPLES; ++sample) {
            DWORD a = tnlp_pixels[0][scene][sample];
            DWORD b = tnlp_pixels[1][scene][sample];
            DWORD d = tnlp_channel(a, b, 0u);

            if (tnlp_channel(a, b, 8u) > d) {
                d = tnlp_channel(a, b, 8u);
            }
            if (tnlp_channel(a, b, 16u) > d) {
                d = tnlp_channel(a, b, 16u);
            }
            if (a != TNLP_BACKGROUND && b == TNLP_BACKGROUND) {
                ++missing;
            }
            if (a == TNLP_BACKGROUND && b != TNLP_BACKGROUND) {
                ++extra;
            }
            if (d > TNLP_TOLERANCE) {
                ++off;
                if (first == 0xfffffffful) {
                    first = sample;
                }
            }
            if (d > worst) {
                worst = d;
            }
        }
        /* Lines and points: the pixels they light, all of them. */
        if ((scene >= 33ul && scene != 35ul && scene < 37ul) ||
            (scene >= TNLP_VSPTS_FIRST && scene < TNLP_VS2_FIRST)) {
            DWORD a = tnlp_lit[0][scene];
            DWORD b = tnlp_lit[1][scene];
            DWORD d = a > b ? a - b : b - a;

            wsprintfA(key, "%s", tnlp_names[scene]);
            wsprintfA(value, "%s lit sw %lu hw %lu sum sw %lu hw %lu",
                      d <= 4ul + a / 50ul && a != 0ul ? "PASS" : "FAIL",
                      a, b, tnlp_sum[0][scene], tnlp_sum[1][scene]);
            tnlp_line(key, value);
            if (!(d <= 4ul + a / 50ul && a != 0ul)) {
                ++failures;
            }
            continue;
        }
        wsprintfA(key, "%s", tnlp_names[scene]);
        if (first != 0xfffffffful) {
            wsprintfA(value, "%s off %lu missing %lu extra %lu worst %lu "
                      "at %lu,%lu sw %06lX hw %06lX",
                      off <= TNLP_ALLOWED ? "PASS" : "FAIL", off, missing,
                      extra, worst,
                      first % TNLP_GRID, first / TNLP_GRID,
                      tnlp_pixels[0][scene][first],
                      tnlp_pixels[1][scene][first]);
        } else {
            wsprintfA(value, "PASS off 0 worst %lu", worst);
        }
        tnlp_line(key, value);
        if (off > TNLP_ALLOWED) {
            ++failures;
        }
        /* Every sample of a failing scene, for the record: one row a
         * line, sw then hw. */
        if (off > TNLP_ALLOWED || missing != 0ul || extra != 0ul) {
            DWORD row;
            DWORD pass;

            for (pass = 0ul; pass < 2ul; ++pass) {
                for (row = 0ul; row < TNLP_GRID; ++row) {
                    char line[TNLP_GRID * 7u + 1u];
                    DWORD col;
                    DWORD at = 0ul;

                    for (col = 0ul; col < TNLP_GRID; ++col) {
                        DWORD p = tnlp_pixels[pass][scene][row * TNLP_GRID +
                                                          col];

                        wsprintfA(line + at, "%06lX ", p);
                        at += 7ul;
                    }
                    line[at] = '\0';
                    wsprintfA(key, "%s%s%02lu", tnlp_names[scene],
                              pass == 0ul ? "Sw" : "Hw", row);
                    tnlp_line(key, line);
                }
            }
        }
    }
    tnlp_release(d3d);
    DestroyWindow(window);
    wsprintfA(value, "%s failures=%lu", failures == 0ul ? "PASS" : "FAIL",
              failures);
    tnlp_finish(value, failures == 0ul ? 0u : 1u);
}
