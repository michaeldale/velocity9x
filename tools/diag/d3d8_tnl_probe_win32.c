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
#define TNLP_SCENES 40u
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
    "IndexRow", "IndexCol"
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
    tnlp_rs(d, 152ul, 0ul);           /* CLIPPLANEENABLE */
    tnlp_rs(d, 156ul, 0ul);           /* POINTSPRITEENABLE */
    tnlp_rs(d, 157ul, 0ul);           /* POINTSCALEENABLE */
    tnlp_rs(d, 154ul, tnlp_float_bits(1.0f));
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
    case 38ul:
    case 39ul:
        if (!tnlp_scene(d, 37ul, shader)) {
            return 0;
        }
        tnlp_rs(d, RS_VERTEXBLEND, 256ul);
        return 1;
    case 11ul:
        if (!tnlp_has_ps || shader == 0ul) {
            return 0;
        }
        tnlp_texmat(d, 0ul, 2.0f, 2.0f, 0.1f, 0.2f, 0.0f, 0.0f);
        tnlp_tss(d, 0ul, TSS_TTF, 2ul);
        ((tnlp_dword_fn)d->vtbl[DEV8_SET_PIXEL_SHADER])(d, shader);
        return 1;
    default:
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

    for (scene = 0ul; scene < TNLP_SCENES; ++scene) {
        int blend = scene == 9ul;
        int by_index = scene >= 37ul;
        const BYTE *first = (const BYTE *)tnlp_vertices;
        static BYTE plain[TNLP_VERTS * 44u];
        static BYTE indexed[TNLP_VERTS * 52u];

        tnlp_drawn[pass][scene] = 0ul;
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
        ((tnlp_dword_fn)device->vtbl[DEV8_SET_VERTEX_SHADER])(
            device, !by_index ? (blend ? FVF_BLEND : FVF_PLAIN)
                    : scene == 37ul ? 0x1258ul : 0x1256ul);
        ((tnlp_clear_fn)device->vtbl[DEV8_CLEAR])(device, 0ul, 0, 1ul,
                                                  0xff202040ul, 1.0f, 0ul);
        ((tnlp_void_fn)device->vtbl[DEV8_BEGIN_SCENE])(device);
        if (scene >= 26ul && scene != 35ul && !by_index) {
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
                scene == 37ul ? 52u : blend || by_index ? 48u : 44u);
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
    tnlp_has_ps = (caps[51] & 0xfffful) >= 0x0101ul ? 1ul : 0ul;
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
        if (scene >= 33ul && scene != 35ul && scene < 37ul) {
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
