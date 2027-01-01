#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/ps11.h"
#include "probe_lock.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

/*
 * V9XD32.EXE: Direct3D's HAL device at a 32 bpp display mode, every pixel it
 * draws read back (docs\plans\32bpp-acceleration-and-3d.md, Phase 2).
 *
 * V9XDDP sets 640x480x16 and reads 16-bit pixels throughout, so it cannot
 * answer whether a driver renders at 32 bpp. This sets 640x480x32 (or
 * 640x480x16 with /bpp16, the control: the same checks against a path
 * already measured) and, on the flip chain's back buffer with a 16-bit Z
 * buffer:
 *
 *   T1 a flat triangle: every pixel well inside is the vertex colour, every
 *      pixel well outside is the clear colour;
 *   T2 a Gouraud triangle: each corner's pixel dominated by its own channel;
 *   T3 depth: a quad at z 0.5, a triangle behind it that must not draw and
 *      one in front that must;
 *   T4 a flat triangle into a 64x64 offscreen render target of its own;
 *      the target is also read between its clear and the draw (T4Cleared).
 *      /t4prelock reads it before the clear too, /t4predraw draws a green
 *      triangle on the back buffer just before the clear, and /t4refill
 *      fills it blue and then zero again after the first clear - the
 *      measurements behind the ViRGE's fill-after-3D fault. T4Copy then
 *      copies a 64x64 pattern into the target straight after a 3D draw,
 *      every pixel judged;
 *   T5 depth precision: a quad a tenth of a 16-bit step in front of
 *      another, which a 16-bit buffer cannot tell apart and a 24-bit one
 *      can;
 *   T6 an 8x8 ARGB1555 texture of four full-scale colours, DECAL and
 *      nearest, each quadrant's centre within 8 of its texel;
 *   T7 half-alpha red over opaque green, SRCALPHA / INVSRCALPHA, an 8x8
 *      average within 8 of 0x807F00 (a half stipple averages the same);
 *   T8 sloped depth: two quads whose z runs in opposite directions across
 *      the same pixels, once along x and once along y, must cross at the
 *      centre.
 *   T20 DX5 render states the others leave alone: vertex fog (full and
 *      half), the ADD and DECALALPHA texture blends, and a source colour
 *      key on an RGB565 texture, each at its quadrant centres within 8
 *      (d32_t20_draw); only the parts the HAL's caps advertise count.
 *   T21 a six-level RGB565 mip chain, each level its own colour, drawn
 *      MIPNEAREST at four sizes: each quad the level its size selects
 *      (d32_t21_draw); counted only when MIPNEAREST is advertised.
 *   T22 T6's map at 32 bits a texel, A8R8G8B8 and X8R8G8B8, with red and
 *      blue unequal in every texel so a swapped byte order shows; each
 *      quadrant's centre within 8 of its texel. Skipped, not counted,
 *      where the driver does not take the format.
 *   T11 culling by every submit form the DX5 device has - a triangle list,
 *      an indexed list, a strip (its odd triangle's swap), a fan, an
 *      indexed strip and an indexed list over 260 vertices - each under
 *      no culling, CW and CCW, with a clockwise and a counter-clockwise
 *      quad: present where Direct3D keeps it, absent where it culls. A
 *      direction the device's triangle D3DPMISCCAPS do not advertise is
 *      expected drawn, in T9 too: the driver does not cull it.
 *
 * T1, T4 and T14's flat triangles report <T>Flat: EXACT, DITHERED (outside
 * clean, some inside exact, every miss one step high, at 16 bpp) or FAIL.
 * Dithered passes: the ViRGE dithers 16-bit output whatever the
 * DITHERENABLE state says.
 *   T12 two texture stages through a DirectX 6 device: a quadrant texture
 *      on stage 0 and a lightmap on stage 1 with its own coordinates,
 *      MODULATE and ADD, each quadrant against its expected colour; skipped
 *      when the device's caps offer one stage.
 *   T13 volume: a list, an indexed list and a strip at DirectX 5's 1024
 *      vertices a call, 48 times each, and T12's two stages over 340
 *      triangles a call: the centres drawn and nothing stray in the band.
 *   T25 flat shading with four colours to a quad, by list, indexed list,
 *      strip, indexed strip, fan and indexed fan (d32_flat).
 *   T14 a second copy of this program (/child) that draws, flips and exits
 *      inside a scene without releasing anything; then this one sets the
 *      mode again and draws T1's triangle.
 *   T15 a pattern in process memory, a shared mapping and a file read
 *      back through the disk cache, laid before the first draw and checked
 *      after the last; the memory is scanned again at every stage line,
 *      and each bad word is written out with its address and value.
 *      /t15early lays it before DirectDraw loads; /t15only draws nothing
 *      and watches it for 30 s instead; /t15bare does that without loading
 *      DirectDraw; /t15small lays 4 MiB and 1 MiB instead of 32 and 8.
 *      Each page's page-table entry is kept, to tell a page the pager
 *      wrote out and read back from one that stayed.
 *
 * Every run also fails if the engine gave up on a wait (RunIdleTimeouts,
 * RunFifoTimeouts): a driver that times out draws the rest on the CPU, and
 * the pixels come out right.
 *
 * T9 and each T11 form also record which path drew them, from the HAL's
 * own counters read through the V9X_DDGETTRACE escape before and after:
 * DrawPrimitives2 calls (DDI 6), the engine's whole indexed path and the
 * core's triangle list. A check is only as good as the path it reached:
 * T9 passed for weeks through the core's culling while the Rage 128's
 * hardware cull was inverted (2026-10-24), and nothing said which path
 * had answered.
 *
 * /ddi5, /ddi6, /ddi7 and /ddi8 set this program's [Velocity9x.Direct3DDdi]
 * entry in SYSTEM.INI for the run and restore it after, so one probe covers
 * each interface; without any the driver's own choice stands.
 *
 * /z24 makes the Z buffer 32 bits (24 of depth on Gen3) and clears it at
 * that full scale; T5 then expects the nearer quad, and without it the
 * farther one.
 *
 * At 32 bpp the comparisons are exact for flat colour (eight bits a channel
 * and nothing to round); at 16 bpp each channel is compared after expansion
 * to eight bits, within 8. The X byte of a 32-bit pixel must be zero.
 *
 * Each stage is appended to C:\V9XDIAG\V9XD32.TXT and flushed before it runs,
 * as V9XDDF does, so the last line after a hang names the step.
 */
#define D32_TEXT_PATH "C:\\V9XDIAG\\V9XD32.TXT"
#define D32_WIDTH 640ul
#define D32_HEIGHT 480ul

#define DDSD_CAPS 0x00000001ul
#define DDSD_HEIGHT 0x00000002ul
#define DDSD_WIDTH 0x00000004ul
#define DDSD_BACKBUFFERCOUNT 0x00000020ul
#define DDSD_ZBUFFERBITDEPTH 0x00000040ul
#define DDSCAPS_BACKBUFFER 0x00000004ul
#define DDSCAPS_COMPLEX 0x00000008ul
#define DDSCAPS_FLIP 0x00000010ul
#define DDSCAPS_OFFSCREENPLAIN 0x00000040ul
#define DDSCAPS_PRIMARYSURFACE 0x00000200ul
#define DDSCAPS_3DDEVICE 0x00002000ul
#define D32_DDSCAPS_SYSTEMMEMORY 0x00000800ul
#define DDSCAPS_VIDEOMEMORY 0x00004000ul
#define DDSCAPS_ZBUFFER 0x00020000ul
#define DDSCL_FULLSCREEN 0x00000001ul
#define DDSCL_EXCLUSIVE 0x00000010ul
#define DDBLT_COLORFILL 0x00000400ul
#define DDBLT_WAIT 0x01000000ul
#define DDBLT_DEPTHFILL 0x02000000ul
#define DDLOCK_WAIT 0x00000001ul
#define DDBD_16 0x00000400ul
#define DDBD_32 0x00000100ul

#define D3DPT_TRIANGLELIST 4ul
#define D3DPT_TRIANGLESTRIP 5ul
#define D3DPT_TRIANGLEFAN 6ul
#define D3DVT_TLVERTEX 3ul
#define D3DRENDERSTATE_ZENABLE 7ul
#define D3DRENDERSTATE_SHADEMODE 9ul
#define D3DRENDERSTATE_ZWRITEENABLE 14ul
#define D3DRENDERSTATE_CULLMODE 22ul
#define D3DRENDERSTATE_ZFUNC 23ul
#define D3DRENDERSTATE_DITHERENABLE 26ul
#define D3DRENDERSTATE_TEXTUREHANDLE 1ul
#define D3DRENDERSTATE_TEXTUREPERSPECTIVE 4ul
#define D3DRENDERSTATE_TEXTUREMAG 17ul
#define D3DRENDERSTATE_TEXTUREMIN 18ul
#define D3DRENDERSTATE_SRCBLEND 19ul
#define D3DRENDERSTATE_DESTBLEND 20ul
#define D3DRENDERSTATE_TEXTUREMAPBLEND 21ul
#define D3DRENDERSTATE_ALPHABLENDENABLE 27ul
#define D3DFILTER_NEAREST 1ul
#define D3DTBLEND_DECAL 1ul
#define D3DTBLEND_MODULATE 2ul
#define D3DTBLEND_DECALALPHA 3ul
#define D3DTBLEND_ADD 8ul
#define D3DRENDERSTATE_FOGENABLE 28ul
#define D3DRENDERSTATE_FOGCOLOR 34ul
#define D3DRENDERSTATE_COLORKEYENABLE 41ul
#define DDCKEY_SRCBLT 0x00000008ul
#define DDS_SET_COLOR_KEY 29
#define D3DBLEND_SRCALPHA 5ul
#define D3DBLEND_INVSRCALPHA 6ul
#define DDSD_PIXELFORMAT 0x00001000ul
#define DDSCAPS_TEXTURE 0x00001000ul
#define DDPF_RGB 0x00000040ul
#define DDPF_ALPHAPIXELS 0x00000001ul
#define D3DTEX2_GET_HANDLE 3
#define D3DSHADE_FLAT 1ul
#define D3DSHADE_GOURAUD 2ul
#define D3DCULL_NONE 1ul
#define D3DCULL_CW 2ul
#define D3DCULL_CCW 3ul
#define D3DCMP_LESS 2ul
#define D3DCMP_LESSEQUAL 4ul
#define D3DCMP_GREATER 5ul
#define D3DRENDERSTATE_ALPHATESTENABLE 15ul
#define D3DRENDERSTATE_ALPHAREF 24ul
#define D3DRENDERSTATE_ALPHAFUNC 25ul
#define D3DBLEND_ZERO 1ul
#define D3DBLEND_SRCCOLOR 3ul

typedef struct d32_surface_desc {
    DWORD dwSize;
    DWORD dwFlags;
    DWORD dwHeight;
    DWORD dwWidth;
    LONG lPitch;
    DWORD dwBackBufferCount;
    DWORD dwMipMapCount;        /* dwZBufferBitDepth in a Z request */
    DWORD dwAlphaBitDepth;
    DWORD dwReserved;
    void *lpSurface;
    DWORD colorkeys[8];
    DWORD ddpfPixelFormat[8];   /* size, flags, fourcc, bits, r, g, b, a */
    DWORD ddsCaps;
} D32_SURFACE_DESC;

typedef char d32_surface_desc_is_108[
    sizeof(D32_SURFACE_DESC) == 108 ? 1 : -1];

/* DDBLTFX: dwFillColor (and dwFillDepth, its union twin) is the 21st DWORD. */
typedef struct d32_bltfx {
    DWORD dwSize;
    DWORD before_fill[19];
    DWORD dwFillColor;
    DWORD colorkeys[4];
} D32_BLTFX;

typedef char d32_bltfx_is_100[sizeof(D32_BLTFX) == 100 ? 1 : -1];

typedef struct d32_viewport2 {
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
} D32_VIEWPORT2;

typedef struct d32_tlvertex {
    float sx;
    float sy;
    float sz;
    float rhw;
    DWORD color;
    DWORD specular;
    float tu;
    float tv;
} D32_TLVERTEX;

typedef struct d32_object { void **vtbl; } D32_OBJECT;

/* vtable slots, in ddraw.h and d3d.h order. */
#define COM_QUERY_INTERFACE 0
#define COM_RELEASE 2
#define DD_CREATE_SURFACE 6
#define DD_GET_DISPLAY_MODE 12
#define DD_RESTORE_DISPLAY_MODE 19
#define DD_SET_COOPERATIVE_LEVEL 20
#define DD_SET_DISPLAY_MODE 21
#define DDS_ADD_ATTACHED_SURFACE 3
#define DDS_BLT 5
#define DDS_GET_ATTACHED_SURFACE 12
#define DDS_LOCK 25
#define DDS_UNLOCK 32
#define D3D2_ENUM_DEVICES 3
#define D3D2_CREATE_VIEWPORT 6
#define D3D2_CREATE_DEVICE 8
#define D3DDEV2_ADD_VIEWPORT 6
#define D3DDEV2_BEGIN_SCENE 10
#define D3DDEV2_END_SCENE 11
#define D3DDEV2_SET_CURRENT_VIEWPORT 13
#define D3DDEV2_SET_RENDER_STATE 23
#define D3DDEV2_DRAW_PRIMITIVE 29
#define D3DDEV2_DRAW_INDEXED_PRIMITIVE 30
#define D3DVP2_SET_VIEWPORT2 17

/* D3DDEVICEDESC as DWORDs: the render and Z depth masks are the 40th and
 * 41st, after the two 14-DWORD primitive caps. */
#define D3DDESC_RENDER_DEPTH 39
#define D3DDESC_Z_DEPTH 40
/* dpcTriCaps.dwMiscCaps: the triangle D3DPRIMCAPS starts at the 26th DWORD,
 * after the header (4), transform (2), clipping (1), lighting (4) and line
 * caps (14); its second DWORD. */
#define D3DDESC_TRI_MISC_CAPS 26
#define D3DPMISCCAPS_CULLCW 0x00000020ul
#define D3DPMISCCAPS_CULLCCW 0x00000040ul
/* The rest of dpcTriCaps that T20 and T21 need: dwRasterCaps,
 * dwTextureCaps, dwTextureFilterCaps and dwTextureBlendCaps follow
 * dwMiscCaps at 1, 7, 8 and 9 DWORDs on (D3DPRIMCAPS in d3dcaps.h). */
#define D3DDESC_TRI_RASTER_CAPS 27
#define D3DDESC_TRI_TEXTURE_CAPS 33
#define D3DDESC_TRI_FILTER_CAPS 34
#define D3DDESC_TRI_BLEND_CAPS 35
/* dwDestBlendCaps and dwAlphaCmpCaps, 4 and 5 DWORDs after dwMiscCaps. */
#define D3DDESC_TRI_DEST_BLEND_CAPS 30
#define D3DDESC_TRI_ALPHA_CMP_CAPS 31
#define D3DPBLENDCAPS_SRCCOLOR 0x00000004ul
#define D3DPCMPCAPS_GREATER 0x00000010ul
#define D3DPRASTERCAPS_FOGVERTEX 0x00000080ul
#define D3DPRASTERCAPS_WBUFFER 0x00040000ul
#define D3DZB_USEW 2ul
#define D3DPTEXTURECAPS_PERSPECTIVE 0x00000001ul
#define D3DPTEXTURECAPS_TRANSPARENCY 0x00000008ul
#define D3DPTFILTERCAPS_MIPNEAREST 0x00000004ul
#define D3DPTBLENDCAPS_DECALALPHA 0x00000004ul
#define D3DPTBLENDCAPS_ADD 0x00000080ul

typedef HRESULT (WINAPI *d32_create_fn)(void *, D32_OBJECT **, void *);
typedef ULONG (WINAPI *d32_release_fn)(D32_OBJECT *);
typedef HRESULT (WINAPI *d32_query_fn)(D32_OBJECT *, const GUID *, void **);
typedef HRESULT (WINAPI *d32_create_surface_fn)(D32_OBJECT *,
    D32_SURFACE_DESC *, D32_OBJECT **, void *);
typedef HRESULT (WINAPI *d32_display_mode_fn)(D32_OBJECT *,
                                              D32_SURFACE_DESC *);
typedef HRESULT (WINAPI *d32_restore_fn)(D32_OBJECT *);
typedef HRESULT (WINAPI *d32_coop_fn)(D32_OBJECT *, HWND, DWORD);
typedef HRESULT (WINAPI *d32_set_mode_fn)(D32_OBJECT *, DWORD, DWORD,
                                          DWORD);
typedef HRESULT (WINAPI *d32_attach_fn)(D32_OBJECT *, D32_OBJECT *);
typedef HRESULT (WINAPI *d32_blt_fn)(D32_OBJECT *, RECT *, D32_OBJECT *,
    RECT *, DWORD, D32_BLTFX *);
typedef HRESULT (WINAPI *d32_get_attached_fn)(D32_OBJECT *, DWORD *,
                                              D32_OBJECT **);
typedef HRESULT (WINAPI *d32_lock_fn)(D32_OBJECT *, RECT *,
    D32_SURFACE_DESC *, DWORD, HANDLE);
typedef HRESULT (WINAPI *d32_unlock_fn)(D32_OBJECT *, void *);
typedef HRESULT (WINAPI *d32_enum_callback)(GUID *, char *, char *,
                                            DWORD *, DWORD *, void *);
typedef HRESULT (WINAPI *d32_enum_devices_fn)(D32_OBJECT *,
                                              d32_enum_callback, void *);
typedef HRESULT (WINAPI *d32_create_viewport_fn)(D32_OBJECT *,
                                                 D32_OBJECT **, void *);
typedef HRESULT (WINAPI *d32_create_device_fn)(D32_OBJECT *, const GUID *,
                                               D32_OBJECT *, D32_OBJECT **);
typedef HRESULT (WINAPI *d32_device_viewport_fn)(D32_OBJECT *,
                                                 D32_OBJECT *);
typedef HRESULT (WINAPI *d32_scene_fn)(D32_OBJECT *);
typedef HRESULT (WINAPI *d32_render_state_fn)(D32_OBJECT *, DWORD, DWORD);
typedef HRESULT (WINAPI *d32_draw_fn)(D32_OBJECT *, DWORD, DWORD, void *,
                                      DWORD, DWORD);
typedef HRESULT (WINAPI *d32_draw_indexed_fn)(D32_OBJECT *, DWORD, DWORD,
                                              void *, DWORD, WORD *, DWORD,
                                              DWORD);
typedef HRESULT (WINAPI *d32_set_viewport2_fn)(D32_OBJECT *,
                                               D32_VIEWPORT2 *);

static const GUID d32_iid_d3d2 = {
    0x6aae1ec1ul, 0x662a, 0x11d0,
    { 0x88, 0x9d, 0x00, 0xaa, 0x00, 0xbb, 0xb7, 0x6a }
};

static const GUID d32_iid_d3d_texture2 = {
    0x93281502ul, 0x8cf8, 0x11d0,
    { 0x89, 0xab, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29 }
};

typedef HRESULT (WINAPI *d32_texture_handle_fn)(D32_OBJECT *, D32_OBJECT *,
                                                DWORD *);

static const GUID d32_iid_d3d_hal = {
    0x84e63de0ul, 0x46aa, 0x11cf,
    { 0x81, 0x6f, 0x00, 0x00, 0xc0, 0x20, 0x15, 0x6e }
};

static HANDLE d32_file = INVALID_HANDLE_VALUE;

/* The mode's layout, read from the primary's pixel format. */
static DWORD d32_bytes;
static DWORD d32_masks[3];
static DWORD d32_tolerance;
/* The HAL device's triangle D3DPMISCCAPS. A device that advertises no
 * culling direction does not cull it (Direct3D leaves culling to the
 * driver), so T9 and T11 expect such triangles drawn, not gone. */
static DWORD d32_tri_misc_caps;
/* The HAL device's triangle raster, texture, filter and blend caps. T20
 * and T21 judge only what the device advertises: a device that does not
 * publish vertex fog, a blend, colour keying or mip filtering is not
 * failed for drawing without it. */
static DWORD d32_tri_raster_caps;
static DWORD d32_tri_texture_caps;
static DWORD d32_tri_filter_caps;
static DWORD d32_tri_blend_caps;
static DWORD d32_tri_dest_blend_caps;
static DWORD d32_tri_alpha_cmp_caps;

static void d32_hex(char *text, DWORD value)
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

static void d32_sentinel_check(const char *stage);

/* One line, written through and flushed before the caller goes on. A
 * stage line first scans T15's pattern (d32_sentinel_check). */
static void d32_line(const char *key, const char *value)
{
    DWORD written;
    if (d32_file == INVALID_HANDLE_VALUE) {
        return;
    }
    if (lstrcmpA(key, "Stage") == 0) {
        d32_sentinel_check(value);
    }
    WriteFile(d32_file, key, (DWORD)lstrlenA(key), &written, 0);
    WriteFile(d32_file, "=", 1ul, &written, 0);
    WriteFile(d32_file, value, (DWORD)lstrlenA(value), &written, 0);
    WriteFile(d32_file, "\r\n", 2ul, &written, 0);
    FlushFileBuffers(d32_file);
}

static void d32_hx(const char *key, DWORD value)
{
    char text[11];
    d32_hex(text, value);
    d32_line(key, text);
}

/*
 * A switch is written /name or -name, in any case. The dash form used to
 * match nothing and say nothing: A8U4I5's 0.32.0 checks ran
 * "-t14nomode", and T14 quietly ran its default child
 * (docs\decisions\2026-10-27-0.32.0-release-checks-ati-ironlake.md).
 * Switches the probe does not know are listed in the report
 * (d32_report_switches).
 */
static int d32_has_switch(const char *option)
{
    const char *line = GetCommandLineA();
    unsigned offset;
    unsigned index;
    for (offset = 0u; line[offset] != '\0'; ++offset) {
        for (index = 0u; option[index] != '\0'; ++index) {
            char c = line[offset + index];
            if (c >= 'A' && c <= 'Z') {
                c = (char)(c + ('a' - 'A'));
            }
            if (index == 0u && c == '-' && option[0] == '/') {
                continue;
            }
            if (c != option[index]) {
                break;
            }
        }
        if (option[index] == '\0') {
            return 1;
        }
    }
    return 0;
}

/* Every switch the probe reads; a name ending in '=' takes a value. */
static const char *const d32_known_switches[] = {
    "/bpp16", "/z24", "/ddi5", "/ddi6", "/ddi7", "/ddi8", "/child",
    "/clean", "/endscene", "/nomode", "/release3d",
    "/t4predraw", "/t4prelock", "/t4refill",
    "/t14clean", "/t14endscene", "/t14nomode", "/t14release3d", "/t14wait",
    "/t15bare", "/t15early", "/t15frames", "/t15fresh", "/t15ones",
    "/t15only", "/t15small", "/t15mb=", "/t15frame=", "/t15hunt=",
    "/t15watch="
};

/* Whether one command-line word, of length bytes and starting with / or -,
 * is a switch the probe reads. */
static int d32_switch_known(const char *word, unsigned length)
{
    unsigned entry;
    unsigned index;

    for (entry = 0u;
         entry < sizeof(d32_known_switches) / sizeof(d32_known_switches[0]);
         ++entry) {
        const char *name = d32_known_switches[entry];

        for (index = 1u; name[index] != '\0' && index < length; ++index) {
            char c = word[index];

            if (c >= 'A' && c <= 'Z') {
                c = (char)(c + ('a' - 'A'));
            }
            if (c != name[index]) {
                break;
            }
        }
        if (name[index] == '\0' &&
            (index == length || name[index - 1u] == '=')) {
            return 1;
        }
    }
    return 0;
}

/*
 * The command line as given, and each word after the program's name that
 * starts with / or - and names no switch the probe reads: those changed
 * nothing, and a run that looks like it tested something it did not
 * should say so in its own report.
 */
static void d32_report_switches(void)
{
    const char *line = GetCommandLineA();
    char word[64];
    unsigned at = 0u;
    unsigned length;
    unsigned unknown = 0u;
    int quoted = 0;

    d32_line("CommandLine", line);
    /* Past the program's name, quoted or not. */
    while (line[at] != '\0' && (quoted || line[at] != ' ')) {
        if (line[at] == '"') {
            quoted = !quoted;
        }
        ++at;
    }
    while (line[at] != '\0') {
        while (line[at] == ' ') {
            ++at;
        }
        length = 0u;
        while (line[at + length] != '\0' && line[at + length] != ' ') {
            ++length;
        }
        if (length != 0u && (line[at] == '/' || line[at] == '-') &&
            !d32_switch_known(line + at, length)) {
            unsigned copy = length < sizeof(word) - 1u
                ? length : (unsigned)sizeof(word) - 1u;
            unsigned index;

            for (index = 0u; index < copy; ++index) {
                word[index] = line[at + index];
            }
            word[copy] = '\0';
            d32_line("UnknownSwitch", word);
            ++unknown;
        }
        at += length;
    }
    d32_hx("UnknownSwitches", (DWORD)unknown);
}

static void d32_zero(void *block, unsigned length)
{
    unsigned char *bytes = (unsigned char *)block;
    while (length-- != 0u) {
        *bytes++ = 0u;
    }
}

static int d32_guid_equal(const GUID *left, const GUID *right)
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

static LRESULT CALLBACK d32_window_proc(HWND window, UINT message,
                                        WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

typedef struct d32_enum_result {
    DWORD hal_found;
    DWORD render_depth;
    DWORD z_depth;
    DWORD tri_misc_caps;
    DWORD tri_raster_caps;
    DWORD tri_texture_caps;
    DWORD tri_filter_caps;
    DWORD tri_blend_caps;
    DWORD tri_dest_blend_caps;
    DWORD tri_alpha_cmp_caps;
} D32_ENUM_RESULT;

static HRESULT WINAPI d32_enum_device(GUID *guid, char *description,
                                      char *name, DWORD *hardware,
                                      DWORD *software, void *context)
{
    D32_ENUM_RESULT *result = (D32_ENUM_RESULT *)context;

    (void)description;
    (void)name;
    (void)software;
    if (guid != 0 && hardware != 0 &&
        d32_guid_equal(guid, &d32_iid_d3d_hal)) {
        result->hal_found = 1ul;
        result->render_depth = hardware[D3DDESC_RENDER_DEPTH];
        result->z_depth = hardware[D3DDESC_Z_DEPTH];
        result->tri_misc_caps = hardware[D3DDESC_TRI_MISC_CAPS];
        result->tri_raster_caps = hardware[D3DDESC_TRI_RASTER_CAPS];
        result->tri_texture_caps = hardware[D3DDESC_TRI_TEXTURE_CAPS];
        result->tri_filter_caps = hardware[D3DDESC_TRI_FILTER_CAPS];
        result->tri_blend_caps = hardware[D3DDESC_TRI_BLEND_CAPS];
        result->tri_dest_blend_caps = hardware[D3DDESC_TRI_DEST_BLEND_CAPS];
        result->tri_alpha_cmp_caps = hardware[D3DDESC_TRI_ALPHA_CMP_CAPS];
    }
    return 1;   /* D3DENUMRET_OK */
}

/* A channel of a pixel, expanded to eight bits by its mask. */
static DWORD d32_channel(DWORD pixel, DWORD mask)
{
    DWORD shift = 0ul;
    DWORD width = 0ul;
    DWORD value;

    if (mask == 0ul) {
        return 0ul;
    }
    while ((mask & 1ul) == 0ul) {
        mask >>= 1;
        ++shift;
    }
    while ((mask & 1ul) != 0ul) {
        mask >>= 1;
        ++width;
    }
    value = (pixel >> shift) & ((1ul << width) - 1ul);
    if (width >= 8ul) {
        return value >> (width - 8ul);
    }
    /* Replicate the high bits into the low ones, so full scale is 255. */
    value <<= 8ul - width;
    return value | (value >> width);
}

static DWORD d32_difference(DWORD a, DWORD b)
{
    return a > b ? a - b : b - a;
}

/* Whether a pixel is the colour 0x00RRGGBB, within the mode's tolerance,
 * with the X byte zero at 32 bpp. */
static int d32_is_colour(DWORD pixel, DWORD rgb)
{
    if (d32_bytes == 4ul && (pixel & 0xff000000ul) != 0ul) {
        return 0;
    }
    return d32_difference(d32_channel(pixel, d32_masks[0]),
                          (rgb >> 16) & 0xfful) <= d32_tolerance &&
           d32_difference(d32_channel(pixel, d32_masks[1]),
                          (rgb >> 8) & 0xfful) <= d32_tolerance &&
           d32_difference(d32_channel(pixel, d32_masks[2]),
                          rgb & 0xfful) <= d32_tolerance;
}

static DWORD d32_pixel(const D32_SURFACE_DESC *desc, DWORD x, DWORD y)
{
    const BYTE *row = (const BYTE *)desc->lpSurface + y * (DWORD)desc->lPitch;
    if (d32_bytes == 4ul) {
        return ((const DWORD *)row)[x];
    }
    return (DWORD)((const WORD *)row)[x];
}

static void d32_ddi_restore(void);

static void d32_finish(const char *result, UINT code)
{
    d32_ddi_restore();
    d32_line("Result", result);
    if (d32_file != INVALID_HANDLE_VALUE) {
        CloseHandle(d32_file);
    }
    ExitProcess(code);
}

static void d32_vertex(D32_TLVERTEX *vertex, float x, float y, float z,
                       DWORD colour)
{
    vertex->sx = x;
    vertex->sy = y;
    vertex->sz = z;
    vertex->rhw = 1.0f;
    vertex->color = colour;
    vertex->specular = 0ul;
    vertex->tu = 0.0f;
    vertex->tv = 0.0f;
}

static HRESULT d32_draw(D32_OBJECT *device, D32_TLVERTEX *vertices,
                        DWORD count)
{
    HRESULT hr;
    HRESULT draw_hr;

    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_BEGIN_SCENE])(device);
    if (hr != 0) {
        return hr;
    }
    draw_hr = ((d32_draw_fn)device->vtbl[D3DDEV2_DRAW_PRIMITIVE])(
        device, D3DPT_TRIANGLELIST, D3DVT_TLVERTEX, vertices, count, 0ul);
    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_END_SCENE])(device);
    return draw_hr != 0 ? draw_hr : hr;
}

static HRESULT d32_draw_indexed(D32_OBJECT *device, D32_TLVERTEX *vertices,
                                DWORD vertex_count, WORD *indices,
                                DWORD index_count)
{
    HRESULT hr;
    HRESULT draw_hr;

    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_BEGIN_SCENE])(device);
    if (hr != 0) {
        return hr;
    }
    draw_hr = ((d32_draw_indexed_fn)
               device->vtbl[D3DDEV2_DRAW_INDEXED_PRIMITIVE])(
        device, D3DPT_TRIANGLELIST, D3DVT_TLVERTEX, vertices, vertex_count,
        indices, index_count, 0ul);
    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_END_SCENE])(device);
    return draw_hr != 0 ? draw_hr : hr;
}

static void d32_state(D32_OBJECT *device, DWORD state, DWORD value)
{
    ((d32_render_state_fn)device->vtbl[D3DDEV2_SET_RENDER_STATE])(
        device, state, value);
}

/* One primitive of any type, in its own scene. */
static HRESULT d32_draw_type(D32_OBJECT *device, DWORD type,
                             D32_TLVERTEX *vertices, DWORD count)
{
    HRESULT hr;
    HRESULT draw_hr;

    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_BEGIN_SCENE])(device);
    if (hr != 0) {
        return hr;
    }
    draw_hr = ((d32_draw_fn)device->vtbl[D3DDEV2_DRAW_PRIMITIVE])(
        device, type, D3DVT_TLVERTEX, vertices, count, 0ul);
    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_END_SCENE])(device);
    return draw_hr != 0 ? draw_hr : hr;
}

static HRESULT d32_draw_indexed_type(D32_OBJECT *device, DWORD type,
                                     D32_TLVERTEX *vertices,
                                     DWORD vertex_count, WORD *indices,
                                     DWORD index_count)
{
    HRESULT hr;
    HRESULT draw_hr;

    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_BEGIN_SCENE])(device);
    if (hr != 0) {
        return hr;
    }
    draw_hr = ((d32_draw_indexed_fn)
               device->vtbl[D3DDEV2_DRAW_INDEXED_PRIMITIVE])(
        device, type, D3DVT_TLVERTEX, vertices, vertex_count, indices,
        index_count, 0ul);
    hr = ((d32_scene_fn)device->vtbl[D3DDEV2_END_SCENE])(device);
    return draw_hr != 0 ? draw_hr : hr;
}

/*
 * /ddi5 and /ddi6: this program's [Velocity9x.Direct3DDdi] entry, which
 * the HAL reads when the runtime negotiates (d3d_core.c,
 * v9x_d3d_dp2_for_process), set before DirectDraw is created. Whatever was
 * there is put back by d32_finish, on every way out.
 */
#define D32_DDI_SECTION "Velocity9x.Direct3DDdi"
#define D32_DDI_KEY "V9XD32.EXE"

static int d32_ddi_set;
static char d32_ddi_previous[16];

static void d32_ddi_apply(const char *value)
{
    GetPrivateProfileStringA(D32_DDI_SECTION, D32_DDI_KEY, "",
                             d32_ddi_previous, sizeof(d32_ddi_previous),
                             "SYSTEM.INI");
    d32_ddi_set = 1;
    WritePrivateProfileStringA(D32_DDI_SECTION, D32_DDI_KEY, value,
                               "SYSTEM.INI");
    d32_line("DdiRequested", value);
    d32_line("DdiPrevious", d32_ddi_previous[0] != '\0'
                                ? d32_ddi_previous : "(none)");
}

static void d32_ddi_restore(void)
{
    if (!d32_ddi_set) {
        return;
    }
    d32_ddi_set = 0;
    WritePrivateProfileStringA(D32_DDI_SECTION, D32_DDI_KEY,
                               d32_ddi_previous[0] != '\0'
                                   ? d32_ddi_previous : 0,
                               "SYSTEM.INI");
}

/*
 * Which path drew: the HAL's Direct3D counters through V9X_DDGETTRACE, as
 * V9XTRACE reads them. GDI32 is reached through GetProcAddress, so the
 * probe still imports only KERNEL32 and USER32. The 16-bit escape copies
 * the snapshot without a length check, so the buffer carries slack (an
 * undersized one crashed V9XCPU, a19476c9).
 */
typedef int (WINAPI *d32_ext_escape_fn)(HDC, int, int, LPCSTR, int, LPSTR);

typedef struct d32_path {
    DWORD ok;
    DWORD dp2_calls;
    DWORD indexed_engine;
    DWORD core_list;
    DWORD core_culled;
    DWORD two_unit;
    /* The engine's own: a wait it gave up on, and whether it is still
     * trusted. */
    DWORD idle_timeouts;
    DWORD fifo_timeouts;
    DWORD engine_flags;
} D32_PATH;

static union {
    V9X_DD_TRACE_SNAPSHOT snapshot;
    BYTE slack[sizeof(V9X_DD_TRACE_SNAPSHOT) + 65536u];
} d32_trace;

static void d32_path_read(D32_PATH *path)
{
    static d32_ext_escape_fn escape;
    V9X_DCICMD command;
    HDC screen;
    int result;

    d32_zero(path, sizeof(*path));
    if (escape == 0) {
        HMODULE gdi = LoadLibraryA("GDI32.DLL");

        escape = gdi != 0 ? (d32_ext_escape_fn)GetProcAddress(gdi,
                                                              "ExtEscape")
                          : 0;
        if (escape == 0) {
            return;
        }
    }
    screen = GetDC(0);
    if (screen == 0) {
        return;
    }
    d32_zero(&d32_trace, sizeof(d32_trace));
    command.dwCommand = V9X_DDGETTRACE;
    command.dwParam1 = 0ul;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    result = escape(screen, V9X_DCICOMMAND, sizeof(command),
                    (LPCSTR)&command, sizeof(d32_trace.snapshot),
                    (LPSTR)&d32_trace.snapshot);
    ReleaseDC(0, screen);
    if (result <= 0 ||
        d32_trace.snapshot.dwSize != sizeof(V9X_DD_TRACE_SNAPSHOT) ||
        d32_trace.snapshot.abi != V9X_DD_SHARED_ABI) {
        return;
    }
    path->ok = 1ul;
    path->dp2_calls = d32_trace.snapshot.d3d.dp2_calls;
    path->indexed_engine = d32_trace.snapshot.d3d.indexed_engine_calls;
    path->core_list = d32_trace.snapshot.d3d.r3d_list_triangles_in;
    path->core_culled = d32_trace.snapshot.d3d.r3d_list_culled;
    path->two_unit = d32_trace.snapshot.d3d.two_unit_batches;
    path->idle_timeouts = d32_trace.snapshot.engine.idle_timeouts;
    path->fifo_timeouts = d32_trace.snapshot.engine.fifo_timeouts;
    path->engine_flags = d32_trace.snapshot.engine.flags;
}

/*
 * What happened between two reads, as <prefix>Path=: "engine-two-unit"
 * when batches went on two texture units, "engine-indexed"
 * when the engine took indexed triangles whole, "core-list" when the core's
 * list builder had them, "none" when neither moved, "unknown" without the
 * escape; and the counts, with Dp2 saying the interface was DDI 6.
 */
static void d32_path_write(const char *prefix, const D32_PATH *before,
                           const D32_PATH *after)
{
    char key[48];
    const char *path;

    if (!before->ok || !after->ok) {
        path = "unknown";
    } else if (after->two_unit != before->two_unit) {
        path = "engine-two-unit";
    } else if (after->indexed_engine != before->indexed_engine) {
        path = "engine-indexed";
    } else if (after->core_list != before->core_list) {
        path = "core-list";
    } else {
        path = "none";
    }
    wsprintfA(key, "%sPath", prefix);
    d32_line(key, path);
    wsprintfA(key, "%sDp2Calls", prefix);
    d32_hx(key, after->dp2_calls - before->dp2_calls);
    wsprintfA(key, "%sEngineIndexed", prefix);
    d32_hx(key, after->indexed_engine - before->indexed_engine);
    wsprintfA(key, "%sCoreTriangles", prefix);
    d32_hx(key, after->core_list - before->core_list);
    wsprintfA(key, "%sCoreCulled", prefix);
    d32_hx(key, after->core_culled - before->core_culled);
    wsprintfA(key, "%sTwoUnit", prefix);
    d32_hx(key, after->two_unit - before->two_unit);
}

static HRESULT d32_fill(D32_OBJECT *surface, DWORD flags, DWORD value)
{
    D32_BLTFX fx;

    d32_zero(&fx, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = value;
    return ((d32_blt_fn)surface->vtbl[DDS_BLT])(surface, 0, 0, 0,
                                                flags | DDBLT_WAIT, &fx);
}

/* The device, a viewport over width x height, and the states every test
 * starts from: no culling, no dithering, Gouraud, depth off. */
static D32_OBJECT *d32_device(D32_OBJECT *d3d, D32_OBJECT *target,
                              DWORD width, DWORD height, const char *prefix)
{
    D32_OBJECT *device = 0;
    D32_OBJECT *viewport = 0;
    D32_VIEWPORT2 view;
    HRESULT hr;
    char key[32];

    hr = ((d32_create_device_fn)d3d->vtbl[D3D2_CREATE_DEVICE])(
        d3d, &d32_iid_d3d_hal, target, &device);
    lstrcpyA(key, prefix);
    lstrcatA(key, "CreateDeviceHr");
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || device == 0) {
        return 0;
    }
    hr = ((d32_create_viewport_fn)d3d->vtbl[D3D2_CREATE_VIEWPORT])(
        d3d, &viewport, 0);
    if (hr == 0 && viewport != 0) {
        hr = ((d32_device_viewport_fn)device->vtbl[D3DDEV2_ADD_VIEWPORT])(
            device, viewport);
    }
    if (hr == 0) {
        d32_zero(&view, sizeof(view));
        view.dwSize = sizeof(view);
        view.dwWidth = width;
        view.dwHeight = height;
        view.dvClipX = -1.0f;
        view.dvClipY = 1.0f;
        view.dvClipWidth = 2.0f;
        view.dvClipHeight = 2.0f;
        view.dvMinZ = 0.0f;
        view.dvMaxZ = 1.0f;
        hr = ((d32_set_viewport2_fn)viewport->vtbl[D3DVP2_SET_VIEWPORT2])(
            viewport, &view);
    }
    if (hr == 0) {
        hr = ((d32_device_viewport_fn)
                  device->vtbl[D3DDEV2_SET_CURRENT_VIEWPORT])(device,
                                                              viewport);
    }
    lstrcpyA(key, prefix);
    lstrcatA(key, "ViewportHr");
    d32_hx(key, (DWORD)hr);
    if (hr != 0) {
        ((d32_release_fn)device->vtbl[COM_RELEASE])(device);
        return 0;
    }
    d32_state(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_state(device, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_state(device, D3DRENDERSTATE_SHADEMODE, D3DSHADE_GOURAUD);
    d32_state(device, D3DRENDERSTATE_ZENABLE, 0ul);
    return device;
}

/*
 * A flat triangle at (left, top), legs of 48 pixels, over a target cleared
 * to zero. Pixels whose centre is at least one pixel inside every edge must
 * be the colour, and those at least one pixel outside must be zero; the
 * pixels on the edges belong to the coverage rule and are not judged here.
 *
 * The last call's inside and outside misses, and the first of each with its
 * pixel, are kept for d32_flat_report: a count alone cannot tell a wrong
 * colour from a stray write or an uncleared target. So are the inside
 * pixels that are exact and the misses that are one step high, for
 * d32_flat_verdict.
 */
static DWORD d32_flat_inside_bad;
static DWORD d32_flat_outside_bad;
static DWORD d32_flat_inside_first;
static DWORD d32_flat_outside_first;
static DWORD d32_flat_inside_exact;
static DWORD d32_flat_inside_step;
/* The first D32_FLAT_OUTSIDE_KEPT outside misses, as the First values. */
#define D32_FLAT_OUTSIDE_KEPT 16ul
static DWORD d32_flat_outside_at[D32_FLAT_OUTSIDE_KEPT];

/*
 * Whether every channel of the pixel is the colour truncated to the
 * channel's width, or one step above it: what an ordered dither leaves of a
 * flat colour. The ViRGE dithers all 16-bit 3D output under no command bit
 * (docs\decisions\2026-11-04-virge-dx-silicon-3d-and-mip-filter-swap.md).
 * Never at eight bits a channel, where there is nothing to dither.
 */
static int d32_one_step_high(DWORD pixel, DWORD rgb)
{
    DWORD index;

    for (index = 0ul; index < 3ul; ++index) {
        DWORD mask = d32_masks[index];
        DWORD shift = 0ul;
        DWORD width = 0ul;
        DWORD value;
        DWORD want;

        if (mask == 0ul) {
            return 0;
        }
        while ((mask & 1ul) == 0ul) {
            mask >>= 1;
            ++shift;
        }
        while ((mask & 1ul) != 0ul) {
            mask >>= 1;
            ++width;
        }
        if (width >= 8ul) {
            return 0;
        }
        value = (pixel >> shift) & ((1ul << width) - 1ul);
        want = ((rgb >> (16ul - index * 8ul)) & 0xfful) >> (8ul - width);
        if (value != want && value != want + 1ul) {
            return 0;
        }
    }
    return 1;
}

static DWORD d32_flat_mismatches(const D32_SURFACE_DESC *desc, DWORD left,
                                 DWORD top, DWORD rgb, DWORD *judged)
{
    DWORD mismatches = 0ul;
    DWORD x;
    DWORD y;

    d32_flat_inside_bad = 0ul;
    d32_flat_outside_bad = 0ul;
    d32_flat_inside_first = 0xfffffffful;
    d32_flat_outside_first = 0xfffffffful;
    d32_flat_inside_exact = 0ul;
    d32_flat_inside_step = 0ul;
    *judged = 0ul;
    for (y = 0ul; y < 64ul; ++y) {
        for (x = 0ul; x < 64ul; ++x) {
            DWORD pixel = d32_pixel(desc, left + x, top + y);
            /* Centre (x + 0.5, y + 0.5) against x >= 0, y >= 0 and
             * x + y <= 48, in triangle-local pixels. */
            int inside = x >= 1ul && y >= 1ul && x + y + 1ul <= 46ul;
            int outside = x + y + 1ul >= 50ul;

            if (inside) {
                ++*judged;
                if (d32_is_colour(pixel, rgb)) {
                    ++d32_flat_inside_exact;
                } else {
                    ++mismatches;
                    if (d32_one_step_high(pixel, rgb)) {
                        ++d32_flat_inside_step;
                    }
                    if (d32_flat_inside_bad++ == 0ul) {
                        d32_flat_inside_first = (x << 24) | (y << 16) |
                                                (pixel & 0xfffful);
                    }
                }
            } else if (outside) {
                ++*judged;
                if (pixel != 0ul) {
                    ++mismatches;
                    if (d32_flat_outside_bad < D32_FLAT_OUTSIDE_KEPT) {
                        d32_flat_outside_at[d32_flat_outside_bad] =
                            (x << 24) | (y << 16) | (pixel & 0xfffful);
                    }
                    if (d32_flat_outside_bad++ == 0ul) {
                        d32_flat_outside_first = (x << 24) | (y << 16) |
                                                 (pixel & 0xfffful);
                    }
                }
            }
        }
    }
    return mismatches;
}

/* The last d32_flat_mismatches call's misses under `prefix`. A First value
 * is x << 24 | y << 16 | the pixel's low 16 bits, triangle-local. */
static void d32_flat_report(const char *prefix)
{
    char key[32];
    DWORD index;

    wsprintfA(key, "%sInsideBad", prefix);
    d32_hx(key, d32_flat_inside_bad);
    wsprintfA(key, "%sInsideFirst", prefix);
    d32_hx(key, d32_flat_inside_first);
    wsprintfA(key, "%sOutsideBad", prefix);
    d32_hx(key, d32_flat_outside_bad);
    wsprintfA(key, "%sOutsideFirst", prefix);
    d32_hx(key, d32_flat_outside_first);
    wsprintfA(key, "%sInsideStep", prefix);
    d32_hx(key, d32_flat_inside_step);
    for (index = 0ul; index < d32_flat_outside_bad &&
                      index < D32_FLAT_OUTSIDE_KEPT; ++index) {
        wsprintfA(key, "%sOutsideAt%02lu", prefix, index);
        d32_hx(key, d32_flat_outside_at[index]);
    }
}

/*
 * The last d32_flat_mismatches call judged, as `<prefix>Flat`: EXACT;
 * DITHERED when nothing outside was written, some inside pixels are exact
 * and every inside miss is one step high; else FAIL. Returns the failures,
 * 0 or 1. Dithered is not exact, and is named as such, but it is what a
 * chip that cannot turn its dither off draws correctly. A colour the engine
 * rounds wrong misses everywhere, so it still fails: no exact pixel.
 */
static DWORD d32_flat_verdict(const char *prefix, DWORD mismatches)
{
    char key[32];
    const char *verdict = "FAIL";

    if (mismatches == 0ul) {
        verdict = "EXACT";
    } else if (d32_flat_outside_bad == 0ul && d32_flat_inside_exact != 0ul &&
               d32_flat_inside_step == d32_flat_inside_bad) {
        verdict = "DITHERED";
    }
    wsprintfA(key, "%sFlat", prefix);
    d32_line(key, verdict);
    return verdict[0] == 'F' ? 1ul : 0ul;
}

/*
 * A 64x64 target's pixels other than `expected` under `prefix`: where the
 * surface is (to set against the back buffer), the count, the first as a
 * First value, and row 0 as sixteen bits, one per group of four pixels, set
 * where any pixel of the group is not `expected`.
 */
/*
 * T4Copy's source pattern: a different value at every pixel of a 64x64
 * block, never zero, under 16 bits so it reads the same at 16 and 32 bpp
 * (the X byte stays zero).
 */
static DWORD d32_copy_pattern(DWORD x, DWORD y)
{
    return ((y << 6) | x) + 1ul;
}

/* Lay d32_copy_pattern into a 64x64 surface through a lock. */
static int d32_copy_paint(D32_OBJECT *surface)
{
    D32_SURFACE_DESC desc;
    DWORD x;
    DWORD y;

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (((d32_lock_fn)surface->vtbl[DDS_LOCK])(surface, 0, &desc,
                                               DDLOCK_WAIT, 0) != 0 ||
        desc.lpSurface == 0) {
        return 0;
    }
    for (y = 0ul; y < 64ul; ++y) {
        BYTE *row = (BYTE *)desc.lpSurface + y * (DWORD)desc.lPitch;

        for (x = 0ul; x < 64ul; ++x) {
            if (d32_bytes == 4ul) {
                ((DWORD *)row)[x] = d32_copy_pattern(x, y);
            } else {
                ((WORD *)row)[x] = (WORD)d32_copy_pattern(x, y);
            }
        }
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, desc.lpSurface);
    return 1;
}

/*
 * A 64x64 copy of d32_copy_pattern under `prefix`: the pixels that differ,
 * the first as a First value, and row 0 as sixteen bits, one per group of
 * four pixels. Returns the count, or 4096 when the lock fails.
 */
static DWORD d32_copy_scan(D32_OBJECT *surface, const char *prefix)
{
    D32_SURFACE_DESC desc;
    DWORD bad = 0ul;
    DWORD first = 0xfffffffful;
    DWORD row0 = 0ul;
    DWORD x;
    DWORD y;
    char key[32];

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (((d32_lock_fn)surface->vtbl[DDS_LOCK])(surface, 0, &desc,
                                               DDLOCK_WAIT, 0) != 0 ||
        desc.lpSurface == 0) {
        wsprintfA(key, "%sLock", prefix);
        d32_line(key, "FAIL");
        return 4096ul;
    }
    for (y = 0ul; y < 64ul; ++y) {
        for (x = 0ul; x < 64ul; ++x) {
            DWORD pixel = d32_pixel(&desc, x, y);

            if (pixel == d32_copy_pattern(x, y)) {
                continue;
            }
            if (bad++ == 0ul) {
                first = (x << 24) | (y << 16) | (pixel & 0xfffful);
            }
            if (y == 0ul) {
                row0 |= 1ul << (x / 4ul);
            }
        }
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, desc.lpSurface);
    wsprintfA(key, "%sBad", prefix);
    d32_hx(key, bad);
    wsprintfA(key, "%sFirst", prefix);
    d32_hx(key, first);
    wsprintfA(key, "%sRow0", prefix);
    d32_hx(key, row0);
    return bad;
}

/* Blue at 5:5:5 and 5:6:5 alike: the low five bits. */
#define D32_T4_REFILL_COLOUR 0x0000001ful
static void d32_target_scan(D32_OBJECT *surface, DWORD expected,
                            const char *prefix)
{
    D32_SURFACE_DESC desc;
    HRESULT hr;
    DWORD bad = 0ul;
    DWORD first = 0xfffffffful;
    DWORD row0 = 0ul;
    DWORD x;
    DWORD y;
    char key[32];

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)surface->vtbl[DDS_LOCK])(surface, 0, &desc,
                                                DDLOCK_WAIT, 0);
    wsprintfA(key, "%sLockHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        return;
    }
    wsprintfA(key, "%sSurface", prefix);
    d32_hx(key, (DWORD)desc.lpSurface);
    wsprintfA(key, "%sPitch", prefix);
    d32_hx(key, (DWORD)desc.lPitch);
    for (y = 0ul; y < 64ul; ++y) {
        for (x = 0ul; x < 64ul; ++x) {
            DWORD pixel = d32_pixel(&desc, x, y);

            if (pixel == expected) {
                continue;
            }
            if (bad++ == 0ul) {
                first = (x << 24) | (y << 16) | (pixel & 0xfffful);
            }
            if (y == 0ul) {
                row0 |= 1ul << (x / 4ul);
            }
        }
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, desc.lpSurface);
    wsprintfA(key, "%sBad", prefix);
    d32_hx(key, bad);
    wsprintfA(key, "%sFirst", prefix);
    d32_hx(key, first);
    wsprintfA(key, "%sRow0", prefix);
    d32_hx(key, row0);
}

/* Within `tolerance` of 0x00RRGGBB on every channel, X byte zero at
 * 32 bpp: for a sampled or blended colour, whose expansion and rounding
 * are the engine's. */
static int d32_near(DWORD pixel, DWORD rgb, DWORD tolerance)
{
    DWORD saved = d32_tolerance;
    int result;

    d32_tolerance = tolerance;
    result = d32_is_colour(pixel, rgb);
    d32_tolerance = saved;
    return result;
}

/*
 * The T6 texture: 8x8 ARGB1555, every texel opaque, in four 4x4 quadrants
 * red, green, blue and white - each channel at full scale or zero, so the
 * expansion to eight bits cannot be mistaken for a wrong texel. ARGB1555
 * because both the Gen3 and the software engine sample it. Returns the
 * handle, or zero.
 */
/*
 * How much of the Z buffer holds what, recorded and not judged: the share
 * of cells at the far plane in either form a 32-bit buffer may store it
 * (00FFFFFF with a zero pad byte, FFFFFFFF with a set one), at the 16-bit
 * far plane, and anything else, with the first cell and the surface's
 * address. A clear that reached only part of the buffer shows here.
 */
static void d32_zstats(D32_OBJECT *zbuffer, DWORD zbits, const char *prefix)
{
    D32_SURFACE_DESC desc;
    HRESULT hr;
    DWORD counts[4];
    DWORD y;
    DWORD x;
    DWORD cell = zbits == 32ul ? 4ul : 2ul;
    char key[40];

    if (zbuffer == 0) {
        return;
    }
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)zbuffer->vtbl[DDS_LOCK])(zbuffer, 0, &desc,
                                                DDLOCK_WAIT, 0);
    wsprintfA(key, "%sLockHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        return;
    }
    counts[0] = 0ul;
    counts[1] = 0ul;
    counts[2] = 0ul;
    counts[3] = 0ul;
    for (y = 0ul; y < desc.dwHeight; ++y) {
        const BYTE *row = (const BYTE *)desc.lpSurface + y * (DWORD)desc.lPitch;

        for (x = 0ul; x < desc.dwWidth; ++x) {
            DWORD value = cell == 4ul ? ((const DWORD *)row)[x]
                                      : (DWORD)((const WORD *)row)[x];

            if (value == 0x00fffffful) {
                ++counts[0];
            } else if (value == 0xfffffffful) {
                ++counts[1];
            } else if (value == 0x0000fffful) {
                ++counts[2];
            } else {
                ++counts[3];
            }
        }
    }
    wsprintfA(key, "%sAddress", prefix);
    d32_hx(key, (DWORD)desc.lpSurface);
    wsprintfA(key, "%sFirst", prefix);
    d32_hx(key, cell == 4ul ? *(const DWORD *)desc.lpSurface
                            : (DWORD)*(const WORD *)desc.lpSurface);
    wsprintfA(key, "%sFar24", prefix);
    d32_hx(key, counts[0]);
    wsprintfA(key, "%sFar32", prefix);
    d32_hx(key, counts[1]);
    wsprintfA(key, "%sFar16", prefix);
    d32_hx(key, counts[2]);
    wsprintfA(key, "%sOther", prefix);
    d32_hx(key, counts[3]);
    ((d32_unlock_fn)zbuffer->vtbl[DDS_UNLOCK])(zbuffer, desc.lpSurface);
}

/* An 8x8 ARGB1555 texture in video memory (RGB565 with rgb565), its four
 * 4x4 quadrants the given texels (top left, top right, bottom left, bottom
 * right); null when it could not be made. <prefix>CreateHr and LockHr are
 * recorded. */
static D32_OBJECT *d32_texture_surface_format(D32_OBJECT *ddraw,
                                              const WORD quadrant[4],
                                              const char *prefix,
                                              int rgb565)
{
    D32_SURFACE_DESC desc;
    D32_OBJECT *surface = 0;
    DWORD x;
    DWORD y;
    HRESULT hr;
    char key[32];

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = 8ul;
    desc.dwHeight = 8ul;
    desc.ddpfPixelFormat[0] = 32ul;
    desc.ddpfPixelFormat[1] = DDPF_RGB | DDPF_ALPHAPIXELS;
    desc.ddpfPixelFormat[3] = 16ul;
    desc.ddpfPixelFormat[4] = 0x00007c00ul;
    desc.ddpfPixelFormat[5] = 0x000003e0ul;
    desc.ddpfPixelFormat[6] = 0x0000001ful;
    desc.ddpfPixelFormat[7] = 0x00008000ul;
    if (rgb565) {
        desc.ddpfPixelFormat[1] = DDPF_RGB;
        desc.ddpfPixelFormat[4] = 0x0000f800ul;
        desc.ddpfPixelFormat[5] = 0x000007e0ul;
        desc.ddpfPixelFormat[6] = 0x0000001ful;
        desc.ddpfPixelFormat[7] = 0ul;
    }
    desc.ddsCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
        ddraw, &desc, &surface, 0);
    wsprintfA(key, "%sCreateHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)surface->vtbl[DDS_LOCK])(surface, 0, &desc,
                                                DDLOCK_WAIT, 0);
    wsprintfA(key, "%sLockHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        return 0;
    }
    for (y = 0ul; y < 8ul; ++y) {
        WORD *row = (WORD *)((BYTE *)desc.lpSurface +
                             y * (DWORD)desc.lPitch);
        for (x = 0ul; x < 8ul; ++x) {
            row[x] = quadrant[(y >= 4ul ? 2u : 0u) + (x >= 4ul ? 1u : 0u)];
        }
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, desc.lpSurface);
    return surface;
}

/*
 * T22's texture: T6's 8x8 quadrant map at 32 bits a texel, A8R8G8B8 with
 * `alpha` non-zero, else X8R8G8B8 (its top byte left 0, which the
 * format says is ignored), in video memory; null when it could not be
 * made. <prefix>CreateHr and LockHr are recorded.
 */
static D32_OBJECT *d32_texture_surface32(D32_OBJECT *ddraw,
                                         const DWORD quadrant[4],
                                         const char *prefix, int alpha)
{
    D32_SURFACE_DESC desc;
    D32_OBJECT *surface = 0;
    DWORD x;
    DWORD y;
    HRESULT hr;
    char key[32];

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = 8ul;
    desc.dwHeight = 8ul;
    desc.ddpfPixelFormat[0] = 32ul;
    desc.ddpfPixelFormat[1] = alpha ? (DDPF_RGB | DDPF_ALPHAPIXELS)
                                    : DDPF_RGB;
    desc.ddpfPixelFormat[3] = 32ul;
    desc.ddpfPixelFormat[4] = 0x00ff0000ul;
    desc.ddpfPixelFormat[5] = 0x0000ff00ul;
    desc.ddpfPixelFormat[6] = 0x000000fful;
    desc.ddpfPixelFormat[7] = alpha ? 0xff000000ul : 0ul;
    desc.ddsCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
        ddraw, &desc, &surface, 0);
    wsprintfA(key, "%sCreateHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)surface->vtbl[DDS_LOCK])(surface, 0, &desc,
                                                DDLOCK_WAIT, 0);
    wsprintfA(key, "%sLockHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        return 0;
    }
    for (y = 0ul; y < 8ul; ++y) {
        DWORD *row = (DWORD *)((BYTE *)desc.lpSurface +
                               y * (DWORD)desc.lPitch);
        for (x = 0ul; x < 8ul; ++x) {
            row[x] = quadrant[(y >= 4ul ? 2u : 0u) + (x >= 4ul ? 1u : 0u)];
        }
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, desc.lpSurface);
    return surface;
}

static D32_OBJECT *d32_texture_surface(D32_OBJECT *ddraw,
                                       const WORD quadrant[4],
                                       const char *prefix)
{
    return d32_texture_surface_format(ddraw, quadrant, prefix, 0);
}

/* A texture surface's DX5 handle for device, 0 when it has none;
 * <prefix>HandleHr is recorded. */
static DWORD d32_handle_of(D32_OBJECT *surface, D32_OBJECT *device,
                           const char *prefix)
{
    D32_OBJECT *texture = 0;
    DWORD handle = 0ul;
    HRESULT hr;
    char key[32];

    if (surface == 0) {
        return 0ul;
    }
    hr = ((d32_query_fn)surface->vtbl[COM_QUERY_INTERFACE])(
        surface, &d32_iid_d3d_texture2, (void **)&texture);
    if (hr == 0 && texture != 0) {
        hr = ((d32_texture_handle_fn)texture->vtbl[D3DTEX2_GET_HANDLE])(
            texture, device, &handle);
        ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
    }
    wsprintfA(key, "%sHandleHr", prefix);
    d32_hx(key, (DWORD)hr);
    return hr == 0 ? handle : 0ul;
}

/* T6's texture: red, green, blue and white quadrants, and its DX5 handle
 * for device. */
static const WORD d32_quadrants[4] = { 0xfc00u, 0x83e0u, 0x801fu, 0xffffu };

/* T22's quadrants, 0xAARRGGBB: red and blue differ in each, so a sampler
 * reading the bytes in the other order is seen, and none is a channel at
 * 0 or FF alone. */
static const DWORD d32_quadrants32[4] = {
    0xff2040c0ul, 0xffc08020ul, 0xff10e070ul, 0xff90a0f0ul
};

static DWORD d32_texture(D32_OBJECT *ddraw, D32_OBJECT *device,
                         D32_OBJECT **surface_out)
{
    D32_OBJECT *surface;
    D32_OBJECT *texture = 0;
    DWORD handle = 0ul;
    HRESULT hr;

    surface = d32_texture_surface(ddraw, d32_quadrants, "T6");
    *surface_out = surface;
    if (surface == 0) {
        return 0ul;
    }
    hr = ((d32_query_fn)surface->vtbl[COM_QUERY_INTERFACE])(
        surface, &d32_iid_d3d_texture2, (void **)&texture);
    if (hr == 0 && texture != 0) {
        hr = ((d32_texture_handle_fn)texture->vtbl[D3DTEX2_GET_HANDLE])(
            texture, device, &handle);
        ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
    }
    d32_hx("T6HandleHr", (DWORD)hr);
    d32_hx("T6Handle", handle);
    return hr == 0 ? handle : 0ul;
}

/*
 * T20: DX5 render states a DDI 5 device reaches and the earlier tests do
 * not - vertex fog, the ADD and DECALALPHA texture blends and a source
 * colour key - each a 48x48 quad in the band y 96-143, judged at its
 * quadrant centres within 8 (one 16 bpp step widened, as T6):
 *
 *   FogFull  x 8:   red, fog on, colour blue, every specular alpha 0 - blue.
 *   FogHalf  x 64:  the same at specular alpha 80h - red and blue each
 *                   about half (80h, 7Fh).
 *   Add      x 120: T6's quadrant texture, ADD over a diffuse of 004040h -
 *                   red + diffuse FF4040h top left, blue + diffuse 0040FFh
 *                   bottom left.
 *   DecalAlpha x 176: an ARGB1555 texture whose left quadrants have alpha
 *                   0 (red over green) and right ones alpha 1 (red over
 *                   green), DECALALPHA over a blue diffuse - blue on the
 *                   left, the texels on the right.
 *   ColorKey x 232: an RGB565 quadrant texture keyed on its green, DECAL,
 *                   over a grey quad drawn first - grey where green was,
 *                   the other three texels.
 *   AlphaTest x 288: Half-Life's alpha-tested brushes - grey 808080h behind
 *                   at z 0.75, then DecalAlpha's texture DECAL with the
 *                   alpha test (GREATER 80h) and depth writes at 0.5, then
 *                   a grey ZERO/SRCCOLOR lightmap pass at 0.5, LESSEQUAL,
 *                   no depth write - the left (alpha 0) quadrants grey
 *                   halved (404040h), the right ones red and green halved.
 *                   The combination hung the GM965 and was refused on
 *                   Gen4 until 0.48.0, which draws it in two passes.
 *   ModAlpha x 344: DecalAlpha's texture MODULATE over white with vertex
 *                   alpha 40h, alpha test GREATER 80h, over grey at 0.75:
 *                   DX5 MODULATE takes the texel's alpha, so the right
 *                   quadrants draw red and green and the left stay grey.
 *                   Published as T20ModAlphaOk (1 = right), not in T20's
 *                   verdict: it was added on 2026-11-17 for a fault several
 *                   back ends still have.
 *   Perspective x 400, y 240: T6's quadrant texture, DECAL, rhw 1 at the
 *                   left edge and 0.25 at the right. In perspective the
 *                   texture's middle lands 0.8 of the way across: red still
 *                   at column 31 of 48 (0.66), green by column 43. Drawn
 *                   flat, column 31 is green already.
 *   FarRepeat x 456, y 240: the same texture, flat, tu from 40 to 41 - red
 *                   then green, as from 0 to 1. The CPU engine held tu to 16
 *                   until 2026-12-30 and smeared Half-Life's walls. Published
 *                   as T20FarRepeatOk, not in the verdict: a device may limit
 *                   its repeats, and most have not run it.
 *
 * A device that refuses one of these draws leaves the band's clear colour
 * there, which fails.
 */
#define D32_T20_TOP 96.0f
#define D32_T20_SIZE 48.0f
#define D32_T20_ALPHA_X 288.0f
#define D32_T20_MODALPHA_X 344.0f
#define D32_T20_PERSPECTIVE_X 400.0f
#define D32_T20_FAR_X 456.0f
/* Those two's distance below the band, clear of T22's quads. */
#define D32_T20_LOWER 144.0f

typedef HRESULT (WINAPI *d32_set_color_key_fn)(D32_OBJECT *, DWORD,
                                               DWORD *);

static const WORD d32_t20_decal_alpha[4] = { 0x7c00u, 0xfc00u,
                                             0x03e0u, 0x83e0u };
static const WORD d32_t20_keyed[4] = { 0xf800u, 0x07e0u,
                                       0x001fu, 0xffffu };

static void d32_t20_quad(D32_TLVERTEX *v, float x, DWORD colour,
                         DWORD specular)
{
    DWORD index;

    d32_vertex(&v[0], x, D32_T20_TOP, 0.5f, colour);
    d32_vertex(&v[1], x + D32_T20_SIZE, D32_T20_TOP, 0.5f, colour);
    d32_vertex(&v[2], x, D32_T20_TOP + D32_T20_SIZE, 0.5f, colour);
    d32_vertex(&v[3], x + D32_T20_SIZE, D32_T20_TOP, 0.5f, colour);
    d32_vertex(&v[4], x + D32_T20_SIZE, D32_T20_TOP + D32_T20_SIZE, 0.5f,
               colour);
    d32_vertex(&v[5], x, D32_T20_TOP + D32_T20_SIZE, 0.5f, colour);
    v[1].tu = 1.0f;
    v[2].tv = 1.0f;
    v[3].tu = 1.0f;
    v[4].tu = 1.0f;
    v[4].tv = 1.0f;
    v[5].tv = 1.0f;
    for (index = 0ul; index < 6ul; ++index) {
        v[index].specular = specular;
    }
}

/* Draws T20 into the scene; surfaces[0..1] receive its textures for the
 * caller to release. t6_handle is T6's texture, 0 when it had none. */
static void d32_t20_draw(D32_OBJECT *ddraw, D32_OBJECT *device,
                         DWORD t6_handle, D32_OBJECT *surfaces[2])
{
    D32_TLVERTEX v[6];
    DWORD handle;
    DWORD decal_handle;
    DWORD index;
    DWORD key[2];

    d32_line("Stage", "8e-t20-dx5-states");

    /* Fog: vertex fog by the specular alpha, table fog off. */
    d32_state(device, D3DRENDERSTATE_FOGENABLE, 1ul);
    d32_state(device, D3DRENDERSTATE_FOGCOLOR, 0x000000fful);
    d32_t20_quad(v, 8.0f, 0xffff0000ul, 0x00000000ul);
    d32_hx("T20FogFullHr", (DWORD)d32_draw(device, v, 6ul));
    d32_t20_quad(v, 64.0f, 0xffff0000ul, 0x80000000ul);
    d32_hx("T20FogHalfHr", (DWORD)d32_draw(device, v, 6ul));
    d32_state(device, D3DRENDERSTATE_FOGENABLE, 0ul);

    d32_state(device, D3DRENDERSTATE_TEXTUREMAG, D3DFILTER_NEAREST);
    d32_state(device, D3DRENDERSTATE_TEXTUREMIN, D3DFILTER_NEAREST);

    /* ADD on T6's texture. */
    if (t6_handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, t6_handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_ADD);
        d32_t20_quad(v, 120.0f, 0xff004040ul, 0ul);
        d32_hx("T20AddHr", (DWORD)d32_draw(device, v, 6ul));
    }

    /* DECALALPHA over a blue diffuse. */
    surfaces[0] = d32_texture_surface(ddraw, d32_t20_decal_alpha,
                                      "T20DecalAlpha");
    handle = d32_handle_of(surfaces[0], device, "T20DecalAlpha");
    decal_handle = handle;
    if (handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND,
                  D3DTBLEND_DECALALPHA);
        d32_t20_quad(v, 176.0f, 0xff0000fful, 0ul);
        d32_hx("T20DecalAlphaHr", (DWORD)d32_draw(device, v, 6ul));
    }

    /* The colour key: grey first, untextured, then the keyed texture. */
    d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    d32_t20_quad(v, 232.0f, 0xff808080ul, 0ul);
    d32_hx("T20KeyBackHr", (DWORD)d32_draw(device, v, 6ul));
    surfaces[1] = d32_texture_surface_format(ddraw, d32_t20_keyed,
                                             "T20ColorKey", 1);
    if (surfaces[1] != 0) {
        key[0] = 0x000007e0ul;
        key[1] = 0x000007e0ul;
        d32_hx("T20SetColorKeyHr",
               (DWORD)((d32_set_color_key_fn)
                       surfaces[1]->vtbl[DDS_SET_COLOR_KEY])(
                   surfaces[1], DDCKEY_SRCBLT, key));
    }
    handle = d32_handle_of(surfaces[1], device, "T20ColorKey");
    if (handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_DECAL);
        d32_state(device, D3DRENDERSTATE_COLORKEYENABLE, 1ul);
        d32_t20_quad(v, 232.0f, 0xfffffffful, 0ul);
        d32_hx("T20ColorKeyHr", (DWORD)d32_draw(device, v, 6ul));
        d32_state(device, D3DRENDERSTATE_COLORKEYENABLE, 0ul);
    }

    /* The alpha test with depth writes, then a lightmap pass: grey behind
     * at 0.75, the DECALALPHA texture DECAL with GREATER 80h at 0.5 writing
     * depth, then an untextured grey ZERO/SRCCOLOR pass at 0.5, LESSEQUAL,
     * no depth write. */
    d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    d32_t20_quad(v, D32_T20_ALPHA_X, 0xff808080ul, 0ul);
    for (index = 0ul; index < 6ul; ++index) {
        v[index].sz = 0.75f;
    }
    d32_hx("T20AlphaBackHr", (DWORD)d32_draw(device, v, 6ul));
    if (decal_handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, decal_handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_DECAL);
        d32_state(device, D3DRENDERSTATE_ALPHATESTENABLE, 1ul);
        d32_state(device, D3DRENDERSTATE_ALPHAREF, 0x80ul);
        d32_state(device, D3DRENDERSTATE_ALPHAFUNC, D3DCMP_GREATER);
        d32_state(device, D3DRENDERSTATE_ZWRITEENABLE, 1ul);
        d32_t20_quad(v, D32_T20_ALPHA_X, 0xfffffffful, 0ul);
        d32_hx("T20AlphaTestHr", (DWORD)d32_draw(device, v, 6ul));
        d32_state(device, D3DRENDERSTATE_ALPHATESTENABLE, 0ul);

        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
        d32_state(device, D3DRENDERSTATE_ZWRITEENABLE, 0ul);
        d32_state(device, D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
        d32_state(device, D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
        d32_state(device, D3DRENDERSTATE_SRCBLEND, D3DBLEND_ZERO);
        d32_state(device, D3DRENDERSTATE_DESTBLEND, D3DBLEND_SRCCOLOR);
        d32_t20_quad(v, D32_T20_ALPHA_X, 0xff808080ul, 0ul);
        d32_hx("T20AlphaLitHr", (DWORD)d32_draw(device, v, 6ul));
        d32_state(device, D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);
        d32_state(device, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS);
        d32_state(device, D3DRENDERSTATE_ZWRITEENABLE, 1ul);
    }

    /* MODULATE keeps the texel's alpha: grey behind at 0.75, then the
     * DecalAlpha texture MODULATE over white with vertex alpha 40h and
     * the alpha test GREATER 80h at 0.5. Direct3D takes the texel's
     * alpha, so the right (alpha 1) quadrants draw and the left stay
     * grey; a driver that multiplies the vertex's alpha in kills both
     * (docs\issues\2026-11-17-oland-nature-tree-leaves-missing-most-
     * frames.md). */
    d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    d32_t20_quad(v, D32_T20_MODALPHA_X, 0xff808080ul, 0ul);
    for (index = 0ul; index < 6ul; ++index) {
        v[index].sz = 0.75f;
    }
    d32_hx("T20ModAlphaBackHr", (DWORD)d32_draw(device, v, 6ul));
    if (decal_handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, decal_handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND,
                  D3DTBLEND_MODULATE);
        d32_state(device, D3DRENDERSTATE_ALPHATESTENABLE, 1ul);
        d32_state(device, D3DRENDERSTATE_ALPHAREF, 0x80ul);
        d32_state(device, D3DRENDERSTATE_ALPHAFUNC, D3DCMP_GREATER);
        d32_t20_quad(v, D32_T20_MODALPHA_X, 0x40fffffful, 0ul);
        d32_hx("T20ModAlphaHr", (DWORD)d32_draw(device, v, 6ul));
        d32_state(device, D3DRENDERSTATE_ALPHATESTENABLE, 0ul);
    }
    d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_DECAL);

    /* Perspective, the right edge four times as far away, and a texture
     * forty repeats from its origin. */
    if (t6_handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, t6_handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREPERSPECTIVE, 1ul);
        d32_t20_quad(v, D32_T20_PERSPECTIVE_X, 0xfffffffful, 0ul);
        for (index = 0ul; index < 6ul; ++index) {
            v[index].sy += D32_T20_LOWER;
        }
        v[1].rhw = 0.25f;
        v[3].rhw = 0.25f;
        v[4].rhw = 0.25f;
        d32_hx("T20PerspectiveHr", (DWORD)d32_draw(device, v, 6ul));
        d32_t20_quad(v, D32_T20_FAR_X, 0xfffffffful, 0ul);
        for (index = 0ul; index < 6ul; ++index) {
            v[index].sy += D32_T20_LOWER;
            v[index].tu += 40.0f;
        }
        d32_hx("T20FarRepeatHr", (DWORD)d32_draw(device, v, 6ul));
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    }

    /* The W-buffer (2026-12-20), where the device publishes one: at
     * (320, 300), green at w 2 with sz 0.9, then red at w 4 with sz 0.1,
     * LESS. Ordered by w, green stays; by z, red would cover it. The
     * depth test is off for T20 (ZENABLE 0 before it), and so it is left. */
    if ((d32_tri_raster_caps & D3DPRASTERCAPS_WBUFFER) != 0ul) {
        d32_state(device, D3DRENDERSTATE_ZENABLE, D3DZB_USEW);
        for (index = 0ul; index < 2ul; ++index) {
            DWORD colour = index == 0ul ? 0xff00ff00ul : 0xffff0000ul;
            DWORD k;

            d32_vertex(&v[0], 320.0f, 300.0f, 0.5f, colour);
            d32_vertex(&v[1], 352.0f, 300.0f, 0.5f, colour);
            d32_vertex(&v[2], 320.0f, 332.0f, 0.5f, colour);
            d32_vertex(&v[3], 352.0f, 300.0f, 0.5f, colour);
            d32_vertex(&v[4], 352.0f, 332.0f, 0.5f, colour);
            d32_vertex(&v[5], 320.0f, 332.0f, 0.5f, colour);
            for (k = 0ul; k < 6ul; ++k) {
                v[k].sz = index == 0ul ? 0.9f : 0.1f;
                v[k].rhw = index == 0ul ? 0.5f : 0.25f;
            }
            d32_hx(index == 0ul ? "T20WNearHr" : "T20WFarHr",
                   (DWORD)d32_draw(device, v, 6ul));
        }
        d32_state(device, D3DRENDERSTATE_ZENABLE, 0ul);
    }
}

/* One judged point: published, and 1 when within 8 of rgb. */
static DWORD d32_t20_point(const D32_SURFACE_DESC *desc, const char *name,
                           DWORD x, DWORD y, DWORD rgb)
{
    char key[40];
    DWORD pixel = d32_pixel(desc, x, y);

    wsprintfA(key, "T20%s", name);
    d32_hx(key, pixel);
    return d32_near(pixel, rgb, 8ul) ? 1ul : 0ul;
}

/* T20's judgement; returns 1 when any point is wrong. */
static DWORD d32_t20_judge(const D32_SURFACE_DESC *desc)
{
    DWORD ok = 0ul;
    DWORD expected = 0ul;

    ok |= d32_t20_point(desc, "FogFull", 32ul, 120ul, 0x000000fful);
    ok |= d32_t20_point(desc, "FogHalf", 88ul, 120ul, 0x0080007ful) << 1;
    ok |= d32_t20_point(desc, "AddRed", 132ul, 108ul, 0x00ff4040ul) << 2;
    ok |= d32_t20_point(desc, "AddBlue", 132ul, 132ul, 0x000040fful) << 3;
    ok |= d32_t20_point(desc, "DecalAlpha0", 188ul, 108ul, 0x000000fful) << 4;
    ok |= d32_t20_point(desc, "DecalAlpha1", 212ul, 108ul, 0x00ff0000ul) << 5;
    ok |= d32_t20_point(desc, "DecalAlphaG0", 188ul, 132ul, 0x000000fful)
          << 6;
    ok |= d32_t20_point(desc, "DecalAlphaG1", 212ul, 132ul, 0x0000ff00ul)
          << 7;
    ok |= d32_t20_point(desc, "KeyRed", 244ul, 108ul, 0x00ff0000ul) << 8;
    ok |= d32_t20_point(desc, "KeyGone", 268ul, 108ul, 0x00808080ul) << 9;
    ok |= d32_t20_point(desc, "KeyBlue", 244ul, 132ul, 0x000000fful) << 10;
    ok |= d32_t20_point(desc, "KeyWhite", 268ul, 132ul, 0x00fffffful) << 11;
    ok |= d32_t20_point(desc, "AlphaHole", 300ul, 108ul, 0x00404040ul) << 12;
    ok |= d32_t20_point(desc, "AlphaRed", 324ul, 108ul, 0x00800000ul) << 13;
    ok |= d32_t20_point(desc, "AlphaHoleG", 300ul, 132ul, 0x00404040ul) << 14;
    ok |= d32_t20_point(desc, "AlphaGreen", 324ul, 132ul, 0x00008000ul) << 15;
    ok |= d32_t20_point(desc, "WBuffer", 336ul, 316ul, 0x0000ff00ul) << 16;
    ok |= d32_t20_point(desc, "PerspectiveNear", 431ul, 252ul, 0x00ff0000ul)
          << 17;
    ok |= d32_t20_point(desc, "PerspectiveFar", 443ul, 252ul, 0x0000ff00ul)
          << 18;
    d32_hx("T20Ok", ok);

    /* Only the parts the device advertises count: fog bits 0-1, ADD 2-3,
     * DECALALPHA 4-7, the colour key 8-11, the alpha test with its
     * ZERO/SRCCOLOR lightmap pass 12-15, the W-buffer 16, perspective
     * 17-18. T20Ok still shows them all. */
    if ((d32_tri_raster_caps & D3DPRASTERCAPS_FOGVERTEX) != 0ul) {
        expected |= 0x003ul;
    }
    if ((d32_tri_blend_caps & D3DPTBLENDCAPS_ADD) != 0ul) {
        expected |= 0x00cul;
    }
    if ((d32_tri_blend_caps & D3DPTBLENDCAPS_DECALALPHA) != 0ul) {
        expected |= 0x0f0ul;
    }
    if ((d32_tri_texture_caps & D3DPTEXTURECAPS_TRANSPARENCY) != 0ul) {
        expected |= 0xf00ul;
    }
    if ((d32_tri_alpha_cmp_caps & D3DPCMPCAPS_GREATER) != 0ul &&
        (d32_tri_dest_blend_caps & D3DPBLENDCAPS_SRCCOLOR) != 0ul) {
        expected |= 0xf000ul;
    }
    if ((d32_tri_raster_caps & D3DPRASTERCAPS_WBUFFER) != 0ul) {
        expected |= 0x10000ul;
    }
    if ((d32_tri_texture_caps & D3DPTEXTURECAPS_PERSPECTIVE) != 0ul) {
        expected |= 0x60000ul;
    }
    d32_hx("T20Expected", expected);

    /* FarRepeat and ModAlpha, outside the verdict (see the block comment). */
    d32_hx("T20FarRepeatOk",
           d32_t20_point(desc, "FarRepeatRed", 468ul, 252ul, 0x00ff0000ul) &
               d32_t20_point(desc, "FarRepeatGreen", 492ul, 252ul,
                             0x0000ff00ul));
    d32_hx("T20ModAlphaOk",
           d32_t20_point(desc, "ModAlphaHole", 356ul, 108ul, 0x00808080ul) &
               d32_t20_point(desc, "ModAlphaRed", 380ul, 108ul,
                             0x00ff0000ul) &
               d32_t20_point(desc, "ModAlphaGreen", 380ul, 132ul,
                             0x0000ff00ul));
    return (ok & expected) != expected ? 1ul : 0ul;
}

/*
 * T21: a mipmapped texture through DX5. A 32x32 RGB565 texture created
 * with DDSCAPS_MIPMAP | DDSCAPS_COMPLEX and six levels, each level filled
 * with a colour of its own (red, green, blue, white, yellow, cyan) by
 * walking the mipmap attachments, drawn MIPNEAREST (nearest within and
 * between levels) as quads 32, 16, 8 and 4 pixels square at x 8, 48, 72
 * and 88 in the band y 160-191: each quad is the level its size selects,
 * its centre within 8 of that level's colour. A device that samples only
 * the base draws red everywhere and fails.
 */
#define DDSD_MIPMAPCOUNT 0x00020000ul
#define DDSCAPS_MIPMAP 0x00400000ul
#define D3DFILTER_MIPNEAREST 3ul
#define D32_T21_LEVELS 6ul
#define D32_T21_DRAWN 4ul
#define D32_T21_TOP 160.0f

static const WORD d32_t21_colours[D32_T21_LEVELS] = {
    0xf800u, 0x07e0u, 0x001fu, 0xffffu, 0xffe0u, 0x07ffu
};
static const DWORD d32_t21_rgb[D32_T21_DRAWN] = {
    0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0x00fffffful
};
static const DWORD d32_t21_left[D32_T21_DRAWN] = { 8ul, 48ul, 72ul, 88ul };

/* The chain: created, every level filled; null when any step fails. */
static D32_OBJECT *d32_t21_texture(D32_OBJECT *ddraw)
{
    D32_SURFACE_DESC desc;
    D32_OBJECT *surface = 0;
    D32_OBJECT *level;
    DWORD index;
    DWORD x;
    DWORD y;
    DWORD caps;
    HRESULT hr;

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT |
                   DDSD_MIPMAPCOUNT;
    desc.dwWidth = 32ul;
    desc.dwHeight = 32ul;
    desc.dwMipMapCount = D32_T21_LEVELS;
    desc.ddpfPixelFormat[0] = 32ul;
    desc.ddpfPixelFormat[1] = DDPF_RGB;
    desc.ddpfPixelFormat[3] = 16ul;
    desc.ddpfPixelFormat[4] = 0x0000f800ul;
    desc.ddpfPixelFormat[5] = 0x000007e0ul;
    desc.ddpfPixelFormat[6] = 0x0000001ful;
    desc.ddsCaps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP | DDSCAPS_COMPLEX |
                   DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
        ddraw, &desc, &surface, 0);
    d32_hx("T21CreateHr", (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }

    level = surface;
    for (index = 0ul; index < D32_T21_LEVELS; ++index) {
        D32_OBJECT *next = 0;

        d32_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        hr = ((d32_lock_fn)level->vtbl[DDS_LOCK])(level, 0, &desc,
                                                  DDLOCK_WAIT, 0);
        if (hr != 0 || desc.lpSurface == 0) {
            d32_hx("T21LockHr", (DWORD)hr);
            d32_hx("T21LockLevel", index);
            break;
        }
        for (y = 0ul; y < desc.dwHeight; ++y) {
            WORD *row = (WORD *)((BYTE *)desc.lpSurface +
                                 y * (DWORD)desc.lPitch);

            for (x = 0ul; x < desc.dwWidth; ++x) {
                row[x] = d32_t21_colours[index];
            }
        }
        ((d32_unlock_fn)level->vtbl[DDS_UNLOCK])(level, desc.lpSurface);
        if (index + 1ul == D32_T21_LEVELS) {
            ++index;
            break;
        }
        caps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP;
        hr = ((d32_get_attached_fn)level->vtbl[DDS_GET_ATTACHED_SURFACE])(
            level, &caps, &next);
        if (level != surface) {
            ((d32_release_fn)level->vtbl[COM_RELEASE])(level);
        }
        if (hr != 0 || next == 0) {
            d32_hx("T21AttachHr", (DWORD)hr);
            level = surface;
            break;
        }
        level = next;
    }
    if (level != surface) {
        ((d32_release_fn)level->vtbl[COM_RELEASE])(level);
    }
    d32_hx("T21LevelsFilled", index);
    if (index != D32_T21_LEVELS) {
        ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        return 0;
    }
    return surface;
}

static void d32_t21_draw(D32_OBJECT *ddraw, D32_OBJECT *device,
                         D32_OBJECT **surface_out)
{
    D32_TLVERTEX v[6];
    DWORD handle;
    DWORD quad;

    d32_line("Stage", "8e2-t21-mipmaps");
    *surface_out = d32_t21_texture(ddraw);
    handle = d32_handle_of(*surface_out, device, "T21");
    if (handle == 0ul) {
        return;
    }
    d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, handle);
    d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_DECAL);
    d32_state(device, D3DRENDERSTATE_TEXTUREMAG, D3DFILTER_NEAREST);
    d32_state(device, D3DRENDERSTATE_TEXTUREMIN, D3DFILTER_MIPNEAREST);
    for (quad = 0ul; quad < D32_T21_DRAWN; ++quad) {
        float x0 = (float)d32_t21_left[quad];
        float size = (float)(32ul >> quad);

        d32_vertex(&v[0], x0, D32_T21_TOP, 0.5f, 0xfffffffful);
        d32_vertex(&v[1], x0 + size, D32_T21_TOP, 0.5f, 0xfffffffful);
        d32_vertex(&v[2], x0, D32_T21_TOP + size, 0.5f, 0xfffffffful);
        d32_vertex(&v[3], x0 + size, D32_T21_TOP, 0.5f, 0xfffffffful);
        d32_vertex(&v[4], x0 + size, D32_T21_TOP + size, 0.5f, 0xfffffffful);
        d32_vertex(&v[5], x0, D32_T21_TOP + size, 0.5f, 0xfffffffful);
        v[1].tu = 1.0f;
        v[2].tv = 1.0f;
        v[3].tu = 1.0f;
        v[4].tu = 1.0f;
        v[4].tv = 1.0f;
        v[5].tv = 1.0f;
        d32_hx("T21DrawHr", (DWORD)d32_draw(device, v, 6ul));
    }
    d32_state(device, D3DRENDERSTATE_TEXTUREMIN, D3DFILTER_NEAREST);
    d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
}

/* T21's judgement; 1 when any quad is not its level. */
static DWORD d32_t21_judge(const D32_SURFACE_DESC *desc)
{
    DWORD ok = 0ul;
    DWORD quad;
    char key[24];

    for (quad = 0ul; quad < D32_T21_DRAWN; ++quad) {
        DWORD centre = (32ul >> quad) / 2ul;
        DWORD pixel = d32_pixel(desc, d32_t21_left[quad] + centre,
                                160ul + centre);

        wsprintfA(key, "T21Level%lu", quad);
        d32_hx(key, pixel);
        if (d32_near(pixel, d32_t21_rgb[quad], 8ul)) {
            ok |= 1ul << quad;
        }
    }
    d32_hx("T21Ok", ok);

    /* A device that advertises no mip filtering may sample the base
     * alone; T21 counts only where MIPNEAREST is published. */
    if ((d32_tri_filter_caps & D3DPTFILTERCAPS_MIPNEAREST) == 0ul) {
        d32_line("T21Result", "SKIP-NO-MIP-CAPS");
        return 0ul;
    }
    /* Written either way: a failure counted in Failures alone was not
     * found for months on the GT218 (docs\plans\nvidia-gt218-mipmaps.md). */
    d32_line("T21Result", ok == 0xful ? "PASS" : "FAIL");
    return ok != 0xful ? 1ul : 0ul;
}

/*
 * Texel ties, recorded and not judged. A point-sampled pixel whose exact
 * texture coordinate falls on the border of two texels may take either, and
 * an engine whose interpolation is a hair out takes one or the other by
 * position. Two uses want opposite answers: a 1:1 picture drawn with 0..1 at
 * whole pixels has every pixel on a border and needs the upper texel, and
 * Tarzan's 64x64 tiles, drawn 64x128 from half a texel in, end on one and
 * need the lower (docs\decisions\2026-12-28-ga102-texel-ties.md).
 *
 * Each case: a quad, the texels it spans, and for each axis how many pixels
 * on a border took the upper texel, the lower, and how many of all pixels
 * took neither right one.
 */
#define D32_TIE_CASES 12ul
#define D32_TIE_SIDE  256ul
#define D32_TIE_RHW   0x37810e36ul  /* Tarzan's */

typedef struct d32_tie_case {
    const char *name;
    DWORD x;
    DWORD y;
    DWORD width;
    DWORD height;
    DWORD first[2];     /* the texel coordinate at x, y, in halves */
    DWORD span[2];      /* texels across and down */
    DWORD rhw;          /* the float's bits */
} D32_TIE_CASE;

static const D32_TIE_CASE d32_tie_cases[D32_TIE_CASES] = {
    { "TieTileV0", 384ul, 0ul, 64ul, 128ul, { 129ul, 1ul }, { 64ul, 64ul }, D32_TIE_RHW },
    { "TieTileV64", 0ul, 128ul, 64ul, 128ul, { 1ul, 129ul }, { 64ul, 64ul }, D32_TIE_RHW },
    { "TieTileV128", 192ul, 256ul, 64ul, 128ul, { 257ul, 257ul }, { 64ul, 64ul }, D32_TIE_RHW },
    { "TieOne", 0ul, 0ul, 256ul, 256ul, { 0ul, 0ul }, { 256ul, 256ul }, 0x3f800000ul },
    { "TieOneMoved", 333ul, 171ul, 256ul, 256ul, { 0ul, 0ul }, { 256ul, 256ul }, 0x3f800000ul },
    { "TieOnePart", 517ul, 301ul, 64ul, 64ul, { 128ul, 256ul }, { 64ul, 64ul }, 0x3f800000ul },
    { "TieDouble", 100ul, 60ul, 256ul, 256ul, { 0ul, 0ul }, { 128ul, 128ul }, 0x3f800000ul },
    { "TieHalved", 40ul, 200ul, 128ul, 128ul, { 0ul, 0ul }, { 256ul, 256ul }, 0x3f800000ul },
    { "TieOneFar", 0ul, 0ul, 256ul, 256ul, { 0ul, 0ul }, { 256ul, 256ul }, D32_TIE_RHW },
    { "TieOneFarMoved", 333ul, 171ul, 256ul, 256ul, { 0ul, 0ul }, { 256ul, 256ul }, D32_TIE_RHW },
    { "TieOneFarPart", 517ul, 301ul, 64ul, 64ul, { 128ul, 256ul }, { 64ul, 64ul }, D32_TIE_RHW },
    { "TieDoubleFar", 100ul, 60ul, 256ul, 256ul, { 0ul, 0ul }, { 128ul, 128ul }, D32_TIE_RHW }
};

/* A texture whose texels hold their own column (axis 0) or row. */
static D32_OBJECT *d32_tie_texture(D32_OBJECT *ddraw, DWORD axis)
{
    D32_SURFACE_DESC desc;
    D32_OBJECT *surface = 0;
    DWORD x;
    DWORD y;
    DWORD at;
    HRESULT hr;

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = D32_TIE_SIDE;
    desc.dwHeight = D32_TIE_SIDE;
    desc.ddpfPixelFormat[0] = 32ul;
    desc.ddpfPixelFormat[1] = DDPF_RGB;
    desc.ddpfPixelFormat[3] = 16ul;
    desc.ddpfPixelFormat[4] = 0x0000f800ul;
    desc.ddpfPixelFormat[5] = 0x000007e0ul;
    desc.ddpfPixelFormat[6] = 0x0000001ful;
    desc.ddsCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
        ddraw, &desc, &surface, 0);
    d32_hx("TieCreateHr", (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)surface->vtbl[DDS_LOCK])(surface, 0, &desc,
                                                DDLOCK_WAIT, 0);
    if (hr != 0 || desc.lpSurface == 0) {
        d32_hx("TieLockHr", (DWORD)hr);
        ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        return 0;
    }
    for (y = 0ul; y < D32_TIE_SIDE; ++y) {
        WORD *row = (WORD *)((BYTE *)desc.lpSurface + y * (DWORD)desc.lPitch);

        for (x = 0ul; x < D32_TIE_SIDE; ++x) {
            /* The low five bits in red, the high three atop green. */
            at = axis == 0ul ? x : y;
            row[x] = (WORD)(((at & 31ul) << 11) | ((at >> 5) << 8));
        }
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, desc.lpSurface);
    return surface;
}

static void d32_tie_count(const D32_SURFACE_DESC *desc, const D32_TIE_CASE *c,
                          DWORD axis)
{
    DWORD pixels = axis == 0ul ? c->width : c->height;
    DWORD upper = 0ul;
    DWORD lower = 0ul;
    DWORD wrong = 0ul;
    DWORD x;
    DWORD y;
    DWORD at;
    DWORD halves;
    DWORD pixel;
    DWORD got;
    char key[32];
    char text[64];

    for (y = 0ul; y < c->height; ++y) {
        for (x = 0ul; x < c->width; ++x) {
            at = axis == 0ul ? x : y;
            /* In halves; every span here is a whole or half step. */
            halves = c->first[axis] + (at * c->span[axis] * 2ul) / pixels;
            pixel = d32_pixel(desc, c->x + x, c->y + y);
            got = (d32_channel(pixel, d32_masks[0]) >> 3) |
                  ((d32_channel(pixel, d32_masks[1]) >> 5) << 5);
            if ((halves & 1ul) != 0ul) {
                wrong += got != halves >> 1 ? 1ul : 0ul;
            } else if (got == ((halves >> 1) & 255ul)) {
                ++upper;
            } else if (got == (((halves >> 1) + 255ul) & 255ul)) {
                ++lower;
            } else {
                ++wrong;
            }
        }
    }
    wsprintfA(key, "%s%s", c->name, axis == 0ul ? "Cols" : "Rows");
    wsprintfA(text, "upper=%lu lower=%lu wrong=%lu", upper, lower, wrong);
    d32_line(key, text);
}

static void d32_texel_ties(D32_OBJECT *ddraw, D32_OBJECT *device,
                           D32_OBJECT *back)
{
    D32_TLVERTEX v[6];
    D32_SURFACE_DESC desc;
    const D32_TIE_CASE *c;
    D32_OBJECT *surface;
    DWORD handle;
    DWORD axis;
    DWORD index;
    DWORD k;
    float edge[2][2];
    float uv[2][2];
    HRESULT hr;

    d32_line("Stage", "10-texel-ties");
    for (axis = 0ul; axis < 2ul; ++axis) {
        surface = d32_tie_texture(ddraw, axis);
        handle = surface != 0 ? d32_handle_of(surface, device, "Tie") : 0ul;
        for (index = 0ul; handle != 0ul && index < D32_TIE_CASES; ++index) {
            c = &d32_tie_cases[index];
            (void)d32_fill(back, DDBLT_COLORFILL, 0ul);
            d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, handle);
            d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_DECAL);
            d32_state(device, D3DRENDERSTATE_TEXTUREMAG, D3DFILTER_NEAREST);
            d32_state(device, D3DRENDERSTATE_TEXTUREMIN, D3DFILTER_NEAREST);
            d32_state(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
            d32_state(device, D3DRENDERSTATE_ZENABLE, 0ul);
            edge[0][0] = (float)c->x;
            edge[0][1] = (float)(c->x + c->width);
            edge[1][0] = (float)c->y;
            edge[1][1] = (float)(c->y + c->height);
            for (k = 0ul; k < 2ul; ++k) {
                uv[k][0] = (float)c->first[k] / 512.0f;
                uv[k][1] = (float)(c->first[k] + c->span[k] * 2ul) / 512.0f;
            }
            for (k = 0ul; k < 6ul; ++k) {
                /* Tarzan's order: right bottom, right top, left bottom. */
                DWORD left = k == 2ul || k == 3ul || k == 5ul ? 0ul : 1ul;
                DWORD top = k == 1ul || k == 3ul || k == 4ul ? 0ul : 1ul;

                d32_vertex(&v[k], edge[0][left], edge[1][top], 0.5f,
                           0xfffffffful);
                *(DWORD *)&v[k].rhw = c->rhw;
                v[k].tu = uv[0][left];
                v[k].tv = uv[1][top];
            }
            hr = d32_draw(device, v, 6ul);
            d32_zero(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            if (hr != 0 ||
                ((d32_lock_fn)back->vtbl[DDS_LOCK])(back, 0, &desc,
                                                    DDLOCK_WAIT, 0) != 0) {
                d32_hx("TieDrawHr", (DWORD)hr);
                continue;
            }
            d32_tie_count(&desc, c, axis);
            ((d32_unlock_fn)back->vtbl[DDS_UNLOCK])(back, desc.lpSurface);
        }
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
        d32_state(device, D3DRENDERSTATE_ZENABLE, 1ul);
        if (surface != 0) {
            ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        }
    }
}

static int d32_dominant(DWORD pixel, int channel)
{
    DWORD values[3];
    int other;

    if (d32_bytes == 4ul && (pixel & 0xff000000ul) != 0ul) {
        return 0;
    }
    values[0] = d32_channel(pixel, d32_masks[0]);
    values[1] = d32_channel(pixel, d32_masks[1]);
    values[2] = d32_channel(pixel, d32_masks[2]);
    if (values[channel] < 200ul) {
        return 0;
    }
    for (other = 0; other < 3; ++other) {
        if (other != channel && values[other] > 60ul) {
            return 0;
        }
    }
    return 1;
}

/*
 * T11, culling by submit form. Each form draws a 24x24 quad clockwise on
 * the screen (y down) or counter-clockwise, as two triangles of that
 * winding however the form builds them: a strip's second triangle is the
 * odd one Direct3D swaps back, a fan's share the first vertex, and the
 * wide form indexes a 260-vertex pool, past the ranges an engine may copy
 * whole (the Rage 128's DrawPrimitives2 path declines past 192 converted
 * vertices). Every unreferenced vertex of the pool is a copy of the
 * quad's first, so all of them are valid.
 */
#define D32_FORMS 6ul
#define D32_QUAD 24.0f
#define D32_WIDE_POOL 260ul

static const char *const d32_form_names[D32_FORMS] = {
    "List", "Indexed", "Strip", "Fan", "IndexedStrip", "IndexedWide"
};

static D32_TLVERTEX d32_wide[D32_WIDE_POOL];

static HRESULT d32_cull_quad(D32_OBJECT *device, DWORD form, float x,
                             float y, int clockwise)
{
    D32_TLVERTEX v[6];
    WORD indices[6];
    float r = x + D32_QUAD;
    float b = y + D32_QUAD;
    DWORD i;

    switch (form) {
    case 0ul:
        /* (TL TR BL) (TR BR BL) clockwise; their mirror otherwise. */
        d32_vertex(&v[0], x, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[1], clockwise ? r : x, clockwise ? y : b, 0.5f,
                   0xff00ff00ul);
        d32_vertex(&v[2], clockwise ? x : r, clockwise ? b : y, 0.5f,
                   0xff00ff00ul);
        d32_vertex(&v[3], r, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[4], clockwise ? r : x, b, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[5], clockwise ? x : r, b, 0.5f, 0xff00ff00ul);
        return d32_draw_type(device, D3DPT_TRIANGLELIST, v, 6ul);
    case 1ul:
    case 4ul:
        /* TL TR BL BR, indexed as a list or a strip. */
        d32_vertex(&v[0], x, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[1], r, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[2], x, b, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[3], r, b, 0.5f, 0xff00ff00ul);
        if (form == 4ul) {
            indices[0] = 0u;
            indices[1] = (WORD)(clockwise ? 1u : 2u);
            indices[2] = (WORD)(clockwise ? 2u : 1u);
            indices[3] = 3u;
            return d32_draw_indexed_type(device, D3DPT_TRIANGLESTRIP, v, 4ul,
                                         indices, 4ul);
        }
        indices[0] = 0u;
        indices[1] = (WORD)(clockwise ? 1u : 2u);
        indices[2] = (WORD)(clockwise ? 2u : 1u);
        indices[3] = 1u;
        indices[4] = (WORD)(clockwise ? 3u : 2u);
        indices[5] = (WORD)(clockwise ? 2u : 3u);
        return d32_draw_indexed_type(device, D3DPT_TRIANGLELIST, v, 4ul,
                                     indices, 6ul);
    case 2ul:
        /* TL TR BL BR clockwise, TL BL TR BR not. */
        d32_vertex(&v[0], x, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[1], clockwise ? r : x, clockwise ? y : b, 0.5f,
                   0xff00ff00ul);
        d32_vertex(&v[2], clockwise ? x : r, clockwise ? b : y, 0.5f,
                   0xff00ff00ul);
        d32_vertex(&v[3], r, b, 0.5f, 0xff00ff00ul);
        return d32_draw_type(device, D3DPT_TRIANGLESTRIP, v, 4ul);
    case 3ul:
        /* Around the quad from TL: TR BR BL clockwise, BL BR TR not. */
        d32_vertex(&v[0], x, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[1], clockwise ? r : x, clockwise ? y : b, 0.5f,
                   0xff00ff00ul);
        d32_vertex(&v[2], r, b, 0.5f, 0xff00ff00ul);
        d32_vertex(&v[3], clockwise ? x : r, clockwise ? b : y, 0.5f,
                   0xff00ff00ul);
        return d32_draw_type(device, D3DPT_TRIANGLEFAN, v, 4ul);
    default:
        /* TL at 0, TR at 255, BL at 129, BR at 259 of the pool. */
        for (i = 0ul; i < D32_WIDE_POOL; ++i) {
            d32_vertex(&d32_wide[i], x, y, 0.5f, 0xff00ff00ul);
        }
        d32_vertex(&d32_wide[255], r, y, 0.5f, 0xff00ff00ul);
        d32_vertex(&d32_wide[129], x, b, 0.5f, 0xff00ff00ul);
        d32_vertex(&d32_wide[259], r, b, 0.5f, 0xff00ff00ul);
        indices[0] = 0u;
        indices[1] = (WORD)(clockwise ? 255u : 129u);
        indices[2] = (WORD)(clockwise ? 129u : 255u);
        indices[3] = 255u;
        indices[4] = (WORD)(clockwise ? 259u : 129u);
        indices[5] = (WORD)(clockwise ? 129u : 259u);
        return d32_draw_indexed_type(device, D3DPT_TRIANGLELIST, d32_wide,
                                     D32_WIDE_POOL, indices, 6ul);
    }
}

/*
 * The whole matrix on a cleared target: row by form, then six cells - no
 * culling, CW, CCW, each with the clockwise quad and then the other - each
 * judged at four points, one in each corner, so both triangles count
 * whichever diagonal splits the quad. Direct3D's CW culls what runs
 * clockwise on the screen and CCW what runs counter-clockwise. Returns the
 * failures.
 */
static DWORD d32_cull_matrix(D32_OBJECT *device, D32_OBJECT *back)
{
    static const DWORD culls[3] = { D3DCULL_NONE, D3DCULL_CW, D3DCULL_CCW };
    static const DWORD offsets[4][2] = {
        { 5ul, 5ul }, { 19ul, 5ul }, { 5ul, 19ul }, { 19ul, 19ul }
    };
    D32_SURFACE_DESC desc;
    D32_PATH before;
    D32_PATH after;
    DWORD failures = 0ul;
    DWORD form;
    DWORD cell;
    DWORD point;
    HRESULT hr;
    HRESULT first_hr;
    char key[48];

    d32_line("Stage", "10a-t11-cull-matrix");
    d32_hx("T11ClearHr", (DWORD)d32_fill(back, DDBLT_COLORFILL, 0ul));
    for (form = 0ul; form < D32_FORMS; ++form) {
        d32_path_read(&before);
        first_hr = 0;
        for (cell = 0ul; cell < 6ul; ++cell) {
            d32_state(device, D3DRENDERSTATE_CULLMODE, culls[cell / 2ul]);
            hr = d32_cull_quad(device, form, 16.0f + (float)(cell * 40ul),
                               16.0f + (float)(form * 40ul),
                               (cell & 1ul) == 0ul);
            if (first_hr == 0) {
                first_hr = hr;
            }
        }
        d32_state(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
        d32_path_read(&after);
        wsprintfA(key, "T11%sHr", d32_form_names[form]);
        d32_hx(key, (DWORD)first_hr);
        wsprintfA(key, "T11%s", d32_form_names[form]);
        d32_path_write(key, &before, &after);
    }

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)back->vtbl[DDS_LOCK])(back, 0, &desc, DDLOCK_WAIT, 0);
    d32_hx("T11LockHr", (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        return 1ul;
    }
    for (form = 0ul; form < D32_FORMS; ++form) {
        DWORD present = 0ul;
        DWORD ok = 0ul;

        for (cell = 0ul; cell < 6ul; ++cell) {
            DWORD cull = culls[cell / 2ul];
            int clockwise = (cell & 1ul) == 0ul;
            /* A direction the device does not advertise is not culled. */
            int kept = cull == D3DCULL_NONE ||
                       (cull == D3DCULL_CW &&
                        (!clockwise || (d32_tri_misc_caps &
                                        D3DPMISCCAPS_CULLCW) == 0ul)) ||
                       (cull == D3DCULL_CCW &&
                        (clockwise || (d32_tri_misc_caps &
                                       D3DPMISCCAPS_CULLCCW) == 0ul));
            DWORD seen = 0ul;

            for (point = 0ul; point < 4ul; ++point) {
                if (d32_is_colour(
                        d32_pixel(&desc,
                                  16ul + cell * 40ul + offsets[point][0],
                                  16ul + form * 40ul + offsets[point][1]),
                        0x0000ff00ul)) {
                    ++seen;
                }
            }
            present |= seen << (cell * 4ul);
            if ((kept && seen == 4ul) || (!kept && seen == 0ul)) {
                ok |= 1ul << cell;
            }
        }
        /* Four bits a cell, cell 0 lowest: how many points were drawn. */
        wsprintfA(key, "T11%sPresent", d32_form_names[form]);
        d32_hx(key, present);
        wsprintfA(key, "T11%sOk", d32_form_names[form]);
        d32_hx(key, ok);
        failures += ok != 0x3ful ? 1ul : 0ul;
    }
    ((d32_unlock_fn)back->vtbl[DDS_UNLOCK])(back, desc.lpSurface);
    return failures;
}

/*
 * T13, volume: every test above draws a handful of triangles, and an
 * engine splits its work into packets far larger than that. Under PIO the
 * Rage 128 hard-locked A8U4I5 on 3DMark 2000's two-unit batches while
 * T12's two triangles passed (2026-10-25,
 * docs\issues\2026-10-25-rage128-32mib-map-corrupts.md). So each submit
 * form is drawn at DirectX 5's limit of 1024 vertices a call - 340
 * triangles, many packets on any engine - and again D32_VOLUME_REPS
 * times: a list of 170 quads, the same quads indexed, and one strip of
 * 1018 triangles. Each has a band of its own; the quads' centres must be
 * its colour, and no pixel in the band may be anything but its colour or
 * the clear, which is what a malformed packet leaves.
 */
#define D32_VOLUME_QUADS 170ul
#define D32_VOLUME_VERTICES 1020ul
#define D32_VOLUME_REPS 48ul
#define D32_VOLUME_COLUMNS 34ul
#define D32_VOLUME_LIST_TOP 0ul
#define D32_VOLUME_INDEXED_TOP 96ul
#define D32_VOLUME_STRIP_TOP 192ul
#define D32_VOLUME_STRIP_HEIGHT 24ul
#define D32_VOLUME_ROWS_HEIGHT 80ul

static D32_TLVERTEX d32_volume_vertices[D32_VOLUME_VERTICES];
static WORD d32_volume_indices[D32_VOLUME_VERTICES];

/* Quad n of the grid: 12x12 on a 16-pixel pitch, 34 to a row. */
static void d32_volume_corner(DWORD quad, DWORD top, float *x, float *y)
{
    *x = (float)((quad % D32_VOLUME_COLUMNS) * 16ul + 2ul);
    *y = (float)(top + (quad / D32_VOLUME_COLUMNS) * 16ul + 2ul);
}

/* The six corners of every quad, as a list. */
static void d32_volume_list(DWORD top, DWORD colour)
{
    DWORD quad;
    float x;
    float y;
    D32_TLVERTEX *v;

    for (quad = 0ul; quad < D32_VOLUME_QUADS; ++quad) {
        d32_volume_corner(quad, top, &x, &y);
        v = &d32_volume_vertices[quad * 6ul];
        d32_vertex(&v[0], x, y, 0.5f, colour);
        d32_vertex(&v[1], x + 12.0f, y, 0.5f, colour);
        d32_vertex(&v[2], x, y + 12.0f, 0.5f, colour);
        d32_vertex(&v[3], x + 12.0f, y, 0.5f, colour);
        d32_vertex(&v[4], x + 12.0f, y + 12.0f, 0.5f, colour);
        d32_vertex(&v[5], x, y + 12.0f, 0.5f, colour);
    }
}

/* Four corners a quad and six indices into them: 680 vertices. */
static void d32_volume_indexed(DWORD top, DWORD colour)
{
    DWORD quad;
    float x;
    float y;
    D32_TLVERTEX *v;
    WORD *index;
    WORD base;

    for (quad = 0ul; quad < D32_VOLUME_QUADS; ++quad) {
        d32_volume_corner(quad, top, &x, &y);
        v = &d32_volume_vertices[quad * 4ul];
        d32_vertex(&v[0], x, y, 0.5f, colour);
        d32_vertex(&v[1], x + 12.0f, y, 0.5f, colour);
        d32_vertex(&v[2], x, y + 12.0f, 0.5f, colour);
        d32_vertex(&v[3], x + 12.0f, y + 12.0f, 0.5f, colour);
        base = (WORD)(quad * 4ul);
        index = &d32_volume_indices[quad * 6ul];
        index[0] = base;
        index[1] = (WORD)(base + 1u);
        index[2] = (WORD)(base + 2u);
        index[3] = (WORD)(base + 1u);
        index[4] = (WORD)(base + 3u);
        index[5] = (WORD)(base + 2u);
    }
}

/* One strip zigzagging along a band from x 2 to 600. */
static void d32_volume_strip(DWORD top, DWORD colour)
{
    DWORD i;
    float step = 598.0f / (float)(D32_VOLUME_VERTICES / 2ul - 1ul);

    for (i = 0ul; i < D32_VOLUME_VERTICES; ++i) {
        d32_vertex(&d32_volume_vertices[i], 2.0f + (float)(i / 2ul) * step,
                   (float)(top + ((i & 1ul) != 0ul
                                      ? D32_VOLUME_STRIP_HEIGHT : 0ul)),
                   0.5f, colour);
    }
}

/* Pixels in rows top to bottom that are neither colour nor the clear. */
static DWORD d32_stray(const D32_SURFACE_DESC *desc, DWORD top,
                       DWORD bottom, DWORD rgb, DWORD tolerance)
{
    DWORD x;
    DWORD y;
    DWORD pixel;
    DWORD stray = 0ul;

    for (y = top; y < bottom; ++y) {
        for (x = 0ul; x < D32_WIDTH; ++x) {
            pixel = d32_pixel(desc, x, y);
            if (pixel != 0ul && !d32_near(pixel, rgb, tolerance)) {
                ++stray;
            }
        }
    }
    return stray;
}

/* Centres of the first, a middle and the last quad of a grid band. */
static DWORD d32_volume_centres(const D32_SURFACE_DESC *desc, DWORD top,
                                DWORD rgb, DWORD tolerance)
{
    static const DWORD quads[4] = { 0ul, 33ul, 85ul, 169ul };
    DWORD point;
    DWORD ok = 0ul;
    DWORD x;
    DWORD y;

    /* d32_volume_corner's arithmetic in integers: no float conversion in
     * this freestanding build. */
    for (point = 0ul; point < 4ul; ++point) {
        x = (quads[point] % D32_VOLUME_COLUMNS) * 16ul + 2ul;
        y = top + (quads[point] / D32_VOLUME_COLUMNS) * 16ul + 2ul;
        if (d32_near(d32_pixel(desc, x + 6ul, y + 6ul), rgb, tolerance)) {
            ok |= 1ul << point;
        }
    }
    return ok;
}

static DWORD d32_volume(D32_OBJECT *device, D32_OBJECT *back)
{
    static const DWORD list_rgb = 0x0000ff00ul;
    static const DWORD indexed_rgb = 0x000000fful;
    static const DWORD strip_rgb = 0x00ff0000ul;
    D32_SURFACE_DESC desc;
    D32_PATH before;
    D32_PATH after;
    DWORD failures = 0ul;
    DWORD rep;
    DWORD stray;
    DWORD ok;
    HRESULT hr;
    HRESULT first_hr = 0;

    d32_line("Stage", "10c-t13-volume");
    d32_state(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_state(device, D3DRENDERSTATE_ZENABLE, 0ul);
    d32_hx("T13ClearHr", (DWORD)d32_fill(back, DDBLT_COLORFILL, 0ul));

    d32_volume_list(D32_VOLUME_LIST_TOP, 0xff000000ul | list_rgb);
    d32_path_read(&before);
    for (rep = 0ul; rep < D32_VOLUME_REPS; ++rep) {
        hr = d32_draw(device, d32_volume_vertices, D32_VOLUME_VERTICES);
        if (hr != 0 && first_hr == 0) {
            first_hr = hr;
        }
    }
    d32_path_read(&after);
    d32_hx("T13ListHr", (DWORD)first_hr);
    d32_path_write("T13List", &before, &after);

    d32_line("Stage", "10d-t13-volume-indexed");
    first_hr = 0;
    d32_volume_indexed(D32_VOLUME_INDEXED_TOP, 0xff000000ul | indexed_rgb);
    d32_path_read(&before);
    for (rep = 0ul; rep < D32_VOLUME_REPS; ++rep) {
        hr = d32_draw_indexed(device, d32_volume_vertices,
                              D32_VOLUME_QUADS * 4ul, d32_volume_indices,
                              D32_VOLUME_VERTICES);
        if (hr != 0 && first_hr == 0) {
            first_hr = hr;
        }
    }
    d32_path_read(&after);
    d32_hx("T13IndexedHr", (DWORD)first_hr);
    d32_path_write("T13Indexed", &before, &after);

    d32_line("Stage", "10e-t13-volume-strip");
    first_hr = 0;
    d32_volume_strip(D32_VOLUME_STRIP_TOP, 0xff000000ul | strip_rgb);
    d32_path_read(&before);
    for (rep = 0ul; rep < D32_VOLUME_REPS; ++rep) {
        hr = d32_draw_type(device, D3DPT_TRIANGLESTRIP, d32_volume_vertices,
                           D32_VOLUME_VERTICES);
        if (hr != 0 && first_hr == 0) {
            first_hr = hr;
        }
    }
    d32_path_read(&after);
    d32_hx("T13StripHr", (DWORD)first_hr);
    d32_path_write("T13Strip", &before, &after);

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)back->vtbl[DDS_LOCK])(back, 0, &desc, DDLOCK_WAIT, 0);
    d32_hx("T13LockHr", (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        return failures + 1ul;
    }
    ok = d32_volume_centres(&desc, D32_VOLUME_LIST_TOP, list_rgb,
                            d32_tolerance);
    d32_hx("T13ListCentres", ok);
    failures += ok != 15ul ? 1ul : 0ul;
    stray = d32_stray(&desc, D32_VOLUME_LIST_TOP,
                      D32_VOLUME_LIST_TOP + D32_VOLUME_ROWS_HEIGHT, list_rgb,
                      d32_tolerance);
    d32_hx("T13ListStray", stray);
    failures += stray != 0ul ? 1ul : 0ul;

    ok = d32_volume_centres(&desc, D32_VOLUME_INDEXED_TOP, indexed_rgb,
                            d32_tolerance);
    d32_hx("T13IndexedCentres", ok);
    failures += ok != 15ul ? 1ul : 0ul;
    stray = d32_stray(&desc, D32_VOLUME_INDEXED_TOP,
                      D32_VOLUME_INDEXED_TOP + D32_VOLUME_ROWS_HEIGHT,
                      indexed_rgb, d32_tolerance);
    d32_hx("T13IndexedStray", stray);
    failures += stray != 0ul ? 1ul : 0ul;

    ok = (d32_near(d32_pixel(&desc, 8ul, D32_VOLUME_STRIP_TOP + 12ul),
                   strip_rgb, d32_tolerance) ? 1ul : 0ul) |
         (d32_near(d32_pixel(&desc, 300ul, D32_VOLUME_STRIP_TOP + 12ul),
                   strip_rgb, d32_tolerance) ? 2ul : 0ul) |
         (d32_near(d32_pixel(&desc, 594ul, D32_VOLUME_STRIP_TOP + 12ul),
                   strip_rgb, d32_tolerance) ? 4ul : 0ul);
    d32_hx("T13StripSamples", ok);
    failures += ok != 7ul ? 1ul : 0ul;
    stray = d32_stray(&desc, D32_VOLUME_STRIP_TOP,
                      D32_VOLUME_STRIP_TOP + D32_VOLUME_STRIP_HEIGHT + 8ul,
                      strip_rgb, d32_tolerance);
    d32_hx("T13StripStray", stray);
    failures += stray != 0ul ? 1ul : 0ul;
    ((d32_unlock_fn)back->vtbl[DDS_UNLOCK])(back, desc.lpSurface);
    d32_line("T13Result", failures == 0ul ? "PASS" : "FAIL");
    return failures;
}

/*
 * T12, two texture stages through a DirectX 6 device (IDirect3D3,
 * IDirect3DDevice3; slots from d3d.h's declaration order), on the same
 * back buffer through its DirectDrawSurface4 interface. T6's quadrant
 * texture on stage 0, SELECTARG1; on stage 1 a lightmap - dark grey on
 * the left, mid grey on the right - with its own coordinate set, MODULATE
 * over one 64x64 quad and ADD over another. ValidateDevice is recorded;
 * a device that does not take two stages in one pass is recorded as
 * skipped, not failed, since the application then draws its own passes.
 * One that does, and whose HAL counters say no batch went on two units,
 * fails as not exercised: the colours could have come from anywhere.
 */
#define D3D3_CREATE_VIEWPORT 6
#define D3D3_CREATE_DEVICE 8
#define D3DDEV3_GET_CAPS 3
/* DirectX 6's D3DDEVICEDESC is 252 bytes; its last DWORD holds
 * wMaxTextureBlendStages (low) and wMaxSimultaneousTextures (high). */
#define D3DDESC_DX6_DWORDS 63
#define D3DDESC_STAGES 62
#define D3DDEV3_ADD_VIEWPORT 5
#define D3DDEV3_BEGIN_SCENE 9
#define D3DDEV3_END_SCENE 10
#define D3DDEV3_SET_CURRENT_VIEWPORT 12
#define D3DDEV3_SET_RENDER_STATE 22
#define D3DDEV3_DRAW_PRIMITIVE 28
#define D3DDEV3_SET_TEXTURE 38
#define D3DDEV3_SET_TEXTURE_STAGE_STATE 40
#define D3DDEV3_VALIDATE_DEVICE 41
/* XYZRHW | DIFFUSE | SPECULAR | TEX2. */
#define D32_FVF_TL2 0x000002c4ul
#define D32_TSS_COLOROP 1ul
#define D32_TSS_COLORARG1 2ul
#define D32_TSS_COLORARG2 3ul
#define D32_TSS_ALPHAOP 4ul
#define D32_TSS_ALPHAARG1 5ul
#define D32_TSS_ALPHAARG2 6ul
#define D32_TSS_TEXCOORDINDEX 11ul
#define D32_TSS_MAGFILTER 16ul
#define D32_TSS_MINFILTER 17ul
#define D32_TSS_MIPFILTER 18ul
#define D32_TOP_DISABLE 1ul
#define D32_TOP_SELECTARG1 2ul
#define D32_TOP_SELECTARG2 3ul
#define D32_TOP_MODULATE 4ul
#define D32_TOP_ADD 7ul
#define D32_TA_CURRENT 1ul
#define D32_TA_TEXTURE 2ul
#define D32_TFG_POINT 1ul
#define D32_TFP_NONE 1ul

typedef struct d32_tl2vertex {
    float sx;
    float sy;
    float sz;
    float rhw;
    DWORD color;
    DWORD specular;
    float tu0;
    float tv0;
    float tu1;
    float tv1;
} D32_TL2VERTEX;

typedef HRESULT (WINAPI *d32_create_device3_fn)(D32_OBJECT *, const GUID *,
                                                D32_OBJECT *, D32_OBJECT **,
                                                void *);
typedef HRESULT (WINAPI *d32_set_texture_fn)(D32_OBJECT *, DWORD,
                                             D32_OBJECT *);
typedef HRESULT (WINAPI *d32_stage_state_fn)(D32_OBJECT *, DWORD, DWORD,
                                             DWORD);
typedef HRESULT (WINAPI *d32_validate_fn)(D32_OBJECT *, DWORD *);
typedef HRESULT (WINAPI *d32_caps3_fn)(D32_OBJECT *, DWORD *, DWORD *);

static const GUID d32_iid_d3d3 = {
    0xbb223240ul, 0xe72b, 0x11d0,
    { 0xa9, 0xb4, 0x00, 0xaa, 0x00, 0xc0, 0x99, 0x3e }
};

static const GUID d32_iid_surface4 = {
    0x0b2b8630ul, 0xad35, 0x11d0,
    { 0x8e, 0xa6, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b }
};

/* The lightmap: 8 of 31 on the left, 16 of 31 on the right, opaque. */
static const WORD d32_lightmap[4] = { 0xa108u, 0xc210u, 0xa108u, 0xc210u };

static void d32_tss(D32_OBJECT *device, DWORD stage, DWORD state,
                    DWORD value)
{
    ((d32_stage_state_fn)device->vtbl[D3DDEV3_SET_TEXTURE_STAGE_STATE])(
        device, stage, state, value);
}

/* A 64x64 quad at (x, y), both coordinate sets 0 to 1 across it. */
static HRESULT d32_draw_two_set_quad(D32_OBJECT *device, float x, float y)
{
    static const float corners[6][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
        { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f }
    };
    D32_TL2VERTEX v[6];
    DWORD i;
    HRESULT hr;
    HRESULT draw_hr;

    for (i = 0ul; i < 6ul; ++i) {
        v[i].sx = x + corners[i][0] * 64.0f;
        v[i].sy = y + corners[i][1] * 64.0f;
        v[i].sz = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = 0xfffffffful;
        v[i].specular = 0xff000000ul;
        v[i].tu0 = corners[i][0];
        v[i].tv0 = corners[i][1];
        v[i].tu1 = corners[i][0];
        v[i].tv1 = corners[i][1];
    }
    hr = ((d32_scene_fn)device->vtbl[D3DDEV3_BEGIN_SCENE])(device);
    if (hr != 0) {
        return hr;
    }
    draw_hr = ((d32_draw_fn)device->vtbl[D3DDEV3_DRAW_PRIMITIVE])(
        device, D3DPT_TRIANGLELIST, D32_FVF_TL2, v, 6ul, 0ul);
    hr = ((d32_scene_fn)device->vtbl[D3DDEV3_END_SCENE])(device);
    return draw_hr != 0 ? draw_hr : hr;
}

/* Each quadrant's centre of the quad at (x, y) against rgb[4], within
 * tolerance: a bit a quadrant. */
static DWORD d32_quadrants_near(const D32_SURFACE_DESC *desc, DWORD x,
                                DWORD y, const DWORD rgb[4],
                                const char *prefix)
{
    static const DWORD offsets[4][2] = {
        { 16ul, 16ul }, { 48ul, 16ul }, { 16ul, 48ul }, { 48ul, 48ul }
    };
    DWORD point;
    DWORD ok = 0ul;
    char key[48];

    for (point = 0ul; point < 4ul; ++point) {
        DWORD pixel = d32_pixel(desc, x + offsets[point][0],
                                y + offsets[point][1]);

        wsprintfA(key, "%sPixel%lu", prefix, point);
        d32_hx(key, pixel);
        if (d32_near(pixel, rgb[point], 16ul)) {
            ok |= 1ul << point;
        }
    }
    return ok;
}

/*
 * T13's two-unit form, on T12's device with T12's textures bound: the 170
 * quads as one list of 1020 two-coordinate vertices, D32_VOLUME_REPS
 * times, MODULATE of the red quadrant by the dark lightmap - 0x420000 -
 * in rows 300 to 380. Two-unit vertices sent inline through PIO are what
 * locked the Rage 128; T12's quads never filled a packet.
 */
static D32_TL2VERTEX d32_volume2_vertices[D32_VOLUME_VERTICES];

static DWORD d32_two_stage_volume(D32_OBJECT *device3, D32_OBJECT *back)
{
    static const float corners[6][2] = {
        { 0.0f, 0.0f }, { 12.0f, 0.0f }, { 0.0f, 12.0f },
        { 12.0f, 0.0f }, { 12.0f, 12.0f }, { 0.0f, 12.0f }
    };
    D32_SURFACE_DESC desc;
    D32_PATH before;
    D32_PATH after;
    D32_TL2VERTEX *v;
    DWORD quad;
    DWORD corner;
    DWORD rep;
    DWORD ok;
    DWORD stray;
    DWORD failures = 0ul;
    float x;
    float y;
    HRESULT hr;
    HRESULT first_hr = 0;

    d32_line("Stage", "10f-t13-volume-two-unit");
    d32_tss(device3, 1ul, D32_TSS_COLOROP, D32_TOP_MODULATE);
    for (quad = 0ul; quad < D32_VOLUME_QUADS; ++quad) {
        d32_volume_corner(quad, 300ul, &x, &y);
        for (corner = 0ul; corner < 6ul; ++corner) {
            v = &d32_volume2_vertices[quad * 6ul + corner];
            v->sx = x + corners[corner][0];
            v->sy = y + corners[corner][1];
            v->sz = 0.5f;
            v->rhw = 1.0f;
            v->color = 0xfffffffful;
            v->specular = 0xff000000ul;
            /* The red quadrant and the lightmap's dark left half. */
            v->tu0 = 0.25f;
            v->tv0 = 0.25f;
            v->tu1 = 0.25f;
            v->tv1 = 0.25f;
        }
    }
    d32_path_read(&before);
    for (rep = 0ul; rep < D32_VOLUME_REPS; ++rep) {
        hr = ((d32_scene_fn)device3->vtbl[D3DDEV3_BEGIN_SCENE])(device3);
        if (hr == 0) {
            hr = ((d32_draw_fn)device3->vtbl[D3DDEV3_DRAW_PRIMITIVE])(
                device3, D3DPT_TRIANGLELIST, D32_FVF_TL2,
                d32_volume2_vertices, D32_VOLUME_VERTICES, 0ul);
            ((d32_scene_fn)device3->vtbl[D3DDEV3_END_SCENE])(device3);
        }
        if (hr != 0 && first_hr == 0) {
            first_hr = hr;
        }
    }
    d32_path_read(&after);
    d32_hx("T13TwoUnitHr", (DWORD)first_hr);
    d32_path_write("T13TwoUnit", &before, &after);

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)back->vtbl[DDS_LOCK])(back, 0, &desc, DDLOCK_WAIT, 0);
    if (hr != 0 || desc.lpSurface == 0) {
        d32_hx("T13TwoUnitLockHr", (DWORD)hr);
        return 1ul;
    }
    ok = d32_volume_centres(&desc, 300ul, 0x00420000ul, 16ul);
    d32_hx("T13TwoUnitCentres", ok);
    failures += ok != 15ul ? 1ul : 0ul;
    stray = d32_stray(&desc, 300ul, 380ul, 0x00420000ul, 16ul);
    d32_hx("T13TwoUnitStray", stray);
    failures += stray != 0ul ? 1ul : 0ul;
    ((d32_unlock_fn)back->vtbl[DDS_UNLOCK])(back, desc.lpSurface);
    d32_line("T13TwoUnitResult", failures == 0ul ? "PASS" : "FAIL");
    return failures;
}

typedef HRESULT (WINAPI *d32_enum_formats7_fn)(
    D32_OBJECT *, HRESULT (WINAPI *)(DWORD *, void *), void *);
static DWORD d32_t16_formats;

/* One DDPIXELFORMAT: dwSize, dwFlags, dwFourCC, bit count, four masks. */
static HRESULT WINAPI d32_t16_format(DWORD *pf, void *context)
{
    char key[32];

    (void)context;
    wsprintfA(key, "T16Fmt%luFlags", d32_t16_formats);
    d32_hx(key, pf[1]);
    wsprintfA(key, "T16Fmt%luFourCC", d32_t16_formats);
    d32_hx(key, pf[2]);
    wsprintfA(key, "T16Fmt%luBits", d32_t16_formats);
    d32_hx(key, pf[3]);
    wsprintfA(key, "T16Fmt%luMasks", d32_t16_formats);
    d32_hx(key, (pf[4] & 0xfffful) | (pf[6] << 16));
    ++d32_t16_formats;
    return 1; /* D3DENUMRET_OK */
}

/*
 * T16, a DirectX 7 device (IDirectDraw7, IDirect3D7, IDirect3DDevice7;
 * slots from ddraw.h and d3d.h's declaration order) on an off-screen
 * target of its own - what the DirectX 7 driver interface (DDI
 * 7, docs\plans\hardware-tnl.md step 5) has to carry, and at DDI 6 what
 * the runtime does for a driver without it:
 *   a. the HAL device's caps: DRAWPRIMITIVES2EX and HWTRANSFORMANDLIGHT;
 *   b. a clear through the device, to dark blue (DDI 7: a CLEAR record);
 *   c. T6's quadrants in a managed texture made through IDirectDraw7
 *      (DDI 7: the texture manager's TEXBLT), SELECTARG1 over a 64x64 TL
 *      quad at (16, 120);
 *   d. an untransformed yellow quad, XYZ | DIFFUSE, lighting off, every
 *      matrix the identity, NDC x -0.5 to -0.3 and y 0.5 to 0.3: pixels
 *      160 to 224 by 120 to 168, transformed by the runtime;
 *   e. a state block made and applied (DDI 7: STATESET).
 * The pixels are read back; the driver's own account of what arrived is
 * C:\V9XDIAG\V9XD7.LOG.
 */
#define DD7_CREATE_SURFACE 6
#define DD7_SET_COOPERATIVE_LEVEL 20
#define D32_DDSCL_NORMAL 0x00000008ul
#define D3D7_CREATE_DEVICE 4
#define D3DDEV7_GET_CAPS 3
#define D3DDEV7_ENUM_TEXTURE_FORMATS 4
#define D3DDEV7_BEGIN_SCENE 5
#define D3DDEV7_END_SCENE 6
#define D3DDEV7_CLEAR 10
#define D3DDEV7_SET_TRANSFORM 11
#define D3DDEV7_SET_VIEWPORT 13
#define D3DDEV7_SET_RENDER_STATE 20
#define D3DDEV7_BEGIN_STATE_BLOCK 22
#define D3DDEV7_END_STATE_BLOCK 23
#define D3DDEV7_DRAW_PRIMITIVE 25
#define D3DDEV7_DRAW_INDEXED_PRIMITIVE 26
#define D3DDEV7_SET_TEXTURE 35
#define D3DDEV7_SET_TEXTURE_STAGE_STATE 37
#define D3DDEV7_APPLY_STATE_BLOCK 39
#define D3DDEV7_DELETE_STATE_BLOCK 41
/* DDSURFACEDESC2 is 124 bytes: the pixel format at DWORD 18, ddsCaps at
 * 26 and its dwCaps2 at 27. */
#define D32_DESC2_DWORDS 31
#define D32_DESC2_FORMAT 18
#define D32_DESC2_CAPS 26
#define D32_DESC2_CAPS2 27
#define D32_DDSCAPS2_TEXTUREMANAGE 0x00000010ul
#define D32_D3DDEVCAPS_DRAWPRIMITIVES2EX 0x00008000ul
#define D32_D3DDEVCAPS_HWTRANSFORMANDLIGHT 0x00010000ul
#define D32_D3DCLEAR_TARGET 0x00000001ul
#define D32_D3DRENDERSTATE_LIGHTING 137ul
#define D32_D3DTS_WORLD 1ul
#define D32_D3DTS_VIEW 2ul
#define D32_D3DTS_PROJECTION 3ul
/* D3DFVF_XYZ | DIFFUSE, D3DFVF_TLVERTEX. */
#define D32_FVF_XYZ_DIFFUSE 0x00000042ul
#define D32_FVF_TLVERTEX 0x000001c4ul
#define D32_D3DSBT_ALL 1ul

typedef struct d32_xyz_diffuse {
    float x;
    float y;
    float z;
    DWORD color;
} D32_XYZ_DIFFUSE;

typedef struct d32_viewport7 {
    DWORD dwX;
    DWORD dwY;
    DWORD dwWidth;
    DWORD dwHeight;
    float dvMinZ;
    float dvMaxZ;
} D32_VIEWPORT7;

typedef HRESULT (WINAPI *d32_create_surface7_fn)(D32_OBJECT *, DWORD *,
                                                 D32_OBJECT **, void *);
typedef HRESULT (WINAPI *d32_create_device7_fn)(D32_OBJECT *, const GUID *,
                                                D32_OBJECT *, D32_OBJECT **);
typedef HRESULT (WINAPI *d32_caps7_fn)(D32_OBJECT *, DWORD *);
typedef HRESULT (WINAPI *d32_clear7_fn)(D32_OBJECT *, DWORD, void *, DWORD,
                                        DWORD, float, DWORD);
typedef HRESULT (WINAPI *d32_transform7_fn)(D32_OBJECT *, DWORD, float *);
typedef HRESULT (WINAPI *d32_viewport7_fn)(D32_OBJECT *, D32_VIEWPORT7 *);
typedef HRESULT (WINAPI *d32_draw7_fn)(D32_OBJECT *, DWORD, DWORD, void *,
                                       DWORD, DWORD);
typedef HRESULT (WINAPI *d32_draw_indexed7_fn)(D32_OBJECT *, DWORD, DWORD,
                                               void *, DWORD, WORD *, DWORD,
                                               DWORD);
typedef HRESULT (WINAPI *d32_end_block7_fn)(D32_OBJECT *, DWORD *);
typedef HRESULT (WINAPI *d32_block7_fn)(D32_OBJECT *, DWORD);
typedef HRESULT (WINAPI *d32_lock7_fn)(D32_OBJECT *, RECT *, DWORD *, DWORD,
                                       void *);
typedef HRESULT (WINAPI *d32_unlock7_fn)(D32_OBJECT *, RECT *);
typedef HRESULT (WINAPI *d32_create_ex_fn)(GUID *, void **, const GUID *,
                                           void *);
typedef HRESULT (WINAPI *d32_cooperate_fn)(D32_OBJECT *, HWND, DWORD);

static const GUID d32_iid_ddraw7 = {
    0x15e65ec0ul, 0x3b9c, 0x11d2,
    { 0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b }
};

static const GUID d32_iid_d3d7 = {
    0xf5049e77ul, 0x4861, 0x11d2,
    { 0xa4, 0x07, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8 }
};

static void d32_render_state7(D32_OBJECT *device, DWORD state, DWORD value)
{
    ((d32_render_state_fn)device->vtbl[D3DDEV7_SET_RENDER_STATE])(
        device, state, value);
}

/* A side x side DXT1 texture in video memory, every block solid green
 * (565 07E0 as both colours, every index 0); null where DirectDraw makes
 * none (an engine that lists no FourCC codes). */
static D32_OBJECT *d32_dxt7(D32_OBJECT *ddraw7, DWORD side)
{
    DWORD bd[D32_DESC2_DWORDS];
    DWORD ld[D32_DESC2_DWORDS];
    D32_OBJECT *surface = 0;
    DWORD row;
    HRESULT hr;

    d32_zero(bd, sizeof(bd));
    bd[0] = sizeof(bd);
    bd[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    bd[2] = side;
    bd[3] = side;
    bd[D32_DESC2_FORMAT] = 32ul;
    bd[D32_DESC2_FORMAT + 1] = 0x00000004ul;
    bd[D32_DESC2_FORMAT + 2] = 0x31545844ul;
    bd[D32_DESC2_CAPS] = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
        ddraw7, bd, &surface, 0);
    d32_hx("T16DxtCreateHr", (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d32_zero(ld, sizeof(ld));
    ld[0] = sizeof(ld);
    hr = ((d32_lock_fn)surface->vtbl[DDS_LOCK])(
        surface, 0, (D32_SURFACE_DESC *)(void *)ld, 1ul, 0);
    d32_hx("T16DxtLockHr", (DWORD)hr);
    d32_hx("T16DxtPitch", ld[4]);
    if (hr != 0 || ld[9] == 0ul) {
        ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        return 0;
    }
    /* The level's blocks back to back, as DDSD_LINEARSIZE has them (the
     * union's dwLinearSize, their bytes): colour0 and colour1 in the
     * first DWORD, the indices in the second. Written at lPitch a row,
     * an 8 x 8's second row fell past its 32 bytes (2026-12-19). */
    d32_hx("T16DxtFlags", ld[1]);
    d32_hx("T16DxtLinear", ld[5]);
    d32_hx("T16DxtLinearOk",
           ld[4] == (side / 4ul) * (side / 4ul) * 8ul ? 1ul : 0ul);
    for (row = 0ul; row < (side / 4ul) * (side / 4ul); ++row) {
        DWORD *block = (DWORD *)((BYTE *)ld[9] + row * 8ul);

        block[0] = 0x07e007e0ul;
        block[1] = 0ul;
    }
    ((d32_unlock_fn)surface->vtbl[DDS_UNLOCK])(surface, 0);
    return surface;
}

/* T6's quadrants in an 8x8 1555 texture, made through IDirectDraw7 with
 * the texture manager's caps when `managed`. */
static D32_OBJECT *d32_texture7(D32_OBJECT *ddraw7, int managed)
{
    DWORD desc[D32_DESC2_DWORDS];
    D32_OBJECT *surface = 0;
    DWORD x;
    DWORD y;
    HRESULT hr;

    d32_zero(desc, sizeof(desc));
    desc[0] = sizeof(desc);
    desc[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc[2] = 8ul;
    desc[3] = 8ul;
    desc[D32_DESC2_FORMAT] = 32ul;
    desc[D32_DESC2_FORMAT + 1] = DDPF_RGB | DDPF_ALPHAPIXELS;
    desc[D32_DESC2_FORMAT + 3] = 16ul;
    desc[D32_DESC2_FORMAT + 4] = 0x00007c00ul;
    desc[D32_DESC2_FORMAT + 5] = 0x000003e0ul;
    desc[D32_DESC2_FORMAT + 6] = 0x0000001ful;
    desc[D32_DESC2_FORMAT + 7] = 0x00008000ul;
    desc[D32_DESC2_CAPS] = DDSCAPS_TEXTURE |
                           (managed ? 0ul : DDSCAPS_VIDEOMEMORY);
    desc[D32_DESC2_CAPS2] = managed ? D32_DDSCAPS2_TEXTUREMANAGE : 0ul;
    hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
        ddraw7, desc, &surface, 0);
    d32_hx(managed ? "T16ManagedCreateHr" : "T16VideoCreateHr", (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d32_zero(desc, sizeof(desc));
    desc[0] = sizeof(desc);
    hr = ((d32_lock7_fn)surface->vtbl[DDS_LOCK])(surface, 0, desc,
                                                 DDLOCK_WAIT, 0);
    if (hr != 0 || desc[9] == 0ul) {
        d32_hx("T16TextureLockHr", (DWORD)hr);
        ((d32_release_fn)surface->vtbl[COM_RELEASE])(surface);
        return 0;
    }
    /* lPitch is DWORD 4, lpSurface DWORD 9. */
    for (y = 0ul; y < 8ul; ++y) {
        WORD *row = (WORD *)((BYTE *)desc[9] + y * desc[4]);

        for (x = 0ul; x < 8ul; ++x) {
            row[x] = d32_quadrants[(y >= 4ul ? 2u : 0u) +
                                   (x >= 4ul ? 1u : 0u)];
        }
    }
    ((d32_unlock7_fn)surface->vtbl[DDS_UNLOCK])(surface, 0);
    return surface;
}

static DWORD d32_dx7(D32_OBJECT *ddraw, D32_OBJECT *back)
{
    static const DWORD quadrants[4] = {
        0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0x00fffffful
    };
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
    };
    static const float corners[6][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f },
        { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f }
    };
    D32_OBJECT *ddraw7 = 0;
    D32_OBJECT *d3d7 = 0;
    D32_OBJECT *back7 = 0;
    D32_OBJECT *device7 = 0;
    D32_OBJECT *texture = 0;
    D32_OBJECT *dxt = 0;
    D32_SURFACE_DESC desc;
    DWORD desc2[D32_DESC2_DWORDS];
    d32_create_ex_fn create_ex;
    D32_VIEWPORT7 view;
    D32_TLVERTEX tl[6];
    D32_XYZ_DIFFUSE xyz[6];
    DWORD caps[64];
    DWORD block = 0ul;
    DWORD failures = 0ul;
    DWORD ok;
    DWORD i;
    HRESULT hr;
    float copy[16];

    /*
     * Direct3D 7 comes only from a DirectDraw object made by
     * DirectDrawCreateEx - a DirectDraw 1 object queried for
     * IDirectDraw7 answers E_NOINTERFACE for IDirect3D7 (the 4570, boot
     * 89) - so T16 has its own, at the normal cooperative level beside
     * the session's exclusive one, and draws into an off-screen target in
     * the display's format, 640x480, rather than the session's back
     * buffer.
     */
    (void)ddraw;
    (void)back;
    d32_line("Stage", "10g-t16-dx7");
    create_ex = (d32_create_ex_fn)GetProcAddress(
        GetModuleHandleA("DDRAW.DLL"), "DirectDrawCreateEx");
    hr = create_ex != 0 ? create_ex(0, (void **)&ddraw7, &d32_iid_ddraw7, 0)
                        : (HRESULT)0x80004002ul;
    d32_hx("T16DDraw7Hr", (DWORD)hr);
    if (hr == 0) {
        hr = ((d32_cooperate_fn)ddraw7->vtbl[DD7_SET_COOPERATIVE_LEVEL])(
            ddraw7, 0, D32_DDSCL_NORMAL);
        d32_hx("T16CooperateHr", (DWORD)hr);
    }
    if (hr == 0) {
        hr = ((d32_query_fn)ddraw7->vtbl[COM_QUERY_INTERFACE])(
            ddraw7, &d32_iid_d3d7, (void **)&d3d7);
        d32_hx("T16D3D7Hr", (DWORD)hr);
    }
    if (hr != 0) {
        d32_line("T16Result", "SKIPPED-NO-D3D7");
        goto release;
    }
    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc2[2] = D32_HEIGHT;
    desc2[3] = D32_WIDTH;
    desc2[D32_DESC2_CAPS] = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                            DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
        ddraw7, desc2, &back7, 0);
    d32_hx("T16TargetHr", (DWORD)hr);
    if (hr == 0) {
        hr = ((d32_create_device7_fn)d3d7->vtbl[D3D7_CREATE_DEVICE])(
            d3d7, &d32_iid_d3d_hal, back7, &device7);
        d32_hx("T16CreateDeviceHr", (DWORD)hr);
    }
    if (hr != 0 || device7 == 0) {
        d32_line("T16Result", "NO-DEVICE7");
        ++failures;
        goto release;
    }

    /* a. */
    d32_zero(caps, sizeof(caps));
    hr = ((d32_caps7_fn)device7->vtbl[D3DDEV7_GET_CAPS])(device7, caps);
    d32_hx("T16CapsHr", (DWORD)hr);
    d32_hx("T16DevCaps", caps[0]);
    d32_hx("T16DrawPrimitives2Ex",
           (caps[0] & D32_D3DDEVCAPS_DRAWPRIMITIVES2EX) != 0ul);
    d32_hx("T16HwTransformAndLight",
           (caps[0] & D32_D3DDEVCAPS_HWTRANSFORMANDLIGHT) != 0ul);
    /* The formats the DX7 device enumerates, bump and FourCC ones
     * included (DDI 7's bump formats, 2026-12-19). */
    d32_t16_formats = 0ul;
    hr = ((d32_enum_formats7_fn)device7->vtbl[D3DDEV7_ENUM_TEXTURE_FORMATS])(
        device7, d32_t16_format, 0);
    d32_hx("T16EnumFormatsHr", (DWORD)hr);
    d32_hx("T16FormatCount", d32_t16_formats);
    d32_hx("T16TextureOpCaps", caps[45]);
    d32_hx("T16Stages", caps[46]);
    d32_hx("T16TextureCaps", caps[15 + 8]);
    /* A V8U8 texture in video memory, as 3DMark 2000's environment
     * bump test makes one (BUMPDUDV, 16 bits, du ff, dv ff00). */
    {
        DWORD bd[D32_DESC2_DWORDS];
        D32_OBJECT *bump = 0;

        d32_zero(bd, sizeof(bd));
        bd[0] = sizeof(bd);
        bd[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        bd[2] = 64ul;
        bd[3] = 64ul;
        bd[D32_DESC2_FORMAT] = 32ul;
        bd[D32_DESC2_FORMAT + 1] = 0x00080000ul;
        bd[D32_DESC2_FORMAT + 3] = 16ul;
        bd[D32_DESC2_FORMAT + 4] = 0x000000fful;
        bd[D32_DESC2_FORMAT + 5] = 0x0000ff00ul;
        bd[D32_DESC2_CAPS] = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
        hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
            ddraw7, bd, &bump, 0);
        d32_hx("T16BumpCreateHr", (DWORD)hr);
        if (hr == 0 && bump != 0) {
            ((d32_release_fn)bump->vtbl[COM_RELEASE])(bump);
        }
    }

    /* b. */
    hr = ((d32_clear7_fn)device7->vtbl[D3DDEV7_CLEAR])(
        device7, 0ul, 0, D32_D3DCLEAR_TARGET, 0xff000040ul, 1.0f, 0ul);
    d32_hx("T16ClearHr", (DWORD)hr);

    view.dwX = 0ul;
    view.dwY = 0ul;
    view.dwWidth = D32_WIDTH;
    view.dwHeight = D32_HEIGHT;
    view.dvMinZ = 0.0f;
    view.dvMaxZ = 1.0f;
    d32_hx("T16ViewportHr",
           (DWORD)((d32_viewport7_fn)device7->vtbl[D3DDEV7_SET_VIEWPORT])(
               device7, &view));
    d32_render_state7(device7, D3DRENDERSTATE_ZENABLE, 0ul);
    d32_render_state7(device7, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_render_state7(device7, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_render_state7(device7, D32_D3DRENDERSTATE_LIGHTING, 0ul);

    /* c. */
    texture = d32_texture7(ddraw7, 1);
    if (texture == 0) {
        texture = d32_texture7(ddraw7, 0);
    }
    d32_hx("T16SetTextureHr",
           (DWORD)((d32_set_texture_fn)device7->vtbl[D3DDEV7_SET_TEXTURE])(
               device7, 0ul, texture));
    ((d32_stage_state_fn)device7->vtbl[D3DDEV7_SET_TEXTURE_STAGE_STATE])(
        device7, 0ul, D32_TSS_COLOROP, D32_TOP_SELECTARG1);
    ((d32_stage_state_fn)device7->vtbl[D3DDEV7_SET_TEXTURE_STAGE_STATE])(
        device7, 0ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    ((d32_stage_state_fn)device7->vtbl[D3DDEV7_SET_TEXTURE_STAGE_STATE])(
        device7, 0ul, D32_TSS_MAGFILTER, D32_TFG_POINT);
    ((d32_stage_state_fn)device7->vtbl[D3DDEV7_SET_TEXTURE_STAGE_STATE])(
        device7, 0ul, D32_TSS_MINFILTER, D32_TFG_POINT);
    for (i = 0ul; i < 6ul; ++i) {
        tl[i].sx = 16.0f + corners[i][0] * 64.0f;
        tl[i].sy = 120.0f + corners[i][1] * 64.0f;
        tl[i].sz = 0.5f;
        tl[i].rhw = 1.0f;
        tl[i].color = 0xfffffffful;
        tl[i].specular = 0xff000000ul;
        tl[i].tu = corners[i][0];
        tl[i].tv = corners[i][1];
    }
    hr = ((d32_scene_fn)device7->vtbl[D3DDEV7_BEGIN_SCENE])(device7);
    if (hr == 0) {
        hr = ((d32_draw7_fn)device7->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
            device7, D3DPT_TRIANGLELIST, D32_FVF_TLVERTEX, tl, 6ul, 0ul);
        ((d32_scene_fn)device7->vtbl[D3DDEV7_END_SCENE])(device7);
    }
    d32_hx("T16TexturedHr", (DWORD)hr);
    /* c2. A DXT1 texture, solid green, over 240-304 by 120-184. */
    {
        /* 64, 16 and 8 texels a side, at x 240, 320 and 400. */
        static const DWORD sides[3] = { 64ul, 16ul, 8ul };
        DWORD n;

        for (n = 0ul; n < 3ul; ++n) {
            D32_OBJECT *one = d32_dxt7(ddraw7, sides[n]);

            if (one == 0) {
                continue;
            }
            ((d32_set_texture_fn)device7->vtbl[D3DDEV7_SET_TEXTURE])(
                device7, 0ul, one);
            for (i = 0ul; i < 6ul; ++i) {
                tl[i].sx = 240.0f + (float)(long)(n * 80ul) +
                           corners[i][0] * 64.0f;
                tl[i].sy = 120.0f + corners[i][1] * 64.0f;
            }
            hr = ((d32_scene_fn)device7->vtbl[D3DDEV7_BEGIN_SCENE])(
                device7);
            if (hr == 0) {
                hr = ((d32_draw7_fn)device7->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
                    device7, D3DPT_TRIANGLELIST, D32_FVF_TLVERTEX, tl, 6ul,
                    0ul);
                ((d32_scene_fn)device7->vtbl[D3DDEV7_END_SCENE])(device7);
            }
            d32_hx("T16DxtDrawHr", (DWORD)hr);
            if (dxt == 0) {
                dxt = one;
            } else {
                ((d32_set_texture_fn)device7->vtbl[D3DDEV7_SET_TEXTURE])(
                    device7, 0ul, 0);
                ((d32_release_fn)one->vtbl[COM_RELEASE])(one);
            }
        }
    }

    /* d. */
    ((d32_set_texture_fn)device7->vtbl[D3DDEV7_SET_TEXTURE])(device7, 0ul,
                                                             0);
    for (i = 0ul; i < 16ul; ++i) {
        copy[i] = identity[i];
    }
    ((d32_transform7_fn)device7->vtbl[D3DDEV7_SET_TRANSFORM])(
        device7, D32_D3DTS_WORLD, copy);
    ((d32_transform7_fn)device7->vtbl[D3DDEV7_SET_TRANSFORM])(
        device7, D32_D3DTS_VIEW, copy);
    hr = ((d32_transform7_fn)device7->vtbl[D3DDEV7_SET_TRANSFORM])(
        device7, D32_D3DTS_PROJECTION, copy);
    d32_hx("T16TransformHr", (DWORD)hr);
    for (i = 0ul; i < 6ul; ++i) {
        xyz[i].x = -0.5f + corners[i][0] * 0.2f;
        xyz[i].y = 0.5f - corners[i][1] * 0.2f;
        xyz[i].z = 0.5f;
        xyz[i].color = 0xffffff00ul;
    }
    hr = ((d32_scene_fn)device7->vtbl[D3DDEV7_BEGIN_SCENE])(device7);
    if (hr == 0) {
        hr = ((d32_draw7_fn)device7->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
            device7, D3DPT_TRIANGLELIST, D32_FVF_XYZ_DIFFUSE, xyz, 6ul, 0ul);
        ((d32_scene_fn)device7->vtbl[D3DDEV7_END_SCENE])(device7);
    }
    d32_hx("T16UntransformedHr", (DWORD)hr);

    /* e. */
    hr = ((d32_scene_fn)device7->vtbl[D3DDEV7_BEGIN_STATE_BLOCK])(device7);
    if (hr == 0) {
        d32_render_state7(device7, D3DRENDERSTATE_DITHERENABLE, 0ul);
        hr = ((d32_end_block7_fn)device7->vtbl[D3DDEV7_END_STATE_BLOCK])(
            device7, &block);
    }
    if (hr == 0) {
        hr = ((d32_block7_fn)device7->vtbl[D3DDEV7_APPLY_STATE_BLOCK])(
            device7, block);
        ((d32_block7_fn)device7->vtbl[D3DDEV7_DELETE_STATE_BLOCK])(device7,
                                                                  block);
    }
    d32_hx("T16StateBlockHr", (DWORD)hr);

    /* The target through DDSURFACEDESC2: lPitch is DWORD 4, lpSurface 9. */
    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    hr = ((d32_lock7_fn)back7->vtbl[DDS_LOCK])(back7, 0, desc2, DDLOCK_WAIT,
                                               0);
    d32_hx("T16LockHr", (DWORD)hr);
    if (hr != 0 || desc2[9] == 0ul) {
        ++failures;
        goto release;
    }
    d32_zero(&desc, sizeof(desc));
    desc.lPitch = (LONG)desc2[4];
    desc.lpSurface = (void *)desc2[9];
    ok = d32_quadrants_near(&desc, 16ul, 120ul, quadrants, "T16Texture");
    d32_hx("T16TextureOk", ok);
    failures += ok != 0xful ? 1ul : 0ul;
    i = d32_pixel(&desc, 192ul, 144ul);
    d32_hx("T16UntransformedPixel", i);
    failures += d32_near(i, 0x00ffff00ul, 16ul) ? 0ul : 1ul;
    if (dxt != 0) {
        DWORD n;
        char key[24];

        for (n = 0ul; n < 3ul; ++n) {
            i = d32_pixel(&desc, 272ul + n * 80ul, 152ul);
            wsprintfA(key, "T16DxtPixel%lu", n);
            d32_hx(key, i);
            failures += d32_near(i, 0x0000ff00ul, 16ul) ? 0ul : 1ul;
        }
    }
    i = d32_pixel(&desc, 400ul, 400ul);
    d32_hx("T16ClearPixel", i);
    failures += d32_near(i, 0x00000040ul, 16ul) ? 0ul : 1ul;
    ((d32_unlock7_fn)back7->vtbl[DDS_UNLOCK])(back7, 0);
    d32_line("T16Result", failures == 0ul ? "PASS" : "FAIL");

release:
    if (dxt != 0) {
        ((d32_release_fn)dxt->vtbl[COM_RELEASE])(dxt);
    }
    if (texture != 0) {
        ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
    }
    if (device7 != 0) {
        ((d32_release_fn)device7->vtbl[COM_RELEASE])(device7);
    }
    if (back7 != 0) {
        ((d32_release_fn)back7->vtbl[COM_RELEASE])(back7);
    }
    if (d3d7 != 0) {
        ((d32_release_fn)d3d7->vtbl[COM_RELEASE])(d3d7);
    }
    if (ddraw7 != 0) {
        ((d32_release_fn)ddraw7->vtbl[COM_RELEASE])(ddraw7);
    }
    return failures;
}

/*
 * T24, stencil (docs\plans\stencil-buffers.md, steps 4, 6 and 7): a
 * DirectX 7 device on T16's kind of off-screen target with a D24S8 Z
 * surface attached - DDPF_ZBUFFER | DDPF_STENCILBUFFER, 32 bits, 8 of
 * stencil - cleared to black, depth 1.0 and stencil 0, then four parts in
 * their own 48x48 regions, pre-transformed quads with lighting off:
 *   a. REPLACE ref 1 over region A's inner 24x24, then an EQUAL ref 1
 *      green quad over all of A: green inside, black around it;
 *   b. REPLACE ref 2 over B's inner square, a ZBUFFER-only clear, then
 *      EQUAL ref 2 blue over B: the clear kept the stencil, so blue
 *      inside, black around it;
 *   c. a near grey quad (z 0.2) over C's inner square, then a far yellow
 *      quad (z 0.8) over all of C with ZFAIL INCR, then EQUAL ref 1
 *      magenta over C with ZFUNC ALWAYS: magenta where the far quad
 *      failed depth, yellow around it;
 *   d. REPLACE ref 3 under write mask 01h over D's inner square, then
 *      EQUAL ref 1 cyan over D: cyan inside (1 stored, not 3).
 * Skipped where the HAL device reports no stencil caps or the Z surface
 * cannot be made. The stencil bytes of A and B are read back from the Z
 * surface too. Gen3 alone offers stencil (2026-11-29).
 */
#define DD7_ADD_ATTACHED_SURFACE 3
#define D32_DDPF_ZBUFFER 0x00000400ul
#define D32_DDPF_STENCILBUFFER 0x00004000ul
#define D32_D3DCLEAR_ZBUFFER 0x00000002ul
#define D32_D3DCLEAR_STENCIL 0x00000004ul
#define D32_RS_STENCILENABLE 52ul
#define D32_RS_STENCILFAIL 53ul
#define D32_RS_STENCILZFAIL 54ul
#define D32_RS_STENCILPASS 55ul
#define D32_RS_STENCILFUNC 56ul
#define D32_RS_STENCILREF 57ul
#define D32_RS_STENCILMASK 58ul
#define D32_RS_STENCILWRITEMASK 59ul
#define D32_STENCILOP_KEEP 1ul
#define D32_STENCILOP_REPLACE 3ul
#define D32_STENCILOP_INCR 7ul
#define D32_T24_CMP_EQUAL 3ul
#define D32_T24_CMP_ALWAYS 8ul
/* D3DDEVICEDESC7's dwStencilCaps, after the primitive caps, the depths,
 * the texture limits and the guard band. */
#define D32_T24_STENCIL_CAPS_DWORD 43
#define D32_T24_TOP 32.0f
#define D32_T24_SIZE 48.0f
#define D32_T24_INSET 12.0f

/* A quad, two triangles, at (x, y) and `size` square. */
static void d32_t24_quad(D32_TLVERTEX *v, float x, float y, float size,
                         float z, DWORD colour)
{
    d32_vertex(&v[0], x, y, z, colour);
    d32_vertex(&v[1], x + size, y, z, colour);
    d32_vertex(&v[2], x, y + size, z, colour);
    d32_vertex(&v[3], x + size, y, z, colour);
    d32_vertex(&v[4], x + size, y + size, z, colour);
    d32_vertex(&v[5], x, y + size, z, colour);
}

static HRESULT d32_t24_draw(D32_OBJECT *device7, float x, float y,
                            float size, float z, DWORD colour)
{
    D32_TLVERTEX v[6];
    HRESULT hr;

    d32_t24_quad(v, x, y, size, z, colour);
    hr = ((d32_scene_fn)device7->vtbl[D3DDEV7_BEGIN_SCENE])(device7);
    if (hr == 0) {
        hr = ((d32_draw7_fn)device7->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
            device7, D3DPT_TRIANGLELIST, D32_FVF_TLVERTEX, v, 6ul, 0ul);
        ((d32_scene_fn)device7->vtbl[D3DDEV7_END_SCENE])(device7);
    }
    return hr;
}

/* The stencil states a part needs, the rest left as they stand. */
static void d32_t24_stencil(D32_OBJECT *device7, DWORD func, DWORD ref,
                            DWORD zfail, DWORD pass, DWORD write_mask)
{
    d32_render_state7(device7, D32_RS_STENCILENABLE, 1ul);
    d32_render_state7(device7, D32_RS_STENCILFUNC, func);
    d32_render_state7(device7, D32_RS_STENCILREF, ref);
    d32_render_state7(device7, D32_RS_STENCILFAIL, D32_STENCILOP_KEEP);
    d32_render_state7(device7, D32_RS_STENCILZFAIL, zfail);
    d32_render_state7(device7, D32_RS_STENCILPASS, pass);
    d32_render_state7(device7, D32_RS_STENCILMASK, 0xfffffffful);
    d32_render_state7(device7, D32_RS_STENCILWRITEMASK, write_mask);
}

/* The region at column `column`: its inner square's centre must be
 * `inside` and a point 6 pixels in from its corner `outside`. */
static DWORD d32_t24_judge(const D32_SURFACE_DESC *desc, DWORD column,
                           const char *name, DWORD inside, DWORD outside)
{
    char key[40];
    DWORD left = 16ul + column * 64ul;
    DWORD top = (DWORD)D32_T24_TOP;
    DWORD in = d32_pixel(desc, left + 24ul, top + 24ul);
    DWORD out = d32_pixel(desc, left + 6ul, top + 6ul);
    DWORD failures = 0ul;

    wsprintfA(key, "T24%sInside", name);
    d32_hx(key, in);
    wsprintfA(key, "T24%sOutside", name);
    d32_hx(key, out);
    failures += d32_near(in, inside, 16ul) ? 0ul : 1ul;
    failures += d32_near(out, outside, 16ul) ? 0ul : 1ul;
    wsprintfA(key, "T24%sOk", name);
    d32_hx(key, failures == 0ul);
    return failures;
}

static DWORD d32_stencil(void)
{
    D32_OBJECT *ddraw7 = 0;
    D32_OBJECT *d3d7 = 0;
    D32_OBJECT *back7 = 0;
    D32_OBJECT *z7 = 0;
    D32_OBJECT *device7 = 0;
    D32_SURFACE_DESC desc;
    DWORD desc2[D32_DESC2_DWORDS];
    d32_create_ex_fn create_ex;
    D32_VIEWPORT7 view;
    DWORD caps[64];
    DWORD failures = 0ul;
    DWORD column;
    float x;
    float inner;
    HRESULT hr;

    d32_line("Stage", "10h-t24-stencil");
    create_ex = (d32_create_ex_fn)GetProcAddress(
        GetModuleHandleA("DDRAW.DLL"), "DirectDrawCreateEx");
    hr = create_ex != 0 ? create_ex(0, (void **)&ddraw7, &d32_iid_ddraw7, 0)
                        : (HRESULT)0x80004002ul;
    if (hr == 0) {
        hr = ((d32_cooperate_fn)ddraw7->vtbl[DD7_SET_COOPERATIVE_LEVEL])(
            ddraw7, 0, D32_DDSCL_NORMAL);
    }
    if (hr == 0) {
        hr = ((d32_query_fn)ddraw7->vtbl[COM_QUERY_INTERFACE])(
            ddraw7, &d32_iid_d3d7, (void **)&d3d7);
    }
    d32_hx("T24D3D7Hr", (DWORD)hr);
    if (hr != 0) {
        d32_line("T24Result", "SKIPPED-NO-D3D7");
        goto release;
    }

    /* The target, as T16's. */
    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc2[2] = D32_HEIGHT;
    desc2[3] = D32_WIDTH;
    desc2[D32_DESC2_CAPS] = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                            DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
        ddraw7, desc2, &back7, 0);
    d32_hx("T24TargetHr", (DWORD)hr);

    /* The D24S8 Z surface, its pixel format's Z fields in the RGB slots:
     * bit depth, stencil depth, Z mask, stencil mask. */
    if (hr == 0) {
        d32_zero(desc2, sizeof(desc2));
        desc2[0] = sizeof(desc2);
        desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
        desc2[2] = D32_HEIGHT;
        desc2[3] = D32_WIDTH;
        desc2[D32_DESC2_FORMAT] = 32ul;
        desc2[D32_DESC2_FORMAT + 1] = D32_DDPF_ZBUFFER |
                                      D32_DDPF_STENCILBUFFER;
        desc2[D32_DESC2_FORMAT + 3] = 32ul;
        desc2[D32_DESC2_FORMAT + 4] = 8ul;
        desc2[D32_DESC2_FORMAT + 5] = 0x00fffffful;
        desc2[D32_DESC2_FORMAT + 6] = 0xff000000ul;
        desc2[D32_DESC2_CAPS] = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
        hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
            ddraw7, desc2, &z7, 0);
        d32_hx("T24ZCreateHr", (DWORD)hr);
        if (hr != 0) {
            d32_line("T24Result", "SKIPPED-NO-D24S8");
            goto release;
        }
        hr = ((d32_attach_fn)back7->vtbl[DD7_ADD_ATTACHED_SURFACE])(back7,
                                                                     z7);
        d32_hx("T24AttachHr", (DWORD)hr);
    }
    if (hr == 0) {
        hr = ((d32_create_device7_fn)d3d7->vtbl[D3D7_CREATE_DEVICE])(
            d3d7, &d32_iid_d3d_hal, back7, &device7);
        d32_hx("T24CreateDeviceHr", (DWORD)hr);
    }
    if (hr != 0 || device7 == 0) {
        d32_line("T24Result", "NO-DEVICE7");
        ++failures;
        goto release;
    }
    d32_zero(caps, sizeof(caps));
    hr = ((d32_caps7_fn)device7->vtbl[D3DDEV7_GET_CAPS])(device7, caps);
    d32_hx("T24StencilCaps", caps[D32_T24_STENCIL_CAPS_DWORD]);
    if (hr != 0 || caps[D32_T24_STENCIL_CAPS_DWORD] == 0ul) {
        d32_line("T24Result", "SKIPPED-NO-STENCIL-CAPS");
        goto release;
    }

    view.dwX = 0ul;
    view.dwY = 0ul;
    view.dwWidth = D32_WIDTH;
    view.dwHeight = D32_HEIGHT;
    view.dvMinZ = 0.0f;
    view.dvMaxZ = 1.0f;
    ((d32_viewport7_fn)device7->vtbl[D3DDEV7_SET_VIEWPORT])(device7, &view);
    d32_render_state7(device7, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_render_state7(device7, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_render_state7(device7, D32_D3DRENDERSTATE_LIGHTING, 0ul);
    d32_render_state7(device7, D3DRENDERSTATE_ZENABLE, 1ul);
    d32_render_state7(device7, D3DRENDERSTATE_ZWRITEENABLE, 1ul);
    d32_render_state7(device7, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS);
    hr = ((d32_clear7_fn)device7->vtbl[D3DDEV7_CLEAR])(
        device7, 0ul, 0,
        D32_D3DCLEAR_TARGET | D32_D3DCLEAR_ZBUFFER | D32_D3DCLEAR_STENCIL,
        0xff000000ul, 1.0f, 0ul);
    d32_hx("T24ClearHr", (DWORD)hr);
    inner = D32_T24_SIZE - 2.0f * D32_T24_INSET;

    /* a. */
    x = 16.0f;
    d32_t24_stencil(device7, D32_T24_CMP_ALWAYS, 1ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_REPLACE, 0xfffffffful);
    d32_hx("T24MaskAHr", (DWORD)d32_t24_draw(device7, x + D32_T24_INSET,
                                              D32_T24_TOP + D32_T24_INSET,
                                              inner, 0.5f, 0xff400000ul));
    d32_t24_stencil(device7, D32_T24_CMP_EQUAL, 1ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_KEEP, 0xfffffffful);
    d32_render_state7(device7, D3DRENDERSTATE_ZFUNC, D32_T24_CMP_ALWAYS);
    d32_hx("T24EqualAHr", (DWORD)d32_t24_draw(device7, x, D32_T24_TOP,
                                               D32_T24_SIZE, 0.5f,
                                               0xff00ff00ul));

    /* b. */
    x = 80.0f;
    d32_render_state7(device7, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS);
    d32_t24_stencil(device7, D32_T24_CMP_ALWAYS, 2ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_REPLACE, 0xfffffffful);
    d32_hx("T24MaskBHr", (DWORD)d32_t24_draw(device7, x + D32_T24_INSET,
                                              D32_T24_TOP + D32_T24_INSET,
                                              inner, 0.5f, 0xff000040ul));
    d32_hx("T24ZOnlyClearHr",
           (DWORD)((d32_clear7_fn)device7->vtbl[D3DDEV7_CLEAR])(
               device7, 0ul, 0, D32_D3DCLEAR_ZBUFFER, 0ul, 1.0f, 0ul));
    d32_t24_stencil(device7, D32_T24_CMP_EQUAL, 2ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_KEEP, 0xfffffffful);
    d32_hx("T24EqualBHr", (DWORD)d32_t24_draw(device7, x, D32_T24_TOP,
                                               D32_T24_SIZE, 0.5f,
                                               0xff0000fful));

    /* c. */
    x = 144.0f;
    d32_render_state7(device7, D32_RS_STENCILENABLE, 0ul);
    d32_hx("T24NearCHr", (DWORD)d32_t24_draw(device7, x + D32_T24_INSET,
                                              D32_T24_TOP + D32_T24_INSET,
                                              inner, 0.2f, 0xff808080ul));
    d32_t24_stencil(device7, D32_T24_CMP_ALWAYS, 0ul, D32_STENCILOP_INCR,
                    D32_STENCILOP_KEEP, 0xfffffffful);
    d32_hx("T24FarCHr", (DWORD)d32_t24_draw(device7, x, D32_T24_TOP,
                                             D32_T24_SIZE, 0.8f,
                                             0xffffff00ul));
    d32_t24_stencil(device7, D32_T24_CMP_EQUAL, 1ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_KEEP, 0xfffffffful);
    d32_render_state7(device7, D3DRENDERSTATE_ZFUNC, D32_T24_CMP_ALWAYS);
    d32_hx("T24EqualCHr", (DWORD)d32_t24_draw(device7, x, D32_T24_TOP,
                                               D32_T24_SIZE, 0.1f,
                                               0xffff00fful));

    /* d. */
    x = 208.0f;
    d32_render_state7(device7, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS);
    d32_t24_stencil(device7, D32_T24_CMP_ALWAYS, 3ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_REPLACE, 0x00000001ul);
    d32_hx("T24MaskDHr", (DWORD)d32_t24_draw(device7, x + D32_T24_INSET,
                                              D32_T24_TOP + D32_T24_INSET,
                                              inner, 0.5f, 0xff004040ul));
    d32_t24_stencil(device7, D32_T24_CMP_EQUAL, 1ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_KEEP, 0xfffffffful);
    d32_render_state7(device7, D3DRENDERSTATE_ZFUNC, D32_T24_CMP_ALWAYS);
    d32_hx("T24EqualDHr", (DWORD)d32_t24_draw(device7, x, D32_T24_TOP,
                                               D32_T24_SIZE, 0.5f,
                                               0xff00fffful));
    d32_render_state7(device7, D32_RS_STENCILENABLE, 0ul);

    /* The target, through DDSURFACEDESC2 as T16 reads it. */
    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    hr = ((d32_lock7_fn)back7->vtbl[DDS_LOCK])(back7, 0, desc2, DDLOCK_WAIT,
                                               0);
    d32_hx("T24LockHr", (DWORD)hr);
    if (hr != 0 || desc2[9] == 0ul) {
        ++failures;
        goto release;
    }
    d32_zero(&desc, sizeof(desc));
    desc.lPitch = (LONG)desc2[4];
    desc.lpSurface = (void *)desc2[9];
    failures += d32_t24_judge(&desc, 0ul, "A", 0x0000ff00ul, 0ul);
    failures += d32_t24_judge(&desc, 1ul, "B", 0x000000fful, 0ul);
    failures += d32_t24_judge(&desc, 2ul, "C", 0x00ff00fful, 0x00ffff00ul);
    failures += d32_t24_judge(&desc, 3ul, "D", 0x0000fffful, 0ul);
    ((d32_unlock7_fn)back7->vtbl[DDS_UNLOCK])(back7, 0);

    /* The cells themselves, A's and B's inner centres: the stencil byte
     * and the depth beside it, for the record. */
    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    hr = ((d32_lock7_fn)z7->vtbl[DDS_LOCK])(z7, 0, desc2, DDLOCK_WAIT, 0);
    d32_hx("T24ZLockHr", (DWORD)hr);
    if (hr == 0 && desc2[9] != 0ul) {
        for (column = 0ul; column < 2ul; ++column) {
            const DWORD *row = (const DWORD *)((const BYTE *)desc2[9] +
                                               ((DWORD)D32_T24_TOP + 24ul) *
                                                   desc2[4]);

            d32_hx(column == 0ul ? "T24CellA" : "T24CellB",
                   row[16ul + column * 64ul + 24ul]);
        }
        ((d32_unlock7_fn)z7->vtbl[DDS_UNLOCK])(z7, 0);
    }
    d32_line("T24Result", failures == 0ul ? "PASS" : "FAIL");

release:
    if (device7 != 0) {
        ((d32_release_fn)device7->vtbl[COM_RELEASE])(device7);
    }
    if (z7 != 0) {
        ((d32_release_fn)z7->vtbl[COM_RELEASE])(z7);
    }
    if (back7 != 0) {
        ((d32_release_fn)back7->vtbl[COM_RELEASE])(back7);
    }
    if (d3d7 != 0) {
        ((d32_release_fn)d3d7->vtbl[COM_RELEASE])(d3d7);
    }
    if (ddraw7 != 0) {
        ((d32_release_fn)ddraw7->vtbl[COM_RELEASE])(ddraw7);
    }
    return failures;
}

/*
 * T18, the T&L device (docs\plans\hardware-tnl.md step 6's gate): the same
 * lit scenes drawn twice, once on the HAL device - which the runtime
 * transforms and lights itself, sending pre-transformed vertices - and
 * once on the T&L HAL device, which sends them untransformed for this
 * driver's vertex kernels; each into its own 640x480 target, the centres
 * of twelve 16x16 quads read back from both and compared.
 *   1. a coloured directional light with specular, an infinite viewer;
 *   2. an attenuated point light and a spot, a local viewer, specular;
 *   3. vertex diffuse as the diffuse and ambient source, two-length
 *      normals renormalised, linear vertex fog to blue.
 * Every matrix is the identity, so object, eye and clip space are one and
 * the quads sit at z 0.5. Skipped when there is no T&L device.
 */
#define D3DDEV7_SET_MATERIAL 16
#define D3DDEV7_SET_LIGHT 18
#define D3DDEV7_LIGHT_ENABLE 44
#define D32_T18_QUADS 12ul
#define D32_T18_TOLERANCE 12ul
#define D32_RS_SPECULARENABLE 29ul
#define D32_RS_FOGENABLE 28ul
#define D32_RS_FOGCOLOR 34ul
#define D32_RS_FOGSTART 36ul
#define D32_RS_FOGEND 37ul
#define D32_RS_AMBIENT 139ul
#define D32_RS_FOGVERTEXMODE 140ul
#define D32_RS_LOCALVIEWER 142ul
#define D32_RS_NORMALIZENORMALS 143ul
#define D32_RS_DIFFUSEMATERIALSOURCE 145ul
#define D32_RS_AMBIENTMATERIALSOURCE 147ul
/* D3DFVF_XYZ | NORMAL and | DIFFUSE. */
#define D32_FVF_XYZ_NORMAL 0x00000012ul
#define D32_FVF_XYZ_NORMAL_DIFFUSE 0x00000052ul

typedef struct d32_light7 {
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
} D32_LIGHT7;

typedef struct d32_material7 {
    float diffuse[4];
    float ambient[4];
    float specular[4];
    float emissive[4];
    float power;
} D32_MATERIAL7;

typedef struct d32_lit_vertex {
    float x;
    float y;
    float z;
    float nx;
    float ny;
    float nz;
    DWORD color;
} D32_LIT_VERTEX;

typedef HRESULT (WINAPI *d32_material7_fn)(D32_OBJECT *, D32_MATERIAL7 *);
typedef HRESULT (WINAPI *d32_light7_fn)(D32_OBJECT *, DWORD, D32_LIGHT7 *);
typedef HRESULT (WINAPI *d32_light_enable7_fn)(D32_OBJECT *, DWORD, BOOL);

static const GUID d32_iid_d3d_tnl_hal = {
    0xf5049e78ul, 0x4861, 0x11d2,
    { 0xa4, 0x07, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8 }
};

static void d32_set4(float *out, float x, float y, float z, float w)
{
    out[0] = x;
    out[1] = y;
    out[2] = z;
    out[3] = w;
}

static DWORD d32_float_bits(float value)
{
    union {
        float value;
        DWORD bits;
    } u;

    u.value = value;
    return u.bits;
}

/* Quad q's screen centre: four columns of three rows. */
static DWORD d32_t18_x(DWORD q)
{
    return 80ul + 160ul * (q % 4ul);
}

static DWORD d32_t18_y(DWORD q)
{
    return 80ul + 160ul * (q / 4ul);
}

/*
 * Scenes 4 and 6's stages (2026-12-19): stage 0 the lit diffuse, stage 1
 * passing it on, stage 2 `texture` - three stages, so the stages' own
 * program draws them. Scene 4 takes the texel at the vertex's set 0;
 * scene 6 (`generated`) modulates by it at the eye-space reflection
 * vector through stage 2's matrix, (0.5 R + 0.45), which the T&L device
 * generates and transforms on the vertex stage (V9X_R3D_TNL_WIDE).
 */
typedef HRESULT (WINAPI *d32_validate7_fn)(D32_OBJECT *, DWORD *);
#define D32_T18_TSS_TEXTURETRANSFORMFLAGS 24ul
#define D32_T18_TS_TEXTURE2 18ul
#define D32_T18_TCI_REFLECTION 0x00030000ul

static void d32_t18_stages(D32_OBJECT *device, D32_OBJECT *texture,
                           int generated)
{
    static const float matrix[16] = {
        0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f, 0.45f, 0.45f, 0.0f, 1.0f
    };
    d32_stage_state_fn stage =
        (d32_stage_state_fn)device->vtbl[D3DDEV7_SET_TEXTURE_STAGE_STATE];
    float copy[16];
    DWORD i;

    for (i = 0ul; i < 16ul; ++i) {
        copy[i] = matrix[i];
    }
    stage(device, 0ul, D32_TSS_COLOROP, D32_TOP_SELECTARG1);
    stage(device, 0ul, D32_TSS_COLORARG1, 0ul);         /* DIFFUSE */
    stage(device, 0ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG1);
    stage(device, 0ul, D32_TSS_ALPHAARG1, 0ul);
    stage(device, 1ul, D32_TSS_COLOROP, D32_TOP_SELECTARG1);
    stage(device, 1ul, D32_TSS_COLORARG1, D32_TA_CURRENT);
    stage(device, 1ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG1);
    stage(device, 1ul, D32_TSS_ALPHAARG1, D32_TA_CURRENT);
    ((d32_set_texture_fn)device->vtbl[D3DDEV7_SET_TEXTURE])(device, 2ul,
                                                            texture);
    stage(device, 2ul, D32_TSS_COLOROP,
          generated ? D32_TOP_MODULATE : D32_TOP_SELECTARG1);
    stage(device, 2ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    stage(device, 2ul, D32_TSS_COLORARG2, D32_TA_CURRENT);
    stage(device, 2ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG1);
    stage(device, 2ul, D32_TSS_ALPHAARG1, D32_TA_CURRENT);
    stage(device, 2ul, D32_TSS_MAGFILTER, D32_TFG_POINT);
    stage(device, 2ul, D32_TSS_MINFILTER, D32_TFG_POINT);
    stage(device, 2ul, D32_TSS_TEXCOORDINDEX,
          generated ? D32_T18_TCI_REFLECTION : 0ul);
    stage(device, 2ul, D32_T18_TSS_TEXTURETRANSFORMFLAGS,
          generated ? 2ul : 0ul);
    ((d32_transform7_fn)device->vtbl[D3DDEV7_SET_TRANSFORM])(
        device, D32_T18_TS_TEXTURE2, copy);
    {
        DWORD passes = 0ul;
        HRESULT hr = ((d32_validate7_fn)device->vtbl[38])(device, &passes);

        d32_hx("T18Stage2ValidateHr", (DWORD)hr);
        d32_hx("T18Stage2Passes", passes);
    }
}

/* Scene 6: scene 5's lookup on stage 0 alone, the same reflection through
 * stage 0's matrix - the two-set path's generation, for scene 5's to be
 * read against. */
static void d32_t18_stage0(D32_OBJECT *device, D32_OBJECT *texture)
{
    static const float matrix[16] = {
        0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f, 0.45f, 0.45f, 0.0f, 1.0f
    };
    d32_stage_state_fn stage =
        (d32_stage_state_fn)device->vtbl[D3DDEV7_SET_TEXTURE_STAGE_STATE];
    float copy[16];
    DWORD i;

    for (i = 0ul; i < 16ul; ++i) {
        copy[i] = matrix[i];
    }
    for (i = 1ul; i < 3ul; ++i) {
        stage(device, i, D32_TSS_COLOROP, D32_TOP_DISABLE);
        stage(device, i, D32_TSS_ALPHAOP, D32_TOP_DISABLE);
        ((d32_set_texture_fn)device->vtbl[D3DDEV7_SET_TEXTURE])(device, i, 0);
    }
    ((d32_set_texture_fn)device->vtbl[D3DDEV7_SET_TEXTURE])(device, 0ul,
                                                            texture);
    stage(device, 0ul, D32_TSS_COLOROP, D32_TOP_MODULATE);
    stage(device, 0ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    stage(device, 0ul, D32_TSS_COLORARG2, 0ul);         /* DIFFUSE */
    stage(device, 0ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG1);
    stage(device, 0ul, D32_TSS_ALPHAARG1, 0ul);
    stage(device, 0ul, D32_TSS_MAGFILTER, D32_TFG_POINT);
    stage(device, 0ul, D32_TSS_MINFILTER, D32_TFG_POINT);
    stage(device, 0ul, D32_TSS_TEXCOORDINDEX, D32_T18_TCI_REFLECTION);
    stage(device, 0ul, D32_T18_TSS_TEXTURETRANSFORMFLAGS, 2ul);
    ((d32_transform7_fn)device->vtbl[D3DDEV7_SET_TRANSFORM])(
        device, 16ul, copy);                            /* TEXTURE0 */
}

/* One scene's state and quads on a device. */
static HRESULT d32_t18_scene(D32_OBJECT *device, DWORD scene,
                             D32_OBJECT *texture)
{
    static const float normals[D32_T18_QUADS][3] = {
        { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.6f, -0.8f }, { 0.6f, 0.0f, -0.8f },
        { -0.6f, 0.0f, -0.8f }, { 0.0f, -0.6f, -0.8f }, { 0.48f, 0.6f, -0.64f },
        { -0.48f, -0.6f, -0.64f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f },
        { 0.36f, -0.48f, -0.8f }, { -0.8f, 0.0f, -0.6f }, { 0.0f, 0.8f, -0.6f }
    };
    static const float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f
    };
    static const float corners[6][2] = {
        { -1.0f, -1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f },
        { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f }
    };
    D32_LIT_VERTEX v[D32_T18_QUADS * 6ul];
    D32_MATERIAL7 material;
    D32_LIGHT7 light;
    D32_VIEWPORT7 view;
    float copy[16];
    DWORD q;
    DWORD i;
    float scale = scene == 3ul ? 2.0f : 1.0f;
    HRESULT hr;

    view.dwX = 0ul;
    view.dwY = 0ul;
    view.dwWidth = D32_WIDTH;
    view.dwHeight = D32_HEIGHT;
    view.dvMinZ = 0.0f;
    view.dvMaxZ = 1.0f;
    ((d32_viewport7_fn)device->vtbl[D3DDEV7_SET_VIEWPORT])(device, &view);
    for (i = 0ul; i < 16ul; ++i) {
        copy[i] = identity[i];
    }
    ((d32_transform7_fn)device->vtbl[D3DDEV7_SET_TRANSFORM])(
        device, D32_D3DTS_WORLD, copy);
    ((d32_transform7_fn)device->vtbl[D3DDEV7_SET_TRANSFORM])(
        device, D32_D3DTS_VIEW, copy);
    ((d32_transform7_fn)device->vtbl[D3DDEV7_SET_TRANSFORM])(
        device, D32_D3DTS_PROJECTION, copy);
    d32_render_state7(device, D3DRENDERSTATE_ZENABLE, 0ul);
    d32_render_state7(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_render_state7(device, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_render_state7(device, D32_D3DRENDERSTATE_LIGHTING, 1ul);
    d32_render_state7(device, D32_RS_SPECULARENABLE, scene != 3ul);
    d32_render_state7(device, D32_RS_LOCALVIEWER, scene == 2ul);
    d32_render_state7(device, D32_RS_NORMALIZENORMALS, scene == 3ul);
    d32_render_state7(device, D32_RS_AMBIENT, 0x00202020ul);
    d32_render_state7(device, D32_RS_DIFFUSEMATERIALSOURCE,
                      scene == 3ul ? 1ul : 0ul);
    d32_render_state7(device, D32_RS_AMBIENTMATERIALSOURCE,
                      scene == 3ul ? 1ul : 0ul);
    d32_render_state7(device, D32_RS_FOGENABLE, scene == 3ul);
    d32_render_state7(device, D32_RS_FOGCOLOR, 0x000000fful);
    d32_render_state7(device, D32_RS_FOGVERTEXMODE, scene == 3ul ? 3ul : 0ul);
    d32_render_state7(device, D32_RS_FOGSTART, d32_float_bits(0.0f));
    d32_render_state7(device, D32_RS_FOGEND, d32_float_bits(1.5f));
    ((d32_set_texture_fn)device->vtbl[D3DDEV7_SET_TEXTURE])(device, 0ul, 0);

    d32_zero(&material, sizeof(material));
    d32_set4(material.diffuse, 0.8f, 0.8f, 0.8f, 1.0f);
    d32_set4(material.ambient, 1.0f, 1.0f, 1.0f, 1.0f);
    d32_set4(material.specular, 0.6f, 0.6f, 0.6f, 1.0f);
    material.power = scene == 2ul ? 16.0f : 8.0f;
    ((d32_material7_fn)device->vtbl[D3DDEV7_SET_MATERIAL])(device, &material);

    d32_zero(&light, sizeof(light));
    light.type = 3ul;                       /* directional */
    d32_set4(light.diffuse, 1.0f, 0.5f, 0.25f, 1.0f);
    d32_set4(light.specular, 1.0f, 1.0f, 1.0f, 1.0f);
    d32_set4(light.ambient, 0.1f, 0.1f, 0.1f, 1.0f);
    light.direction[2] = 1.0f;
    if (scene == 3ul) {
        light.direction[0] = 0.3f;
        light.direction[1] = -0.3f;
    }
    light.range = 1000.0f;
    light.attenuation[0] = 1.0f;
    ((d32_light7_fn)device->vtbl[D3DDEV7_SET_LIGHT])(device, 0ul, &light);
    ((d32_light_enable7_fn)device->vtbl[D3DDEV7_LIGHT_ENABLE])(
        device, 0ul, scene != 2ul);
    if (scene == 2ul) {
        light.type = 1ul;                   /* point at the eye */
        d32_set4(light.diffuse, 0.0f, 1.0f, 0.5f, 1.0f);
        light.attenuation[0] = 0.3f;
        light.attenuation[1] = 0.5f;
        light.attenuation[2] = 0.2f;
        light.range = 100.0f;
        ((d32_light7_fn)device->vtbl[D3DDEV7_SET_LIGHT])(device, 1ul, &light);
        light.type = 2ul;                   /* a spot down +z */
        d32_set4(light.diffuse, 1.0f, 1.0f, 0.0f, 1.0f);
        light.position[0] = 0.3f;
        light.position[1] = 0.2f;
        light.attenuation[0] = 1.0f;
        light.attenuation[1] = 0.0f;
        light.attenuation[2] = 0.0f;
        light.theta = 0.6f;
        light.phi = 1.2f;
        light.falloff = 1.0f;
        ((d32_light7_fn)device->vtbl[D3DDEV7_SET_LIGHT])(device, 2ul, &light);
    }
    ((d32_light_enable7_fn)device->vtbl[D3DDEV7_LIGHT_ENABLE])(
        device, 1ul, scene == 2ul);
    ((d32_light_enable7_fn)device->vtbl[D3DDEV7_LIGHT_ENABLE])(
        device, 2ul, scene == 2ul);

    for (q = 0ul; q < D32_T18_QUADS; ++q) {
        float cx = (float)(long)d32_t18_x(q) / 320.0f - 1.0f;
        float cy = 1.0f - (float)(long)d32_t18_y(q) / 240.0f;

        for (i = 0ul; i < 6ul; ++i) {
            D32_LIT_VERTEX *p = &v[q * 6ul + i];

            p->x = cx + corners[i][0] * (8.0f / 320.0f);
            p->y = cy + corners[i][1] * (8.0f / 240.0f);
            p->z = 0.5f;
            p->nx = normals[q][0] * scale;
            p->ny = normals[q][1] * scale;
            p->nz = normals[q][2] * scale;
            p->color = 0xff000000ul | ((q * 0x15ul & 0xfful) << 16) |
                       ((0xfful - q * 0x11ul) << 8) | (0x40ul + q * 0x0cul);
        }
    }
    if (scene == 4ul || scene == 6ul) {
        d32_t18_stages(device, texture, scene == 6ul);
    } else if (scene == 5ul) {
        d32_t18_stage0(device, texture);
    }
    hr = ((d32_scene_fn)device->vtbl[D3DDEV7_BEGIN_SCENE])(device);
    if (hr == 0) {
        /* The same 28-byte vertices for both formats: without DIFFUSE the
         * colour is past the stride's end, so they are drawn as two
         * formats of two strides. */
        if (scene >= 4ul) {
            /* Position, normal and one set: quad q at the centre of
             * quadrant q % 4, for scene 4's stage 2 to read as it is. */
            static float set[D32_T18_QUADS * 6ul * 8ul];

            for (i = 0ul; i < D32_T18_QUADS * 6ul; ++i) {
                DWORD k = (i / 6ul) % 4ul;

                set[i * 8ul] = v[i].x;
                set[i * 8ul + 1ul] = v[i].y;
                set[i * 8ul + 2ul] = v[i].z;
                set[i * 8ul + 3ul] = v[i].nx;
                set[i * 8ul + 4ul] = v[i].ny;
                set[i * 8ul + 5ul] = v[i].nz;
                set[i * 8ul + 6ul] = (k & 1ul) != 0ul ? 0.75f : 0.25f;
                set[i * 8ul + 7ul] = (k & 2ul) != 0ul ? 0.75f : 0.25f;
            }
            hr = ((d32_draw7_fn)device->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
                device, D3DPT_TRIANGLELIST, 0x112ul, set,
                D32_T18_QUADS * 6ul, 0ul);
        } else if (scene == 3ul) {
            hr = ((d32_draw7_fn)device->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
                device, D3DPT_TRIANGLELIST, D32_FVF_XYZ_NORMAL_DIFFUSE, v,
                D32_T18_QUADS * 6ul, 0ul);
        } else {
            static float plain[D32_T18_QUADS * 6ul * 6ul];

            for (i = 0ul; i < D32_T18_QUADS * 6ul; ++i) {
                plain[i * 6ul] = v[i].x;
                plain[i * 6ul + 1ul] = v[i].y;
                plain[i * 6ul + 2ul] = v[i].z;
                plain[i * 6ul + 3ul] = v[i].nx;
                plain[i * 6ul + 4ul] = v[i].ny;
                plain[i * 6ul + 5ul] = v[i].nz;
            }
            hr = ((d32_draw7_fn)device->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
                device, D3DPT_TRIANGLELIST, D32_FVF_XYZ_NORMAL, plain,
                D32_T18_QUADS * 6ul, 0ul);
        }
        ((d32_scene_fn)device->vtbl[D3DDEV7_END_SCENE])(device);
    }
    return hr;
}

static DWORD d32_t18_channel_difference(DWORD a, DWORD b)
{
    DWORD worst = 0ul;
    DWORD k;

    for (k = 0ul; k < 3ul; ++k) {
        DWORD d = d32_difference(d32_channel(a, d32_masks[k]),
                                 d32_channel(b, d32_masks[k]));

        if (d > worst) {
            worst = d;
        }
    }
    return worst;
}

static DWORD d32_tnl(void)
{
    static const char *const names[7] = { "", "Dir", "Pos", "ColourFog",
                                          "Stage2", "Stage0Gen",
                                          "Stage2Gen" };
    D32_OBJECT *texture = 0;
    DWORD stage0[D32_T18_QUADS];
    D32_OBJECT *ddraw7 = 0;
    D32_OBJECT *d3d7 = 0;
    D32_OBJECT *target[2] = { 0, 0 };
    D32_OBJECT *device[2] = { 0, 0 };
    DWORD desc2[D32_DESC2_DWORDS];
    DWORD pixels[2][D32_T18_QUADS];
    d32_create_ex_fn create_ex;
    DWORD caps[64];
    DWORD failures = 0ul;
    DWORD worst = 0ul;
    DWORD scene;
    DWORD d;
    DWORD q;
    HRESULT hr;
    char key[32];
    char value[64];

    d32_line("Stage", "10h-t18-tnl");
    create_ex = (d32_create_ex_fn)GetProcAddress(
        GetModuleHandleA("DDRAW.DLL"), "DirectDrawCreateEx");
    hr = create_ex != 0 ? create_ex(0, (void **)&ddraw7, &d32_iid_ddraw7, 0)
                        : (HRESULT)0x80004002ul;
    if (hr == 0) {
        hr = ((d32_cooperate_fn)ddraw7->vtbl[DD7_SET_COOPERATIVE_LEVEL])(
            ddraw7, 0, D32_DDSCL_NORMAL);
    }
    if (hr == 0) {
        hr = ((d32_query_fn)ddraw7->vtbl[COM_QUERY_INTERFACE])(
            ddraw7, &d32_iid_d3d7, (void **)&d3d7);
    }
    if (hr != 0) {
        d32_line("T18Result", "SKIPPED-NO-D3D7");
        goto release;
    }
    for (d = 0ul; d < 2ul; ++d) {
        d32_zero(desc2, sizeof(desc2));
        desc2[0] = sizeof(desc2);
        desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        desc2[2] = D32_HEIGHT;
        desc2[3] = D32_WIDTH;
        desc2[D32_DESC2_CAPS] = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                                DDSCAPS_VIDEOMEMORY;
        hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
            ddraw7, desc2, &target[d], 0);
        if (hr == 0) {
            hr = ((d32_create_device7_fn)d3d7->vtbl[D3D7_CREATE_DEVICE])(
                d3d7, d == 0ul ? &d32_iid_d3d_hal : &d32_iid_d3d_tnl_hal,
                target[d], &device[d]);
        }
        d32_hx(d == 0ul ? "T18HalDeviceHr" : "T18TnlDeviceHr", (DWORD)hr);
        if (hr != 0 || device[d] == 0) {
            d32_line("T18Result", d == 0ul ? "NO-HAL-DEVICE" : "NO-TNL-DEVICE");
            if (d == 0ul) {
                ++failures;
            }
            goto release;
        }
    }
    d32_zero(caps, sizeof(caps));
    ((d32_caps7_fn)device[1]->vtbl[D3DDEV7_GET_CAPS])(device[1], caps);
    d32_hx("T18TnlDevCaps", caps[0]);

    /* Scene 4's texture: T6's quadrants, in video memory. */
    texture = d32_texture7(ddraw7, 0);
    d32_hx("T18TextureMade", texture != 0 ? 1ul : 0ul);
    for (scene = 1ul; scene <= (texture != 0 ? 6ul : 3ul); ++scene) {
        for (d = 0ul; d < 2ul; ++d) {
            ((d32_clear7_fn)device[d]->vtbl[D3DDEV7_CLEAR])(
                device[d], 0ul, 0, D32_D3DCLEAR_TARGET, 0xff000000ul, 1.0f,
                0ul);
            hr = d32_t18_scene(device[d], scene, texture);
            wsprintfA(key, "T18%s%sHr", names[scene],
                      d == 0ul ? "Hal" : "Tnl");
            d32_hx(key, (DWORD)hr);
            d32_zero(desc2, sizeof(desc2));
            desc2[0] = sizeof(desc2);
            hr = ((d32_lock7_fn)target[d]->vtbl[DDS_LOCK])(
                target[d], 0, desc2, DDLOCK_WAIT, 0);
            if (hr != 0 || desc2[9] == 0ul) {
                d32_hx("T18LockHr", (DWORD)hr);
                ++failures;
                goto release;
            }
            {
                D32_SURFACE_DESC desc;

                d32_zero(&desc, sizeof(desc));
                desc.lPitch = (LONG)desc2[4];
                desc.lpSurface = (void *)desc2[9];
                for (q = 0ul; q < D32_T18_QUADS; ++q) {
                    pixels[d][q] = d32_pixel(&desc, d32_t18_x(q),
                                             d32_t18_y(q));
                }
            }
            ((d32_unlock7_fn)target[d]->vtbl[DDS_UNLOCK])(target[d], 0);
        }
        /*
         * Scene 6's reference is scene 5's: the same lookup on stage 0.
         * The runtime's own vertex processing moves a set generated for
         * stage 2 to its output set 1 and draws it without stage 2's
         * matrix (the M4800, 2026-12-19), so the HAL device is no
         * reference for it there; on stage 0 it is.
         */
        for (q = 0ul; q < D32_T18_QUADS; ++q) {
            if (scene == 5ul) {
                stage0[q] = pixels[0][q];
            } else if (scene == 6ul) {
                pixels[0][q] = stage0[q];
            }
        }
        for (q = 0ul; q < D32_T18_QUADS; ++q) {
            DWORD diff = d32_t18_channel_difference(pixels[0][q],
                                                    pixels[1][q]);

            if (diff > worst) {
                worst = diff;
            }
            wsprintfA(key, "T18%s%lu", names[scene], q);
            wsprintfA(value, "tnl %06lX hal %06lX diff %lu %s",
                      pixels[1][q], pixels[0][q], diff,
                      diff <= D32_T18_TOLERANCE ? "ok" : "off");
            d32_line(key, value);
            if (diff > D32_T18_TOLERANCE) {
                ++failures;
            }
        }
    }
    d32_hx("T18WorstChannel", worst);
    d32_line("T18Result", failures == 0ul ? "PASS" : "FAIL");

release:
    for (d = 0ul; d < 2ul; ++d) {
        if (device[d] != 0) {
            ((d32_set_texture_fn)device[d]->vtbl[D3DDEV7_SET_TEXTURE])(
                device[d], 2ul, 0);
            ((d32_release_fn)device[d]->vtbl[COM_RELEASE])(device[d]);
        }
        if (target[d] != 0) {
            ((d32_release_fn)target[d]->vtbl[COM_RELEASE])(target[d]);
        }
    }
    if (texture != 0) {
        ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
    }
    if (d3d7 != 0) {
        ((d32_release_fn)d3d7->vtbl[COM_RELEASE])(d3d7);
    }
    if (ddraw7 != 0) {
        ((d32_release_fn)ddraw7->vtbl[COM_RELEASE])(ddraw7);
    }
    return failures;
}

/*
 * T25: D3DSHADE_FLAT where a triangle's vertices differ in colour, which
 * T1, T4 and T14 cannot see. One quad to a shape, its corners red, green,
 * blue and yellow, on the HAL device and the T&L one (which skips when
 * there is none). Direct3D gives a list's triangle its first vertex's
 * colour, a strip's triangle i vertex i's and a fan's vertex i + 1's.
 * Each triangle is read near its own first corner and near another, so a
 * Gouraud blend misses at both. Untransformed vertices under identity
 * matrices, lighting off, no cull. Direct3D's own RGB software device
 * draws the same into system memory first, recorded and not judged: it is
 * the reference for which vertex a strip or fan takes.
 */
static const GUID d32_iid_d3d_rgb = {
    0xa4665c60ul, 0x2673, 0x11cf,
    { 0xa3, 0x1a, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56 }
};

#define D32_T25_DEVICES 3ul
#define D32_T25_SHAPES 6ul
#define D32_T25_HALF 32ul
#define D32_T25_TOLERANCE 12ul

typedef struct d32_t25_shape {
    const char *name;
    DWORD type;
    DWORD indexed;
    DWORD fan;          /* corners round the quad, not in two rows */
    DWORD want[2];      /* the corner each triangle takes its colour from */
} D32_T25_SHAPE;

static const D32_T25_SHAPE d32_t25_shapes[D32_T25_SHAPES] = {
    { "List", D3DPT_TRIANGLELIST, 0ul, 0ul, { 0ul, 3ul } },
    { "IndexedList", D3DPT_TRIANGLELIST, 1ul, 0ul, { 0ul, 3ul } },
    { "Strip", D3DPT_TRIANGLESTRIP, 0ul, 0ul, { 0ul, 1ul } },
    { "IndexedStrip", D3DPT_TRIANGLESTRIP, 1ul, 0ul, { 0ul, 1ul } },
    { "Fan", D3DPT_TRIANGLEFAN, 0ul, 1ul, { 1ul, 2ul } },
    { "IndexedFan", D3DPT_TRIANGLEFAN, 1ul, 1ul, { 1ul, 2ul } }
};

static const DWORD d32_t25_colours[4] = {
    0xffdc2828ul, 0xff28c828ul, 0xff2828dcul, 0xffc8c828ul
};

static DWORD d32_t25_x(DWORD shape)
{
    return 70ul + 100ul * shape;
}

static HRESULT d32_t25_draw(D32_OBJECT *device)
{
    static const WORD order[6] = { 0u, 1u, 2u, 3u, 2u, 1u };
    static const WORD plain[4] = { 0u, 1u, 2u, 3u };
    float identity[16];
    D32_XYZ_DIFFUSE corner[4];
    D32_XYZ_DIFFUSE list[6];
    WORD words[6];
    D32_VIEWPORT7 view;
    DWORD shape;
    DWORD i;
    HRESULT hr;
    HRESULT worst = 0;

    view.dwX = 0ul;
    view.dwY = 0ul;
    view.dwWidth = D32_WIDTH;
    view.dwHeight = D32_HEIGHT;
    view.dvMinZ = 0.0f;
    view.dvMaxZ = 1.0f;
    ((d32_viewport7_fn)device->vtbl[D3DDEV7_SET_VIEWPORT])(device, &view);
    for (i = 0ul; i < 16ul; ++i) {
        identity[i] = i % 5ul == 0ul ? 1.0f : 0.0f;
    }
    for (i = D32_D3DTS_WORLD; i <= D32_D3DTS_PROJECTION; ++i) {
        ((d32_transform7_fn)device->vtbl[D3DDEV7_SET_TRANSFORM])(device, i,
                                                                identity);
    }
    d32_render_state7(device, D3DRENDERSTATE_ZENABLE, 0ul);
    d32_render_state7(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_render_state7(device, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_render_state7(device, D3DRENDERSTATE_SHADEMODE, D3DSHADE_FLAT);
    d32_render_state7(device, D32_D3DRENDERSTATE_LIGHTING, 0ul);
    d32_render_state7(device, D32_RS_FOGENABLE, 0ul);
    d32_render_state7(device, D32_RS_SPECULARENABLE, 0ul);
    ((d32_set_texture_fn)device->vtbl[D3DDEV7_SET_TEXTURE])(device, 0ul, 0);

    hr = ((d32_scene_fn)device->vtbl[D3DDEV7_BEGIN_SCENE])(device);
    if (hr != 0) {
        return hr;
    }
    for (shape = 0ul; shape < D32_T25_SHAPES; ++shape) {
        const D32_T25_SHAPE *s = &d32_t25_shapes[shape];
        int is_list = s->type == D3DPT_TRIANGLELIST;

        /* Corners 0 top left, 1 top right, then 2 bottom left and 3 bottom
         * right, or for a fan the other way about. */
        for (i = 0ul; i < 4ul; ++i) {
            int right = s->fan != 0ul ? i == 1ul || i == 2ul
                                      : (i & 1ul) != 0ul;
            long x = (long)d32_t25_x(shape) +
                     (right ? (long)D32_T25_HALF : -(long)D32_T25_HALF);
            long y = 240l + (i >= 2ul ? (long)D32_T25_HALF
                                      : -(long)D32_T25_HALF);

            corner[i].x = (float)x / 320.0f - 1.0f;
            corner[i].y = 1.0f - (float)y / 240.0f;
            corner[i].z = 0.5f;
            corner[i].color = d32_t25_colours[i];
        }
        for (i = 0ul; i < 6ul; ++i) {
            list[i] = corner[order[i]];
            words[i] = is_list ? order[i] : plain[i & 3ul];
        }
        if (s->indexed != 0ul) {
            hr = ((d32_draw_indexed7_fn)
                      device->vtbl[D3DDEV7_DRAW_INDEXED_PRIMITIVE])(
                device, s->type, D32_FVF_XYZ_DIFFUSE, corner, 4ul, words,
                is_list ? 6ul : 4ul, 0ul);
        } else {
            hr = ((d32_draw7_fn)device->vtbl[D3DDEV7_DRAW_PRIMITIVE])(
                device, s->type, D32_FVF_XYZ_DIFFUSE,
                is_list ? list : corner, is_list ? 6ul : 4ul, 0ul);
        }
        if (hr != 0) {
            worst = hr;
        }
    }
    ((d32_scene_fn)device->vtbl[D3DDEV7_END_SCENE])(device);
    return worst;
}

/* The pixels of one shape's two triangles; the count that miss. */
static DWORD d32_t25_judge(const D32_SURFACE_DESC *desc, DWORD shape,
                           const char *device_name)
{
    /* Two points inside each triangle, in eighths of the quad, x and y:
     * for two rows (cut from bottom left to top right) and for the fan
     * (cut from top left to bottom right). */
    static const BYTE points[2][2][2][2] = {
        { { { 1u, 1u }, { 5u, 1u } }, { { 7u, 7u }, { 3u, 7u } } },
        { { { 7u, 1u }, { 3u, 1u } }, { { 1u, 7u }, { 5u, 7u } } }
    };
    const D32_T25_SHAPE *s = &d32_t25_shapes[shape];
    DWORD failures = 0ul;
    DWORD t;
    DWORD p;
    char key[48];
    char value[64];

    for (t = 0ul; t < 2ul; ++t) {
        DWORD want = d32_t25_colours[s->want[t]] & 0x00fffffful;
        DWORD got[2];
        DWORD off = 0ul;

        for (p = 0ul; p < 2ul; ++p) {
            const BYTE *at = points[s->fan][t][p];
            DWORD x = d32_t25_x(shape) - D32_T25_HALF +
                      (DWORD)at[0] * (D32_T25_HALF / 4ul);
            DWORD y = 240ul - D32_T25_HALF +
                      (DWORD)at[1] * (D32_T25_HALF / 4ul);
            DWORD k;

            got[p] = d32_pixel(desc, x, y);
            for (k = 0ul; k < 3ul; ++k) {
                if (d32_difference(d32_channel(got[p], d32_masks[k]),
                                   (want >> (16ul - 8ul * k)) & 0xfful) >
                    D32_T25_TOLERANCE) {
                    off = 1ul;
                }
            }
        }
        wsprintfA(key, "T25%s%s%lu", device_name, s->name, t);
        wsprintfA(value, "want %06lX raw %06lX %06lX %s", want, got[0],
                  got[1], off == 0ul ? "ok" : "off");
        d32_line(key, value);
        failures += off;
    }
    return failures;
}

static DWORD d32_flat(void)
{
    D32_OBJECT *ddraw7 = 0;
    D32_OBJECT *d3d7 = 0;
    DWORD desc2[D32_DESC2_DWORDS];
    d32_create_ex_fn create_ex;
    DWORD failures = 0ul;
    DWORD d;
    DWORD shape;
    HRESULT hr;

    d32_line("Stage", "10i-t25-flat");
    create_ex = (d32_create_ex_fn)GetProcAddress(
        GetModuleHandleA("DDRAW.DLL"), "DirectDrawCreateEx");
    hr = create_ex != 0 ? create_ex(0, (void **)&ddraw7, &d32_iid_ddraw7, 0)
                        : (HRESULT)0x80004002ul;
    if (hr == 0) {
        hr = ((d32_cooperate_fn)ddraw7->vtbl[DD7_SET_COOPERATIVE_LEVEL])(
            ddraw7, 0, D32_DDSCL_NORMAL);
    }
    if (hr == 0) {
        hr = ((d32_query_fn)ddraw7->vtbl[COM_QUERY_INTERFACE])(
            ddraw7, &d32_iid_d3d7, (void **)&d3d7);
    }
    if (hr != 0) {
        d32_line("T25Result", "SKIPPED-NO-D3D7");
        goto release;
    }
    for (d = 0ul; d < D32_T25_DEVICES; ++d) {
        static const char *const names[D32_T25_DEVICES] = {
            "Rgb", "Hal", "Tnl"
        };
        const GUID *guid = d == 0ul ? &d32_iid_d3d_rgb
                         : d == 1ul ? &d32_iid_d3d_hal
                                    : &d32_iid_d3d_tnl_hal;
        char key[32];
        D32_OBJECT *target = 0;
        D32_OBJECT *device = 0;

        d32_zero(desc2, sizeof(desc2));
        desc2[0] = sizeof(desc2);
        desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        desc2[2] = D32_HEIGHT;
        desc2[3] = D32_WIDTH;
        desc2[D32_DESC2_CAPS] = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                                (d == 0ul ? D32_DDSCAPS_SYSTEMMEMORY
                                          : DDSCAPS_VIDEOMEMORY);
        hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
            ddraw7, desc2, &target, 0);
        if (hr == 0) {
            hr = ((d32_create_device7_fn)d3d7->vtbl[D3D7_CREATE_DEVICE])(
                d3d7, guid, target, &device);
        }
        wsprintfA(key, "T25%sDeviceHr", names[d]);
        d32_hx(key, (DWORD)hr);
        if (hr == 0 && device != 0) {
            ((d32_clear7_fn)device->vtbl[D3DDEV7_CLEAR])(
                device, 0ul, 0, D32_D3DCLEAR_TARGET, 0xff000000ul, 1.0f, 0ul);
            wsprintfA(key, "T25%sDrawHr", names[d]);
            d32_hx(key, (DWORD)d32_t25_draw(device));
            d32_zero(desc2, sizeof(desc2));
            desc2[0] = sizeof(desc2);
            hr = ((d32_lock7_fn)target->vtbl[DDS_LOCK])(target, 0, desc2,
                                                       DDLOCK_WAIT, 0);
            if (hr == 0 && desc2[9] != 0ul) {
                D32_SURFACE_DESC desc;

                d32_zero(&desc, sizeof(desc));
                desc.lPitch = (LONG)desc2[4];
                desc.lpSurface = (void *)desc2[9];
                for (shape = 0ul; shape < D32_T25_SHAPES; ++shape) {
                    DWORD off = d32_t25_judge(&desc, shape, names[d]);

                    failures += d != 0ul ? off : 0ul;
                }
                ((d32_unlock7_fn)target->vtbl[DDS_UNLOCK])(target, 0);
            } else {
                d32_hx("T25LockHr", (DWORD)hr);
                ++failures;
            }
        } else if (d == 1ul) {
            ++failures;
        }
        if (device != 0) {
            ((d32_release_fn)device->vtbl[COM_RELEASE])(device);
        }
        if (target != 0) {
            ((d32_release_fn)target->vtbl[COM_RELEASE])(target);
        }
    }
    d32_line("T25Result", failures == 0ul ? "PASS" : "FAIL");

release:
    if (d3d7 != 0) {
        ((d32_release_fn)d3d7->vtbl[COM_RELEASE])(d3d7);
    }
    if (ddraw7 != 0) {
        ((d32_release_fn)ddraw7->vtbl[COM_RELEASE])(ddraw7);
    }
    return failures;
}

/*
 * T26, alpha kept in a target (docs\plans\nvidia-ga102-dx8-dx9.md, slice
 * 4): a DirectX 7 device on an A8R8G8B8 off-screen target with T24's D24S8
 * Z surface, cleared to 40FF0000h, then in T24's regions:
 *   a. an opaque green quad blended DESTALPHA and INVDESTALPHA: a quarter
 *      green, three quarters red, and the alpha blended the same way,
 *      1 x 1/4 + 1/4 x 3/4 = 70h;
 *   b. a blue quad of alpha 80h without blending: 800000FFh kept whole;
 *   c. ZENABLE FALSE and the stencil on: REPLACE ref 1 over the inner
 *      square, then EQUAL ref 1 white over the region: white inside, the
 *      clear around it. The stencil tests without the depth test.
 * Skipped where no such target or Z surface is made, or the HAL device
 * does not report DESTALPHA.
 */
#define D32_T26_SRC_BLEND_CAPS_DWORD 19
#define D32_T26_CAPS_DESTALPHA 0x00000040ul
#define D32_T26_BLEND_DESTALPHA 7ul
#define D32_T26_BLEND_INVDESTALPHA 8ul
#define D32_T26_TOLERANCE 2ul

/* All four bytes of one pixel, which is A8R8G8B8 whatever the desktop. */
static DWORD d32_t26_judge(const DWORD *desc2, DWORD x, DWORD y,
                           const char *name, DWORD want)
{
    DWORD got = ((const DWORD *)((const BYTE *)desc2[9] +
                                 y * desc2[4]))[x];
    DWORD off = 0ul;
    DWORD shift;
    char key[40];
    char value[64];

    for (shift = 0ul; shift < 32ul; shift += 8ul) {
        if (d32_difference((got >> shift) & 0xfful, (want >> shift) & 0xfful) >
            D32_T26_TOLERANCE) {
            off = 1ul;
        }
    }
    wsprintfA(key, "T26%s", name);
    wsprintfA(value, "want %08lX got %08lX %s", want, got,
              off == 0ul ? "ok" : "off");
    d32_line(key, value);
    return off;
}

static DWORD d32_alpha_target(void)
{
    D32_OBJECT *ddraw7 = 0;
    D32_OBJECT *d3d7 = 0;
    D32_OBJECT *back7 = 0;
    D32_OBJECT *z7 = 0;
    D32_OBJECT *device7 = 0;
    DWORD desc2[D32_DESC2_DWORDS];
    d32_create_ex_fn create_ex;
    D32_VIEWPORT7 view;
    DWORD caps[64];
    DWORD failures = 0ul;
    DWORD top = (DWORD)D32_T24_TOP;
    float inner = D32_T24_SIZE - 2.0f * D32_T24_INSET;
    HRESULT hr;

    d32_line("Stage", "10j-t26-alpha-target");
    create_ex = (d32_create_ex_fn)GetProcAddress(
        GetModuleHandleA("DDRAW.DLL"), "DirectDrawCreateEx");
    hr = create_ex != 0 ? create_ex(0, (void **)&ddraw7, &d32_iid_ddraw7, 0)
                        : (HRESULT)0x80004002ul;
    if (hr == 0) {
        hr = ((d32_cooperate_fn)ddraw7->vtbl[DD7_SET_COOPERATIVE_LEVEL])(
            ddraw7, 0, D32_DDSCL_NORMAL);
    }
    if (hr == 0) {
        hr = ((d32_query_fn)ddraw7->vtbl[COM_QUERY_INTERFACE])(
            ddraw7, &d32_iid_d3d7, (void **)&d3d7);
    }
    if (hr != 0) {
        d32_line("T26Result", "SKIPPED-NO-D3D7");
        goto release;
    }

    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc2[2] = D32_HEIGHT;
    desc2[3] = D32_WIDTH;
    desc2[D32_DESC2_FORMAT] = 32ul;
    desc2[D32_DESC2_FORMAT + 1] = DDPF_RGB | DDPF_ALPHAPIXELS;
    desc2[D32_DESC2_FORMAT + 3] = 32ul;
    desc2[D32_DESC2_FORMAT + 4] = 0x00ff0000ul;
    desc2[D32_DESC2_FORMAT + 5] = 0x0000ff00ul;
    desc2[D32_DESC2_FORMAT + 6] = 0x000000fful;
    desc2[D32_DESC2_FORMAT + 7] = 0xff000000ul;
    desc2[D32_DESC2_CAPS] = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                            DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
        ddraw7, desc2, &back7, 0);
    d32_hx("T26TargetHr", (DWORD)hr);
    if (hr != 0) {
        d32_line("T26Result", "SKIPPED-NO-TARGET");
        goto release;
    }
    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    desc2[1] = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc2[2] = D32_HEIGHT;
    desc2[3] = D32_WIDTH;
    desc2[D32_DESC2_FORMAT] = 32ul;
    desc2[D32_DESC2_FORMAT + 1] = D32_DDPF_ZBUFFER | D32_DDPF_STENCILBUFFER;
    desc2[D32_DESC2_FORMAT + 3] = 32ul;
    desc2[D32_DESC2_FORMAT + 4] = 8ul;
    desc2[D32_DESC2_FORMAT + 5] = 0x00fffffful;
    desc2[D32_DESC2_FORMAT + 6] = 0xff000000ul;
    desc2[D32_DESC2_CAPS] = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface7_fn)ddraw7->vtbl[DD7_CREATE_SURFACE])(
        ddraw7, desc2, &z7, 0);
    d32_hx("T26ZCreateHr", (DWORD)hr);
    if (hr != 0) {
        d32_line("T26Result", "SKIPPED-NO-D24S8");
        goto release;
    }
    hr = ((d32_attach_fn)back7->vtbl[DD7_ADD_ATTACHED_SURFACE])(back7, z7);
    if (hr == 0) {
        hr = ((d32_create_device7_fn)d3d7->vtbl[D3D7_CREATE_DEVICE])(
            d3d7, &d32_iid_d3d_hal, back7, &device7);
    }
    d32_hx("T26CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device7 == 0) {
        d32_line("T26Result", "NO-DEVICE7");
        ++failures;
        goto release;
    }
    d32_zero(caps, sizeof(caps));
    (void)((d32_caps7_fn)device7->vtbl[D3DDEV7_GET_CAPS])(device7, caps);
    d32_hx("T26SrcBlendCaps", caps[D32_T26_SRC_BLEND_CAPS_DWORD]);
    if ((caps[D32_T26_SRC_BLEND_CAPS_DWORD] & D32_T26_CAPS_DESTALPHA) ==
        0ul) {
        d32_line("T26Result", "SKIPPED-NO-DESTALPHA");
        goto release;
    }

    view.dwX = 0ul;
    view.dwY = 0ul;
    view.dwWidth = D32_WIDTH;
    view.dwHeight = D32_HEIGHT;
    view.dvMinZ = 0.0f;
    view.dvMaxZ = 1.0f;
    ((d32_viewport7_fn)device7->vtbl[D3DDEV7_SET_VIEWPORT])(device7, &view);
    d32_render_state7(device7, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_render_state7(device7, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_render_state7(device7, D32_D3DRENDERSTATE_LIGHTING, 0ul);
    d32_render_state7(device7, D3DRENDERSTATE_ZENABLE, 0ul);
    hr = ((d32_clear7_fn)device7->vtbl[D3DDEV7_CLEAR])(
        device7, 0ul, 0,
        D32_D3DCLEAR_TARGET | D32_D3DCLEAR_ZBUFFER | D32_D3DCLEAR_STENCIL,
        0x40ff0000ul, 1.0f, 0ul);
    d32_hx("T26ClearHr", (DWORD)hr);

    /* a. */
    d32_render_state7(device7, D3DRENDERSTATE_SRCBLEND,
                      D32_T26_BLEND_DESTALPHA);
    d32_render_state7(device7, D3DRENDERSTATE_DESTBLEND,
                      D32_T26_BLEND_INVDESTALPHA);
    d32_render_state7(device7, D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
    (void)d32_t24_draw(device7, 16.0f + D32_T24_INSET,
                       D32_T24_TOP + D32_T24_INSET, inner, 0.5f,
                       0xff00ff00ul);
    d32_render_state7(device7, D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);

    /* b. */
    (void)d32_t24_draw(device7, 80.0f + D32_T24_INSET,
                       D32_T24_TOP + D32_T24_INSET, inner, 0.5f,
                       0x800000fful);

    /* c. */
    d32_t24_stencil(device7, D32_T24_CMP_ALWAYS, 1ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_REPLACE, 0xfffffffful);
    (void)d32_t24_draw(device7, 144.0f + D32_T24_INSET,
                       D32_T24_TOP + D32_T24_INSET, inner, 0.5f,
                       0xff404040ul);
    d32_t24_stencil(device7, D32_T24_CMP_EQUAL, 1ul, D32_STENCILOP_KEEP,
                    D32_STENCILOP_KEEP, 0xfffffffful);
    (void)d32_t24_draw(device7, 144.0f, D32_T24_TOP, D32_T24_SIZE, 0.5f,
                       0xfffffffful);
    d32_render_state7(device7, D32_RS_STENCILENABLE, 0ul);

    d32_zero(desc2, sizeof(desc2));
    desc2[0] = sizeof(desc2);
    hr = ((d32_lock7_fn)back7->vtbl[DDS_LOCK])(back7, 0, desc2, DDLOCK_WAIT,
                                               0);
    d32_hx("T26LockHr", (DWORD)hr);
    if (hr != 0 || desc2[9] == 0ul) {
        ++failures;
        goto release;
    }
    failures += d32_t26_judge(desc2, 16ul + 6ul, top + 6ul, "Clear",
                              0x40ff0000ul);
    failures += d32_t26_judge(desc2, 16ul + 24ul, top + 24ul, "Blend",
                              0x70bf4000ul);
    failures += d32_t26_judge(desc2, 80ul + 24ul, top + 24ul, "Write",
                              0x800000fful);
    failures += d32_t26_judge(desc2, 144ul + 24ul, top + 24ul,
                              "StencilInside", 0xfffffffful);
    failures += d32_t26_judge(desc2, 144ul + 6ul, top + 6ul,
                              "StencilOutside", 0x40ff0000ul);
    ((d32_unlock7_fn)back7->vtbl[DDS_UNLOCK])(back7, 0);
    d32_line("T26Result", failures == 0ul ? "PASS" : "FAIL");

release:
    if (device7 != 0) {
        ((d32_release_fn)device7->vtbl[COM_RELEASE])(device7);
    }
    if (z7 != 0) {
        ((d32_release_fn)z7->vtbl[COM_RELEASE])(z7);
    }
    if (back7 != 0) {
        ((d32_release_fn)back7->vtbl[COM_RELEASE])(back7);
    }
    if (d3d7 != 0) {
        ((d32_release_fn)d3d7->vtbl[COM_RELEASE])(d3d7);
    }
    if (ddraw7 != 0) {
        ((d32_release_fn)ddraw7->vtbl[COM_RELEASE])(ddraw7);
    }
    return failures;
}

/*
 * T17, recorded and not judged: whether the Direct3D 8 and 9 runtimes see
 * a hardware device on this driver at this DDI level (the plan's step 5
 * asks it of DDI 7). Each runtime is loaded, made (SDK versions 220 and
 * 32) and asked for the HAL device's caps on adapter 0; the answer and
 * DevCaps (the eighth DWORD of D3DCAPS8 and D3DCAPS9) are written.
 * IDirect3D8::GetDeviceCaps is slot 13; IDirect3D9 inserts
 * CheckDeviceFormatConversion before it, slot 14.
 */
#define D32_D3DDEVTYPE_HAL 1ul

typedef void *(WINAPI *d32_create_d3dx_fn)(UINT);
typedef HRESULT (WINAPI *d32_device_caps_fn)(D32_OBJECT *, UINT, DWORD,
                                             DWORD *);

static void d32_d3dx_caps(const char *dll, const char *entry, UINT sdk,
                          DWORD slot, const char *prefix, DWORD fields)
{
    static DWORD caps[512];
    HMODULE module = LoadLibraryA(dll);
    d32_create_d3dx_fn create = module != 0
        ? (d32_create_d3dx_fn)GetProcAddress(module, entry) : 0;
    D32_OBJECT *d3d = create != 0 ? (D32_OBJECT *)create(sdk) : 0;
    HRESULT hr;
    char key[48];
    DWORD index;

    wsprintfA(key, "%sCreated", prefix);
    d32_hx(key, d3d != 0);
    if (d3d == 0) {
        return;
    }
    d32_zero(caps, sizeof(caps));
    hr = ((d32_device_caps_fn)d3d->vtbl[slot])(d3d, 0u, D32_D3DDEVTYPE_HAL,
                                              caps);
    wsprintfA(key, "%sHalCapsHr", prefix);
    d32_hx(key, (DWORD)hr);
    wsprintfA(key, "%sHalDevCaps", prefix);
    d32_hx(key, caps[7]);
    /* DDI 8 (docs\plans\haswell-ddi8-pixel-shaders.md): what the runtime
     * made of the driver's D3DCAPS8, or of its DDI 7 answers when it did
     * not ask. D3DCAPS9 has D3DCAPS8's order this far; the DWORD indices
     * are the fields' places in d3d8caps.h. */
    wsprintfA(key, "%sHalRasterCaps", prefix);
    d32_hx(key, caps[9]);
    wsprintfA(key, "%sHalTextureFilterCaps", prefix);
    d32_hx(key, caps[16]);
    wsprintfA(key, "%sHalMaxPrimitiveCount", prefix);
    d32_hx(key, caps[45]);
    wsprintfA(key, "%sHalMaxVertexIndex", prefix);
    d32_hx(key, caps[46]);
    wsprintfA(key, "%sHalMaxStreams", prefix);
    d32_hx(key, caps[47]);
    wsprintfA(key, "%sHalVertexShaderVersion", prefix);
    d32_hx(key, caps[49]);
    wsprintfA(key, "%sHalPixelShaderVersion", prefix);
    d32_hx(key, caps[51]);
    /* All 53 D3DCAPS8 fields, so the caps the runtime builds at DDI 7
     * can be compared with the driver's D3DCAPS8 at DDI 8 field by field;
     * for D3DCAPS9 all 76, its DirectX 9 tail at 53-75 (DDI 9 step 1,
     * docs\specifications\ddi9-on-win9x.md section 3). */
    for (index = 0ul; index < fields; ++index) {
        wsprintfA(key, "%sCaps%02lu", prefix, index);
        d32_hx(key, caps[index]);
    }
    ((d32_release_fn)d3d->vtbl[COM_RELEASE])(d3d);
}

static void d32_d3d89(void)
{
    d32_line("Stage", "10h-t17-d3d8-d3d9");
    d32_d3dx_caps("D3D8.DLL", "Direct3DCreate8", 220u, 13ul, "T17D3D8",
                  53ul);
    d32_d3dx_caps("D3D9.DLL", "Direct3DCreate9", 32u, 14ul, "T17D3D9",
                  76ul);
}

/*
 * T19, the gate of step 5b of docs\plans\haswell-ddi8-pixel-shaders.md:
 * pixel shader 1.1 programs drawn by the Direct3D 8 runtime on a windowed
 * HAL device, read back with LockRect and judged pixel by pixel against
 * the reference interpreter (src\display32\d3d\d3d_ps11_ref.c), linked
 * in. The programs, textures, constants and judging rules are step 5a's
 * (V9XHSWMM /ps11, docs\decisions\2026-10-30-haswell-ps11-step5a-probe.md)
 * without the cube cases, which wait for 5c. That probe drew on the
 * engine directly; this one goes through the runtime and the HAL. Two
 * more draw Push under vertex fog and Kill under table fog: fog after the
 * shader.
 *
 * Skipped, and not counted, where the HAL device does not claim PS 1.1 or
 * the desktop is neither 32 bpp nor R5G6B5; where it does, a failure
 * counts towards Result as T18's does.
 *
 * The vtable slots are counted from d3d8.h's declaration order, IUnknown's
 * three first. IDirect3D8: GetAdapterDisplayMode 8, GetDeviceCaps 13
 * (T17's), CreateDevice 15. IDirect3DDevice8: GetBackBuffer 16,
 * CreateTexture 20, BeginScene 34, EndScene 35, Clear 36, SetRenderState
 * 50, SetTexture 61, SetTextureStageState 63, DrawPrimitiveUP 72,
 * SetVertexShader 76, CreatePixelShader 87, SetPixelShader 88,
 * DeletePixelShader 90, SetPixelShaderConstant 91. IDirect3DTexture8,
 * after IDirect3DResource8's 3-10 and IDirect3DBaseTexture8's 11-13:
 * LockRect 16, UnlockRect 17. IDirect3DSurface8, after GetDevice, the
 * three private-data methods, GetContainer and GetDesc: LockRect 9,
 * UnlockRect 10.
 */
#define D3D8_GET_ADAPTER_DISPLAY_MODE 8
#define D3D8_GET_DEVICE_CAPS 13
#define D3D8_CREATE_DEVICE 15
#define D3DDEV8_GET_BACK_BUFFER 16
#define D3DDEV8_CREATE_TEXTURE 20
#define D3DDEV8_BEGIN_SCENE 34
#define D3DDEV8_END_SCENE 35
#define D3DDEV8_CLEAR 36
#define D3DDEV8_SET_RENDER_STATE 50
#define D3DDEV8_SET_TEXTURE 61
#define D3DDEV8_SET_TEXTURE_STAGE_STATE 63
#define D3DDEV8_DRAW_PRIMITIVE_UP 72
#define D3DDEV8_SET_VERTEX_SHADER 76
#define D3DDEV8_CREATE_PIXEL_SHADER 87
#define D3DDEV8_SET_PIXEL_SHADER 88
#define D3DDEV8_DELETE_PIXEL_SHADER 90
#define D3DDEV8_SET_PIXEL_SHADER_CONSTANT 91
#define D3DTEX8_LOCK_RECT 16
#define D3DTEX8_UNLOCK_RECT 17
#define D3DSURF8_LOCK_RECT 9
#define D3DSURF8_UNLOCK_RECT 10

/* d3d8types.h and d3d8caps.h values. */
#define D32_D3DFMT_A8R8G8B8 21ul
#define D32_D3DFMT_X8R8G8B8 22ul
#define D32_D3DPOOL_MANAGED 1ul
#define D32_D3DSWAPEFFECT_COPY 3ul
#define D32_D3DPRESENTFLAG_LOCKABLE_BACKBUFFER 0x00000001ul
#define D32_D3DCREATE_SOFTWARE_VERTEXPROCESSING 0x00000020ul
#define D32_D3DBACKBUFFER_TYPE_MONO 0ul
#define D32_D3DLOCK_READONLY 0x00000010ul
#define D32_D3DTSS_BUMPENVMAT00 7ul
#define D32_D3DTSS_ADDRESSU 13ul
#define D32_D3DTSS_ADDRESSV 14ul
#define D32_D3DTADDRESS_CLAMP 3ul
#define D32_D3DTEXF_NONE 0ul
#define D32_D3DTEXF_POINT 1ul
#define D32_D3DCAPS8_PIXEL_SHADER_VERSION 51
#define D32_D3DPS_VERSION_11 0x0101ul

/* XYZRHW 004h | DIFFUSE 040h | SPECULAR 080h | TEX4 400h, and
 * D3DFVF_TEXCOORDSIZE4 (format 2 at bits 16 + 2N) for sets 0-3: 88 bytes.
 * The first build had 5C4h, five sets, and the driver refused every draw
 * as a 96-byte format on an 88-byte stream (boot 128). */
#define D32_FVF_T19 0x00aa04c4ul

#define D32_T19_SIDE 64ul
#define D32_T19_TEXELS 8l
#define D32_T19_STAGES 4ul
#define D32_T19_PROGRAMS 25ul
#define D32_T19_GUARD 0xa5a5a5a5ul
/* Judging margins, step 5a's: a pixel centre within 1/16 pixel of an
 * edge, a lookup within 1/64 texel of a texel boundary and a texkill
 * coordinate within 0.001 of zero are not judged. Edge distances are in
 * quarter pixels, so 1/16 pixel is |e| / len < 1/4. */
#define D32_T19_EDGE_SCALE 4l
#define D32_T19_TEXEL_MARGIN (1.0f / 64.0f)
#define D32_T19_KILL_MARGIN 0.001f
#define D32_T19_TOLERANCE 2ul
/* A R5G6B5 back buffer (the 4570's desktop at boot 128): both sides
 * rounded through 565 and widened back to 8 bits, so one 5-bit step (8.2)
 * apart where the hardware's rounding and this one's differ, plus the
 * 32-bit tolerance. Coarser than 8888's, and named so in the record. */
#define D32_T19_TOLERANCE_565 9ul
#define D32_D3DFMT_R5G6B5 23ul
/* A channel error that stands for "the guard where a colour belongs", or
 * the reverse: larger than any 8-bit difference. */
#define D32_T19_GUARD_ERROR 256ul

typedef struct d32_d3ddisplaymode {
    UINT Width;
    UINT Height;
    UINT RefreshRate;
    DWORD Format;
} D32_D3DDISPLAYMODE;

/* D3DPRESENT_PARAMETERS as d3d8types.h has it: no MultiSampleQuality,
 * which Direct3D 9 added after MultiSampleType. */
typedef struct d32_d3dpresent_parameters {
    UINT BackBufferWidth;
    UINT BackBufferHeight;
    DWORD BackBufferFormat;
    UINT BackBufferCount;
    DWORD MultiSampleType;
    DWORD SwapEffect;
    HWND hDeviceWindow;
    BOOL Windowed;
    BOOL EnableAutoDepthStencil;
    DWORD AutoDepthStencilFormat;
    DWORD Flags;
    UINT FullScreen_RefreshRateInHz;
    UINT FullScreen_PresentationInterval;
} D32_D3DPRESENT_PARAMETERS;

typedef char d32_d3dpresent_parameters_is_52[
    sizeof(D32_D3DPRESENT_PARAMETERS) == 52 ? 1 : -1];

typedef struct d32_d3dlocked_rect {
    INT Pitch;
    void *pBits;
} D32_D3DLOCKED_RECT;

/* D32_FVF_T19's vertex. */
typedef struct d32_t19_vertex {
    float sx;
    float sy;
    float sz;
    float rhw;
    DWORD diffuse;
    DWORD specular;
    float tc[4][4];
} D32_T19_VERTEX;

typedef char d32_t19_vertex_is_88[sizeof(D32_T19_VERTEX) == 88 ? 1 : -1];

typedef HRESULT (WINAPI *d32_d3d8_mode_fn)(D32_OBJECT *, UINT,
                                           D32_D3DDISPLAYMODE *);
typedef HRESULT (WINAPI *d32_d3d8_create_device_fn)(D32_OBJECT *, UINT,
    DWORD, HWND, DWORD, D32_D3DPRESENT_PARAMETERS *, D32_OBJECT **);
typedef HRESULT (WINAPI *d32_d3d8_back_buffer_fn)(D32_OBJECT *, UINT, DWORD,
                                                  D32_OBJECT **);
typedef HRESULT (WINAPI *d32_d3d8_create_texture_fn)(D32_OBJECT *, UINT,
    UINT, UINT, DWORD, DWORD, DWORD, D32_OBJECT **);
typedef HRESULT (WINAPI *d32_d3d8_dword_fn)(D32_OBJECT *, DWORD);
/* IDirect3DDevice8::GetAvailableTextureMem, slot 4: what 3DMark 2001 SE
 * preloads maps against, a map at a time while it is 1 MB or more
 * (e2mfc.dll P_Map's preload loop). */
#define D3DDEV8_GET_AVAILABLE_TEXTURE_MEM 4
typedef UINT (WINAPI *d32_d3d8_avail_fn)(D32_OBJECT *);
typedef HRESULT (WINAPI *d32_d3d8_draw_up_fn)(D32_OBJECT *, DWORD, UINT,
                                              const void *, UINT);
typedef HRESULT (WINAPI *d32_d3d8_create_ps_fn)(D32_OBJECT *, const DWORD *,
                                                DWORD *);
typedef HRESULT (WINAPI *d32_d3d8_ps_const_fn)(D32_OBJECT *, DWORD,
                                               const void *, DWORD);
typedef HRESULT (WINAPI *d32_d3d8_tex_lock_fn)(D32_OBJECT *, UINT,
    D32_D3DLOCKED_RECT *, const RECT *, DWORD);
typedef HRESULT (WINAPI *d32_d3d8_tex_unlock_fn)(D32_OBJECT *, UINT);
typedef HRESULT (WINAPI *d32_d3d8_surf_lock_fn)(D32_OBJECT *,
    D32_D3DLOCKED_RECT *, const RECT *, DWORD);
typedef HRESULT (WINAPI *d32_d3d8_surf_unlock_fn)(D32_OBJECT *);

/* Shader tokens (ddi8-on-win9x.md section 6), as the host tests and step
 * 5a build them: every source unswizzled, every destination all four
 * channels. */
#define D32_PT_VER11             0xffff0101ul
#define D32_PT_END               0x0000fffful
#define D32_PT_DST(file, reg) \
    (0x80000000ul | ((DWORD)(file) << 28) | (0xful << 16) | (DWORD)(reg))
#define D32_PT_SRC(file, reg) \
    (0x80000000ul | ((DWORD)(file) << 28) | (0xe4ul << 16) | (DWORD)(reg))
#define D32_PT_R(n)              D32_PT_SRC(V9X_PS11_FILE_TEMP, n)
#define D32_PT_V(n)              D32_PT_SRC(V9X_PS11_FILE_INPUT, n)
#define D32_PT_C(n)              D32_PT_SRC(V9X_PS11_FILE_CONST, n)
#define D32_PT_T(n)              D32_PT_SRC(V9X_PS11_FILE_TEXTURE, n)
/* t(n).a, the alpha replicated (swizzle FFh). */
#define D32_PT_T_A(n) \
    (0x80000000ul | ((DWORD)V9X_PS11_FILE_TEXTURE << 28) | (0xfful << 16) | \
     (DWORD)(n))
#define D32_PT_TO_R(n)           D32_PT_DST(V9X_PS11_FILE_TEMP, n)
#define D32_PT_TO_T(n)           D32_PT_DST(V9X_PS11_FILE_TEXTURE, n)
/* For the fixed-function rows: r(n).rgb saturated and r(n).a as
 * destinations, a source read signed (_bx2, modifier 4 at 27:24), dp3,
 * and the co-issue bit that pairs an alpha write with the colour one. */
#define D32_PT_TO_R_RGB_SAT(n) \
    (0x80000000ul | ((DWORD)V9X_PS11_FILE_TEMP << 28) | (0x1ul << 20) | \
     (0x7ul << 16) | (DWORD)(n))
#define D32_PT_TO_R_A(n) \
    (0x80000000ul | ((DWORD)V9X_PS11_FILE_TEMP << 28) | (0x8ul << 16) | \
     (DWORD)(n))
#define D32_PT_SIGNED            ((DWORD)V9X_PS11_SRC_SIGN << 24)
#define D32_PT_COISSUE           0x40000000ul
#define D32_PT_DP3               8ul
#define D32_PT_MOV               1ul
#define D32_PT_MAD               4ul
#define D32_PT_MUL               5ul
#define D32_PT_ADD               2ul
#define D32_PT_LRP               18ul
#define D32_PT_TEXKILL           65ul
#define D32_PT_TEX               66ul
#define D32_PT_TEXBEM            67ul
#define D32_PT_TEXBEML           68ul

/* Fog after the shader: none; vertex fog, the factor each vertex's
 * specular alpha; or LINEAR table fog over D32_T19_FOG_START to _END of
 * device Z, which varies by vertex (d32_t19_fog_z). FOGTABLEMODE is
 * D3DRS 35. */
#define D32_T19_FOG_NONE 0ul
#define D32_T19_FOG_VERTEX 1ul
#define D32_T19_FOG_TABLE 2ul
#define D32_RS_FOGTABLEMODE 35ul
#define D32_D3DFOG_NONE 0ul
#define D32_D3DFOG_LINEAR 3ul
#define D32_T19_FOG_COLOR 0x0040a0e0ul
#define D32_T19_FOG_START 0.1f
#define D32_T19_FOG_END 0.9f

typedef struct d32_t19_program {
    const char *name;
    DWORD kill_set;     /* 1 + the coordinate set texkill reads, or 0 */
    DWORD fog;          /* D32_T19_FOG_*                               */
    DWORD cube;         /* bit N: stage N samples the cube texture     */
    DWORD normal;       /* bit N: stage N samples the normal map       */
    DWORD tokens[24];
    DWORD dxt;          /* 1 or 3: stage 0 samples that DXT texture    */
    DWORD fixed;        /* 1 + a d32_t19_fixed row: drawn by those stage
                           states with no shader bound, tokens what they
                           mean                                        */
} D32_T19_PROGRAM;

/*
 * DOT3 and environment bump mapping as fixed-function stage ops, which
 * the HAL draws through a ps.1.1 program of its own making
 * (v9x_d3d_ps_fixed). Each row is drawn with no pixel shader bound and
 * judged against the program written here by hand, not the HAL's:
 *
 *   FfDot3   stage 0 DOTPRODUCT3 of the texel and the vertex colour, the
 *            alpha the vertex's: dp3_sat r0.rgb, t0_bx2, v0_bx2.
 *   FfDot3F  the same against D3DRS_TEXTUREFACTOR, which is c0's colour.
 *   FfBem    stage 0 BUMPENVMAP, stage 1 its texel: Bem's program, with
 *            the bump matrix set on stage 0, where Direct3D keeps a
 *            fixed-function one, and stage 1's zeroed.
 *   FfBem3   the base map, BUMPENVMAP on stage 1 and the environment on
 *            stage 2, as 3DMark 2001 SE's bump test has them.
 *
 *   FfSpec   Direct3D's own stage 0, the texel times the vertex colour,
 *            under D3DRS_SPECULARENABLE (29): the specular colour added
 *            after the stages, colour only, saturated. Gen3 draws it
 *            through the stages' program, its fixed-function path adding
 *            none; elsewhere it judges the engine's own specular add.
 *            Skipped where ShadeCaps (DWORD 14) lacks
 *            D3DPSHADECAPS_SPECULARGOURAUDRGB (200h).
 *
 *   FfSpecFog  FfSpec under vertex fog; FfSpecU with no texture in stage
 *   FfSpecU    0, which selects the vertex colour; FfSpec2 with two
 *   FfSpec2    textures, each modulating what came before. The forms
 *              Gen3's specular add takes beside FfSpec's (fog on, the
 *              untextured program, the two-unit one).
 *   FfBemL8  FfBem's stages with BUMPENVMAPLUMINANCE (23, cap 00400000h)
 *   FfBemL6  over an X8L8V8U8 (62) and an L6V5U5 (61) map in stage 0:
 *            texbeml, stage 1's colour times the map's luminance scaled
 *            and offset by stage 0's BUMPENVLSCALE and BUMPENVLOFFSET
 *            (22, 23). du and dv are read as signed over 127 or 15, the
 *            luminance over 255 or 63. Skipped where CheckDeviceFormat
 *            refuses the map.
 *
 * Skipped, not counted, where D3DCAPS8 TextureOpCaps (DWORD 36) lacks the
 * op. ValidateDevice (IDirect3DDevice8 slot 64) is recorded beside each,
 * not judged. D3DRS_TEXTUREFACTOR is 60; D3DTOP_BUMPENVMAP 22 and
 * DOTPRODUCT3 24, their caps 00200000h and 00800000h.
 */
#define D3DDEV8_VALIDATE_DEVICE 64
#define D32_D3DCAPS8_TEXTURE_OP_CAPS 36
#define D32_RS_TEXTUREFACTOR 60ul
#define D32_TOP_BUMPENVMAP 22ul
#define D32_TOP_DOTPRODUCT3 24ul
#define D32_TA_DIFFUSE 0ul
#define D32_TA_TFACTOR 3ul
#define D32_TEXOPCAPS_BUMPENVMAP 0x00200000ul
#define D32_TEXOPCAPS_DOTPRODUCT3 0x00800000ul
#define D32_D3DCAPS8_SHADE_CAPS 14
#define D32_SHADECAPS_SPECULARGOURAUDRGB 0x00000200ul
/* c0 of d32_t19_env as a D3DCOLOR: 0.8, 0.6, 0.4 are 204, 153, 102. */
#define D32_T19_FACTOR 0xe6cc9966ul

typedef HRESULT (WINAPI *d32_d3d8_validate_fn)(D32_OBJECT *, DWORD *);

typedef struct d32_t19_fixed {
    DWORD needs;        /* the TextureOpCaps bit                       */
    DWORD op[2];        /* COLOROP of stages 0 and 1                   */
    DWORD arg1[2];
    DWORD arg2[2];
    DWORD alpha_op[2];
    DWORD alpha_arg1[2];
    DWORD alpha_arg2[2];
    DWORD bump_stage0;  /* the bump matrix on stage 0, stage 1's zero  */
    DWORD stage2[6];    /* stage 2's op, args, alpha op, args; op 0 is
                           DISABLE                                     */
    DWORD specular;     /* SPECULARENABLE, and the row needs the
                           ShadeCaps bit, not a TextureOpCaps one      */
    DWORD lum;          /* 1 or 2: stage 0 holds the X8L8V8U8 or the
                           L6V5U5 luminance bump map, and its
                           BUMPENVLSCALE and BUMPENVLOFFSET are set    */
    DWORD untextured;   /* stage 0 has no texture while the row draws  */
} D32_T19_FIXED;

#define D32_T19_FIXED_ROWS 12ul
/* BUMPENVMAPLUMINANCE's terms for the luminance rows. */
#define D32_T19_LSCALE 0.75f
#define D32_T19_LOFFSET 0.125f
#define D32_D3DTSS_BUMPENVLSCALE 22ul
#define D32_D3DTSS_BUMPENVLOFFSET 23ul
#define D32_TOP_BUMPENVMAPLUMINANCE 23ul
#define D32_TEXOPCAPS_BUMPENVMAPLUMINANCE 0x00400000ul
#define D32_D3DFMT_L6V5U5 61ul
#define D32_D3DFMT_X8L8V8U8 62ul

static const D32_T19_FIXED d32_t19_fixed[D32_T19_FIXED_ROWS] = {
    { D32_TEXOPCAPS_DOTPRODUCT3,
      { D32_TOP_DOTPRODUCT3, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG2, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul },
    { D32_TEXOPCAPS_DOTPRODUCT3,
      { D32_TOP_DOTPRODUCT3, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_TFACTOR, D32_TA_CURRENT },
      { D32_TOP_SELECTARG2, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul },
    { D32_TEXOPCAPS_BUMPENVMAP,
      { D32_TOP_BUMPENVMAP, D32_TOP_SELECTARG1 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_SELECTARG1 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
      1ul },
    /* FfBem3, 3DMark 2001 SE's arrangement: the base map times the
     * vertex colour, the bump map with the matrix on its own stage 1,
     * and the environment on stage 2 times what came before. */
    { D32_TEXOPCAPS_BUMPENVMAP,
      { D32_TOP_MODULATE, D32_TOP_BUMPENVMAP },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_MODULATE, D32_TOP_MODULATE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { D32_TOP_MODULATE, D32_TA_TEXTURE, D32_TA_CURRENT,
        D32_TOP_MODULATE, D32_TA_TEXTURE, D32_TA_CURRENT } },
    /* FfSpec: the texel times the vertex colour, the texel's alpha, and
     * the specular colour enabled. */
    { 0ul,
      { D32_TOP_MODULATE, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      1ul },
    /* FfBemL8 and FfBemL6: FfBem's stages with BUMPENVMAPLUMINANCE, over
     * the X8L8V8U8 and the L6V5U5 map. */
    { D32_TEXOPCAPS_BUMPENVMAPLUMINANCE,
      { D32_TOP_BUMPENVMAPLUMINANCE, D32_TOP_SELECTARG1 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_SELECTARG1 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
      1ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      0ul, 1ul },
    { D32_TEXOPCAPS_BUMPENVMAPLUMINANCE,
      { D32_TOP_BUMPENVMAPLUMINANCE, D32_TOP_SELECTARG1 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_SELECTARG1 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
      1ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      0ul, 2ul },
    /* FfSpecFog: FfSpec's stages, drawn under vertex fog. */
    { 0ul,
      { D32_TOP_MODULATE, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      1ul, 0ul, 0ul },
    /* FfSpecU: no texture in stage 0, which selects the vertex colour. */
    { 0ul,
      { D32_TOP_SELECTARG2, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG2, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      1ul, 0ul, 1ul },
    /* FfSpec2: two textures, each modulating what came before; stage 0's
     * alpha kept. */
    { 0ul,
      { D32_TOP_MODULATE, D32_TOP_MODULATE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_SELECTARG2 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      1ul, 0ul, 0ul },
    /* FfTwo: FfSpec2's two textures with no specular colour, so a
     * failure of that row can be laid to the two stages or to the add. */
    { 0ul,
      { D32_TOP_MODULATE, D32_TOP_MODULATE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_SELECTARG2 },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      0ul, 0ul, 0ul },
    /* FfDxt: stage 0's texel, colour and alpha, nothing else. */
    { 0ul,
      { D32_TOP_SELECTARG1, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      { D32_TOP_SELECTARG1, D32_TOP_DISABLE },
      { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_DIFFUSE, D32_TA_CURRENT },
      0ul,
      { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul },
      0ul, 0ul, 0ul }
};

/* The HAL device's TextureOpCaps and ShadeCaps, while T19 runs. */
static DWORD d32_t19_texop_caps;
static DWORD d32_t19_shade_caps;
/* The luminance bump maps, X8L8V8U8 then L6V5U5, where the driver
 * publishes them; and which one stage 0 holds while a row is judged. */
static D32_OBJECT *d32_t19_lum[2];
static DWORD d32_t19_lum_kind;

/*
 * Step 5d's normal map: 8x8 D3DFMT_Q8W8V8U8 (63), managed, its texels
 * signed in every channel across the range, made where the HAL device
 * takes the format (IDirect3D8 CheckDeviceFormat, slot 10) and filled
 * through LockRect. Normal reads it in stage 0 and maps -1..1 into what a
 * target holds with mad r0, t0, c0, c0. Bytes run U V W Q from the
 * lowest, read as r g b a, each byte over 127 (none is -128). Without the
 * format the program is skipped, not counted.
 */
#define D3D8_CHECK_DEVICE_FORMAT 10
#define D32_D3DFMT_Q8W8V8U8 63ul
#define D32_D3DRTYPE_TEXTURE 3ul

typedef HRESULT (WINAPI *d32_d3d8_check_format_fn)(D32_OBJECT *, UINT,
    DWORD, DWORD, DWORD, DWORD, DWORD);

/* The normal map and stage 0's 2D texture it stands in for. */
static D32_OBJECT *d32_t19_normal;
static D32_OBJECT *d32_t19_stage0;
static DWORD d32_t19_normal_stages;

/*
 * DXT on the HD 4600: 8x8 DXT1 and DXT3 textures, managed, made where the
 * HAL device takes the format, 2 x 2 blocks filled through LockRect a row
 * of blocks a Pitch. Each block has its own two 565 colours, colour 0 the
 * larger so DXT1 is in four-colour mode, and every texel its own index, so
 * both end colours and both thirds are read; DXT3 adds a 4-bit alpha a
 * texel. The judge decodes the blocks itself: 565 widened by repeating the
 * top bits, the thirds (2a + b) / 3 rounded down. Without the format the
 * program is skipped, not counted. Nature in 3DMark 2001 SE draws its
 * distant terrain and mountains with DXT1 and DXT3. DXT5 (added for the
 * GeForce 210, whose Car Chase ground went white on DXTC) has per block
 * two 8-bit alpha ends, the first the larger so all eight values are
 * interpolated, ((8 - i) a0 + (i - 1) a1) / 7 for index i of 2 to 7, and
 * a 3-bit index a texel.
 */
#define D32_D3DFMT_DXT1 0x31545844ul
#define D32_D3DFMT_DXT3 0x33545844ul
#define D32_D3DFMT_DXT5 0x35545844ul
#define D32_T19_DXT_BLOCKS 2l

static D32_OBJECT *d32_t19_dxt1;
static D32_OBJECT *d32_t19_dxt3;
static D32_OBJECT *d32_t19_dxt5;
/* The DXT kind (1, 3 or 5) stage 0 holds while a program is judged, or 0. */
static DWORD d32_t19_dxt_kind;
/* The HAL claims PS 1.1; without it only the FfDxt rows run. */
static DWORD d32_t19_has_ps;

/* The texture of DXT kind 1, 3 or 5, or null. */
static D32_OBJECT *d32_t19_dxt_object(DWORD kind)
{
    return kind == 1ul ? d32_t19_dxt1 : kind == 3ul ? d32_t19_dxt3
                                                   : d32_t19_dxt5;
}

/*
 * Step 5c's cube: 8x8, two levels, A8R8G8B8, managed, made with
 * CreateCubeTexture where the device claims cube maps (D3DCAPS8
 * TextureCaps, DWORD 15) and filled face by face through LockRect. Cube
 * draws it from stage 1 at directions over all six faces; level 0 is
 * what a magnified lookup with no mip filter reads. Without the cap the
 * program is skipped, not counted. IDirect3DDevice8 CreateCubeTexture is
 * slot 22; IDirect3DCubeTexture8 LockRect 16 and UnlockRect 17, after
 * IDirect3DBaseTexture8's 11-13 and its own GetLevelDesc and
 * GetCubeMapSurface.
 */
#define D3DDEV8_CREATE_CUBE_TEXTURE 22
#define D3DCUBE8_LOCK_RECT 16
#define D3DCUBE8_UNLOCK_RECT 17
#define D32_D3DCAPS8_TEXTURE_CAPS 15
#define D32_D3DPTEXTURECAPS_CUBEMAP 0x00000800ul
#define D32_T19_CUBE_LEVELS 2u

typedef HRESULT (WINAPI *d32_d3d8_create_cube_fn)(D32_OBJECT *, UINT, UINT,
    DWORD, DWORD, DWORD, D32_OBJECT **);
typedef HRESULT (WINAPI *d32_d3d8_cube_lock_fn)(D32_OBJECT *, DWORD, UINT,
    D32_D3DLOCKED_RECT *, const RECT *, DWORD);
typedef HRESULT (WINAPI *d32_d3d8_cube_unlock_fn)(D32_OBJECT *, DWORD, UINT);

/* The cube and stage 1's 2D texture it stands in for, while T19 runs. */
static D32_OBJECT *d32_t19_cube;
static D32_OBJECT *d32_t19_stage1;
/* The stages the program being judged samples as cubes. */
static DWORD d32_t19_cube_stages;

static const D32_T19_PROGRAM d32_t19_programs[D32_T19_PROGRAMS] = {
    /* Push: both colours and constants c0, c5 and c7. */
    { "Push", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_MAD, D32_PT_TO_R(1), D32_PT_V(0), D32_PT_C(0), D32_PT_C(7),
        D32_PT_MAD, D32_PT_TO_R(0), D32_PT_V(1), D32_PT_C(5), D32_PT_R(1),
        D32_PT_END } },
    /* FourTex: all four stages sampled and combined. */
    { "FourTex", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0), D32_PT_TEX, D32_PT_TO_T(1),
        D32_PT_TEX, D32_PT_TO_T(2), D32_PT_TEX, D32_PT_TO_T(3),
        D32_PT_MUL, D32_PT_TO_R(1), D32_PT_T(0), D32_PT_T(1),
        D32_PT_MUL, D32_PT_TO_R(0), D32_PT_T(2), D32_PT_T(3),
        D32_PT_LRP, D32_PT_TO_R(0), D32_PT_C(0), D32_PT_R(1), D32_PT_R(0),
        D32_PT_END } },
    /* Kill: set 1's u crosses zero, so part of the triangle is killed. */
    { "Kill", 2ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0), D32_PT_TEXKILL, D32_PT_TO_T(1),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END } },
    /* Bem: stage 1 looked up at its coordinates moved by stage 0's red
     * and green through stage 1's bump matrix. */
    { "Bem", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_TEXBEM, D32_PT_TO_T(1), D32_PT_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(1),
        D32_PT_END } },
    /* Push under vertex fog, and Kill under table fog: fog after the
     * shader, and after texkill. */
    { "PushFog", 0ul, D32_T19_FOG_VERTEX, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_MAD, D32_PT_TO_R(1), D32_PT_V(0), D32_PT_C(0), D32_PT_C(7),
        D32_PT_MAD, D32_PT_TO_R(0), D32_PT_V(1), D32_PT_C(5), D32_PT_R(1),
        D32_PT_END } },
    { "KillFog", 2ul, D32_T19_FOG_TABLE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0), D32_PT_TEXKILL, D32_PT_TO_T(1),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END } },
    /* Cube: tex t1 from the cube over all six faces; mov r0, t1. */
    { "Cube", 0ul, D32_T19_FOG_NONE, 0x2ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(1),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(1),
        D32_PT_END } },
    /* Normal: tex t0 from the signed normal map; mad r0, t0, c0, c0. */
    { "Normal", 0ul, D32_T19_FOG_NONE, 0ul, 0x1ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MAD, D32_PT_TO_R(0), D32_PT_T(0), D32_PT_C(0), D32_PT_C(0),
        D32_PT_END } },
    /* Dxt1: tex t0 from a DXT1 texture; mov r0, t0. */
    { "Dxt1", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END }, 1ul },
    /* Dxt3: its explicit alpha shown too: mul r0, t0, t0.a. */
    { "Dxt3", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MUL, D32_PT_TO_R(0), D32_PT_T(0), D32_PT_T_A(0),
        D32_PT_END }, 3ul },
    /* Dxt5: its interpolated alpha shown the same way. */
    { "Dxt5", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MUL, D32_PT_TO_R(0), D32_PT_T(0), D32_PT_T_A(0),
        D32_PT_END }, 5ul },
    /* The fixed-function rows (d32_t19_fixed), each program what its
     * stage states mean. */
    { "FfDot3", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_DP3, D32_PT_TO_R_RGB_SAT(0), D32_PT_T(0) | D32_PT_SIGNED,
        D32_PT_V(0) | D32_PT_SIGNED,
        D32_PT_MOV | D32_PT_COISSUE, D32_PT_TO_R_A(0), D32_PT_V(0),
        D32_PT_END }, 0ul, 1ul },
    { "FfDot3F", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_DP3, D32_PT_TO_R_RGB_SAT(0), D32_PT_T(0) | D32_PT_SIGNED,
        D32_PT_C(0) | D32_PT_SIGNED,
        D32_PT_MOV | D32_PT_COISSUE, D32_PT_TO_R_A(0), D32_PT_V(0),
        D32_PT_END }, 0ul, 2ul },
    { "FfBem", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_TEXBEM, D32_PT_TO_T(1), D32_PT_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(1),
        D32_PT_END }, 0ul, 3ul },
    { "FfBem3", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0), D32_PT_TEX, D32_PT_TO_T(1),
        D32_PT_TEXBEM, D32_PT_TO_T(2), D32_PT_T(1),
        D32_PT_MUL, D32_PT_TO_R(0), D32_PT_T(0), D32_PT_V(0),
        D32_PT_MUL, D32_PT_TO_R(0), D32_PT_T(2), D32_PT_R(0),
        D32_PT_END }, 0ul, 4ul },
    { "FfSpec", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MUL, D32_PT_TO_R_RGB_SAT(0), D32_PT_T(0), D32_PT_V(0),
        D32_PT_MOV | D32_PT_COISSUE, D32_PT_TO_R_A(0), D32_PT_T(0),
        D32_PT_ADD, D32_PT_TO_R_RGB_SAT(0), D32_PT_R(0), D32_PT_V(1),
        D32_PT_END }, 0ul, 5ul },
    { "FfBemL8", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_TEXBEML, D32_PT_TO_T(1), D32_PT_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(1),
        D32_PT_END }, 0ul, 6ul },
    { "FfBemL6", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_TEXBEML, D32_PT_TO_T(1), D32_PT_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(1),
        D32_PT_END }, 0ul, 7ul },
    /* The other forms an engine's specular add takes: under fog, with no
     * texture, and after two textures. */
    { "FfSpecFog", 0ul, D32_T19_FOG_VERTEX, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MUL, D32_PT_TO_R_RGB_SAT(0), D32_PT_T(0), D32_PT_V(0),
        D32_PT_MOV | D32_PT_COISSUE, D32_PT_TO_R_A(0), D32_PT_T(0),
        D32_PT_ADD, D32_PT_TO_R_RGB_SAT(0), D32_PT_R(0), D32_PT_V(1),
        D32_PT_END }, 0ul, 8ul },
    { "FfSpecU", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_V(0),
        D32_PT_ADD, D32_PT_TO_R_RGB_SAT(0), D32_PT_R(0), D32_PT_V(1),
        D32_PT_END }, 0ul, 9ul },
    { "FfSpec2", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0), D32_PT_TEX, D32_PT_TO_T(1),
        D32_PT_MUL, D32_PT_TO_R_RGB_SAT(0), D32_PT_T(0), D32_PT_V(0),
        D32_PT_MOV | D32_PT_COISSUE, D32_PT_TO_R_A(0), D32_PT_T(0),
        D32_PT_MUL, D32_PT_TO_R_RGB_SAT(0), D32_PT_R(0), D32_PT_T(1),
        D32_PT_ADD, D32_PT_TO_R_RGB_SAT(0), D32_PT_R(0), D32_PT_V(1),
        D32_PT_END }, 0ul, 10ul },
    { "FfTwo", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0), D32_PT_TEX, D32_PT_TO_T(1),
        D32_PT_MUL, D32_PT_TO_R_RGB_SAT(0), D32_PT_T(0), D32_PT_V(0),
        D32_PT_MOV | D32_PT_COISSUE, D32_PT_TO_R_A(0), D32_PT_T(0),
        D32_PT_MUL, D32_PT_TO_R_RGB_SAT(0), D32_PT_R(0), D32_PT_T(1),
        D32_PT_END }, 0ul, 11ul },
    /* FfDxt1/3/5: each DXT texture drawn as it is, its colour judged
     * (mov r0, t0), by stage states alone. The rows a HAL without pixel
     * shaders runs (the FX 5200, 2026-12-07). */
    { "FfDxt1", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END }, 1ul, 12ul },
    { "FfDxt3", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END }, 3ul, 12ul },
    { "FfDxt5", 0ul, D32_T19_FOG_NONE, 0ul, 0ul, {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END }, 5ul, 12ul }
};

/* The Cube program's set 1 per vertex: directions whose plane passes near
 * the origin, so all six faces are reached (V9XHSWMM /ps11:1's). */
static const float d32_t19_direction[3][3] = {
    { 1.0f, -0.6f, -0.6f }, { -0.6f, 1.0f, -0.6f }, { -0.6f, -0.6f, 1.0f }
};

/* A fogged program's vertex depths: inside the fog range, where the
 * driver's per-vertex LINEAR factor equals a per-pixel one (past an end it
 * clamps at the vertex, which d3d_fog.h records as its approximation, not
 * this test's subject). Unfogged programs keep 0.5. */
static const float d32_t19_fog_z[3] = { 0.15f, 0.85f, 0.5f };

/* The triangle in quarter pixels, step 5a's: (8.25, 8.25), (55.75, 10.25),
 * (10.25, 55.75), clockwise on the screen. */
static const long d32_t19_tri_x[3] = { 33l, 223l, 41l };
static const long d32_t19_tri_y[3] = { 33l, 41l, 223l };

/* Step 5a's vertex colours, as D3DCOLORs. */
static const DWORD d32_t19_diffuse[3] = {
    0xffe6331aul, 0x991acc4dul, 0x4d334de6ul
};
static const DWORD d32_t19_specular[3] = {
    0x331a80e6ul, 0xe6b31a66ul, 0x8066e633ul
};
static const float d32_t19_kill_x[3] = { 0.6f, -0.6f, 0.3f };

#ifdef __WATCOMC__
/* Float to long by fistp, rounding to nearest: a cast would call
 * Watcom's __CHP, from the C runtime the probe does not link. */
static long d32_t19_to_long(float value);
#pragma aux d32_t19_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long d32_t19_to_long(float value)
{
    return (long)(value < 0.0f ? value - 0.5f : value + 0.5f);
}
#endif

/* The x87 status and control words as a row's judging starts: TOP in
 * status 13:11, stack fault 6 and invalid operation 0 sticky. The
 * reference is float arithmetic in this process, after the driver has
 * run in it; an x87 stack someone left full makes every load an
 * indefinite and every fistp 80000000h. */
#ifdef __WATCOMC__
static unsigned short d32_fpu_status(void);
#pragma aux d32_fpu_status = \
    "fnstsw ax" \
    value [ax] modify exact [ax];
static unsigned short d32_fpu_control(void);
#pragma aux d32_fpu_control = \
    "sub esp,4" \
    "fnstcw word ptr [esp]" \
    "pop eax" \
    value [ax] modify exact [eax];
#else
static unsigned short d32_fpu_status(void)
{
    return 0u;
}

static unsigned short d32_fpu_control(void)
{
    return 0u;
}
#endif

/* Constants c0-c7, every one distinct, the three Push reads set apart;
 * stage 1's bump matrix for Bem. One environment serves all four. */
static void d32_t19_env(V9X_PS11_ENV *env)
{
    DWORD k;
    DWORD c;

    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            env->c[k][c] = 0.1f * (float)k - 0.05f * (float)c - 0.3f;
        }
    }
    for (k = 0ul; k < 4ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            env->bump[k][c] = 0.0f;
        }
        env->luminance[k][0] = 0.0f;
        env->luminance[k][1] = 0.0f;
    }
    env->cube = 0ul;
    env->projected = 0ul;
    /* Every stage bound. The field came after this function was written;
     * left unset, the reference read the caller's stack and on some
     * machines took stage 0 as empty, (0, 0, 0, 1): the M-NZHWBR HD 3000
     * and the GeForce 210's 0.54.0 run at X8R8G8B8 failed the same rows
     * with the same pixels (2026-11-20-sandybridge-ddi8-ps11.md). */
    env->unbound = 0ul;
    env->c[0][0] = 0.8f;
    env->c[0][1] = 0.6f;
    env->c[0][2] = 0.4f;
    env->c[0][3] = 0.9f;
    env->c[5][0] = 0.3f;
    env->c[5][1] = 0.7f;
    env->c[5][2] = -0.5f;
    env->c[5][3] = 0.2f;
    env->c[7][0] = 0.05f;
    env->c[7][1] = -0.1f;
    env->c[7][2] = 0.2f;
    env->c[7][3] = 0.1f;
    env->bump[1][0] = 0.25f;
    env->bump[1][1] = -0.1f;
    env->bump[1][2] = 0.05f;
    env->bump[1][3] = 0.3f;
}

/* Coordinate set `set` of vertex k: u v over the corners (0,0), (1,0),
 * (0,1), turned one vertex per set so each stage's mapping differs; Kill's
 * set 1 has a u that crosses zero. */
static void d32_t19_coords(DWORD program, DWORD k, DWORD set, float out[4])
{
    static const float corner[3][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }
    };

    out[0] = corner[(k + set) % 3ul][0];
    out[1] = corner[(k + set) % 3ul][1];
    out[2] = 0.25f + 0.25f * (float)k;
    out[3] = 1.0f;
    if (d32_t19_programs[program].kill_set == set + 1ul) {
        out[0] = d32_t19_kill_x[k];
        out[1] = 0.4f;
        out[2] = 0.5f;
    }
    if ((d32_t19_programs[program].cube & (1ul << set)) != 0ul) {
        out[0] = d32_t19_direction[k][0];
        out[1] = d32_t19_direction[k][1];
        out[2] = d32_t19_direction[k][2];
    }
}

/* A cube face's texels at a level: red names the face, alpha the level,
 * green and blue the column and row (V9XHSWMM /ps11:1's, with the
 * level). */
static DWORD d32_t19_face_texel(DWORD face, DWORD level, long x, long y)
{
    return ((0xfful - face * 16ul - level * 8ul) << 24) |
           ((face * 40ul + 20ul) << 16) |
           (((DWORD)x * 32ul + 16ul) << 8) | ((DWORD)y * 32ul + 16ul);
}

/*
 * The face and face coordinates of a direction, by the table Direct3D and
 * OpenGL share: +X -X +Y -Y +Z -Z are faces 0-5, which are also
 * D3DCUBEMAP_FACES' order; s = (sc / |ma| + 1) / 2 across, t = (tc / |ma|
 * + 1) / 2 down (V9XHSWMM's v9x_ps11_face).
 */
static DWORD d32_t19_face(const float *d, float *s, float *t)
{
    float ax = d[0] < 0.0f ? -d[0] : d[0];
    float ay = d[1] < 0.0f ? -d[1] : d[1];
    float az = d[2] < 0.0f ? -d[2] : d[2];
    float sc;
    float tc;
    float ma;
    DWORD face;

    if (ax >= ay && ax >= az) {
        ma = ax;
        face = d[0] >= 0.0f ? 0ul : 1ul;
        sc = d[0] >= 0.0f ? -d[2] : d[2];
        tc = -d[1];
    } else if (ay >= az) {
        ma = ay;
        face = d[1] >= 0.0f ? 2ul : 3ul;
        sc = d[0];
        tc = d[1] >= 0.0f ? d[2] : -d[2];
    } else {
        ma = az;
        face = d[2] >= 0.0f ? 4ul : 5ul;
        sc = d[2] >= 0.0f ? d[0] : -d[0];
        tc = -d[1];
    }
    if (ma <= 0.0f) {
        *s = 0.0f;
        *t = 0.0f;
        return face;
    }
    *s = (sc / ma + 1.0f) * 0.5f;
    *t = (tc / ma + 1.0f) * 0.5f;
    return face;
}

/* Stage s's 8x8 texels, A8R8G8B8 (step 5a's): every channel moves with x
 * or y, and no two stages alike. Stage 0 is also Bem's du dv. */
static DWORD d32_t19_texel(DWORD stage, long x, long y)
{
    DWORD a;
    DWORD r;
    DWORD g;
    DWORD b;

    if (stage == 0ul) {
        a = 0xfful - (DWORD)x * 8ul;
        r = 0x58ul + (DWORD)x * 12ul;
        g = 0x58ul + (DWORD)y * 12ul;
        b = 0xe0ul - (DWORD)(x + y) * 4ul;
    } else if (stage == 1ul) {
        a = 0x90ul + (DWORD)y * 8ul;
        r = (DWORD)x * 32ul + 16ul;
        g = 0xfful - (DWORD)y * 32ul;
        b = 0x40ul + (DWORD)((x + y) & 1l) * 0x80ul;
    } else if (stage == 2ul) {
        a = 0x70ul + (DWORD)x * 16ul;
        r = 0x20ul + (DWORD)y * 28ul;
        g = 0x30ul + (DWORD)x * 20ul;
        b = 0xc0ul - (DWORD)y * 16ul;
    } else {
        a = 0xd0ul - (DWORD)(x + y) * 4ul;
        r = 0xf0ul - (DWORD)x * 16ul;
        g = 0x10ul + (DWORD)(x * y) * 3ul;
        b = (DWORD)y * 32ul + 8ul;
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

/* A nearest texel index under CLAMP; near a texel edge it is marked not
 * judged. floor() as round(x - 0.5), exact away from integers, which are
 * the ones not judged. */
static long d32_t19_index(float coord, int *unjudged)
{
    float scaled = coord * (float)D32_T19_TEXELS;
    long index;
    float frac;

    if (scaled <= 0.0f) {
        if (scaled > -D32_T19_TEXEL_MARGIN) {
            *unjudged = 1;
        }
        return 0l;
    }
    if (scaled >= (float)D32_T19_TEXELS) {
        if (scaled < (float)D32_T19_TEXELS + D32_T19_TEXEL_MARGIN) {
            *unjudged = 1;
        }
        return D32_T19_TEXELS - 1l;
    }
    index = d32_t19_to_long(scaled - 0.5f);
    frac = scaled - (float)index;
    if (frac < D32_T19_TEXEL_MARGIN || frac > 1.0f - D32_T19_TEXEL_MARGIN) {
        *unjudged = 1;
    }
    return index;
}

/* The interpreter's sampler: point sampling of the 2D stages, and level 0
 * of the cube for a cube stage; the user pointer the pixel's not-judged
 * flag. */
/* The normal map's texel: U V W Q bytes, each signed and none -128, moving
 * with x and y through both signs. */
static DWORD d32_t19_normal_texel(long x, long y)
{
    long u = x * 32l - 112l;
    long v = 112l - y * 32l;
    long w = (x + y) * 16l - 100l;
    long q = 120l - x * 30l;

    return ((DWORD)(u & 0xffl)) | ((DWORD)(v & 0xffl) << 8) |
           ((DWORD)(w & 0xffl) << 16) | ((DWORD)(q & 0xffl) << 24);
}

/* The luminance bump maps' texel: du and dv signed, moving through both
 * signs and never the most negative code, and a luminance that is never
 * 0. Kind 1 is X8L8V8U8, a byte each from the lowest; kind 2 L6V5U5, du
 * in bits 4:0, dv in 9:5, the luminance in 15:10. */
static DWORD d32_t19_lum_texel(DWORD kind, long x, long y)
{
    long u = x * 4l - 14l;
    long v = 13l - y * 4l;
    long l = 12l + x * 3l + y * 4l;

    if (kind == 2ul) {
        return ((DWORD)(u & 0x1fl)) | ((DWORD)(v & 0x1fl) << 5) |
               ((DWORD)l << 10);
    }
    return ((DWORD)((u * 8l) & 0xffl)) | ((DWORD)((v * 8l) & 0xffl) << 8) |
           ((DWORD)(l * 4l) << 16);
}

/* That texel as the sampler is taken to give it: du, dv, luminance, 1. */
static void d32_t19_lum_rgba(DWORD kind, DWORD texel, float rgba[4])
{
    long u;
    long v;

    if (kind == 2ul) {
        u = (long)(texel & 0x1ful);
        v = (long)((texel >> 5) & 0x1ful);
        rgba[0] = (float)(u > 15l ? u - 32l : u) / 15.0f;
        rgba[1] = (float)(v > 15l ? v - 32l : v) / 15.0f;
        rgba[2] = (float)((texel >> 10) & 0x3ful) / 63.0f;
    } else {
        u = (long)(texel & 0xfful);
        v = (long)((texel >> 8) & 0xfful);
        rgba[0] = (float)(u > 127l ? u - 256l : u) / 127.0f;
        rgba[1] = (float)(v > 127l ? v - 256l : v) / 127.0f;
        rgba[2] = (float)((texel >> 16) & 0xfful) / 255.0f;
    }
    rgba[3] = 1.0f;
}

/* A block's two 565 colours; colour 0's red is the larger, so it is the
 * larger number and DXT1 decodes four colours. */
static void d32_t19_dxt_ends(long bx, long by, DWORD *c0, DWORD *c1)
{
    *c0 = ((DWORD)(31l - bx * 10l) << 11) | ((DWORD)(10l + by * 30l) << 5) |
          (DWORD)(5l + bx * 12l + by * 6l);
    *c1 = ((DWORD)(2l + by * 9l) << 11) | ((DWORD)(60l - bx * 20l) << 5) |
          (DWORD)(28l - by * 15l);
}

/* Texel (x, y)'s colour index in its block, and DXT3's 4-bit alpha. */
static DWORD d32_t19_dxt_index(long x, long y)
{
    return (DWORD)((x + y + x / 4l + y / 4l) & 3l);
}

static DWORD d32_t19_dxt_alpha4(long x, long y)
{
    return (DWORD)((x * 3l + y * 5l + x / 4l * 7l + y / 4l) & 15l);
}

/* DXT5: block (bx, by)'s alpha ends, a0 above a1, and texel (x, y)'s
 * 3-bit alpha index. */
static void d32_t19_dxt5_ends(long bx, long by, DWORD *a0, DWORD *a1)
{
    *a0 = (DWORD)(200l + bx * 30l + by * 10l);
    *a1 = (DWORD)(20l + bx * 15l + by * 25l);
}

static DWORD d32_t19_dxt5_index(long x, long y)
{
    return (DWORD)((x * 5l + y * 3l + x / 4l + y / 4l * 2l) & 7l);
}

/* Texel (x, y)'s DXT5 alpha, decoded. */
static DWORD d32_t19_dxt5_alpha(long x, long y)
{
    DWORD a0;
    DWORD a1;
    DWORD i = d32_t19_dxt5_index(x, y);

    d32_t19_dxt5_ends(x / 4l, y / 4l, &a0, &a1);
    if (i == 0ul) {
        return a0;
    }
    if (i == 1ul) {
        return a1;
    }
    return ((8ul - i) * a0 + (i - 1ul) * a1) / 7ul;
}

/* A 565 colour as 8-bit channels, the top bits repeated below. */
static void d32_t19_565(DWORD c, DWORD rgb[3])
{
    DWORD r = (c >> 11) & 31ul;
    DWORD g = (c >> 5) & 63ul;
    DWORD b = c & 31ul;

    rgb[0] = (r << 3) | (r >> 2);
    rgb[1] = (g << 2) | (g >> 4);
    rgb[2] = (b << 3) | (b >> 2);
}

/*
 * NVIDIA's DXT1 colour decode, as rgbcx.h (Rich Geldreich, MIT/public
 * domain) gives it for bc1_approx_mode NVidia: the thirds of red and blue
 * from the raw 5-bit ends, ((2 v0 + v1) * 22) / 8, and of green from the
 * widened 8-bit ends, (256 c0 + d / 4 + 128 + 80 d) / 256 with d = c1 -
 * c0. The GeForce 9500 GT (G96) draws it exactly where the rule above it
 * is up to 4 off (M-Z2T02D, docs\decisions\2026-11-28-g96-dxt-decode.md);
 * the GeForce 210 matches the rule above. Set only for a second judging.
 */
static DWORD d32_t19_dxt_nv;

static DWORD d32_t19_nv5(DWORD v0, DWORD v1)
{
    return ((2ul * v0 + v1) * 22ul) / 8ul;
}

static DWORD d32_t19_nv6(DWORD c0, DWORD c1)
{
    long d = (long)c1 - (long)c0;

    /* C division truncates toward zero, as rgbcx's int arithmetic does. */
    return (DWORD)((256l * (long)c0 + d / 4l + 128l + d * 80l) / 256l);
}

/* Thirds 2 (k = 2) and 3 (k = 3) by NVIDIA's rule, into out. */
static void d32_t19_dxt_nv_third(DWORD c0, DWORD c1, DWORD k, DWORD out[3])
{
    DWORD a[3];
    DWORD b[3];
    DWORD near0 = k == 2ul;

    d32_t19_565(c0, a);
    d32_t19_565(c1, b);
    out[0] = near0 ? d32_t19_nv5((c0 >> 11) & 31ul, (c1 >> 11) & 31ul)
                   : d32_t19_nv5((c1 >> 11) & 31ul, (c0 >> 11) & 31ul);
    out[1] = near0 ? d32_t19_nv6(a[1], b[1]) : d32_t19_nv6(b[1], a[1]);
    out[2] = near0 ? d32_t19_nv5(c0 & 31ul, c1 & 31ul)
                   : d32_t19_nv5(c1 & 31ul, c0 & 31ul);
}

/* Texel (x, y) of the DXT `kind` texture as A8R8G8B8, decoded. */
static DWORD d32_t19_dxt_texel(DWORD kind, long x, long y)
{
    DWORD c0;
    DWORD c1;
    DWORD a[3];
    DWORD b[3];
    DWORD out[3];
    DWORD index = d32_t19_dxt_index(x, y);
    DWORD alpha = 255ul;
    DWORD k;

    d32_t19_dxt_ends(x / 4l, y / 4l, &c0, &c1);
    d32_t19_565(c0, a);
    d32_t19_565(c1, b);
    for (k = 0ul; k < 3ul; ++k) {
        out[k] = index == 0ul ? a[k] : index == 1ul ? b[k] :
                 index == 2ul ? (2ul * a[k] + b[k]) / 3ul
                              : (a[k] + 2ul * b[k]) / 3ul;
    }
    if (d32_t19_dxt_nv != 0ul && index >= 2ul) {
        d32_t19_dxt_nv_third(c0, c1, index, out);
    }
    if (kind == 3ul) {
        alpha = d32_t19_dxt_alpha4(x, y) * 17ul;
    } else if (kind == 5ul) {
        alpha = d32_t19_dxt5_alpha(x, y);
    }
    return (alpha << 24) | (out[0] << 16) | (out[1] << 8) | out[2];
}

/* A signed byte over 127. */
static float d32_t19_snorm(DWORD byte)
{
    long value = (long)(byte & 0xfful);

    if (value > 127l) {
        value -= 256l;
    }
    return (float)value / 127.0f;
}

static void d32_t19_sample(void *user, v9x_u32 stage, v9x_u32 count,
                           const float *coords, float rgba[4])
{
    int *unjudged = (int *)user;
    DWORD texel;
    DWORD face;
    float s;
    float t;

    if (d32_t19_dxt_kind != 0ul && stage == 0ul) {
        texel = d32_t19_dxt_texel(d32_t19_dxt_kind,
                                  d32_t19_index(coords[0], unjudged),
                                  d32_t19_index(coords[1], unjudged));
        rgba[0] = (float)((texel >> 16) & 0xfful) / 255.0f;
        rgba[1] = (float)((texel >> 8) & 0xfful) / 255.0f;
        rgba[2] = (float)(texel & 0xfful) / 255.0f;
        rgba[3] = (float)(texel >> 24) / 255.0f;
        return;
    }
    if (d32_t19_lum_kind != 0ul && stage == 0ul) {
        d32_t19_lum_rgba(d32_t19_lum_kind,
                         d32_t19_lum_texel(d32_t19_lum_kind,
                                           d32_t19_index(coords[0], unjudged),
                                           d32_t19_index(coords[1], unjudged)),
                         rgba);
        return;
    }
    if ((d32_t19_normal_stages & (1ul << stage)) != 0ul) {
        texel = d32_t19_normal_texel(d32_t19_index(coords[0], unjudged),
                                     d32_t19_index(coords[1], unjudged));
        rgba[0] = d32_t19_snorm(texel);
        rgba[1] = d32_t19_snorm(texel >> 8);
        rgba[2] = d32_t19_snorm(texel >> 16);
        rgba[3] = d32_t19_snorm(texel >> 24);
        return;
    }
    if ((d32_t19_cube_stages & (1ul << stage)) != 0ul && count >= 3ul) {
        face = d32_t19_face(coords, &s, &t);
        texel = d32_t19_face_texel(face, 0ul, d32_t19_index(s, unjudged),
                                   d32_t19_index(t, unjudged));
    } else {
        texel = d32_t19_texel(stage, d32_t19_index(coords[0], unjudged),
                              d32_t19_index(coords[1], unjudged));
    }
    rgba[0] = (float)((texel >> 16) & 0xfful) / 255.0f;
    rgba[1] = (float)((texel >> 8) & 0xfful) / 255.0f;
    rgba[2] = (float)(texel & 0xfful) / 255.0f;
    rgba[3] = (float)(texel >> 24) / 255.0f;
}

static DWORD d32_t19_unorm(float value)
{
    if (value <= 0.0f) {
        return 0ul;
    }
    if (value >= 1.0f) {
        return 255ul;
    }
    return (DWORD)d32_t19_to_long(value * 255.0f);
}

/* A D3DCOLOR as the shader's v0 or v1 sees it: r g b a, bytes over 255. */
static void d32_t19_colour(DWORD colour, float out[4])
{
    out[0] = (float)((colour >> 16) & 0xfful) / 255.0f;
    out[1] = (float)((colour >> 8) & 0xfful) / 255.0f;
    out[2] = (float)(colour & 0xfful) / 255.0f;
    out[3] = (float)(colour >> 24) / 255.0f;
}

/* Edge a->b's function at (px, py), quarter pixels; positive inside. */
static long d32_t19_edge(DWORD a, DWORD b, long px, long py)
{
    return (d32_t19_tri_x[b] - d32_t19_tri_x[a]) * (py - d32_t19_tri_y[a]) -
           (d32_t19_tri_y[b] - d32_t19_tri_y[a]) * (px - d32_t19_tri_x[a]);
}

static long d32_t19_isqrt(long value)
{
    long root = 0l;

    while ((root + 1l) * (root + 1l) <= value) {
        ++root;
    }
    return root;
}

static void d32_t19_key(const char *name, const char *field, DWORD value)
{
    char key[48];

    wsprintfA(key, "T19%s%s", name, field);
    d32_hx(key, value);
}

/*
 * The locked back buffer against the interpreter. Direct3D puts a pixel's
 * centre on its whole coordinate (the HAL moves vertices onto the engine's
 * x + 0.5 centres itself, d3d_core.c v9x_d3d_centre), so pixel (x, y) is
 * judged at (x, y): judging at x + 0.5 here would hold the driver to the
 * engine's rule and miss a missing half-pixel move. Inputs are the
 * vertices' attributes weighted by the edges opposite (rhw is 1, so
 * linear). Channels outside `mask` are not compared. Returns the verdict.
 */
/* A 565 pixel widened to X8R8G8B8 by repeating its top bits. */
static DWORD d32_t19_widen(DWORD pixel)
{
    DWORD r = (pixel >> 11) & 0x1ful;
    DWORD g = (pixel >> 5) & 0x3ful;
    DWORD b = pixel & 0x1ful;

    return (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) |
           ((b << 3) | (b >> 2));
}

/* The largest 8-bit channel difference inside mask. */
static DWORD d32_t19_diff(DWORD a, DWORD b, DWORD mask)
{
    DWORD error = 0ul;
    DWORD i;

    for (i = 0ul; i < 32ul; i += 8ul) {
        DWORD p = (a >> i) & 0xfful;
        DWORD q = (b >> i) & 0xfful;
        DWORD diff = p > q ? p - q : q - p;

        if (((mask >> i) & 0xfful) != 0ul && diff > error) {
            error = diff;
        }
    }
    return error;
}

/* An 8888 colour rounded to 565 and widened back, as the target holds
 * it. */
static DWORD d32_t19_through_565(DWORD colour)
{
    DWORD r = (((colour >> 16) & 0xfful) * 31ul + 127ul) / 255ul;
    DWORD g = (((colour >> 8) & 0xfful) * 63ul + 127ul) / 255ul;
    DWORD b = ((colour & 0xfful) * 31ul + 127ul) / 255ul;

    return d32_t19_widen((r << 11) | (g << 5) | b);
}

static const char *d32_t19_judge(DWORD program, const V9X_PS11_PROGRAM *parsed,
                                 const V9X_PS11_ENV *env,
                                 const D32_T19_VERTEX *vertex,
                                 const BYTE *bits, DWORD pitch, DWORD format)
{
    /* X8R8G8B8 and R5G6B5 keep no alpha: only an A8R8G8B8 target's is
     * compared. */
    DWORD mask = format == D32_D3DFMT_A8R8G8B8 ? 0xfffffffful : 0x00fffffful;
    int narrow = format == D32_D3DFMT_R5G6B5;
    DWORD guard = narrow ? d32_t19_through_565(D32_T19_GUARD) : D32_T19_GUARD;
    DWORD tolerance = narrow ? D32_T19_TOLERANCE_565 : D32_T19_TOLERANCE;
    const char *name = d32_t19_programs[program].name;
    /* A pixel dump of one row, named as Row= under [T19Dump] in
     * C:\V9XDIAG\T19DUMP.INI: each judged pixel's x, y, got, want and set
     * 1's coordinates times 1000, to C:\V9XDIAG\V9XT19D.TXT. For tracing a
     * mismatch the first and last bad pixel cannot place. */
    HANDLE dump = INVALID_HANDLE_VALUE;
    char dump_row[32];
    char dump_line[96];
    DWORD dump_written;
    DWORD kill_set = d32_t19_programs[program].kill_set;
    DWORD fog = d32_t19_programs[program].fog;
    V9X_PS11_PIXEL pixel;
    float attribute[3][6][4];
    float fog_rgba[4];
    float out[4];
    float sum;
    long area;
    long len[3];
    long e[3];
    long w[3];
    long px;
    long py;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD a;
    DWORD c;
    DWORD got;
    DWORD want;
    DWORD error;
    DWORD inside = 0ul;
    DWORD outside = 0ul;
    DWORD outside_drawn = 0ul;
    DWORD unjudged = 0ul;
    DWORD killed = 0ul;
    DWORD bad = 0ul;
    DWORD max_error = 0ul;
    DWORD first_bad = 0xfffffffful;
    DWORD first_got = 0ul;
    DWORD first_want = 0ul;
    DWORD last_bad = 0xfffffffful;
    DWORD last_got = 0ul;
    DWORD last_want = 0ul;
    int on_edge;
    int in;
    int kept;
    int lookup_unjudged;
    int got_guard;

    GetPrivateProfileStringA("T19Dump", "Row", "", dump_row,
                             sizeof(dump_row), "C:\\V9XDIAG\\T19DUMP.INI");
    if (dump_row[0] != '\0' && lstrcmpiA(dump_row, name) == 0) {
        dump = CreateFileA("C:\\V9XDIAG\\V9XT19D.TXT", GENERIC_WRITE, 0, 0,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    }
    d32_t19_key(name, "FpuStatus", (DWORD)d32_fpu_status());
    d32_t19_key(name, "FpuControl", (DWORD)d32_fpu_control());
    for (i = 0ul; i < 3ul; ++i) {
        d32_t19_colour(vertex[i].diffuse, attribute[i][0]);
        d32_t19_colour(vertex[i].specular, attribute[i][1]);
        for (a = 0ul; a < 4ul; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                attribute[i][2ul + a][c] = vertex[i].tc[a][c];
            }
        }
    }
    area = d32_t19_edge(0ul, 1ul, d32_t19_tri_x[2], d32_t19_tri_y[2]);
    for (i = 0ul; i < 3ul; ++i) {
        DWORD j = (i + 1ul) % 3ul;
        long dx = d32_t19_tri_x[j] - d32_t19_tri_x[i];
        long dy = d32_t19_tri_y[j] - d32_t19_tri_y[i];

        len[i] = d32_t19_isqrt(dx * dx + dy * dy);
    }

    for (y = 0ul; y < D32_T19_SIDE; ++y) {
        for (x = 0ul; x < D32_T19_SIDE; ++x) {
            px = (long)x * 4l;
            py = (long)y * 4l;
            on_edge = 0;
            in = 1;
            for (i = 0ul; i < 3ul; ++i) {
                e[i] = d32_t19_edge(i, (i + 1ul) % 3ul, px, py);
                if ((e[i] < 0l ? -e[i] : e[i]) * D32_T19_EDGE_SCALE < len[i]) {
                    on_edge = 1;
                }
                if (e[i] < 0l) {
                    in = 0;
                }
            }
            got = narrow ? d32_t19_widen(((const WORD *)(bits + y * pitch))[x])
                         : ((const DWORD *)(bits + y * pitch))[x];
            if (on_edge) {
                ++unjudged;
                continue;
            }

            want = guard;
            if (in) {
                /* The weight of vertex k is the edge opposite it. */
                w[0] = e[1];
                w[1] = e[2];
                w[2] = e[0];
                for (a = 0ul; a < 6ul; ++a) {
                    for (c = 0ul; c < 4ul; ++c) {
                        sum = 0.0f;
                        for (i = 0ul; i < 3ul; ++i) {
                            sum += (float)w[i] * attribute[i][a][c];
                        }
                        sum /= (float)area;
                        if (a < 2ul) {
                            pixel.v[a][c] = sum;
                        } else {
                            pixel.tc[a - 2ul][c] = sum;
                        }
                    }
                }
                lookup_unjudged = 0;
                if (kill_set != 0ul) {
                    for (c = 0ul; c < 3ul; ++c) {
                        sum = pixel.tc[kill_set - 1ul][c];
                        if ((sum < 0.0f ? -sum : sum) < D32_T19_KILL_MARGIN) {
                            lookup_unjudged = 1;
                        }
                    }
                }
                kept = v9x_ps11_run(parsed, env, &pixel, d32_t19_sample,
                                    &lookup_unjudged, out);
                if (lookup_unjudged) {
                    ++unjudged;
                    continue;
                }
                ++inside;
                /* Direct3D's fog after the shader: the result clamped,
                 * then (colour - fog) f + fog. f is the specular alpha
                 * for vertex fog; for LINEAR table fog it is (end - z) /
                 * (end - start) of the pixel's own Z, clamped, as a fog
                 * table is defined: the driver's per-vertex factor is
                 * exact for LINEAR over a Z linear in screen space. */
                if (kept && fog != D32_T19_FOG_NONE) {
                    float f = pixel.v[1][3];

                    if (fog == D32_T19_FOG_TABLE) {
                        sum = 0.0f;
                        for (i = 0ul; i < 3ul; ++i) {
                            sum += (float)w[i] * vertex[i].sz;
                        }
                        sum /= (float)area;
                        f = (D32_T19_FOG_END - sum) /
                            (D32_T19_FOG_END - D32_T19_FOG_START);
                        f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
                    }
                    d32_t19_colour(D32_T19_FOG_COLOR, fog_rgba);
                    for (c = 0ul; c < 4ul; ++c) {
                        out[c] = out[c] < 0.0f ? 0.0f
                               : out[c] > 1.0f ? 1.0f : out[c];
                    }
                    for (c = 0ul; c < 3ul; ++c) {
                        out[c] = (out[c] - fog_rgba[c]) * f + fog_rgba[c];
                    }
                }
                if (kept) {
                    want = (d32_t19_unorm(out[3]) << 24) |
                           (d32_t19_unorm(out[0]) << 16) |
                           (d32_t19_unorm(out[1]) << 8) |
                           d32_t19_unorm(out[2]);
                    if (narrow) {
                        want = d32_t19_through_565(want);
                    }
                } else {
                    ++killed;
                }
            } else {
                ++outside;
            }

            /* The guard is compared whole (within the mask); a colour
             * channel by channel, within the tolerance. */
            /* In 565 the clear's own rounding of the guard is the
             * hardware's, so the guard is matched within the tolerance. */
            got_guard = narrow
                ? d32_t19_diff(got, guard, mask) <= tolerance
                : (got & mask) == (guard & mask);
            error = 0ul;
            if (want == guard || got_guard) {
                error = (want == guard) == got_guard ? 0ul
                                                     : D32_T19_GUARD_ERROR;
            } else {
                for (i = 0ul; i < 32ul; i += 8ul) {
                    DWORD p = (got >> i) & 0xfful;
                    DWORD q = (want >> i) & 0xfful;
                    DWORD diff = p > q ? p - q : q - p;

                    if (((mask >> i) & 0xfful) == 0ul) {
                        continue;
                    }
                    if (diff > error) {
                        error = diff;
                    }
                }
            }
            if (error > max_error && error != D32_T19_GUARD_ERROR) {
                max_error = error;
            }
            if (!in && error != 0ul) {
                ++outside_drawn;
            }
            if (dump != INVALID_HANDLE_VALUE && in) {
                int length = wsprintfA(
                    dump_line, "%lu %lu %08lX %08lX %ld %ld %ld\r\n", x, y,
                    got, want, d32_t19_to_long(pixel.tc[1][0] * 1000.0f),
                    d32_t19_to_long(pixel.tc[1][1] * 1000.0f),
                    d32_t19_to_long(pixel.tc[1][2] * 1000.0f));

                WriteFile(dump, dump_line, (DWORD)length, &dump_written, 0);
            }
            if (error > tolerance) {
                ++bad;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                    first_want = want;
                }
                /* The last too: the first is at the triangle's corner,
                 * where every set's coordinates are near zero, so it
                 * cannot tell a wrong lookup from a wrong coordinate. */
                last_bad = (y << 16) | x;
                last_got = got;
                last_want = want;
            }
        }
    }

    if (dump != INVALID_HANDLE_VALUE) {
        CloseHandle(dump);
    }
    d32_t19_key(name, "Inside", inside);
    d32_t19_key(name, "Outside", outside);
    d32_t19_key(name, "OutsideDrawn", outside_drawn);
    d32_t19_key(name, "NotJudged", unjudged);
    d32_t19_key(name, "Killed", killed);
    d32_t19_key(name, "Mismatches", bad);
    d32_t19_key(name, "MaxChannelError", max_error);
    d32_t19_key(name, "FirstBadYX", first_bad);
    d32_t19_key(name, "FirstBadGot", first_got);
    d32_t19_key(name, "FirstBadWant", first_want);
    d32_t19_key(name, "LastBadYX", last_bad);
    d32_t19_key(name, "LastBadGot", last_got);
    d32_t19_key(name, "LastBadWant", last_want);
    if (bad != 0ul) {
        return "mismatch";
    }
    if (inside == 0ul) {
        return "no-pixels-judged";
    }
    return "pass";
}

/* Stage s's texture: 8x8 A8R8G8B8, managed, filled through LockRect. */
static HRESULT d32_t19_texture(D32_OBJECT *device, DWORD stage,
                               D32_OBJECT **texture)
{
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    long x;
    long y;

    *texture = 0;
    hr = ((d32_d3d8_create_texture_fn)device->vtbl[D3DDEV8_CREATE_TEXTURE])(
        device, (UINT)D32_T19_TEXELS, (UINT)D32_T19_TEXELS, 1u, 0ul,
        D32_D3DFMT_A8R8G8B8, D32_D3DPOOL_MANAGED, texture);
    if (hr != 0 || *texture == 0) {
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    d32_zero(&locked, sizeof(locked));
    hr = ((d32_d3d8_tex_lock_fn)(*texture)->vtbl[D3DTEX8_LOCK_RECT])(
        *texture, 0u, &locked, 0, 0ul);
    if (hr != 0 || locked.pBits == 0) {
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (y = 0l; y < D32_T19_TEXELS; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.pBits + y * locked.Pitch);

        for (x = 0l; x < D32_T19_TEXELS; ++x) {
            row[x] = d32_t19_texel(stage, x, y);
        }
    }
    return ((d32_d3d8_tex_unlock_fn)(*texture)->vtbl[D3DTEX8_UNLOCK_RECT])(
        *texture, 0u);
}

/* The normal map: one level, filled through LockRect. */
static HRESULT d32_t19_normal_texture(D32_OBJECT *device, D32_OBJECT **map)
{
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    long x;
    long y;

    *map = 0;
    hr = ((d32_d3d8_create_texture_fn)device->vtbl[D3DDEV8_CREATE_TEXTURE])(
        device, (UINT)D32_T19_TEXELS, (UINT)D32_T19_TEXELS, 1u, 0ul,
        D32_D3DFMT_Q8W8V8U8, D32_D3DPOOL_MANAGED, map);
    if (hr != 0 || *map == 0) {
        *map = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    d32_zero(&locked, sizeof(locked));
    hr = ((d32_d3d8_tex_lock_fn)(*map)->vtbl[D3DTEX8_LOCK_RECT])(
        *map, 0u, &locked, 0, 0ul);
    if (hr != 0 || locked.pBits == 0) {
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (y = 0l; y < D32_T19_TEXELS; ++y) {
        DWORD *row = (DWORD *)((BYTE *)locked.pBits + y * locked.Pitch);

        for (x = 0l; x < D32_T19_TEXELS; ++x) {
            row[x] = d32_t19_normal_texel(x, y);
        }
    }
    return ((d32_d3d8_tex_unlock_fn)(*map)->vtbl[D3DTEX8_UNLOCK_RECT])(
        *map, 0u);
}

/* A luminance bump map, kind 1 X8L8V8U8 or 2 L6V5U5: one level, filled
 * through LockRect. */
static HRESULT d32_t19_lum_texture(D32_OBJECT *device, DWORD kind,
                                   D32_OBJECT **map)
{
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    long x;
    long y;

    *map = 0;
    hr = ((d32_d3d8_create_texture_fn)device->vtbl[D3DDEV8_CREATE_TEXTURE])(
        device, (UINT)D32_T19_TEXELS, (UINT)D32_T19_TEXELS, 1u, 0ul,
        kind == 2ul ? D32_D3DFMT_L6V5U5 : D32_D3DFMT_X8L8V8U8,
        D32_D3DPOOL_MANAGED, map);
    if (hr != 0 || *map == 0) {
        *map = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    d32_zero(&locked, sizeof(locked));
    hr = ((d32_d3d8_tex_lock_fn)(*map)->vtbl[D3DTEX8_LOCK_RECT])(
        *map, 0u, &locked, 0, 0ul);
    if (hr != 0 || locked.pBits == 0) {
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (y = 0l; y < D32_T19_TEXELS; ++y) {
        BYTE *row = (BYTE *)locked.pBits + y * locked.Pitch;

        for (x = 0l; x < D32_T19_TEXELS; ++x) {
            DWORD texel = d32_t19_lum_texel(kind, x, y);

            if (kind == 2ul) {
                ((WORD *)row)[x] = (WORD)texel;
            } else {
                ((DWORD *)row)[x] = texel;
            }
        }
    }
    return ((d32_d3d8_tex_unlock_fn)(*map)->vtbl[D3DTEX8_UNLOCK_RECT])(
        *map, 0u);
}

/* A DXT texture, one level, its blocks written through LockRect: for
 * DXT3 eight bytes of 4-bit alphas, low nibble first, for DXT5 the two
 * alpha ends and 48 bits of 3-bit indices, texel 0 in the low bits; then
 * the colour block - two 565 colours and 2-bit indices, texel 0 in the
 * low bits. */
static HRESULT d32_t19_dxt_texture(D32_OBJECT *device, DWORD kind,
                                   D32_OBJECT **texture)
{
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    long bx;
    long by;
    long x;
    long y;

    *texture = 0;
    hr = ((d32_d3d8_create_texture_fn)device->vtbl[D3DDEV8_CREATE_TEXTURE])(
        device, (UINT)D32_T19_TEXELS, (UINT)D32_T19_TEXELS, 1u, 0ul,
        kind == 1ul ? D32_D3DFMT_DXT1 : kind == 3ul ? D32_D3DFMT_DXT3
                                                    : D32_D3DFMT_DXT5,
        D32_D3DPOOL_MANAGED, texture);
    if (hr != 0 || *texture == 0) {
        *texture = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    d32_zero(&locked, sizeof(locked));
    hr = ((d32_d3d8_tex_lock_fn)(*texture)->vtbl[D3DTEX8_LOCK_RECT])(
        *texture, 0u, &locked, 0, 0ul);
    if (hr != 0 || locked.pBits == 0) {
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    d32_hx(kind == 1ul ? "T19Dxt1Pitch" : kind == 3ul ? "T19Dxt3Pitch"
                                                      : "T19Dxt5Pitch",
           (DWORD)locked.Pitch);
    for (by = 0l; by < D32_T19_DXT_BLOCKS; ++by) {
        for (bx = 0l; bx < D32_T19_DXT_BLOCKS; ++bx) {
            BYTE *block = (BYTE *)locked.pBits + by * locked.Pitch +
                          bx * (kind == 1ul ? 8l : 16l);
            DWORD c0;
            DWORD c1;
            DWORD indices = 0ul;

            if (kind == 3ul) {
                for (y = 0l; y < 4l; ++y) {
                    for (x = 0l; x < 4l; x += 2l) {
                        block[y * 2l + x / 2l] = (BYTE)(
                            d32_t19_dxt_alpha4(bx * 4l + x, by * 4l + y) |
                            (d32_t19_dxt_alpha4(bx * 4l + x + 1l,
                                                by * 4l + y) << 4));
                    }
                }
                block += 8;
            } else if (kind == 5ul) {
                DWORD a0;
                DWORD a1;
                DWORD low = 0ul;    /* texels 0-7's indices, 24 bits */
                DWORD high = 0ul;   /* texels 8-15's */

                d32_t19_dxt5_ends(bx, by, &a0, &a1);
                for (y = 0l; y < 4l; ++y) {
                    for (x = 0l; x < 4l; ++x) {
                        DWORD i = d32_t19_dxt5_index(bx * 4l + x,
                                                     by * 4l + y);
                        long n = y * 4l + x;

                        if (n < 8l) {
                            low |= i << (3l * n);
                        } else {
                            high |= i << (3l * (n - 8l));
                        }
                    }
                }
                block[0] = (BYTE)a0;
                block[1] = (BYTE)a1;
                block[2] = (BYTE)low;
                block[3] = (BYTE)(low >> 8);
                block[4] = (BYTE)(low >> 16);
                block[5] = (BYTE)high;
                block[6] = (BYTE)(high >> 8);
                block[7] = (BYTE)(high >> 16);
                block += 8;
            }
            d32_t19_dxt_ends(bx, by, &c0, &c1);
            for (y = 0l; y < 4l; ++y) {
                for (x = 0l; x < 4l; ++x) {
                    indices |= d32_t19_dxt_index(bx * 4l + x, by * 4l + y)
                               << (2l * (y * 4l + x));
                }
            }
            block[0] = (BYTE)c0;
            block[1] = (BYTE)(c0 >> 8);
            block[2] = (BYTE)c1;
            block[3] = (BYTE)(c1 >> 8);
            block[4] = (BYTE)indices;
            block[5] = (BYTE)(indices >> 8);
            block[6] = (BYTE)(indices >> 16);
            block[7] = (BYTE)(indices >> 24);
        }
    }
    return ((d32_d3d8_tex_unlock_fn)(*texture)->vtbl[D3DTEX8_UNLOCK_RECT])(
        *texture, 0u);
}

/*
 * CubeMips: every level of every face, which Cube's magnified lookups never
 * reach. An 8x8 cube of four levels; level n of face f is drawn as a square
 * of 8 >> n pixels holding the whole face, so every pixel's level of detail
 * is n exactly and its centre a texel's centre. Four levels, because the
 * sampler is told where level 1 starts and finds levels 2 and 3 by the
 * chip's own spacing of the faces (docs\plans\ati-terascale-ps11.md, step
 * 6). A driver that samples a cube at level 0 alone (the GT218, GFX9) is
 * named so and not failed.
 *
 * The texel: red the face and x's second bit, green the level and x's
 * first, blue y, each step wider than 565's tolerance.
 */
#define D32_T19_MIP_LEVELS 4u
#define D32_T19_MIP_BADS   8ul

static D32_OBJECT *d32_t19_cube_mips;

static DWORD d32_t19_mip_texel(DWORD face, DWORD level, long x, long y)
{
    return 0xff000000ul |
           ((face * 40ul + ((DWORD)x >> 1 & 1ul) * 20ul + 5ul) << 16) |
           ((level * 64ul + ((DWORD)x & 1ul) * 32ul + 8ul) << 8) |
           ((DWORD)y * 32ul + 16ul);
}

/* The cube: each face and level filled through LockRect. */
static HRESULT d32_t19_cube_texture(D32_OBJECT *device, UINT levels,
                                    D32_OBJECT **cube)
{
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    DWORD face;
    DWORD level;
    long side;
    long x;
    long y;

    *cube = 0;
    hr = ((d32_d3d8_create_cube_fn)
          device->vtbl[D3DDEV8_CREATE_CUBE_TEXTURE])(
        device, (UINT)D32_T19_TEXELS, levels, 0ul,
        D32_D3DFMT_A8R8G8B8, D32_D3DPOOL_MANAGED, cube);
    if (hr != 0 || *cube == 0) {
        *cube = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (face = 0ul; face < 6ul; ++face) {
        for (level = 0ul; level < levels; ++level) {
            side = D32_T19_TEXELS >> level;
            d32_zero(&locked, sizeof(locked));
            hr = ((d32_d3d8_cube_lock_fn)(*cube)->vtbl[D3DCUBE8_LOCK_RECT])(
                *cube, face, (UINT)level, &locked, 0, 0ul);
            if (hr != 0 || locked.pBits == 0) {
                return hr != 0 ? hr : (HRESULT)0x80004005ul;
            }
            for (y = 0l; y < side; ++y) {
                DWORD *row = (DWORD *)((BYTE *)locked.pBits +
                                       y * locked.Pitch);

                for (x = 0l; x < side; ++x) {
                    row[x] = levels == D32_T19_CUBE_LEVELS
                                 ? d32_t19_face_texel(face, level, x, y)
                                 : d32_t19_mip_texel(face, level, x, y);
                }
            }
            hr = ((d32_d3d8_cube_unlock_fn)
                  (*cube)->vtbl[D3DCUBE8_UNLOCK_RECT])(*cube, face,
                                                        (UINT)level);
            if (hr != 0) {
                return hr;
            }
        }
    }
    return 0;
}

/* Stages 0 and 1 as a fixed-function row has them, or with no row as
 * Direct3D starts them, which the shader programs draw under; and the
 * bump matrix (env's stage 1 one) on the stage that holds it. */
static void d32_t19_fixed_states(D32_OBJECT *device,
                                 const D32_T19_FIXED *fixed,
                                 const V9X_PS11_ENV *env)
{
    static const D32_T19_FIXED defaults = {
        0ul,
        { D32_TOP_MODULATE, D32_TOP_DISABLE },
        { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
        { D32_TOP_SELECTARG1, D32_TOP_DISABLE },
        { D32_TA_TEXTURE, D32_TA_TEXTURE }, { D32_TA_CURRENT, D32_TA_CURRENT },
        0ul
    };
    d32_stage_state_fn tss =
        (d32_stage_state_fn)device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    const D32_T19_FIXED *row = fixed != 0 ? fixed : &defaults;
    DWORD holder = row->bump_stage0 != 0ul ? 0ul : 1ul;
    DWORD stage;
    DWORD k;

    for (stage = 0ul; stage < 2ul; ++stage) {
        tss(device, stage, D32_TSS_COLOROP, row->op[stage]);
        tss(device, stage, D32_TSS_COLORARG1, row->arg1[stage]);
        tss(device, stage, D32_TSS_COLORARG2, row->arg2[stage]);
        tss(device, stage, D32_TSS_ALPHAOP, row->alpha_op[stage]);
        tss(device, stage, D32_TSS_ALPHAARG1, row->alpha_arg1[stage]);
        tss(device, stage, D32_TSS_ALPHAARG2, row->alpha_arg2[stage]);
        for (k = 0ul; k < 4ul; ++k) {
            tss(device, stage, D32_D3DTSS_BUMPENVMAT00 + k,
                d32_float_bits(stage == holder ? env->bump[1][k] : 0.0f));
        }
    }
    tss(device, 2ul, D32_TSS_COLOROP,
        row->stage2[0] != 0ul ? row->stage2[0] : D32_TOP_DISABLE);
    tss(device, 2ul, D32_TSS_COLORARG1, row->stage2[1]);
    tss(device, 2ul, D32_TSS_COLORARG2, row->stage2[2]);
    tss(device, 2ul, D32_TSS_ALPHAOP,
        row->stage2[3] != 0ul ? row->stage2[3] : D32_TOP_DISABLE);
    tss(device, 2ul, D32_TSS_ALPHAARG1, row->stage2[4]);
    tss(device, 2ul, D32_TSS_ALPHAARG2, row->stage2[5]);
}

/* One program drawn and judged; 1 when it passes. */
/*
 * T19 Lines: a line and a point drawn under a pixel shader. A program of
 * the application's own sends its points and lines through the HAL's
 * shader path, which drew none until 2026-12-03 (no point or line sink:
 * counted undrawn). mov r0, v0 over a constant colour; the line from
 * (8, 20) to (40, 20) lights row 20 from x 8 to 39, the point (50, 30)
 * one pixel, each judged at pixels inside and beside it.
 */
#define D32_T19_LINE_COLOUR  0xff20c040ul
#define D32_T19_POINT_COLOUR 0xff4080e0ul
#define D32_D3DPT_POINTLIST  1ul
#define D32_D3DPT_LINELIST   2ul

static const DWORD d32_t19_lines_tokens[] = {
    D32_PT_VER11,
    D32_PT_MOV, D32_PT_TO_R(0), D32_PT_V(0),
    D32_PT_END
};

/* One pixel of the back buffer, as X8R8G8B8. */
static DWORD d32_t19_pixel(const BYTE *bits, DWORD pitch, DWORD format,
                           DWORD x, DWORD y)
{
    if (format == D32_D3DFMT_R5G6B5) {
        return d32_t19_widen(((const WORD *)(bits + y * pitch))[x]);
    }
    return ((const DWORD *)(bits + y * pitch))[x] & 0x00fffffful;
}

/* Every channel within T19's tolerance of want, as stored at this format:
 * VMware's host stores green C0h in 565 as 48 of 63, where rounding gives 47
 * (boot 47), and the 2 asked of both formats until then called that wrong. */
static int d32_t19_near(DWORD got, DWORD want, DWORD format)
{
    long tolerance = (long)(format == D32_D3DFMT_R5G6B5
                                ? D32_T19_TOLERANCE_565
                                : D32_T19_TOLERANCE);
    DWORD shift;

    if (format == D32_D3DFMT_R5G6B5) {
        want = d32_t19_through_565(want);
    }
    for (shift = 0ul; shift < 24ul; shift += 8ul) {
        long a = (long)((got >> shift) & 0xfful);
        long b = (long)((want >> shift) & 0xfful);

        if (a - b > tolerance || b - a > tolerance) {
            return 0;
        }
    }
    return 1;
}

static DWORD d32_t19_lines(D32_OBJECT *device, DWORD format)
{
    static const DWORD inside[3][2] = { { 12ul, 20ul }, { 30ul, 20ul },
                                        { 50ul, 30ul } };
    static const DWORD outside[3][2] = { { 30ul, 22ul }, { 45ul, 20ul },
                                         { 52ul, 30ul } };
    D32_T19_VERTEX line[2];
    D32_T19_VERTEX point;
    D32_D3DLOCKED_RECT locked;
    D32_OBJECT *back = 0;
    const char *verdict = "draw-failed";
    DWORD handle = 0ul;
    DWORD k;
    DWORD got;
    DWORD bad = 0ul;
    HRESULT create_hr;
    HRESULT set_hr = (HRESULT)0x80004005ul;
    HRESULT line_hr = (HRESULT)0x80004005ul;
    HRESULT point_hr = (HRESULT)0x80004005ul;
    HRESULT back_hr;
    HRESULT lock_hr = (HRESULT)0x80004005ul;

    d32_line("T19Program", "Lines");
    d32_zero(line, sizeof(line));
    d32_zero(&point, sizeof(point));
    for (k = 0ul; k < 2ul; ++k) {
        line[k].sx = k == 0ul ? 8.0f : 40.0f;
        line[k].sy = 20.0f;
        line[k].sz = 0.5f;
        line[k].rhw = 1.0f;
        line[k].diffuse = D32_T19_LINE_COLOUR;
    }
    point.sx = 50.0f;
    point.sy = 30.0f;
    point.sz = 0.5f;
    point.rhw = 1.0f;
    point.diffuse = D32_T19_POINT_COLOUR;

    ((d32_clear7_fn)device->vtbl[D3DDEV8_CLEAR])(
        device, 0ul, 0, D32_D3DCLEAR_TARGET, D32_T19_GUARD, 1.0f, 0ul);
    ((d32_scene_fn)device->vtbl[D3DDEV8_BEGIN_SCENE])(device);
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D32_RS_FOGENABLE, 0ul);
    create_hr = ((d32_d3d8_create_ps_fn)
                 device->vtbl[D3DDEV8_CREATE_PIXEL_SHADER])(
        device, d32_t19_lines_tokens, &handle);
    if (create_hr == 0) {
        set_hr = ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(
            device, handle);
    }
    if (create_hr == 0 && set_hr == 0) {
        line_hr = ((d32_d3d8_draw_up_fn)
                   device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
            device, D32_D3DPT_LINELIST, 1u, line,
            (UINT)sizeof(D32_T19_VERTEX));
        point_hr = ((d32_d3d8_draw_up_fn)
                    device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
            device, D32_D3DPT_POINTLIST, 1u, &point,
            (UINT)sizeof(D32_T19_VERTEX));
    }
    ((d32_scene_fn)device->vtbl[D3DDEV8_END_SCENE])(device);
    back_hr = ((d32_d3d8_back_buffer_fn)device->vtbl[D3DDEV8_GET_BACK_BUFFER])(
        device, 0u, D32_D3DBACKBUFFER_TYPE_MONO, &back);
    d32_zero(&locked, sizeof(locked));
    if (back_hr == 0 && back != 0) {
        lock_hr = ((d32_d3d8_surf_lock_fn)back->vtbl[D3DSURF8_LOCK_RECT])(
            back, &locked, 0, D32_D3DLOCK_READONLY);
    }
    d32_hx("T19LinesCreateHr", (DWORD)create_hr);
    d32_hx("T19LinesLineHr", (DWORD)line_hr);
    d32_hx("T19LinesPointHr", (DWORD)point_hr);
    if (line_hr == 0 && point_hr == 0 && lock_hr == 0 &&
        locked.pBits != 0) {
        for (k = 0ul; k < 3ul; ++k) {
            got = d32_t19_pixel((const BYTE *)locked.pBits,
                                (DWORD)locked.Pitch, format, inside[k][0],
                                inside[k][1]);
            if (!d32_t19_near(got, k < 2ul ? D32_T19_LINE_COLOUR
                                           : D32_T19_POINT_COLOUR,
                              format)) {
                ++bad;
                if (bad == 1ul) {
                    d32_hx("T19LinesFirstBad", (inside[k][0] << 16) |
                                               inside[k][1]);
                    d32_hx("T19LinesFirstGot", got);
                }
            }
            got = d32_t19_pixel((const BYTE *)locked.pBits,
                                (DWORD)locked.Pitch, format, outside[k][0],
                                outside[k][1]);
            if (!d32_t19_near(got, D32_T19_GUARD, format)) {
                ++bad;
                if (bad == 1ul) {
                    d32_hx("T19LinesFirstBad", (outside[k][0] << 16) |
                                               outside[k][1]);
                    d32_hx("T19LinesFirstGot", got);
                }
            }
        }
        verdict = bad == 0ul ? "pass" : "mismatch";
    }
    if (lock_hr == 0) {
        ((d32_d3d8_surf_unlock_fn)back->vtbl[D3DSURF8_UNLOCK_RECT])(back);
    }
    if (back != 0) {
        ((d32_release_fn)back->vtbl[COM_RELEASE])(back);
    }
    if (create_hr == 0) {
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device,
                                                                   0ul);
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_DELETE_PIXEL_SHADER])(
            device, handle);
    }
    d32_line("T19LinesVerdict", verdict);
    return lstrcmpA(verdict, "pass") == 0 ? 1ul : 0ul;
}

/*
 * Culling under a 1.x shader, one row (2026-12-29): the core's shader path
 * drew every triangle whatever D3DRS_CULLMODE said, on every engine, so a
 * wall seen from inside covered 3DMark 2001's archers. One triangle of each
 * winding under each mode, T11's rule: CW removes what runs clockwise on
 * the screen, CCW the other. Each has a 20-pixel cell of its own.
 */
#define D32_T19_CULL_SIDE 16.0f

static DWORD d32_t19_cull_row(D32_OBJECT *device, DWORD format)
{
    static const DWORD modes[3] = { D3DCULL_NONE, D3DCULL_CW, D3DCULL_CCW };
    D32_T19_VERTEX v[3];
    D32_D3DLOCKED_RECT locked;
    D32_OBJECT *back = 0;
    const char *verdict = "draw-failed";
    char key[32];
    DWORD handle = 0ul;
    DWORD cell;
    DWORD k;
    DWORD bad = 0ul;
    DWORD failed = 0ul;
    HRESULT hr;
    HRESULT lock_hr = (HRESULT)0x80004005ul;

    d32_line("T19Program", "Cull");
    ((d32_clear7_fn)device->vtbl[D3DDEV8_CLEAR])(
        device, 0ul, 0, D32_D3DCLEAR_TARGET, D32_T19_GUARD, 1.0f, 0ul);
    hr = ((d32_d3d8_create_ps_fn)device->vtbl[D3DDEV8_CREATE_PIXEL_SHADER])(
        device, d32_t19_lines_tokens, &handle);
    if (hr != 0) {
        d32_hx("T19CullCreateHr", (DWORD)hr);
        d32_line("T19CullVerdict", "no-shader");
        return 0ul;
    }
    ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device,
                                                               handle);
    ((d32_scene_fn)device->vtbl[D3DDEV8_BEGIN_SCENE])(device);
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D32_RS_FOGENABLE, 0ul);
    for (cell = 0ul; cell < 6ul; ++cell) {
        float x = 2.0f + 20.0f * (float)(long)(cell % 3ul);
        float y = 2.0f + 20.0f * (float)(long)(cell / 3ul);

        ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
            device, D3DRENDERSTATE_CULLMODE, modes[cell % 3ul]);
        d32_zero(v, sizeof(v));
        for (k = 0ul; k < 3ul; ++k) {
            v[k].sx = x;
            v[k].sy = y;
            v[k].sz = 0.5f;
            v[k].rhw = 1.0f;
            v[k].diffuse = D32_T19_LINE_COLOUR;
        }
        /* Along the top and down the left, clockwise; or the other way. */
        v[cell < 3ul ? 1 : 2].sx = x + D32_T19_CULL_SIDE;
        v[cell < 3ul ? 2 : 1].sy = y + D32_T19_CULL_SIDE;
        if (((d32_d3d8_draw_up_fn)device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
                device, D3DPT_TRIANGLELIST, 1u, v,
                (UINT)sizeof(D32_T19_VERTEX)) != 0) {
            ++failed;
        }
    }
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    ((d32_scene_fn)device->vtbl[D3DDEV8_END_SCENE])(device);
    ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device, 0ul);
    ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_DELETE_PIXEL_SHADER])(device,
                                                                  handle);
    hr = ((d32_d3d8_back_buffer_fn)device->vtbl[D3DDEV8_GET_BACK_BUFFER])(
        device, 0u, D32_D3DBACKBUFFER_TYPE_MONO, &back);
    d32_zero(&locked, sizeof(locked));
    if (hr == 0 && back != 0) {
        lock_hr = ((d32_d3d8_surf_lock_fn)back->vtbl[D3DSURF8_LOCK_RECT])(
            back, &locked, 0, D32_D3DLOCK_READONLY);
    }
    if (failed == 0ul && lock_hr == 0 && locked.pBits != 0) {
        for (cell = 0ul; cell < 6ul; ++cell) {
            DWORD mode = modes[cell % 3ul];
            int kept = mode == D3DCULL_NONE ||
                       (mode == D3DCULL_CW) == (cell >= 3ul);
            DWORD got = d32_t19_pixel((const BYTE *)locked.pBits,
                                      (DWORD)locked.Pitch, format,
                                      7ul + 20ul * (cell % 3ul),
                                      7ul + 20ul * (cell / 3ul));

            if (!d32_t19_near(got, kept ? D32_T19_LINE_COLOUR
                                        : D32_T19_GUARD, format)) {
                wsprintfA(key, "T19CullCell%luGot", cell);
                d32_hx(key, got);
                ++bad;
            }
        }
        verdict = bad == 0ul ? "pass" : "mismatch";
    }
    if (lock_hr == 0) {
        ((d32_d3d8_surf_unlock_fn)back->vtbl[D3DSURF8_UNLOCK_RECT])(back);
    }
    if (back != 0) {
        ((d32_release_fn)back->vtbl[COM_RELEASE])(back);
    }
    d32_line("T19CullVerdict", verdict);
    return lstrcmpA(verdict, "pass") == 0 ? 1ul : 0ul;
}

/* The direction to (s, t) of a face, the major axis 1: d32_t19_face's
 * table read backwards. */
static void d32_t19_face_direction(DWORD face, float s, float t, float *d)
{
    float sc = 2.0f * s - 1.0f;
    float tc = 2.0f * t - 1.0f;

    if (face < 2ul) {
        d[0] = face == 0ul ? 1.0f : -1.0f;
        d[1] = -tc;
        d[2] = face == 0ul ? -sc : sc;
    } else if (face < 4ul) {
        d[0] = sc;
        d[1] = face == 2ul ? 1.0f : -1.0f;
        d[2] = face == 2ul ? tc : -tc;
    } else {
        d[0] = face == 4ul ? sc : -sc;
        d[1] = -tc;
        d[2] = face == 4ul ? 1.0f : -1.0f;
    }
}

static DWORD d32_t19_cube_mip_row(D32_OBJECT *device, DWORD format)
{
    static const DWORD tokens[] = {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(1),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(1),
        D32_PT_END
    };
    static const BYTE right[6] = { 0, 1, 0, 1, 1, 0 };
    static const BYTE down[6] = { 0, 0, 1, 0, 1, 1 };
    static D32_T19_VERTEX vertex[6];
    D32_D3DLOCKED_RECT locked;
    D32_OBJECT *back = 0;
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    const char *verdict = "draw-failed";
    char key[48];
    DWORD handle = 0ul;
    DWORD bad[D32_T19_MIP_LEVELS];
    DWORD bads = 0ul;
    DWORD level0 = 0ul;
    DWORD face;
    DWORD level;
    DWORD k;
    DWORD got;
    DWORD want;
    long side;
    long x;
    long y;
    HRESULT hr;
    HRESULT lock_hr = (HRESULT)0x80004005ul;

    d32_line("T19Program", "CubeMips");
    if (d32_t19_cube_mips == 0) {
        d32_line("T19CubeMipsVerdict", "skip-no-cube");
        return 1ul;
    }
    ((d32_clear7_fn)device->vtbl[D3DDEV8_CLEAR])(
        device, 0ul, 0, D32_D3DCLEAR_TARGET, D32_T19_GUARD, 1.0f, 0ul);
    ((d32_scene_fn)device->vtbl[D3DDEV8_BEGIN_SCENE])(device);
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D32_RS_FOGENABLE, 0ul);
    ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
        device, 1ul, d32_t19_cube_mips);
    tss(device, 1ul, D32_TSS_MIPFILTER, D32_D3DTEXF_POINT);
    hr = ((d32_d3d8_create_ps_fn)device->vtbl[D3DDEV8_CREATE_PIXEL_SHADER])(
        device, tokens, &handle);
    if (hr == 0) {
        hr = ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(
            device, handle);
    }
    /* Face f, level n: a square at (8f, 8n), its edges half a pixel up and
     * left of the first pixel's centre. */
    for (face = 0ul; face < 6ul; ++face) {
        for (level = 0ul; level < D32_T19_MIP_LEVELS; ++level) {
            side = D32_T19_TEXELS >> level;
            d32_zero(vertex, sizeof(vertex));
            for (k = 0ul; k < 6ul; ++k) {
                vertex[k].sx = (float)(long)(face * 8ul) - 0.5f +
                               (right[k] != 0u ? (float)side : 0.0f);
                vertex[k].sy = (float)(long)(level * 8ul) - 0.5f +
                               (down[k] != 0u ? (float)side : 0.0f);
                vertex[k].sz = 0.5f;
                vertex[k].rhw = 1.0f;
                vertex[k].diffuse = 0xfffffffful;
                d32_t19_face_direction(face, right[k] != 0u ? 1.0f : 0.0f,
                                       down[k] != 0u ? 1.0f : 0.0f,
                                       vertex[k].tc[1]);
                vertex[k].tc[1][3] = 1.0f;
            }
            if (hr == 0) {
                hr = ((d32_d3d8_draw_up_fn)
                      device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
                    device, D3DPT_TRIANGLELIST, 2u, vertex,
                    (UINT)sizeof(D32_T19_VERTEX));
            }
        }
    }
    d32_hx("T19CubeMipsDrawHr", (DWORD)hr);
    ((d32_scene_fn)device->vtbl[D3DDEV8_END_SCENE])(device);
    d32_zero(&locked, sizeof(locked));
    if (((d32_d3d8_back_buffer_fn)device->vtbl[D3DDEV8_GET_BACK_BUFFER])(
            device, 0u, D32_D3DBACKBUFFER_TYPE_MONO, &back) == 0 &&
        back != 0) {
        lock_hr = ((d32_d3d8_surf_lock_fn)back->vtbl[D3DSURF8_LOCK_RECT])(
            back, &locked, 0, D32_D3DLOCK_READONLY);
    }
    if (hr == 0 && lock_hr == 0 && locked.pBits != 0) {
        for (level = 0ul; level < D32_T19_MIP_LEVELS; ++level) {
            side = D32_T19_TEXELS >> level;
            bad[level] = 0ul;
            for (k = 0ul; k < 6ul * (DWORD)(side * side); ++k) {
                long tx;
                long ty;
                int found = 0;

                face = k / (DWORD)(side * side);
                x = (long)(k % (DWORD)side);
                y = (long)(k / (DWORD)side) % side;
                want = d32_t19_mip_texel(face, level, x, y);
                got = d32_t19_pixel((const BYTE *)locked.pBits,
                                    (DWORD)locked.Pitch, format,
                                    face * 8ul + (DWORD)x,
                                    level * 8ul + (DWORD)y);
                if (d32_t19_near(got, want, format)) {
                    continue;
                }
                ++bad[level];
                ++bads;
                for (ty = 0l; ty < D32_T19_TEXELS && !found; ++ty) {
                    for (tx = 0l; tx < 4l && !found; ++tx) {
                        found = d32_t19_near(
                            got, d32_t19_mip_texel(face, 0ul, tx, ty),
                            format);
                    }
                }
                if (found) {
                    ++level0;
                }
                if (bads <= D32_T19_MIP_BADS) {
                    /* face, level, x and y, four bits each. */
                    wsprintfA(key, "T19CubeMipsBad%luAt", bads);
                    d32_hx(key, (face << 12) | (level << 8) |
                                ((DWORD)x << 4) | (DWORD)y);
                    wsprintfA(key, "T19CubeMipsBad%luGot", bads);
                    d32_hx(key, got);
                    wsprintfA(key, "T19CubeMipsBad%luWant", bads);
                    d32_hx(key, want & 0x00fffffful);
                }
            }
            wsprintfA(key, "T19CubeMipsLevel%luBad", level);
            d32_hx(key, bad[level]);
        }
        verdict = bads == 0ul ? "pass"
                  : bad[0] == 0ul && level0 == bads ? "level0-only"
                                                    : "mismatch";
    }
    if (lock_hr == 0) {
        ((d32_d3d8_surf_unlock_fn)back->vtbl[D3DSURF8_UNLOCK_RECT])(back);
    }
    if (back != 0) {
        ((d32_release_fn)back->vtbl[COM_RELEASE])(back);
    }
    if (handle != 0ul) {
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device,
                                                                   0ul);
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_DELETE_PIXEL_SHADER])(
            device, handle);
    }
    tss(device, 1ul, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
    ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
        device, 1ul, d32_t19_stage1);
    d32_line("T19CubeMipsVerdict", verdict);
    return lstrcmpA(verdict, "pass") == 0 ||
           lstrcmpA(verdict, "level0-only") == 0 ? 1ul : 0ul;
}

/*
 * DXT mip chains, square and not: every level of a DXT1, DXT3 and DXT5
 * chain drawn at its own size, one level a frame, by a pixel shader and by
 * the fixed function. Each block is one colour, which names its level and
 * its place in it, so a level or a block read from elsewhere shows whatever
 * the decoder's rounding (the Dxt rows judge the decoding). Then a cube of
 * each format, every level of every face, a block's colour naming its face
 * too.
 */
#define D32_T19_DXT_MIPS_BADS 4ul
#define D32_T19_DXT_CUBE_SIDE 16ul
#define D32_T19_NO_FACE       0xfffffffful

static DWORD d32_t19_dxt_mip_565(DWORD face, DWORD level, DWORD bx, DWORD by)
{
    if (face != D32_T19_NO_FACE) {
        return ((face * 4ul + 3ul) << 11) | ((level * 12ul + 3ul) << 5) |
               (by * 8ul + bx * 2ul + 1ul);
    }
    return ((level * 4ul + 3ul) << 11) | ((bx * 4ul + 3ul) << 5) |
           (by * 2ul + 1ul);
}

static UINT d32_t19_dxt_mip_levels(DWORD wide, DWORD high)
{
    DWORD longest = wide > high ? wide : high;
    UINT levels = 1u;

    while (longest > 1ul) {
        longest >>= 1;
        ++levels;
    }
    return levels;
}

/* One level's blocks into locked, alpha 1: DXT3's nibbles all 15, DXT5's
 * first end 255 and every index 0. */
static void d32_t19_dxt_mip_fill(const D32_D3DLOCKED_RECT *locked,
                                 DWORD kind, DWORD face, DWORD level,
                                 DWORD wide, DWORD high)
{
    DWORD bx;
    DWORD by;

    for (by = 0ul; by * 4ul < high; ++by) {
        for (bx = 0ul; bx * 4ul < wide; ++bx) {
            DWORD *block = (DWORD *)((BYTE *)locked->pBits +
                                     (long)by * locked->Pitch +
                                     bx * (kind == 1ul ? 8ul : 16ul));
            DWORD c = d32_t19_dxt_mip_565(face, level, bx, by);

            if (kind == 3ul) {
                *block++ = 0xfffffffful;
                *block++ = 0xfffffffful;
            } else if (kind == 5ul) {
                *block++ = 0x000000fful;
                *block++ = 0ul;
            }
            block[0] = c | (c << 16);
            block[1] = 0ul;
        }
    }
}

static HRESULT d32_t19_dxt_cube_texture(D32_OBJECT *device, DWORD kind,
                                        D32_OBJECT **cube)
{
    UINT levels = d32_t19_dxt_mip_levels(D32_T19_DXT_CUBE_SIDE,
                                         D32_T19_DXT_CUBE_SIDE);
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    DWORD face;
    UINT level;

    *cube = 0;
    hr = ((d32_d3d8_create_cube_fn)
          device->vtbl[D3DDEV8_CREATE_CUBE_TEXTURE])(
        device, (UINT)D32_T19_DXT_CUBE_SIDE, levels, 0ul,
        kind == 1ul ? D32_D3DFMT_DXT1 : kind == 3ul ? D32_D3DFMT_DXT3
                                                    : D32_D3DFMT_DXT5,
        D32_D3DPOOL_MANAGED, cube);
    if (hr != 0 || *cube == 0) {
        *cube = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (face = 0ul; face < 6ul; ++face) {
        for (level = 0u; level < levels; ++level) {
            d32_zero(&locked, sizeof(locked));
            hr = ((d32_d3d8_cube_lock_fn)(*cube)->vtbl[D3DCUBE8_LOCK_RECT])(
                *cube, face, level, &locked, 0, 0ul);
            if (hr != 0 || locked.pBits == 0) {
                return hr != 0 ? hr : (HRESULT)0x80004005ul;
            }
            d32_t19_dxt_mip_fill(&locked, kind, face, level,
                                 D32_T19_DXT_CUBE_SIDE >> level,
                                 D32_T19_DXT_CUBE_SIDE >> level);
            hr = ((d32_d3d8_cube_unlock_fn)
                  (*cube)->vtbl[D3DCUBE8_UNLOCK_RECT])(*cube, face, level);
            if (hr != 0) {
                return hr;
            }
        }
    }
    return 0;
}

static HRESULT d32_t19_dxt_mip_texture(D32_OBJECT *device, DWORD kind,
                                       DWORD wide, DWORD high,
                                       D32_OBJECT **texture)
{
    UINT levels = d32_t19_dxt_mip_levels(wide, high);
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    UINT level;

    *texture = 0;
    hr = ((d32_d3d8_create_texture_fn)device->vtbl[D3DDEV8_CREATE_TEXTURE])(
        device, (UINT)wide, (UINT)high, levels, 0ul,
        kind == 1ul ? D32_D3DFMT_DXT1 : kind == 3ul ? D32_D3DFMT_DXT3
                                                    : D32_D3DFMT_DXT5,
        D32_D3DPOOL_MANAGED, texture);
    if (hr != 0 || *texture == 0) {
        *texture = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (level = 0u; level < levels; ++level) {
        d32_zero(&locked, sizeof(locked));
        hr = ((d32_d3d8_tex_lock_fn)(*texture)->vtbl[D3DTEX8_LOCK_RECT])(
            *texture, level, &locked, 0, 0ul);
        if (hr != 0 || locked.pBits == 0) {
            return hr != 0 ? hr : (HRESULT)0x80004005ul;
        }
        d32_t19_dxt_mip_fill(&locked, kind, D32_T19_NO_FACE, level, wide,
                             high);
        hr = ((d32_d3d8_tex_unlock_fn)
              (*texture)->vtbl[D3DTEX8_UNLOCK_RECT])(*texture, level);
        if (hr != 0) {
            return hr;
        }
        wide = wide > 1ul ? wide >> 1 : 1ul;
        high = high > 1ul ? high >> 1 : 1ul;
    }
    return 0;
}

/* One level drawn at the target's corner and judged, the target around it
 * too; how many pixels are wrong, or all of them when nothing was drawn. */
static DWORD d32_t19_dxt_mip_level(D32_OBJECT *device, const char *name,
                                   DWORD face, DWORD level, DWORD wide,
                                   DWORD high, DWORD format, DWORD *reported)
{
    static const BYTE right[6] = { 0, 1, 0, 1, 1, 0 };
    static const BYTE down[6] = { 0, 0, 1, 0, 1, 1 };
    static D32_T19_VERTEX vertex[6];
    D32_D3DLOCKED_RECT locked;
    D32_OBJECT *back = 0;
    HRESULT hr;
    HRESULT lock_hr = (HRESULT)0x80004005ul;
    char key[64];
    DWORD bad = 0ul;
    DWORD got;
    DWORD want;
    DWORD c;
    DWORD x;
    DWORD y;
    DWORD k;

    d32_zero(vertex, sizeof(vertex));
    for (k = 0ul; k < 6ul; ++k) {
        vertex[k].sx = (right[k] != 0u ? (float)(long)wide : 0.0f) - 0.5f;
        vertex[k].sy = (down[k] != 0u ? (float)(long)high : 0.0f) - 0.5f;
        vertex[k].sz = 0.5f;
        vertex[k].rhw = 1.0f;
        vertex[k].diffuse = 0xfffffffful;
        vertex[k].tc[0][0] = right[k] != 0u ? 1.0f : 0.0f;
        vertex[k].tc[0][1] = down[k] != 0u ? 1.0f : 0.0f;
        if (face != D32_T19_NO_FACE) {
            d32_t19_face_direction(face, vertex[k].tc[0][0],
                                   vertex[k].tc[0][1], vertex[k].tc[0]);
        }
        vertex[k].tc[0][3] = 1.0f;
    }
    ((d32_clear7_fn)device->vtbl[D3DDEV8_CLEAR])(
        device, 0ul, 0, D32_D3DCLEAR_TARGET, D32_T19_GUARD, 1.0f, 0ul);
    ((d32_scene_fn)device->vtbl[D3DDEV8_BEGIN_SCENE])(device);
    hr = ((d32_d3d8_draw_up_fn)device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
        device, D3DPT_TRIANGLELIST, 2u, vertex,
        (UINT)sizeof(D32_T19_VERTEX));
    ((d32_scene_fn)device->vtbl[D3DDEV8_END_SCENE])(device);
    d32_zero(&locked, sizeof(locked));
    if (((d32_d3d8_back_buffer_fn)device->vtbl[D3DDEV8_GET_BACK_BUFFER])(
            device, 0u, D32_D3DBACKBUFFER_TYPE_MONO, &back) == 0 &&
        back != 0) {
        lock_hr = ((d32_d3d8_surf_lock_fn)back->vtbl[D3DSURF8_LOCK_RECT])(
            back, &locked, 0, D32_D3DLOCK_READONLY);
    }
    if (hr != 0 || lock_hr != 0 || locked.pBits == 0) {
        bad = wide * high;
    } else {
        for (k = 0ul; k < D32_T19_SIDE * D32_T19_SIDE; ++k) {
            x = k % D32_T19_SIDE;
            y = k / D32_T19_SIDE;
            want = D32_T19_GUARD;
            if (x < wide && y < high) {
                c = d32_t19_dxt_mip_565(face, level, x / 4ul, y / 4ul);
                want = (((c >> 11) * 255ul / 31ul) << 16) |
                       ((((c >> 5) & 63ul) * 255ul / 63ul) << 8) |
                       ((c & 31ul) * 255ul / 31ul);
            }
            got = d32_t19_pixel((const BYTE *)locked.pBits,
                                (DWORD)locked.Pitch, format, x, y);
            if (d32_t19_near(got, want, format)) {
                continue;
            }
            ++bad;
            if (*reported < D32_T19_DXT_MIPS_BADS) {
                ++*reported;
                /* face, level, x and y, eight bits each. */
                wsprintfA(key, "%sBad%luAt", name, *reported);
                d32_hx(key, (face << 24) | (level << 16) | (x << 8) | y);
                wsprintfA(key, "%sBad%luGot", name, *reported);
                d32_hx(key, got);
                wsprintfA(key, "%sBad%luWant", name, *reported);
                d32_hx(key, want & 0x00fffffful);
            }
        }
    }
    if (lock_hr == 0) {
        ((d32_d3d8_surf_unlock_fn)back->vtbl[D3DSURF8_UNLOCK_RECT])(back);
    }
    if (back != 0) {
        ((d32_release_fn)back->vtbl[COM_RELEASE])(back);
    }
    return bad;
}

static DWORD d32_t19_dxt_mip_row(D32_OBJECT *device, DWORD format)
{
    static const DWORD tokens[] = {
        D32_PT_VER11,
        D32_PT_TEX, D32_PT_TO_T(0),
        D32_PT_MOV, D32_PT_TO_R(0), D32_PT_T(0),
        D32_PT_END
    };
    static const DWORD sizes[4][2] = { { 64ul, 64ul }, { 64ul, 16ul },
                                       { 16ul, 64ul }, { 8ul, 64ul } };
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    D32_OBJECT *texture;
    const char *verdict = "pass";
    char name[40];
    char key[64];
    DWORD handle = 0ul;
    DWORD run;
    DWORD kind;
    DWORD wide;
    DWORD high;
    DWORD levels;
    DWORD level;
    DWORD bad;
    DWORD bad_levels;
    DWORD reported;
    DWORD fixed;
    DWORD face;
    HRESULT hr;

    d32_line("T19Program", "DxtMips");
    if (d32_t19_dxt1 == 0 || d32_t19_dxt3 == 0 || d32_t19_dxt5 == 0) {
        d32_line("T19DxtMipsVerdict", "skip-no-dxt");
        return 1ul;
    }
    hr = ((d32_d3d8_create_ps_fn)device->vtbl[D3DDEV8_CREATE_PIXEL_SHADER])(
        device, tokens, &handle);
    if (hr != 0) {
        d32_line("T19DxtMipsVerdict", "no-shader");
        return 0ul;
    }
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D32_RS_FOGENABLE, 0ul);
    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_POINT);
    tss(device, 0ul, D32_TSS_COLOROP, D32_TOP_SELECTARG1);
    tss(device, 0ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    tss(device, 1ul, D32_TSS_COLOROP, D32_TOP_DISABLE);
    for (run = 0ul; run < 24ul; ++run) {
        kind = run / 8ul * 2ul + 1ul;
        fixed = (run / 4ul) & 1ul;
        wide = sizes[run & 3ul][0];
        high = sizes[run & 3ul][1];
        levels = d32_t19_dxt_mip_levels(wide, high);
        bad_levels = 0ul;
        reported = 0ul;
        wsprintfA(name, "T19DxtMips%lu%s%lux%lu", kind,
                  fixed != 0ul ? "Ff" : "Ps", wide, high);
        hr = d32_t19_dxt_mip_texture(device, kind, wide, high, &texture);
        if (hr != 0) {
            wsprintfA(key, "%sHr", name);
            d32_hx(key, (DWORD)hr);
            verdict = "no-texture";
        } else {
            ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
                device, 0ul, texture);
            ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(
                device, fixed != 0ul ? 0ul : handle);
            for (level = 0ul; level < levels; ++level) {
                bad = d32_t19_dxt_mip_level(
                    device, name, D32_T19_NO_FACE, level,
                    (wide >> level) != 0ul ? wide >> level : 1ul,
                    (high >> level) != 0ul ? high >> level : 1ul, format,
                    &reported);
                if (bad != 0ul) {
                    bad_levels |= 1ul << level;
                }
            }
            /* Levels drawn, and a bit for each that had a wrong pixel. */
            d32_hx(name, (levels << 16) | bad_levels);
            if (bad_levels != 0ul) {
                verdict = "mismatch";
            }
        }
        ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
            device, 0ul, 0);
        if (texture != 0) {
            ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
        }
    }
    /* The cubes, where cubes are claimed; a bit for each face with a wrong
     * pixel and, above it, for each level. */
    ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device,
                                                               handle);
    for (kind = 1ul; d32_t19_cube_mips != 0 && kind <= 5ul; kind += 2ul) {
        reported = 0ul;
        bad_levels = 0ul;
        levels = d32_t19_dxt_mip_levels(D32_T19_DXT_CUBE_SIDE,
                                        D32_T19_DXT_CUBE_SIDE);
        wsprintfA(name, "T19DxtMips%luCube", kind);
        hr = d32_t19_dxt_cube_texture(device, kind, &texture);
        wsprintfA(key, "%sHr", name);
        d32_hx(key, (DWORD)hr);
        if (hr != 0) {
            verdict = "no-texture";
        } else {
            ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
                device, 0ul, texture);
            for (face = 0ul; face < 6ul; ++face) {
                for (level = 0ul; level < levels; ++level) {
                    wide = D32_T19_DXT_CUBE_SIDE >> level;
                    bad = d32_t19_dxt_mip_level(device, name, face, level,
                                                wide, wide, format,
                                                &reported);
                    if (bad != 0ul) {
                        bad_levels |= (1ul << face) | (0x100ul << level);
                        verdict = "mismatch";
                    }
                }
            }
            d32_hx(name, (levels << 16) | bad_levels);
        }
        ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
            device, 0ul, 0);
        if (texture != 0) {
            ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
        }
    }
    ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device, 0ul);
    ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_DELETE_PIXEL_SHADER])(device,
                                                                  handle);
    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
    d32_line("T19DxtMipsVerdict", verdict);
    return lstrcmpA(verdict, "pass") == 0 ? 1ul : 0ul;
}

static DWORD d32_t19_program(D32_OBJECT *device, DWORD program,
                             const V9X_PS11_ENV *env, DWORD format)
{
    const D32_T19_PROGRAM *p = &d32_t19_programs[program];
    const D32_T19_FIXED *fixed =
        p->fixed != 0ul ? &d32_t19_fixed[p->fixed - 1ul] : 0;
    V9X_PS11_PROGRAM parsed;
    D32_T19_VERTEX vertex[3];
    D32_D3DLOCKED_RECT locked;
    D32_OBJECT *back = 0;
    d32_render_state_fn rs;
    const char *verdict = "draw-failed";
    char key[48];
    DWORD handle = 0ul;
    DWORD dwords;
    v9x_u32 where = 0ul;
    v9x_u32 status;
    DWORD k;
    DWORD set;
    HRESULT clear_hr;
    HRESULT begin_hr;
    HRESULT create_hr;
    HRESULT set_hr = (HRESULT)0x80004005ul;
    HRESULT draw_hr = (HRESULT)0x80004005ul;
    HRESULT end_hr;
    HRESULT back_hr;
    HRESULT lock_hr = (HRESULT)0x80004005ul;

    /* Each program's name first, flushed, so a hang names it. */
    d32_line("T19Program", p->name);
    wsprintfA(key, "T19%sVerdict", p->name);
    if (!d32_t19_has_ps && (fixed == 0 || p->dxt == 0ul)) {
        d32_line(key, "skip-no-ps");
        return 1ul;
    }
    if (p->cube != 0ul && d32_t19_cube == 0) {
        d32_line(key, "skip-no-cube");
        return 1ul;
    }
    if (p->normal != 0ul && d32_t19_normal == 0) {
        d32_line(key, "skip-no-q8w8v8u8");
        return 1ul;
    }
    if (p->dxt != 0ul && d32_t19_dxt_object(p->dxt) == 0) {
        d32_line(key, "skip-no-dxt");
        return 1ul;
    }
    if (fixed != 0 && fixed->specular != 0ul) {
        if ((d32_t19_shade_caps & D32_SHADECAPS_SPECULARGOURAUDRGB) == 0ul) {
            d32_line(key, "skip-no-specular");
            return 1ul;
        }
    } else if (fixed != 0 && fixed->needs != 0ul &&
               (d32_t19_texop_caps & fixed->needs) == 0ul) {
        d32_line(key, "skip-no-texop");
        return 1ul;
    }
    if (fixed != 0 && fixed->lum != 0ul &&
        d32_t19_lum[fixed->lum - 1ul] == 0) {
        d32_line(key, "skip-no-lum-format");
        return 1ul;
    }
    d32_t19_lum_kind = fixed != 0 ? fixed->lum : 0ul;
    d32_t19_cube_stages = p->cube;
    d32_t19_normal_stages = p->normal;
    d32_t19_dxt_kind = p->dxt;
    dwords = 0ul;
    while (p->tokens[dwords] != D32_PT_END) {
        ++dwords;
    }
    ++dwords;
    status = v9x_ps11_parse((const v9x_u32 *)p->tokens, dwords, &parsed,
                            &where);
    if (status != V9X_PS11_OK) {
        d32_t19_key(p->name, "ParseStatus", (DWORD)status);
        d32_t19_key(p->name, "ParseWhere", (DWORD)where);
        d32_line(key, "parse-failed");
        return 0ul;
    }

    for (k = 0ul; k < 3ul; ++k) {
        vertex[k].sx = (float)d32_t19_tri_x[k] * 0.25f;
        vertex[k].sy = (float)d32_t19_tri_y[k] * 0.25f;
        vertex[k].sz = p->fog != D32_T19_FOG_NONE ? d32_t19_fog_z[k] : 0.5f;
        vertex[k].rhw = 1.0f;
        vertex[k].diffuse = d32_t19_diffuse[k];
        vertex[k].specular = d32_t19_specular[k];
        for (set = 0ul; set < D32_T19_STAGES; ++set) {
            d32_t19_coords(program, k, set, vertex[k].tc[set]);
        }
    }

    clear_hr = ((d32_clear7_fn)device->vtbl[D3DDEV8_CLEAR])(
        device, 0ul, 0, D32_D3DCLEAR_TARGET, D32_T19_GUARD, 1.0f, 0ul);
    begin_hr = ((d32_scene_fn)device->vtbl[D3DDEV8_BEGIN_SCENE])(device);
    /* Fog set, or cleared, for every program. */
    rs = (d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE];
    rs(device, D32_RS_FOGENABLE, p->fog != D32_T19_FOG_NONE ? 1ul : 0ul);
    rs(device, D32_RS_FOGCOLOR, D32_T19_FOG_COLOR);
    rs(device, D32_RS_FOGTABLEMODE, p->fog == D32_T19_FOG_TABLE
                                        ? D32_D3DFOG_LINEAR : D32_D3DFOG_NONE);
    rs(device, D32_RS_FOGSTART, d32_float_bits(D32_T19_FOG_START));
    rs(device, D32_RS_FOGEND, d32_float_bits(D32_T19_FOG_END));
    /* The specular colour added for the row that asks, off for the rest. */
    rs(device, D32_RS_SPECULARENABLE,
       fixed != 0 && fixed->specular != 0ul ? 1ul : 0ul);
    /* The cube in stage 1 for a program that samples it. */
    if ((p->cube & 0x2ul) != 0ul) {
        d32_t19_key(p->name, "SetCubeHr",
                    (DWORD)((d32_set_texture_fn)
                            device->vtbl[D3DDEV8_SET_TEXTURE])(
                        device, 1ul, d32_t19_cube));
    }
    /* The normal map in stage 0 likewise. */
    if ((p->normal & 0x1ul) != 0ul) {
        d32_t19_key(p->name, "SetNormalHr",
                    (DWORD)((d32_set_texture_fn)
                            device->vtbl[D3DDEV8_SET_TEXTURE])(
                        device, 0ul, d32_t19_normal));
    }
    /* A DXT texture in stage 0 likewise. */
    if (p->dxt != 0ul) {
        d32_t19_key(p->name, "SetDxtHr",
                    (DWORD)((d32_set_texture_fn)
                            device->vtbl[D3DDEV8_SET_TEXTURE])(
                        device, 0ul, d32_t19_dxt_object(p->dxt)));
    }
    if (fixed != 0) {
        /* No shader: the row's stage states, the factor, and the bump
         * matrix moved to stage 0 where the row says. CreateHr and SetHr
         * then stand for nothing made and nothing bound. */
        DWORD passes = 0ul;

        d32_t19_fixed_states(device, fixed, env);
        rs(device, D32_RS_TEXTUREFACTOR, D32_T19_FACTOR);
        if (fixed->untextured != 0ul) {
            d32_t19_key(p->name, "SetNoTextureHr",
                        (DWORD)((d32_set_texture_fn)
                                device->vtbl[D3DDEV8_SET_TEXTURE])(
                            device, 0ul, 0));
        }
        /* A luminance row: its map in stage 0, and the terms texbeml
         * scales by on that stage, where Direct3D keeps them. */
        if (fixed->lum != 0ul) {
            d32_stage_state_fn tss = (d32_stage_state_fn)
                device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];

            d32_t19_key(p->name, "SetLumHr",
                        (DWORD)((d32_set_texture_fn)
                                device->vtbl[D3DDEV8_SET_TEXTURE])(
                            device, 0ul, d32_t19_lum[fixed->lum - 1ul]));
            tss(device, 0ul, D32_D3DTSS_BUMPENVLSCALE,
                d32_float_bits(D32_T19_LSCALE));
            tss(device, 0ul, D32_D3DTSS_BUMPENVLOFFSET,
                d32_float_bits(D32_T19_LOFFSET));
        }
        d32_t19_key(p->name, "ValidateHr",
                    (DWORD)((d32_d3d8_validate_fn)
                            device->vtbl[D3DDEV8_VALIDATE_DEVICE])(
                        device, &passes));
        d32_t19_key(p->name, "ValidatePasses", passes);
        create_hr = 0;
        set_hr = 0;
    } else {
        create_hr = ((d32_d3d8_create_ps_fn)
                     device->vtbl[D3DDEV8_CREATE_PIXEL_SHADER])(
            device, p->tokens, &handle);
        if (create_hr == 0) {
            set_hr = ((d32_d3d8_dword_fn)
                      device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device, handle);
        }
    }
    if (create_hr == 0 && set_hr == 0) {
        draw_hr = ((d32_d3d8_draw_up_fn)
                   device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
            device, D3DPT_TRIANGLELIST, 1u, vertex,
            (UINT)sizeof(D32_T19_VERTEX));
    }
    end_hr = ((d32_scene_fn)device->vtbl[D3DDEV8_END_SCENE])(device);
    back_hr = ((d32_d3d8_back_buffer_fn)device->vtbl[D3DDEV8_GET_BACK_BUFFER])(
        device, 0u, D32_D3DBACKBUFFER_TYPE_MONO, &back);
    d32_zero(&locked, sizeof(locked));
    if (back_hr == 0 && back != 0) {
        lock_hr = ((d32_d3d8_surf_lock_fn)back->vtbl[D3DSURF8_LOCK_RECT])(
            back, &locked, 0, D32_D3DLOCK_READONLY);
    }
    d32_t19_key(p->name, "ClearHr", (DWORD)clear_hr);
    d32_t19_key(p->name, "BeginHr", (DWORD)begin_hr);
    d32_t19_key(p->name, "CreateHr", (DWORD)create_hr);
    d32_t19_key(p->name, "SetHr", (DWORD)set_hr);
    d32_t19_key(p->name, "DrawHr", (DWORD)draw_hr);
    d32_t19_key(p->name, "EndHr", (DWORD)end_hr);
    d32_t19_key(p->name, "BackBufferHr", (DWORD)back_hr);
    d32_t19_key(p->name, "LockHr", (DWORD)lock_hr);

    /* The interpreter looks a cube stage up with three coordinates only
     * where its environment says the stage is one (the first Cube run,
     * boot 132, judged the cube's texels against stage 1's 2D ones). */
    if (clear_hr == 0 && begin_hr == 0 && create_hr == 0 && set_hr == 0 &&
        draw_hr == 0 && end_hr == 0 && lock_hr == 0 && locked.pBits != 0) {
        V9X_PS11_ENV judged = *env;

        judged.cube = p->cube;
        /* A three-stage bump row: the program's texbem samples stage 2,
         * so the matrix it reads is there. */
        if (fixed != 0 && fixed->stage2[0] != 0ul) {
            DWORD m;

            for (m = 0ul; m < 4ul; ++m) {
                judged.bump[2][m] = env->bump[1][m];
            }
        }
        /* texbeml samples stage 1, so its terms are read there. */
        if (fixed != 0 && fixed->lum != 0ul) {
            judged.luminance[1][0] = D32_T19_LSCALE;
            judged.luminance[1][1] = D32_T19_LOFFSET;
        }
        verdict = d32_t19_judge(program, &parsed, &judged, vertex,
                                (const BYTE *)locked.pBits,
                                (DWORD)locked.Pitch, format);
        /* A DXT mismatch is judged again by NVIDIA's DXT1 colour decode
         * (d32_t19_dxt_nv): the same image, every pixel, the second set
         * of keys after a Rejudge line. Either decode is the card's, not
         * the driver's, so either passes. */
        if (p->dxt != 0ul && lstrcmpA(verdict, "mismatch") == 0) {
            wsprintfA(key, "T19%sRejudge", p->name);
            d32_line(key, "nv-decode");
            d32_t19_dxt_nv = 1ul;
            verdict = d32_t19_judge(program, &parsed, &judged, vertex,
                                    (const BYTE *)locked.pBits,
                                    (DWORD)locked.Pitch, format);
            d32_t19_dxt_nv = 0ul;
            if (lstrcmpA(verdict, "pass") == 0) {
                verdict = "pass-nv-decode";
            }
        }
    }
    if (lock_hr == 0) {
        ((d32_d3d8_surf_unlock_fn)back->vtbl[D3DSURF8_UNLOCK_RECT])(back);
    }
    if (back != 0) {
        ((d32_release_fn)back->vtbl[COM_RELEASE])(back);
    }
    if (create_hr == 0 && fixed == 0) {
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device,
                                                                   0ul);
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_DELETE_PIXEL_SHADER])(
            device, handle);
    }
    if (fixed != 0) {
        d32_t19_fixed_states(device, 0, env);
        if (fixed->untextured != 0ul) {
            ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
                device, 0ul, d32_t19_stage0);
        }
        if (fixed->lum != 0ul) {
            d32_stage_state_fn tss = (d32_stage_state_fn)
                device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];

            tss(device, 0ul, D32_D3DTSS_BUMPENVLSCALE, 0ul);
            tss(device, 0ul, D32_D3DTSS_BUMPENVLOFFSET, 0ul);
            ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
                device, 0ul, d32_t19_stage0);
        }
    }
    d32_t19_lum_kind = 0ul;
    if ((p->cube & 0x2ul) != 0ul) {
        ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
            device, 1ul, d32_t19_stage1);
    }
    if ((p->normal & 0x1ul) != 0ul || p->dxt != 0ul) {
        ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
            device, 0ul, d32_t19_stage0);
    }
    d32_t19_cube_stages = 0ul;
    d32_t19_normal_stages = 0ul;
    d32_t19_dxt_kind = 0ul;
    wsprintfA(key, "T19%sVerdict", p->name);
    d32_line(key, verdict);
    return (lstrcmpA(verdict, "pass") == 0 ||
            lstrcmpA(verdict, "pass-nv-decode") == 0) ? 1ul : 0ul;
}

/* T19 itself; the count it adds to the run's failures, 0 or 1. */
/*
 * T19 Sampler (2026-12-29): what a stage's sampler does past a filter, in
 * fixed function, each part only where its cap or format is offered.
 *
 *   Border   a 4 by 4 texture over -1 to 2 on both axes, point sampled:
 *            BORDER and WRAP, WRAP and MIRRORONCE, MIRRORONCE and BORDER.
 *            MIRRORONCE is the coordinate's size, held to the last texel.
 *   Bias     a 64 by 64 chain, each level one colour, the nearest level
 *            taken: MIPMAPLODBIAS up from level 0 and down from level 2.
 *   Aniso    the same chain over 64 by 8 pixels: eight texels to a pixel
 *            one way is level 3, and anisotropy keeps it at 1 or less.
 *   Linear   the 4 by 4 texture magnified 16 times, every pixel against the
 *            four texels round it weighted by distance.
 *   Trilin   the chain between levels, by a fractional bias: the two levels
 *            weighted by the fraction. With no mip filter, level 0 alone.
 *
 * L16 is not here: Direct3D 8 refuses the format (INVALIDCALL).
 */
#define D32_D3DTSS_BORDERCOLOR   15ul
#define D32_D3DTSS_MIPMAPLODBIAS 19ul
#define D32_D3DTSS_MAXANISOTROPY 21ul
#define D32_D3DTEXF_LINEAR       2ul
#define D32_D3DTEXF_ANISOTROPIC  3ul
#define D32_D3DTADDRESS_WRAP       1ul
#define D32_D3DTADDRESS_BORDER     4ul
#define D32_D3DTADDRESS_MIRRORONCE 5ul
#define D32_D3DCAPS8_RASTER_CAPS          9
#define D32_D3DCAPS8_TEXTURE_ADDRESS_CAPS 19
#define D32_RASTERCAPS_MIPMAPLODBIAS 0x00002000ul
#define D32_RASTERCAPS_ANISOTROPY    0x00020000ul
/* BORDER, INDEPENDENTUV and MIRRORONCE. */
#define D32_ADDRESSCAPS_SAMPLER      0x00000038ul
#define D32_T19_SAMPLER_BORDER 0xff3366ccul
#define D32_T19_SAMPLER_WIDE   48ul
#define D32_T19_SAMPLER_SIDE   4l
#define D32_T19_SAMPLER_CHAIN  64ul
#define D32_T19_SAMPLER_LEVELS 7u

static DWORD d32_t19_raster_caps;
static DWORD d32_t19_address_caps;
static DWORD d32_t19_sampler_want[D32_T19_SIDE * D32_T19_SIDE];

static DWORD d32_t19_sampler_texel(long x, long y)
{
    return ((DWORD)(x * 64l + 32l) << 16) | ((DWORD)(y * 64l + 32l) << 8) |
           (((x + y) & 1l) != 0l ? 0xd0ul : 0x20ul);
}

static DWORD d32_t19_sampler_level(DWORD level)
{
    return ((level * 36ul + 16ul) << 16) | ((240ul - level * 32ul) << 8) |
           ((level & 1ul) != 0ul ? 0xe0ul : 0x10ul);
}

/* The texel a coordinate names by D3DTADDRESS_*, or -1 for the border.
 * pixel is 16 to a turn, the first turn at -1. */
static long d32_t19_sampler_index(DWORD address, long pixel)
{
    long texel = pixel / 4l - D32_T19_SAMPLER_SIDE;

    if (address == D32_D3DTADDRESS_WRAP) {
        return (texel + D32_T19_SAMPLER_SIDE) % D32_T19_SAMPLER_SIDE;
    }
    if (address == D32_D3DTADDRESS_BORDER) {
        return texel >= 0l && texel < D32_T19_SAMPLER_SIDE ? texel : -1l;
    }
    if (texel < 0l) {
        texel = -1l - texel;
    }
    return texel < D32_T19_SAMPLER_SIDE ? texel : D32_T19_SAMPLER_SIDE - 1l;
}

/* The 4 by 4 texture, or the chain of flat levels. */
static HRESULT d32_t19_sampler_texture(D32_OBJECT *device, DWORD chain,
                                       D32_OBJECT **texture)
{
    DWORD side = chain != 0ul ? D32_T19_SAMPLER_CHAIN
                              : (DWORD)D32_T19_SAMPLER_SIDE;
    UINT levels = chain != 0ul ? D32_T19_SAMPLER_LEVELS : 1u;
    D32_D3DLOCKED_RECT locked;
    HRESULT hr;
    UINT level;
    DWORD x;
    DWORD y;

    *texture = 0;
    hr = ((d32_d3d8_create_texture_fn)device->vtbl[D3DDEV8_CREATE_TEXTURE])(
        device, (UINT)side, (UINT)side, levels, 0ul,
        D32_D3DFMT_A8R8G8B8, D32_D3DPOOL_MANAGED, texture);
    if (hr != 0 || *texture == 0) {
        *texture = 0;
        return hr != 0 ? hr : (HRESULT)0x80004005ul;
    }
    for (level = 0u; level < levels; ++level) {
        d32_zero(&locked, sizeof(locked));
        hr = ((d32_d3d8_tex_lock_fn)(*texture)->vtbl[D3DTEX8_LOCK_RECT])(
            *texture, level, &locked, 0, 0ul);
        if (hr != 0 || locked.pBits == 0) {
            return hr != 0 ? hr : (HRESULT)0x80004005ul;
        }
        for (y = 0ul; y < side; ++y) {
            BYTE *row = (BYTE *)locked.pBits + (long)y * locked.Pitch;

            for (x = 0ul; x < side; ++x) {
                ((DWORD *)row)[x] = 0xff000000ul |
                    (chain != 0ul ? d32_t19_sampler_level((DWORD)level)
                                  : d32_t19_sampler_texel((long)x, (long)y));
            }
        }
        hr = ((d32_d3d8_tex_unlock_fn)
              (*texture)->vtbl[D3DTEX8_UNLOCK_RECT])(*texture, level);
        if (hr != 0) {
            return hr;
        }
        side >>= 1;
    }
    return 0;
}

/* The bound texture from low to high over wide by high pixels of the
 * corner, against d32_t19_sampler_want; the wrong pixels, the first and the
 * middle one reported under name. */
static DWORD d32_t19_sampler_draw(D32_OBJECT *device, const char *name,
                                  DWORD wide, DWORD tall, float low,
                                  float high, DWORD format, DWORD *middle)
{
    static const BYTE right[6] = { 0, 1, 0, 1, 1, 0 };
    static const BYTE down[6] = { 0, 0, 1, 0, 1, 1 };
    static D32_T19_VERTEX vertex[6];
    D32_D3DLOCKED_RECT locked;
    D32_OBJECT *back = 0;
    HRESULT hr;
    HRESULT lock_hr = (HRESULT)0x80004005ul;
    char key[64];
    DWORD bad = 0ul;
    DWORD got;
    DWORD want;
    DWORD x;
    DWORD y;
    DWORD k;

    d32_zero(vertex, sizeof(vertex));
    for (k = 0ul; k < 6ul; ++k) {
        vertex[k].sx = (right[k] != 0u ? (float)(long)wide : 0.0f) - 0.5f;
        vertex[k].sy = (down[k] != 0u ? (float)(long)tall : 0.0f) - 0.5f;
        vertex[k].sz = 0.5f;
        vertex[k].rhw = 1.0f;
        vertex[k].diffuse = 0xfffffffful;
        vertex[k].tc[0][0] = right[k] != 0u ? high : low;
        vertex[k].tc[0][1] = down[k] != 0u ? high : low;
        vertex[k].tc[0][3] = 1.0f;
    }
    ((d32_clear7_fn)device->vtbl[D3DDEV8_CLEAR])(
        device, 0ul, 0, D32_D3DCLEAR_TARGET, D32_T19_GUARD, 1.0f, 0ul);
    ((d32_scene_fn)device->vtbl[D3DDEV8_BEGIN_SCENE])(device);
    hr = ((d32_d3d8_draw_up_fn)device->vtbl[D3DDEV8_DRAW_PRIMITIVE_UP])(
        device, D3DPT_TRIANGLELIST, 2u, vertex,
        (UINT)sizeof(D32_T19_VERTEX));
    ((d32_scene_fn)device->vtbl[D3DDEV8_END_SCENE])(device);
    d32_zero(&locked, sizeof(locked));
    if (((d32_d3d8_back_buffer_fn)device->vtbl[D3DDEV8_GET_BACK_BUFFER])(
            device, 0u, D32_D3DBACKBUFFER_TYPE_MONO, &back) == 0 &&
        back != 0) {
        lock_hr = ((d32_d3d8_surf_lock_fn)back->vtbl[D3DSURF8_LOCK_RECT])(
            back, &locked, 0, D32_D3DLOCK_READONLY);
    }
    *middle = 0xfffffffful;
    if (hr != 0 || lock_hr != 0 || locked.pBits == 0) {
        bad = wide * tall;
    } else {
        *middle = d32_t19_pixel((const BYTE *)locked.pBits,
                                (DWORD)locked.Pitch, format, wide / 2ul,
                                tall / 2ul);
        for (k = 0ul; k < wide * tall; ++k) {
            x = k % wide;
            y = k / wide;
            want = d32_t19_sampler_want[y * D32_T19_SIDE + x];
            got = d32_t19_pixel((const BYTE *)locked.pBits,
                                (DWORD)locked.Pitch, format, x, y);
            if (d32_t19_near(got, want, format)) {
                continue;
            }
            if (bad++ == 0ul) {
                wsprintfA(key, "%sFirstBadYX", name);
                d32_hx(key, (y << 16) | x);
                wsprintfA(key, "%sFirstBadGot", name);
                d32_hx(key, got);
                wsprintfA(key, "%sFirstBadWant", name);
                d32_hx(key, want & 0x00fffffful);
            }
        }
    }
    wsprintfA(key, "%sBad", name);
    d32_hx(key, bad);
    if (lock_hr == 0) {
        ((d32_d3d8_surf_unlock_fn)back->vtbl[D3DSURF8_UNLOCK_RECT])(back);
    }
    if (back != 0) {
        ((d32_release_fn)back->vtbl[COM_RELEASE])(back);
    }
    return bad;
}

static void d32_t19_sampler_flat(DWORD colour)
{
    DWORD k;

    for (k = 0ul; k < D32_T19_SIDE * D32_T19_SIDE; ++k) {
        d32_t19_sampler_want[k] = colour;
    }
}

static DWORD d32_t19_sampler_borders(D32_OBJECT *device, DWORD format)
{
    static const DWORD modes[3][2] = {
        { D32_D3DTADDRESS_BORDER, D32_D3DTADDRESS_WRAP },
        { D32_D3DTADDRESS_WRAP, D32_D3DTADDRESS_MIRRORONCE },
        { D32_D3DTADDRESS_MIRRORONCE, D32_D3DTADDRESS_BORDER }
    };
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    char name[40];
    DWORD bad = 0ul;
    DWORD middle;
    DWORD run;
    DWORD x;
    DWORD y;
    long u;
    long v;

    tss(device, 0ul, D32_D3DTSS_BORDERCOLOR, D32_T19_SAMPLER_BORDER);
    for (run = 0ul; run < 3ul; ++run) {
        tss(device, 0ul, D32_D3DTSS_ADDRESSU, modes[run][0]);
        tss(device, 0ul, D32_D3DTSS_ADDRESSV, modes[run][1]);
        for (y = 0ul; y < D32_T19_SAMPLER_WIDE; ++y) {
            for (x = 0ul; x < D32_T19_SAMPLER_WIDE; ++x) {
                u = d32_t19_sampler_index(modes[run][0], (long)x);
                v = d32_t19_sampler_index(modes[run][1], (long)y);
                d32_t19_sampler_want[y * D32_T19_SIDE + x] =
                    u < 0l || v < 0l
                        ? D32_T19_SAMPLER_BORDER & 0x00fffffful
                        : d32_t19_sampler_texel(u, v);
            }
        }
        wsprintfA(name, "T19SamplerAddress%lu%lu", modes[run][0],
                  modes[run][1]);
        bad += d32_t19_sampler_draw(device, name, D32_T19_SAMPLER_WIDE,
                                    D32_T19_SAMPLER_WIDE, -1.0f, 2.0f,
                                    format, &middle);
    }
    tss(device, 0ul, D32_D3DTSS_ADDRESSU, D32_D3DTADDRESS_CLAMP);
    tss(device, 0ul, D32_D3DTSS_ADDRESSV, D32_D3DTADDRESS_CLAMP);
    return bad;
}

static DWORD d32_t19_sampler_biases(D32_OBJECT *device, DWORD format)
{
    /* The quad's side, the bias and the level that makes. */
    static const struct {
        DWORD side;
        float bias;
        DWORD level;
    } runs[5] = {
        { 64ul, 0.0f, 0ul }, { 64ul, 1.0f, 1ul }, { 64ul, 2.25f, 2ul },
        { 16ul, 0.0f, 2ul }, { 16ul, -1.0f, 1ul }
    };
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    char name[40];
    DWORD bad = 0ul;
    DWORD middle;
    DWORD run;

    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_POINT);
    for (run = 0ul; run < 5ul; ++run) {
        tss(device, 0ul, D32_D3DTSS_MIPMAPLODBIAS,
            d32_float_bits(runs[run].bias));
        d32_t19_sampler_flat(d32_t19_sampler_level(runs[run].level));
        wsprintfA(name, "T19SamplerBias%lu", run);
        bad += d32_t19_sampler_draw(device, name, runs[run].side,
                                    runs[run].side, 0.0f, 1.0f, format,
                                    &middle);
    }
    tss(device, 0ul, D32_D3DTSS_MIPMAPLODBIAS, 0ul);
    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
    return bad;
}

/* Judged by the middle pixel's level alone: which one a chip takes at
 * eight to one is its own. */
static DWORD d32_t19_sampler_aniso(D32_OBJECT *device, DWORD format)
{
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    DWORD middle;
    DWORD isotropic;

    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_POINT);
    d32_t19_sampler_flat(d32_t19_sampler_level(3ul));
    isotropic = d32_t19_sampler_draw(device, "T19SamplerAniso1", 64ul, 8ul,
                                     0.0f, 1.0f, format, &middle);
    d32_hx("T19SamplerAniso1Middle", middle);
    tss(device, 0ul, D32_TSS_MINFILTER, D32_D3DTEXF_ANISOTROPIC);
    tss(device, 0ul, D32_D3DTSS_MAXANISOTROPY, 16ul);
    d32_t19_sampler_flat(d32_t19_sampler_level(0ul));
    (void)d32_t19_sampler_draw(device, "T19SamplerAniso16", 64ul, 8ul, 0.0f,
                               1.0f, format, &middle);
    d32_hx("T19SamplerAniso16Middle", middle);
    tss(device, 0ul, D32_TSS_MINFILTER, D32_D3DTEXF_POINT);
    tss(device, 0ul, D32_D3DTSS_MAXANISOTROPY, 1ul);
    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
    return isotropic != 0ul ||
           (!d32_t19_near(middle, d32_t19_sampler_level(0ul), format) &&
            !d32_t19_near(middle, d32_t19_sampler_level(1ul), format));
}

/* near and far mixed, part of whole of the second, to the nearest step. */
static DWORD d32_t19_sampler_mix(DWORD near_colour, DWORD far_colour,
                                 long part, long whole)
{
    DWORD mixed = 0ul;
    DWORD shift;

    for (shift = 0ul; shift < 24ul; shift += 8ul) {
        long a = (long)((near_colour >> shift) & 0xfful);
        long b = (long)((far_colour >> shift) & 0xfful);

        mixed |= (DWORD)((a * (whole - part) + b * part + whole / 2l) / whole)
                 << shift;
    }
    return mixed;
}

/* A pixel's place among the four texels of an axis: the texel before it and
 * how far past that one's centre it is, in 32nds, held at the edges. */
static long d32_t19_sampler_place(long pixel, long *next, long *part)
{
    long at = pixel * 2l + 1l - 16l;
    long texel;

    if (at < 0l) {
        at = 0l;
    }
    texel = at / 32l;
    *part = at % 32l;
    *next = texel + 1l;
    if (*next >= D32_T19_SAMPLER_SIDE) {
        *next = D32_T19_SAMPLER_SIDE - 1l;
    }
    return texel;
}

static DWORD d32_t19_sampler_linear(D32_OBJECT *device, DWORD format)
{
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    DWORD bad;
    DWORD middle;
    DWORD x;
    DWORD y;

    for (y = 0ul; y < D32_T19_SIDE; ++y) {
        for (x = 0ul; x < D32_T19_SIDE; ++x) {
            long right;
            long below;
            long across;
            long down;
            long u = d32_t19_sampler_place((long)x, &right, &across);
            long v = d32_t19_sampler_place((long)y, &below, &down);

            d32_t19_sampler_want[y * D32_T19_SIDE + x] = d32_t19_sampler_mix(
                d32_t19_sampler_mix(d32_t19_sampler_texel(u, v),
                                    d32_t19_sampler_texel(right, v),
                                    across, 32l),
                d32_t19_sampler_mix(d32_t19_sampler_texel(u, below),
                                    d32_t19_sampler_texel(right, below),
                                    across, 32l),
                down, 32l);
        }
    }
    tss(device, 0ul, D32_TSS_MAGFILTER, D32_D3DTEXF_LINEAR);
    bad = d32_t19_sampler_draw(device, "T19SamplerLinear", D32_T19_SIDE,
                               D32_T19_SIDE, 0.0f, 1.0f, format, &middle);
    tss(device, 0ul, D32_TSS_MAGFILTER, D32_D3DTEXF_POINT);
    return bad;
}

static DWORD d32_t19_sampler_trilinear(D32_OBJECT *device, DWORD format)
{
    /* The quad's side, the bias, the nearer level and the quarters of the
     * next one; the last run takes no mip filter. */
    static const struct {
        DWORD side;
        float bias;
        DWORD level;
        long quarters;
        DWORD filter;
    } runs[4] = {
        { 64ul, 0.5f, 0ul, 2l, D32_D3DTEXF_LINEAR },
        { 64ul, 1.75f, 1ul, 3l, D32_D3DTEXF_LINEAR },
        { 16ul, -0.75f, 1ul, 1l, D32_D3DTEXF_LINEAR },
        { 16ul, 0.0f, 0ul, 0l, D32_D3DTEXF_NONE }
    };
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    char name[40];
    DWORD bad = 0ul;
    DWORD middle;
    DWORD run;

    tss(device, 0ul, D32_TSS_MINFILTER, D32_D3DTEXF_LINEAR);
    tss(device, 0ul, D32_TSS_MAGFILTER, D32_D3DTEXF_LINEAR);
    for (run = 0ul; run < 4ul; ++run) {
        tss(device, 0ul, D32_TSS_MIPFILTER, runs[run].filter);
        tss(device, 0ul, D32_D3DTSS_MIPMAPLODBIAS,
            d32_float_bits(runs[run].bias));
        d32_t19_sampler_flat(d32_t19_sampler_mix(
            d32_t19_sampler_level(runs[run].level),
            d32_t19_sampler_level(runs[run].level + 1ul),
            runs[run].quarters, 4l));
        wsprintfA(name, "T19SamplerTrilin%lu", run);
        bad += d32_t19_sampler_draw(device, name, runs[run].side,
                                    runs[run].side, 0.0f, 1.0f, format,
                                    &middle);
    }
    tss(device, 0ul, D32_D3DTSS_MIPMAPLODBIAS, 0ul);
    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
    tss(device, 0ul, D32_TSS_MINFILTER, D32_D3DTEXF_POINT);
    tss(device, 0ul, D32_TSS_MAGFILTER, D32_D3DTEXF_POINT);
    return bad;
}

static DWORD d32_t19_sampler_row(D32_OBJECT *device, DWORD format)
{
    static const char *const names[5] = { "Border", "Bias", "Aniso",
                                          "Linear", "Trilin" };
    /* The chain of flat levels, or the 4 by 4 texture. */
    static const BYTE chained[5] = { 0, 1, 1, 0, 1 };
    d32_stage_state_fn tss = (d32_stage_state_fn)
        device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];
    D32_OBJECT *texture;
    const char *verdict;
    char key[40];
    DWORD passed = 1ul;
    DWORD part;
    DWORD bad;
    HRESULT hr;

    d32_line("T19Program", "Sampler");
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D32_RS_FOGENABLE, 0ul);
    if (d32_t19_has_ps) {
        ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_PIXEL_SHADER])(device,
                                                                   0ul);
    }
    tss(device, 0ul, D32_TSS_COLOROP, D32_TOP_SELECTARG1);
    tss(device, 0ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    tss(device, 0ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG1);
    tss(device, 0ul, D32_TSS_ALPHAARG1, D32_TA_TEXTURE);
    tss(device, 0ul, D32_TSS_TEXCOORDINDEX, 0ul);
    tss(device, 0ul, D32_TSS_MAGFILTER, D32_D3DTEXF_POINT);
    tss(device, 0ul, D32_TSS_MINFILTER, D32_D3DTEXF_POINT);
    tss(device, 0ul, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
    tss(device, 0ul, D32_D3DTSS_ADDRESSU, D32_D3DTADDRESS_CLAMP);
    tss(device, 0ul, D32_D3DTSS_ADDRESSV, D32_D3DTADDRESS_CLAMP);
    tss(device, 1ul, D32_TSS_COLOROP, D32_TOP_DISABLE);
    for (part = 0ul; part < 5ul; ++part) {
        verdict = 0;
        texture = 0;
        if ((part == 0ul &&
             (d32_t19_address_caps & D32_ADDRESSCAPS_SAMPLER) !=
                 D32_ADDRESSCAPS_SAMPLER) ||
            ((part == 1ul || part == 4ul) &&
             (d32_t19_raster_caps & D32_RASTERCAPS_MIPMAPLODBIAS) == 0ul) ||
            (part == 2ul &&
             (d32_t19_raster_caps & D32_RASTERCAPS_ANISOTROPY) == 0ul)) {
            verdict = "skip-no-cap";
        } else {
            hr = d32_t19_sampler_texture(device, chained[part], &texture);
            if (hr != 0) {
                wsprintfA(key, "T19Sampler%sHr", names[part]);
                d32_hx(key, (DWORD)hr);
                verdict = "no-texture";
            }
        }
        if (verdict == 0) {
            ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
                device, 0ul, texture);
            bad = part == 0ul ? d32_t19_sampler_borders(device, format) :
                  part == 1ul ? d32_t19_sampler_biases(device, format) :
                  part == 2ul ? d32_t19_sampler_aniso(device, format) :
                  part == 3ul ? d32_t19_sampler_linear(device, format) :
                                d32_t19_sampler_trilinear(device, format);
            verdict = bad == 0ul ? "pass" : "mismatch";
        }
        ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(device, 0ul,
                                                               0);
        if (texture != 0) {
            ((d32_release_fn)texture->vtbl[COM_RELEASE])(texture);
        }
        wsprintfA(key, "T19Sampler%sVerdict", names[part]);
        d32_line(key, verdict);
        if (lstrcmpA(verdict, "mismatch") == 0 ||
            lstrcmpA(verdict, "no-texture") == 0) {
            passed = 0ul;
        }
    }
    return passed;
}

static DWORD d32_ps11(void)
{
    static DWORD caps[512];
    D32_OBJECT *d3d;
    D32_OBJECT *device = 0;
    D32_OBJECT *texture[D32_T19_STAGES];
    D32_D3DDISPLAYMODE mode;
    D32_D3DPRESENT_PARAMETERS present;
    V9X_PS11_ENV env;
    HMODULE module;
    d32_create_d3dx_fn create;
    HWND window = 0;
    const char *reason = 0;
    char text[48];
    DWORD failures = 0ul;
    DWORD stage;
    DWORD program;
    HRESULT hr;

    d32_line("Stage", "12-t19-ps11");
    for (stage = 0ul; stage < D32_T19_STAGES; ++stage) {
        texture[stage] = 0;
    }
    module = LoadLibraryA("D3D8.DLL");
    create = module != 0
        ? (d32_create_d3dx_fn)GetProcAddress(module, "Direct3DCreate8") : 0;
    d3d = create != 0 ? (D32_OBJECT *)create(220u) : 0;
    if (d3d == 0) {
        d32_line("T19Result", "SKIP-NO-D3D8");
        return 0ul;
    }

    /* Whether the HAL device claims PS 1.1, before making one. A driver
     * that does not runs only the fixed-function DXT rows (FfDxt1/3/5);
     * with no DXT format either it is skipped, not failed. */
    d32_zero(caps, sizeof(caps));
    hr = ((d32_device_caps_fn)d3d->vtbl[D3D8_GET_DEVICE_CAPS])(
        d3d, 0u, D32_D3DDEVTYPE_HAL, caps);
    d32_hx("T19CapsHr", (DWORD)hr);
    d32_hx("T19PixelShaderVersion", caps[D32_D3DCAPS8_PIXEL_SHADER_VERSION]);
    if (hr != 0) {
        d32_line("T19Result", "SKIP-NO-PS");
        goto release;
    }
    d32_t19_has_ps = (caps[D32_D3DCAPS8_PIXEL_SHADER_VERSION] & 0xfffful) >=
                     D32_D3DPS_VERSION_11 ? 1ul : 0ul;

    /* A windowed device's back buffer is in the desktop's format. */
    d32_zero(&mode, sizeof(mode));
    hr = ((d32_d3d8_mode_fn)d3d->vtbl[D3D8_GET_ADAPTER_DISPLAY_MODE])(
        d3d, 0u, &mode);
    d32_hx("T19DisplayModeHr", (DWORD)hr);
    d32_hx("T19DisplayFormat", mode.Format);
    if (hr != 0) {
        reason = "no-display-mode";
        goto release;
    }
    if (mode.Format != D32_D3DFMT_X8R8G8B8 &&
        mode.Format != D32_D3DFMT_A8R8G8B8 &&
        mode.Format != D32_D3DFMT_R5G6B5) {
        d32_line("T19Result", "SKIP-FORMAT");
        goto release;
    }
    d32_hx("T19Tolerance", mode.Format == D32_D3DFMT_R5G6B5
                               ? D32_T19_TOLERANCE_565 : D32_T19_TOLERANCE);

    window = CreateWindowExA(0ul, "Velocity9xD3d32ProbeWindow",
                             "Velocity9x T19", WS_POPUP, 0, 0,
                             (int)D32_T19_SIDE, (int)D32_T19_SIDE, 0, 0,
                             GetModuleHandleA(0), 0);
    if (window == 0) {
        reason = "no-window";
        goto release;
    }
    ShowWindow(window, SW_SHOWNORMAL);

    d32_zero(&present, sizeof(present));
    present.BackBufferWidth = (UINT)D32_T19_SIDE;
    present.BackBufferHeight = (UINT)D32_T19_SIDE;
    present.BackBufferFormat = mode.Format;
    present.BackBufferCount = 1u;
    present.SwapEffect = D32_D3DSWAPEFFECT_COPY;
    present.hDeviceWindow = window;
    present.Windowed = TRUE;
    present.Flags = D32_D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
    hr = ((d32_d3d8_create_device_fn)d3d->vtbl[D3D8_CREATE_DEVICE])(
        d3d, 0u, D32_D3DDEVTYPE_HAL, window,
        D32_D3DCREATE_SOFTWARE_VERTEXPROCESSING, &present, &device);
    d32_hx("T19DeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        device = 0;
        reason = "no-device";
        goto release;
    }

    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D3DRENDERSTATE_ZENABLE, 0ul);
    ((d32_render_state_fn)device->vtbl[D3DDEV8_SET_RENDER_STATE])(
        device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    for (stage = 0ul; stage < D32_T19_STAGES; ++stage) {
        d32_stage_state_fn tss =
            (d32_stage_state_fn)device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE];

        hr = d32_t19_texture(device, stage, &texture[stage]);
        wsprintfA(text, "T19Texture%luHr", stage);
        d32_hx(text, (DWORD)hr);
        if (hr != 0) {
            reason = "no-texture";
            goto release;
        }
        hr = ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
            device, stage, texture[stage]);
        wsprintfA(text, "T19SetTexture%luHr", stage);
        d32_hx(text, (DWORD)hr);
        tss(device, stage, D32_TSS_MAGFILTER, D32_D3DTEXF_POINT);
        tss(device, stage, D32_TSS_MINFILTER, D32_D3DTEXF_POINT);
        tss(device, stage, D32_TSS_MIPFILTER, D32_D3DTEXF_NONE);
        tss(device, stage, D32_D3DTSS_ADDRESSU, D32_D3DTADDRESS_CLAMP);
        tss(device, stage, D32_D3DTSS_ADDRESSV, D32_D3DTADDRESS_CLAMP);
    }

    d32_t19_stage1 = texture[1];
    d32_t19_stage0 = texture[0];
    d32_hx("T19AvailableTextureMem",
           (DWORD)((d32_d3d8_avail_fn)
                   device->vtbl[D3DDEV8_GET_AVAILABLE_TEXTURE_MEM])(device));
    hr = ((d32_d3d8_check_format_fn)d3d->vtbl[D3D8_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D32_D3DDEVTYPE_HAL, mode.Format, 0ul, D32_D3DRTYPE_TEXTURE,
        D32_D3DFMT_Q8W8V8U8);
    d32_hx("T19Q8W8V8U8CheckHr", (DWORD)hr);
    if (hr == 0) {
        hr = d32_t19_normal_texture(device, &d32_t19_normal);
        d32_hx("T19NormalHr", (DWORD)hr);
        if (hr != 0) {
            reason = "no-normal-map";
            goto release;
        }
    }
    hr = ((d32_d3d8_check_format_fn)d3d->vtbl[D3D8_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D32_D3DDEVTYPE_HAL, mode.Format, 0ul, D32_D3DRTYPE_TEXTURE,
        D32_D3DFMT_DXT1);
    d32_hx("T19Dxt1CheckHr", (DWORD)hr);
    if (hr == 0) {
        hr = d32_t19_dxt_texture(device, 1ul, &d32_t19_dxt1);
        d32_hx("T19Dxt1Hr", (DWORD)hr);
        if (hr != 0) {
            reason = "no-dxt1";
            goto release;
        }
    }
    hr = ((d32_d3d8_check_format_fn)d3d->vtbl[D3D8_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D32_D3DDEVTYPE_HAL, mode.Format, 0ul, D32_D3DRTYPE_TEXTURE,
        D32_D3DFMT_DXT3);
    d32_hx("T19Dxt3CheckHr", (DWORD)hr);
    if (hr == 0) {
        hr = d32_t19_dxt_texture(device, 3ul, &d32_t19_dxt3);
        d32_hx("T19Dxt3Hr", (DWORD)hr);
        if (hr != 0) {
            reason = "no-dxt3";
            goto release;
        }
    }
    hr = ((d32_d3d8_check_format_fn)d3d->vtbl[D3D8_CHECK_DEVICE_FORMAT])(
        d3d, 0u, D32_D3DDEVTYPE_HAL, mode.Format, 0ul, D32_D3DRTYPE_TEXTURE,
        D32_D3DFMT_DXT5);
    d32_hx("T19Dxt5CheckHr", (DWORD)hr);
    if (hr == 0) {
        hr = d32_t19_dxt_texture(device, 5ul, &d32_t19_dxt5);
        d32_hx("T19Dxt5Hr", (DWORD)hr);
        if (hr != 0) {
            reason = "no-dxt5";
            goto release;
        }
    }
    /* The luminance bump maps, each where the driver publishes it. */
    for (stage = 0ul; stage < 2ul; ++stage) {
        hr = ((d32_d3d8_check_format_fn)d3d->vtbl[D3D8_CHECK_DEVICE_FORMAT])(
            d3d, 0u, D32_D3DDEVTYPE_HAL, mode.Format, 0ul,
            D32_D3DRTYPE_TEXTURE,
            stage == 0ul ? D32_D3DFMT_X8L8V8U8 : D32_D3DFMT_L6V5U5);
        wsprintfA(text, "T19Lum%luCheckHr", stage + 1ul);
        d32_hx(text, (DWORD)hr);
        if (hr == 0) {
            hr = d32_t19_lum_texture(device, stage + 1ul,
                                     &d32_t19_lum[stage]);
            wsprintfA(text, "T19Lum%luHr", stage + 1ul);
            d32_hx(text, (DWORD)hr);
            if (hr != 0) {
                reason = "no-lum-map";
                goto release;
            }
        }
    }
    d32_t19_texop_caps = caps[D32_D3DCAPS8_TEXTURE_OP_CAPS];
    d32_hx("T19TextureOpCaps", d32_t19_texop_caps);
    d32_t19_shade_caps = caps[D32_D3DCAPS8_SHADE_CAPS];
    d32_t19_raster_caps = caps[D32_D3DCAPS8_RASTER_CAPS];
    d32_t19_address_caps = caps[D32_D3DCAPS8_TEXTURE_ADDRESS_CAPS];
    d32_hx("T19ShadeCaps", d32_t19_shade_caps);
    d32_hx("T19TextureCaps", caps[D32_D3DCAPS8_TEXTURE_CAPS]);
    if ((caps[D32_D3DCAPS8_TEXTURE_CAPS] & D32_D3DPTEXTURECAPS_CUBEMAP) !=
        0ul) {
        hr = d32_t19_cube_texture(device, D32_T19_CUBE_LEVELS,
                                  &d32_t19_cube);
        d32_hx("T19CubeHr", (DWORD)hr);
        if (hr != 0) {
            reason = "no-cube";
            goto release;
        }
        hr = d32_t19_cube_texture(device, D32_T19_MIP_LEVELS,
                                  &d32_t19_cube_mips);
        d32_hx("T19CubeMipsHr", (DWORD)hr);
        if (hr != 0) {
            reason = "no-cube-mips";
            goto release;
        }
    }

    d32_t19_env(&env);
    for (stage = 0ul; stage < 4ul; ++stage) {
        ((d32_stage_state_fn)device->vtbl[D3DDEV8_SET_TEXTURE_STAGE_STATE])(
            device, 1ul, D32_D3DTSS_BUMPENVMAT00 + stage,
            d32_float_bits(env.bump[1][stage]));
    }
    hr = ((d32_d3d8_ps_const_fn)
          device->vtbl[D3DDEV8_SET_PIXEL_SHADER_CONSTANT])(
        device, 0ul, env.c, 8ul);
    d32_hx("T19ConstantsHr", (DWORD)hr);
    hr = ((d32_d3d8_dword_fn)device->vtbl[D3DDEV8_SET_VERTEX_SHADER])(
        device, D32_FVF_T19);
    d32_hx("T19FvfHr", (DWORD)hr);

    for (program = 0ul; program < D32_T19_PROGRAMS; ++program) {
        if (d32_t19_program(device, program, &env, mode.Format) == 0ul &&
            reason == 0) {
            reason = d32_t19_programs[program].name;
        }
    }
    if (d32_t19_has_ps && d32_t19_cube_mip_row(device, mode.Format) == 0ul &&
        reason == 0) {
        reason = "CubeMips";
    }
    if (d32_t19_has_ps && d32_t19_dxt_mip_row(device, mode.Format) == 0ul &&
        reason == 0) {
        reason = "DxtMips";
    }
    if (d32_t19_has_ps && d32_t19_lines(device, mode.Format) == 0ul &&
        reason == 0) {
        reason = "Lines";
    }
    if (d32_t19_has_ps && d32_t19_cull_row(device, mode.Format) == 0ul &&
        reason == 0) {
        reason = "Cull";
    }
    /* Last: it leaves its states behind. */
    if (d32_t19_has_ps && d32_t19_sampler_row(device, mode.Format) == 0ul &&
        reason == 0) {
        reason = "Sampler";
    }
    /* Again once every texture has been drawn, so is resident. */
    d32_hx("T19AvailableTextureMemAfter",
           (DWORD)((d32_d3d8_avail_fn)
                   device->vtbl[D3DDEV8_GET_AVAILABLE_TEXTURE_MEM])(device));

release:
    if (reason != 0 && !d32_t19_has_ps && d32_t19_dxt1 == 0) {
        /* No pixel shaders, and stopped before any DXT row could draw:
         * what T19 skipped before the FfDxt rows. The DirectX 8 runtime
         * gives no HAL device to a DDI 5 driver (E_OUTOFMEMORY, every
         * /ddi5 run, 2026-12-08), and a fixed-function HAL may lack the
         * shader rows' base texture format (the Voodoo5 at 16 bpp). */
        d32_line("T19Result", "SKIP-NO-PS");
        d32_line("T19SkipReason", reason);
    } else if (reason != 0) {
        d32_line("T19Result", "FAIL");
        d32_line("T19Reason", reason);
        failures = 1ul;
    } else if (device != 0 && !d32_t19_has_ps && d32_t19_dxt1 == 0) {
        /* No pixel shaders and no DXT: nothing was drawn. */
        d32_line("T19Result", "SKIP-NO-PS");
    } else if (device != 0) {
        d32_line("T19Result", "PASS");
    }
    for (stage = 0ul; stage < D32_T19_STAGES; ++stage) {
        if (device != 0) {
            ((d32_set_texture_fn)device->vtbl[D3DDEV8_SET_TEXTURE])(
                device, stage, 0);
        }
        if (texture[stage] != 0) {
            ((d32_release_fn)texture[stage]->vtbl[COM_RELEASE])(
                texture[stage]);
        }
    }
    if (d32_t19_cube != 0) {
        ((d32_release_fn)d32_t19_cube->vtbl[COM_RELEASE])(d32_t19_cube);
        d32_t19_cube = 0;
    }
    if (d32_t19_cube_mips != 0) {
        ((d32_release_fn)d32_t19_cube_mips->vtbl[COM_RELEASE])(
            d32_t19_cube_mips);
        d32_t19_cube_mips = 0;
    }
    if (d32_t19_normal != 0) {
        ((d32_release_fn)d32_t19_normal->vtbl[COM_RELEASE])(d32_t19_normal);
        d32_t19_normal = 0;
    }
    if (d32_t19_dxt1 != 0) {
        ((d32_release_fn)d32_t19_dxt1->vtbl[COM_RELEASE])(d32_t19_dxt1);
        d32_t19_dxt1 = 0;
    }
    if (d32_t19_dxt3 != 0) {
        ((d32_release_fn)d32_t19_dxt3->vtbl[COM_RELEASE])(d32_t19_dxt3);
        d32_t19_dxt3 = 0;
    }
    if (d32_t19_dxt5 != 0) {
        ((d32_release_fn)d32_t19_dxt5->vtbl[COM_RELEASE])(d32_t19_dxt5);
        d32_t19_dxt5 = 0;
    }
    for (stage = 0ul; stage < 2ul; ++stage) {
        if (d32_t19_lum[stage] != 0) {
            ((d32_release_fn)d32_t19_lum[stage]->vtbl[COM_RELEASE])(
                d32_t19_lum[stage]);
            d32_t19_lum[stage] = 0;
        }
    }
    d32_t19_stage0 = 0;
    d32_t19_stage1 = 0;
    if (device != 0) {
        ((d32_release_fn)device->vtbl[COM_RELEASE])(device);
    }
    ((d32_release_fn)d3d->vtbl[COM_RELEASE])(d3d);
    if (window != 0) {
        DestroyWindow(window);
    }
    return failures;
}

static DWORD d32_two_stage(D32_OBJECT *ddraw, D32_OBJECT *back,
                           D32_OBJECT *base_surface)
{
    /* SELECTARG1 of the quadrants, then the lightmap: 0x42 on the left
     * and 0x84 on the right, multiplied or added. */
    static const DWORD modulated[4] = {
        0x00420000ul, 0x00008400ul, 0x00000042ul, 0x00848484ul
    };
    static const DWORD added[4] = {
        0x00ff4242ul, 0x0084ff84ul, 0x004242fful, 0x00fffffful
    };
    D32_OBJECT *d3d3 = 0;
    D32_OBJECT *back4 = 0;
    D32_OBJECT *device3 = 0;
    D32_OBJECT *viewport3 = 0;
    D32_OBJECT *lightmap = 0;
    D32_OBJECT *texture0 = 0;
    D32_OBJECT *texture1 = 0;
    D32_VIEWPORT2 view;
    D32_SURFACE_DESC desc;
    D32_PATH before;
    D32_PATH after;
    DWORD hal_caps[D3DDESC_DX6_DWORDS];
    DWORD hel_caps[D3DDESC_DX6_DWORDS];
    DWORD passes = 0ul;
    DWORD failures = 0ul;
    DWORD ok;
    HRESULT hr;

    d32_line("Stage", "10b-t12-two-stages");
    lightmap = d32_texture_surface(ddraw, d32_lightmap, "T12Lightmap");
    hr = ((d32_query_fn)ddraw->vtbl[COM_QUERY_INTERFACE])(
        ddraw, &d32_iid_d3d3, (void **)&d3d3);
    d32_hx("T12D3D3Hr", (DWORD)hr);
    if (hr == 0) {
        hr = ((d32_query_fn)back->vtbl[COM_QUERY_INTERFACE])(
            back, &d32_iid_surface4, (void **)&back4);
        d32_hx("T12Surface4Hr", (DWORD)hr);
    }
    if (hr == 0) {
        hr = ((d32_create_device3_fn)d3d3->vtbl[D3D3_CREATE_DEVICE])(
            d3d3, &d32_iid_d3d_hal, back4, &device3, 0);
        d32_hx("T12CreateDeviceHr", (DWORD)hr);
    }
    if (hr == 0) {
        hr = ((d32_create_viewport_fn)d3d3->vtbl[D3D3_CREATE_VIEWPORT])(
            d3d3, &viewport3, 0);
    }
    if (hr == 0) {
        hr = ((d32_device_viewport_fn)device3->vtbl[D3DDEV3_ADD_VIEWPORT])(
            device3, viewport3);
    }
    if (hr == 0) {
        d32_zero(&view, sizeof(view));
        view.dwSize = sizeof(view);
        view.dwWidth = D32_WIDTH;
        view.dwHeight = D32_HEIGHT;
        view.dvClipX = -1.0f;
        view.dvClipY = 1.0f;
        view.dvClipWidth = 2.0f;
        view.dvClipHeight = 2.0f;
        view.dvMinZ = 0.0f;
        view.dvMaxZ = 1.0f;
        hr = ((d32_set_viewport2_fn)viewport3->vtbl[D3DVP2_SET_VIEWPORT2])(
            viewport3, &view);
    }
    if (hr == 0) {
        hr = ((d32_device_viewport_fn)
                  device3->vtbl[D3DDEV3_SET_CURRENT_VIEWPORT])(device3,
                                                               viewport3);
    }
    d32_hx("T12ViewportHr", (DWORD)hr);
    if (hr == 0 && base_surface != 0 && lightmap != 0) {
        hr = ((d32_query_fn)base_surface->vtbl[COM_QUERY_INTERFACE])(
            base_surface, &d32_iid_d3d_texture2, (void **)&texture0);
        if (hr == 0) {
            hr = ((d32_query_fn)lightmap->vtbl[COM_QUERY_INTERFACE])(
                lightmap, &d32_iid_d3d_texture2, (void **)&texture1);
        }
        d32_hx("T12TextureHr", (DWORD)hr);
    } else if (hr == 0) {
        hr = (HRESULT)0x80004005ul;
    }
    if (hr != 0) {
        d32_line("T12Result", "NO-DEVICE3");
        ++failures;
        goto release;
    }

    ((d32_render_state_fn)device3->vtbl[D3DDEV3_SET_RENDER_STATE])(
        device3, D3DRENDERSTATE_ZENABLE, 0ul);
    ((d32_render_state_fn)device3->vtbl[D3DDEV3_SET_RENDER_STATE])(
        device3, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    ((d32_render_state_fn)device3->vtbl[D3DDEV3_SET_RENDER_STATE])(
        device3, D3DRENDERSTATE_DITHERENABLE, 0ul);
    d32_hx("T12SetTexture0Hr",
           (DWORD)((d32_set_texture_fn)device3->vtbl[D3DDEV3_SET_TEXTURE])(
               device3, 0ul, texture0));
    d32_hx("T12SetTexture1Hr",
           (DWORD)((d32_set_texture_fn)device3->vtbl[D3DDEV3_SET_TEXTURE])(
               device3, 1ul, texture1));
    d32_tss(device3, 0ul, D32_TSS_COLOROP, D32_TOP_SELECTARG1);
    d32_tss(device3, 0ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    d32_tss(device3, 0ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG1);
    d32_tss(device3, 0ul, D32_TSS_ALPHAARG1, D32_TA_TEXTURE);
    d32_tss(device3, 0ul, D32_TSS_TEXCOORDINDEX, 0ul);
    d32_tss(device3, 0ul, D32_TSS_MAGFILTER, D32_TFG_POINT);
    d32_tss(device3, 0ul, D32_TSS_MINFILTER, D32_TFG_POINT);
    d32_tss(device3, 0ul, D32_TSS_MIPFILTER, D32_TFP_NONE);
    d32_tss(device3, 1ul, D32_TSS_COLOROP, D32_TOP_MODULATE);
    d32_tss(device3, 1ul, D32_TSS_COLORARG1, D32_TA_TEXTURE);
    d32_tss(device3, 1ul, D32_TSS_COLORARG2, D32_TA_CURRENT);
    d32_tss(device3, 1ul, D32_TSS_ALPHAOP, D32_TOP_SELECTARG2);
    d32_tss(device3, 1ul, D32_TSS_ALPHAARG2, D32_TA_CURRENT);
    d32_tss(device3, 1ul, D32_TSS_TEXCOORDINDEX, 1ul);
    d32_tss(device3, 1ul, D32_TSS_MAGFILTER, D32_TFG_POINT);
    d32_tss(device3, 1ul, D32_TSS_MINFILTER, D32_TFG_POINT);
    d32_tss(device3, 1ul, D32_TSS_MIPFILTER, D32_TFP_NONE);
    d32_tss(device3, 2ul, D32_TSS_COLOROP, D32_TOP_DISABLE);
    hr = ((d32_validate_fn)device3->vtbl[D3DDEV3_VALIDATE_DEVICE])(device3,
                                                                  &passes);
    d32_hx("T12ValidateHr", (DWORD)hr);
    d32_hx("T12ValidatePasses", passes);
    /*
     * The device's own stage counts decide, not ValidateDevice alone: at
     * DDI 5 the DX6 runtime answered one pass for these two stages and
     * then drew stage 0 only (A8U4I5, 2026-10-24), since a DX5 driver is
     * never told of stage 1. An application that reads the caps sees one
     * stage there and draws its own passes.
     */
    d32_zero(hal_caps, sizeof(hal_caps));
    d32_zero(hel_caps, sizeof(hel_caps));
    hal_caps[0] = sizeof(hal_caps);
    hel_caps[0] = sizeof(hel_caps);
    d32_hx("T12CapsHr",
           (DWORD)((d32_caps3_fn)device3->vtbl[D3DDEV3_GET_CAPS])(
               device3, hal_caps, hel_caps));
    d32_hx("T12BlendStages", hal_caps[D3DDESC_STAGES] & 0xfffful);
    d32_hx("T12SimultaneousTextures", hal_caps[D3DDESC_STAGES] >> 16);
    if ((hal_caps[D3DDESC_STAGES] & 0xfffful) < 2ul ||
        (hal_caps[D3DDESC_STAGES] >> 16) < 2ul) {
        d32_line("T12Result", "SKIPPED-ONE-STAGE");
        goto release;
    }
    if (hr != 0 || passes != 1ul) {
        d32_line("T12Result", "SKIPPED-NOT-ONE-PASS");
        goto release;
    }

    d32_hx("T12ClearHr", (DWORD)d32_fill(back, DDBLT_COLORFILL, 0ul));
    d32_path_read(&before);
    d32_hx("T12ModulateHr", (DWORD)d32_draw_two_set_quad(device3, 16.0f,
                                                         16.0f));
    d32_tss(device3, 1ul, D32_TSS_COLOROP, D32_TOP_ADD);
    d32_hx("T12AddHr", (DWORD)d32_draw_two_set_quad(device3, 96.0f, 16.0f));
    d32_path_read(&after);
    d32_path_write("T12", &before, &after);

    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)back->vtbl[DDS_LOCK])(back, 0, &desc, DDLOCK_WAIT, 0);
    d32_hx("T12LockHr", (DWORD)hr);
    if (hr != 0 || desc.lpSurface == 0) {
        ++failures;
        goto release;
    }
    ok = d32_quadrants_near(&desc, 16ul, 16ul, modulated, "T12Modulate") |
         (d32_quadrants_near(&desc, 96ul, 16ul, added, "T12Add") << 4);
    ((d32_unlock_fn)back->vtbl[DDS_UNLOCK])(back, desc.lpSurface);
    d32_hx("T12Ok", ok);
    failures += ok != 0xfful ? 1ul : 0ul;
    /* One pass promised and the trace readable: a pass that never touched
     * the second unit proves nothing about it. */
    if (before.ok && after.ok && after.two_unit == before.two_unit) {
        d32_line("T12Result", "NOT-EXERCISED");
        ++failures;
    } else {
        d32_line("T12Result", ok == 0xfful ? "PASS" : "FAIL");
    }
    failures += d32_two_stage_volume(device3, back);

release:
    if (texture1 != 0) {
        ((d32_release_fn)texture1->vtbl[COM_RELEASE])(texture1);
    }
    if (texture0 != 0) {
        ((d32_release_fn)texture0->vtbl[COM_RELEASE])(texture0);
    }
    if (viewport3 != 0) {
        ((d32_release_fn)viewport3->vtbl[COM_RELEASE])(viewport3);
    }
    if (device3 != 0) {
        ((d32_release_fn)device3->vtbl[COM_RELEASE])(device3);
    }
    if (back4 != 0) {
        ((d32_release_fn)back4->vtbl[COM_RELEASE])(back4);
    }
    if (d3d3 != 0) {
        ((d32_release_fn)d3d3->vtbl[COM_RELEASE])(d3d3);
    }
    if (lightmap != 0) {
        ((d32_release_fn)lightmap->vtbl[COM_RELEASE])(lightmap);
    }
    return failures;
}

/*
 * T15, memory outside the driver: a pattern in this process's own memory,
 * in a shared mapping (the shared arena, where Windows 9x also maps AGP
 * pages and file views) and in a file read back through the disk cache,
 * laid down before the first draw and checked after the last, the child's
 * included. With the Rage 128's AGP ring, 3DMark 2001 SE read its own data
 * files back corrupt within a minute while every pixel test passed
 * (2026-10-25); nothing here looked at memory the driver does not own.
 */
#define D32_SENTINEL_HEAP_BYTES 0x02000000ul
#define D32_SENTINEL_MAP_BYTES 0x00800000ul
#define D32_SENTINEL_FILE_BYTES 0x00400000ul
#define D32_SENTINEL_CHUNK_BYTES 0x00010000ul
#define D32_SENTINEL_PATH "C:\\V9XDIAG\\V9XD32.SEN"
#define D32_SENTINEL_BARE_PATH "C:\\V9XDIAG\\V9XD32W.SEN"
#define D32_SENTINEL_HEAP_SEED 0xa5a5a5a5ul
#define D32_SENTINEL_MAP_SEED 0x5a5a5a5aul
#define D32_SENTINEL_FILE_SEED 0x3c3c3c3cul
/* /t15only's watch: about as long as a full run takes on A8U4I5. */
#define D32_SENTINEL_WATCH_MS 30000ul
#define D32_SENTINEL_WATCH_STEP_MS 1000ul

static const char *d32_sentinel_path = D32_SENTINEL_PATH;
static DWORD *d32_sentinel_heap;
static DWORD *d32_sentinel_map;
/* /t15small: 4 MiB and 1 MiB, which a 64 MiB machine keeps resident. */
#define D32_SENTINEL_SMALL_HEAP_BYTES 0x00400000ul
#define D32_SENTINEL_SMALL_MAP_BYTES 0x00100000ul
static DWORD d32_sentinel_heap_bytes = D32_SENTINEL_HEAP_BYTES;
static DWORD d32_sentinel_map_bytes = D32_SENTINEL_MAP_BYTES;

/*
 * The page-table entry behind each pattern page, as laid and as found,
 * so a bad word is named by its physical frame and not only its linear
 * address. Ring 3 cannot read Windows 98's page tables (a guarded read at
 * FF800000h failed on A8U4I5), so PFRM.VXD copies them with
 * _CopyPageTable (tools\diag\page_frames.asm); without it every entry
 * reads FFFFFFFFh. A frame that changed, or an entry not present, is a
 * page the pager wrote out: T15 commits 40 MiB, and A8U4I5 has 64 MiB.
 */
#define D32_PFRM_VXD "\\\\.\\PFRM.VXD"
#define D32_PFRM_COPY 1ul
#define D32_PFRM_PAGES_MAX 8192ul
#define D32_PAGE_PRESENT 0x00000001ul
#define D32_PAGE_FRAME 0xfffff000ul
#define D32_SENTINEL_HEAP_PAGES (0x02000000ul / 4096ul)
#define D32_SENTINEL_MAP_PAGES (0x00800000ul / 4096ul)

static DWORD d32_sentinel_heap_pte[D32_SENTINEL_HEAP_PAGES];
static DWORD d32_sentinel_map_pte[D32_SENTINEL_MAP_PAGES];
static DWORD d32_pte_now[D32_SENTINEL_HEAP_PAGES];
static HANDLE d32_pfrm = INVALID_HANDLE_VALUE;
static int d32_pfrm_tried;

/* Entries for pages pages from linear, each FFFFFFFFh when they cannot
 * be read. */
static void d32_pte_copy(const void *linear, DWORD pages, DWORD *out)
{
    DWORD request[2];
    DWORD returned = 0ul;
    DWORD page;

    if (!d32_pfrm_tried) {
        d32_pfrm_tried = 1;
        d32_pfrm = CreateFileA(D32_PFRM_VXD, 0, 0, 0, CREATE_NEW,
                               FILE_FLAG_DELETE_ON_CLOSE, 0);
    }
    /* PFRM.VXD copies at most D32_PFRM_PAGES_MAX entries a call. */
    for (page = 0ul; page < pages; page += request[1]) {
        request[0] = ((DWORD)linear >> 12) + page;
        request[1] = pages - page < D32_PFRM_PAGES_MAX ? pages - page
                                                       : D32_PFRM_PAGES_MAX;
        returned = 0ul;
        if (d32_pfrm == INVALID_HANDLE_VALUE ||
            !DeviceIoControl(d32_pfrm, D32_PFRM_COPY, request,
                             sizeof(request), out + page, request[1] * 4ul,
                             &returned, 0) ||
            returned != request[1] * 4ul) {
            for (returned = 0ul; returned < request[1]; ++returned) {
                out[page + returned] = 0xfffffffful;
            }
        }
    }
}

static DWORD d32_pte(const void *linear)
{
    DWORD entry;

    d32_pte_copy(linear, 1ul, &entry);
    return entry;
}

/* The entry as laid, for a word in the heap or the mapping. */
static DWORD d32_pte_laid(const DWORD *word)
{
    DWORD at = (DWORD)word;

    if (d32_sentinel_heap != 0 && at >= (DWORD)d32_sentinel_heap &&
        at - (DWORD)d32_sentinel_heap < d32_sentinel_heap_bytes) {
        return d32_sentinel_heap_pte[(at - (DWORD)d32_sentinel_heap) >> 12];
    }
    if (d32_sentinel_map != 0 && at >= (DWORD)d32_sentinel_map &&
        at - (DWORD)d32_sentinel_map < d32_sentinel_map_bytes) {
        return d32_sentinel_map_pte[(at - (DWORD)d32_sentinel_map) >> 12];
    }
    return 0xfffffffful;
}

/* Pages whose entry is no longer the one laid: not present now, or
 * present in another frame. */
static DWORD d32_pte_moved(const DWORD *words, DWORD pages,
                           const DWORD *ptes, DWORD *absent)
{
    DWORD page;
    DWORD now;
    DWORD moved = 0ul;

    *absent = 0ul;
    d32_pte_copy(words, pages, d32_pte_now);
    for (page = 0ul; page < pages; ++page) {
        now = d32_pte_now[page];
        if ((now & D32_PAGE_PRESENT) == 0ul || now == 0xfffffffful) {
            ++*absent;
            ++moved;
        } else if ((now & D32_PAGE_FRAME) != (ptes[page] & D32_PAGE_FRAME)) {
            ++moved;
        }
    }
    return moved;
}
static int d32_sentinel_file;
static DWORD d32_sentinel_chunk[D32_SENTINEL_CHUNK_BYTES / 4ul];

/* /t15ones lays every bit set, so a writer that only clears bits shows
 * wherever it lands; the bad words found so far each had one bit cleared. */
static int d32_sentinel_ones = -1;

static DWORD d32_sentinel_word(DWORD index, DWORD seed)
{
    if (d32_sentinel_ones < 0) {
        d32_sentinel_ones = d32_has_switch("/t15ones");
    }
    if (d32_sentinel_ones) {
        return 0xfffffffful;
    }
    return (index * 0x9e3779b1ul) ^ seed;
}

static void d32_sentinel_pattern(DWORD *words, DWORD first, DWORD count,
                                 DWORD seed)
{
    DWORD i;

    for (i = 0ul; i < count; ++i) {
        words[i] = d32_sentinel_word(first + i, seed);
    }
}

/*
 * /t15frame=XXXXXXXX names a physical frame (hex); the fill says whether
 * the pattern holds it, where, and which word of it the pattern puts at
 * page offset 5C0h. A bad word that keeps its physical address across
 * runs is either one cell or one writer at a fixed address.
 */
static DWORD d32_switch_number(const char *option, DWORD base)
{
    const char *line = GetCommandLineA();
    DWORD value = 0ul;
    DWORD digit;
    unsigned length = (unsigned)lstrlenA(option);
    unsigned offset;
    unsigned index;
    char c;

    for (offset = 0u; line[offset] != '\0'; ++offset) {
        /* /name= or -name=, as d32_has_switch takes them. */
        if (option[0] == '/' && line[offset] == '-') {
            if (length < 2u ||
                CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE,
                               line + offset + 1, (int)(length - 1u),
                               option + 1, (int)(length - 1u)) !=
                    CSTR_EQUAL) {
                continue;
            }
        } else if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE,
                                  line + offset, (int)length, option,
                                  (int)length) != CSTR_EQUAL) {
            continue;
        }
        for (index = offset + length; line[index] != '\0'; ++index) {
            c = line[index];
            if (c >= '0' && c <= '9') {
                digit = (DWORD)(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = (DWORD)(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                digit = (DWORD)(c - 'A' + 10);
            } else {
                break;
            }
            if (digit >= base) {
                break;
            }
            value = value * base + digit;
        }
        return value;
    }
    return 0ul;
}

/*
 * /t15bare's watch with /t15watch=<seconds>: every D32_SENTINEL_HIT_STEP_MS
 * the heap and the mapping are scanned, each bad word is written out with
 * the time, its linear address, its page-table entry and its value, and
 * put back, so the next hit on the same word shows too. How often the
 * writer comes, and whether its physical target stays put, is what this
 * measures.
 */
#define D32_SENTINEL_HIT_STEP_MS 250ul
#define D32_SENTINEL_HIT_LINES 200ul
static DWORD d32_sentinel_hits;

static void d32_sentinel_repair(DWORD *words, DWORD count, DWORD seed,
                                const char *name)
{
    char text[96];
    DWORD i;
    DWORD expected;

    for (i = 0ul; i < count; ++i) {
        expected = d32_sentinel_word(i, seed);
        if (words[i] == expected) {
            continue;
        }
        if (d32_sentinel_hits < D32_SENTINEL_HIT_LINES) {
            wsprintfA(text, "%lu %s %08lX %08lX pte %08lX %08lX",
                      GetTickCount(), name, (DWORD)&words[i],
                      d32_pte(&words[i]), words[i], expected);
            d32_line("T15Hit", text);
        }
        ++d32_sentinel_hits;
        words[i] = expected;
    }
}

/*
 * /t15bare /t15hunt=<cycles> [/t15mb=<MiB>]: the address map of the bad
 * bits, apart from anything else T15 does. One block (96 MiB unless
 * /t15mb says otherwise) is committed; each cycle writes it all ones or
 * all zeros by turns, waits D32_HUNT_WAIT_MS and reads it back, and every
 * word that changed is written out with its physical address and the bits
 * that flipped. Then the block's frames are summarised, so a rate per
 * address class can be worked out: every hit through boot 621 was at a
 * physical address of 15C0h modulo 8000h, bit 23, 1 to 0.
 */
#define D32_HUNT_MB_DEFAULT 96ul
#define D32_HUNT_MB_MAX 128ul
#define D32_HUNT_WAIT_MS 2000ul
#define D32_HUNT_LINES 400ul
#define D32_HUNT_CLASS_STRIDE 0x8000ul
#define D32_HUNT_CLASS_OFFSET 0x15c0ul

static DWORD d32_hunt_pte[D32_HUNT_MB_MAX * 256ul];

static void d32_hunt(DWORD cycles)
{
    char text[96];
    DWORD mb = d32_switch_number("/t15mb=", 10ul);
    DWORD pages;
    DWORD words;
    DWORD *block;
    DWORD cycle;
    DWORD i;
    DWORD fill;
    DWORD frame;
    DWORD lines = 0ul;
    DWORD hits = 0ul;
    DWORD class_pages = 0ul;
    DWORD frame_low = 0xfffffffful;
    DWORD frame_high = 0ul;
    int fresh = d32_has_switch("/t15fresh");

    if (mb == 0ul || mb > D32_HUNT_MB_MAX) {
        mb = D32_HUNT_MB_DEFAULT;
    }
    pages = mb * 256ul;
    words = pages * 1024ul;
    block = (DWORD *)VirtualAlloc(0, pages * 4096ul, MEM_COMMIT,
                                  PAGE_READWRITE);
    d32_hx("HuntBase", (DWORD)block);
    d32_hx("HuntPages", pages);
    if (block == 0) {
        return;
    }
    for (cycle = 0ul; cycle < cycles; ++cycle) {
        fill = (cycle & 1ul) == 0ul ? 0xfffffffful : 0ul;
        /* /t15fresh: every cycle on newly committed pages, all ones; the
         * boot-621 hunt failed almost only on its first cycle. */
        if (fresh) {
            fill = 0xfffffffful;
            if (cycle != 0ul) {
                VirtualFree(block, 0ul, MEM_RELEASE);
                block = (DWORD *)VirtualAlloc(0, pages * 4096ul, MEM_COMMIT,
                                              PAGE_READWRITE);
                if (block == 0) {
                    d32_line("HuntRealloc", "failed");
                    break;
                }
            }
        }
        for (i = 0ul; i < words; ++i) {
            block[i] = fill;
        }
        if (cycle == 0ul || fresh) {
            d32_pte_copy(block, pages, d32_hunt_pte);
        }
        Sleep(D32_HUNT_WAIT_MS);
        for (i = 0ul; i < words; ++i) {
            if (block[i] == fill) {
                continue;
            }
            ++hits;
            if (lines < D32_HUNT_LINES) {
                frame = d32_hunt_pte[i >> 10] & D32_PAGE_FRAME;
                wsprintfA(text, "%lu %08lX %08lX %08lX", cycle,
                          (DWORD)&block[i], frame + (i & 1023ul) * 4ul,
                          block[i] ^ fill);
                d32_line("HuntHit", text);
                ++lines;
            }
        }
    }
    /* The frames the block had, and how many sit in the suspect class. */
    for (i = 0ul; i < pages; ++i) {
        frame = d32_hunt_pte[i] & D32_PAGE_FRAME;
        if ((d32_hunt_pte[i] & D32_PAGE_PRESENT) == 0ul) {
            continue;
        }
        if (frame < frame_low) {
            frame_low = frame;
        }
        if (frame > frame_high) {
            frame_high = frame;
        }
        if (((frame + 0x5c0ul) & (D32_HUNT_CLASS_STRIDE - 1ul)) ==
            D32_HUNT_CLASS_OFFSET) {
            ++class_pages;
        }
    }
    d32_hx("HuntFrameLow", frame_low);
    d32_hx("HuntFrameHigh", frame_high);
    d32_hx("HuntClassPages", class_pages);
    d32_hx("HuntHits", hits);
    /* Every frame, eight to a line, for working out which rows were held. */
    for (i = 0ul; i < pages && d32_has_switch("/t15frames"); i += 8ul) {
        wsprintfA(text, "%05lX %05lX %05lX %05lX %05lX %05lX %05lX %05lX",
                  d32_hunt_pte[i] >> 12, d32_hunt_pte[i + 1ul] >> 12,
                  d32_hunt_pte[i + 2ul] >> 12, d32_hunt_pte[i + 3ul] >> 12,
                  d32_hunt_pte[i + 4ul] >> 12, d32_hunt_pte[i + 5ul] >> 12,
                  d32_hunt_pte[i + 6ul] >> 12, d32_hunt_pte[i + 7ul] >> 12);
        d32_line("HuntFrames", text);
    }
}

static void d32_sentinel_watch_hits(DWORD seconds)
{
    DWORD started = GetTickCount();

    while (GetTickCount() - started < seconds * 1000ul) {
        Sleep(D32_SENTINEL_HIT_STEP_MS);
        d32_sentinel_repair(d32_sentinel_heap, d32_sentinel_heap_bytes / 4ul,
                            D32_SENTINEL_HEAP_SEED, "heap");
        d32_sentinel_repair(d32_sentinel_map, d32_sentinel_map_bytes / 4ul,
                            D32_SENTINEL_MAP_SEED, "map");
    }
    d32_hx("T15Hits", d32_sentinel_hits);
}

static void d32_sentinel_find_frame(void)
{
    char text[64];
    DWORD frame = d32_switch_number("/t15frame=", 16ul) & D32_PAGE_FRAME;
    DWORD page;

    if (frame == 0ul) {
        return;
    }
    for (page = 0ul; page < (d32_sentinel_heap_bytes >> 12); ++page) {
        if ((d32_sentinel_heap_pte[page] & D32_PAGE_FRAME) == frame) {
            wsprintfA(text, "heap %08lX %08lX", page << 12,
                      d32_sentinel_heap[page * 1024ul + 0x5c0ul / 4ul]);
            d32_line("T15FrameAt", text);
            return;
        }
    }
    for (page = 0ul; page < (d32_sentinel_map_bytes >> 12); ++page) {
        if ((d32_sentinel_map_pte[page] & D32_PAGE_FRAME) == frame) {
            wsprintfA(text, "map %08lX %08lX", page << 12,
                      d32_sentinel_map[page * 1024ul + 0x5c0ul / 4ul]);
            d32_line("T15FrameAt", text);
            return;
        }
    }
    /* The file's read buffer, where the boot-619 file word went bad. */
    for (page = 0ul; page <= D32_SENTINEL_CHUNK_BYTES >> 12; ++page) {
        DWORD linear = ((DWORD)d32_sentinel_chunk & D32_PAGE_FRAME) +
                       (page << 12);

        if ((d32_pte((const void *)linear) & D32_PAGE_FRAME) == frame) {
            wsprintfA(text, "chunk %08lX", linear);
            d32_line("T15FrameAt", text);
            return;
        }
    }
    d32_line("T15FrameAt", "none");
}

static void d32_sentinel_fill(void)
{
    HANDLE mapping;
    HANDLE file;
    DWORD at;
    DWORD written;

    d32_line("Stage", "3b-t15-sentinel-fill");
    if (d32_has_switch("/t15small")) {
        d32_sentinel_heap_bytes = D32_SENTINEL_SMALL_HEAP_BYTES;
        d32_sentinel_map_bytes = D32_SENTINEL_SMALL_MAP_BYTES;
    }
    d32_sentinel_heap = (DWORD *)VirtualAlloc(0, d32_sentinel_heap_bytes,
                                              MEM_COMMIT, PAGE_READWRITE);
    /* A page at a time, its entry read while it is surely resident. */
    for (at = 0ul; d32_sentinel_heap != 0 && at < d32_sentinel_heap_bytes;
         at += 4096ul) {
        d32_sentinel_pattern(d32_sentinel_heap + at / 4ul, at / 4ul, 1024ul,
                             D32_SENTINEL_HEAP_SEED);
        d32_sentinel_heap_pte[at >> 12] =
            d32_pte(d32_sentinel_heap + at / 4ul);
    }
    mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0ul,
                                 d32_sentinel_map_bytes, 0);
    if (mapping != 0) {
        d32_sentinel_map = (DWORD *)MapViewOfFile(mapping, FILE_MAP_WRITE,
                                                  0ul, 0ul, 0ul);
    }
    for (at = 0ul; d32_sentinel_map != 0 && at < d32_sentinel_map_bytes;
         at += 4096ul) {
        d32_sentinel_pattern(d32_sentinel_map + at / 4ul, at / 4ul, 1024ul,
                             D32_SENTINEL_MAP_SEED);
        d32_sentinel_map_pte[at >> 12] = d32_pte(d32_sentinel_map + at / 4ul);
    }
    /* Scanned again before and after the file, the fill's slowest part:
     * the hits so far all came before the next stage. */
    d32_sentinel_check("3c-t15-before-file");
    file = CreateFileA(d32_sentinel_path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file != INVALID_HANDLE_VALUE) {
        d32_sentinel_file = 1;
        for (at = 0ul; at < D32_SENTINEL_FILE_BYTES;
             at += D32_SENTINEL_CHUNK_BYTES) {
            d32_sentinel_pattern(d32_sentinel_chunk, at / 4ul,
                                 D32_SENTINEL_CHUNK_BYTES / 4ul,
                                 D32_SENTINEL_FILE_SEED);
            if (!WriteFile(file, d32_sentinel_chunk,
                           D32_SENTINEL_CHUNK_BYTES, &written, 0) ||
                written != D32_SENTINEL_CHUNK_BYTES) {
                d32_sentinel_file = 0;
                break;
            }
        }
        CloseHandle(file);
    }
    d32_sentinel_check("3d-t15-after-file");
    d32_hx("T15HeapReady", d32_sentinel_heap != 0 ? 1ul : 0ul);
    d32_hx("T15HeapBase", (DWORD)d32_sentinel_heap);
    d32_hx("T15MapReady", d32_sentinel_map != 0 ? 1ul : 0ul);
    d32_hx("T15MapBase", (DWORD)d32_sentinel_map);
    d32_hx("T15HeapBytes", d32_sentinel_heap_bytes);
    d32_hx("T15FramesReadable", d32_pfrm != INVALID_HANDLE_VALUE ? 1ul : 0ul);
    d32_sentinel_find_frame();
    d32_hx("T15FillTick", GetTickCount());
    d32_hx("T15FileReady", (DWORD)d32_sentinel_file);
}

/* Words that differ from the pattern; the first one's byte offset goes to
 * first_bad unless an earlier call already set it. With a name, the first
 * D32_SENTINEL_LISTED are written out as "offset linear found expected",
 * and the spread as the last offset: one writer at one page offset reads
 * differently from a run of words or a whole page. */
#define D32_SENTINEL_LISTED 8ul

static DWORD d32_sentinel_compare(const DWORD *words, DWORD first,
                                  DWORD count, DWORD seed, DWORD *first_bad,
                                  const char *name)
{
    char key[32];
    char text[80];
    DWORD i;
    DWORD expected;
    DWORD bad = 0ul;
    DWORD last = 0ul;

    for (i = 0ul; i < count; ++i) {
        expected = d32_sentinel_word(first + i, seed);
        if (words[i] == expected) {
            continue;
        }
        if (bad == 0ul && *first_bad == 0xfffffffful) {
            *first_bad = (first + i) * 4ul;
        }
        if (name != 0 && bad < D32_SENTINEL_LISTED) {
            wsprintfA(key, "%sWord%lu", name, bad);
            wsprintfA(text, "%08lX %08lX %08lX %08lX pte %08lX %08lX",
                      (first + i) * 4ul, (DWORD)&words[i], words[i],
                      expected, d32_pte_laid(&words[i]), d32_pte(&words[i]));
            d32_line(key, text);
        }
        last = (first + i) * 4ul;
        ++bad;
    }
    if (name != 0 && bad != 0ul) {
        wsprintfA(key, "%sLast", name);
        d32_hx(key, last);
    }
    return bad;
}

/*
 * The heap and the mapping scanned again at every stage line, so a bad
 * word is placed between two stages, not only somewhere in the run. A
 * line is written only when a count changes. The file is left to the end:
 * reading it back goes through the disk cache the run is also using.
 */
static DWORD d32_sentinel_seen_heap;
static DWORD d32_sentinel_seen_map;
static int d32_sentinel_scanning;

static void d32_sentinel_check(const char *stage)
{
    char text[64];
    DWORD first_bad = 0xfffffffful;
    DWORD heap = 0ul;
    DWORD map = 0ul;

    if (d32_sentinel_scanning) {
        return;
    }
    /* The page tables first, since the scan pages everything back in. */
    if (d32_sentinel_heap != 0 && d32_sentinel_map != 0) {
        DWORD heap_absent;
        DWORD map_absent;
        DWORD heap_moved = d32_pte_moved(d32_sentinel_heap,
                                         d32_sentinel_heap_bytes >> 12,
                                         d32_sentinel_heap_pte, &heap_absent);
        DWORD map_moved = d32_pte_moved(d32_sentinel_map,
                                        d32_sentinel_map_bytes >> 12,
                                        d32_sentinel_map_pte, &map_absent);

        wsprintfA(text, "%s heap %lu/%lu map %lu/%lu", stage, heap_moved,
                  heap_absent, map_moved, map_absent);
        d32_sentinel_scanning = 1;
        d32_line("T15Paged", text);
        d32_sentinel_scanning = 0;
    }
    if (d32_sentinel_heap != 0) {
        heap = d32_sentinel_compare(d32_sentinel_heap, 0ul,
                                    d32_sentinel_heap_bytes / 4ul,
                                    D32_SENTINEL_HEAP_SEED, &first_bad, 0);
    }
    if (d32_sentinel_map != 0) {
        map = d32_sentinel_compare(d32_sentinel_map, 0ul,
                                   d32_sentinel_map_bytes / 4ul,
                                   D32_SENTINEL_MAP_SEED, &first_bad, 0);
    }
    if (heap == d32_sentinel_seen_heap && map == d32_sentinel_seen_map) {
        return;
    }
    wsprintfA(text, "%s heap %lu map %lu tick %lu", stage, heap, map,
              GetTickCount());
    d32_sentinel_scanning = 1;
    d32_line("T15Seen", text);
    /* The words themselves, the first time a region's count moves: the
     * run may not live to the verify. */
    if (heap != d32_sentinel_seen_heap) {
        first_bad = 0xfffffffful;
        d32_sentinel_compare(d32_sentinel_heap, 0ul,
                             d32_sentinel_heap_bytes / 4ul,
                             D32_SENTINEL_HEAP_SEED, &first_bad,
                             "T15SeenHeap");
    }
    if (map != d32_sentinel_seen_map) {
        first_bad = 0xfffffffful;
        d32_sentinel_compare(d32_sentinel_map, 0ul,
                             d32_sentinel_map_bytes / 4ul,
                             D32_SENTINEL_MAP_SEED, &first_bad, "T15SeenMap");
    }
    d32_sentinel_scanning = 0;
    d32_sentinel_seen_heap = heap;
    d32_sentinel_seen_map = map;
}

static DWORD d32_sentinel_verify(void)
{
    HANDLE file;
    DWORD at;
    DWORD got;
    DWORD bad;
    DWORD first_bad;
    DWORD failures = 0ul;

    d32_line("Stage", "13-t15-sentinel-verify");
    d32_sentinel_scanning = 1;
    if (d32_sentinel_heap != 0) {
        first_bad = 0xfffffffful;
        bad = d32_sentinel_compare(d32_sentinel_heap, 0ul,
                                   d32_sentinel_heap_bytes / 4ul,
                                   D32_SENTINEL_HEAP_SEED, &first_bad,
                                   "T15Heap");
        d32_hx("T15HeapBad", bad);
        d32_hx("T15HeapFirst", first_bad);
        failures += bad != 0ul ? 1ul : 0ul;
    }
    if (d32_sentinel_map != 0) {
        first_bad = 0xfffffffful;
        bad = d32_sentinel_compare(d32_sentinel_map, 0ul,
                                   d32_sentinel_map_bytes / 4ul,
                                   D32_SENTINEL_MAP_SEED, &first_bad,
                                   "T15Map");
        d32_hx("T15MapBad", bad);
        d32_hx("T15MapFirst", first_bad);
        failures += bad != 0ul ? 1ul : 0ul;
    }
    if (d32_sentinel_file) {
        file = CreateFileA(d32_sentinel_path, GENERIC_READ, FILE_SHARE_READ,
                           0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        bad = file == INVALID_HANDLE_VALUE ? 1ul : 0ul;
        first_bad = 0xfffffffful;
        for (at = 0ul; file != INVALID_HANDLE_VALUE &&
                       at < D32_SENTINEL_FILE_BYTES;
             at += D32_SENTINEL_CHUNK_BYTES) {
            if (!ReadFile(file, d32_sentinel_chunk, D32_SENTINEL_CHUNK_BYTES,
                          &got, 0) || got != D32_SENTINEL_CHUNK_BYTES) {
                ++bad;
                break;
            }
            bad += d32_sentinel_compare(d32_sentinel_chunk, at / 4ul,
                                        D32_SENTINEL_CHUNK_BYTES / 4ul,
                                        D32_SENTINEL_FILE_SEED, &first_bad,
                                        bad == 0ul ? "T15File" : 0);
        }
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
        }
        d32_hx("T15FileBad", bad);
        d32_hx("T15FileFirst", first_bad);
        failures += bad != 0ul ? 1ul : 0ul;
    }
    d32_line("T15Result", failures == 0ul ? "PASS" : "FAIL");
    return failures;
}

/*
 * T14, a program that ends without cleaning up, then the next one. The
 * Rage 128's command engine was left running after a program's last
 * batch, into the mode change at its exit, and the next 3D program
 * crashed, drew wrongly or hung the machine (2026-10-25); V9XD32 always
 * released everything in order and never saw it. /child is this program
 * again: it sets the mode, draws T13's list, flips, opens a scene and
 * exits there without releasing anything. Then this process sets the mode
 * itself, draws T1's triangle and reads it back. A child that does not
 * end within D32_CHILD_WAIT_MS is a failure, and is left running.
 */
#define D32_CHILD_TEXT_PATH "C:\\V9XDIAG\\V9XD32C.TXT"
#define D32_BARE_TEXT_PATH "C:\\V9XDIAG\\V9XD32W.TXT"
#define D32_CHILD_WAIT_MS 90000ul
#define D32_CHILD_SETTLE_MS 5000ul
#define D32_CHILD_EXIT_CODE 7u
#define D32_CHILD_FLIPS 4ul
#define DDS_FLIP 11
#define DDFLIP_WAIT 0x00000001ul

typedef HRESULT (WINAPI *d32_flip_fn)(D32_OBJECT *, D32_OBJECT *, DWORD);

/* DirectDraw, exclusive at 640x480 and bpp, a flip chain and a DX5 device
 * on its back buffer; zero where a step fails, which is recorded. */
typedef struct d32_session {
    D32_OBJECT *ddraw;
    D32_OBJECT *primary;
    D32_OBJECT *back;
    D32_OBJECT *d3d;
    D32_OBJECT *device;
} D32_SESSION;

static int d32_session_open(D32_SESSION *session, HWND window, DWORD bpp,
                            const char *prefix)
{
    d32_create_fn create;
    D32_SURFACE_DESC desc;
    DWORD caps;
    HRESULT hr;
    char key[48];
    char step[48];

    /* Each call is named before it is made: the reopen after a child that
     * died mid-scene is where a process has been seen to die. */
    wsprintfA(step, "%sStep", prefix);
    d32_zero(session, sizeof(*session));
    d32_line(step, "create");
    create = (d32_create_fn)GetProcAddress(LoadLibraryA("DDRAW.DLL"),
                                           "DirectDrawCreate");
    if (create == 0 || create(0, &session->ddraw, 0) != 0) {
        return 0;
    }
    d32_line(step, "cooperative");
    ((d32_coop_fn)session->ddraw->vtbl[DD_SET_COOPERATIVE_LEVEL])(
        session->ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    d32_line(step, "set-mode");
    hr = ((d32_set_mode_fn)session->ddraw->vtbl[DD_SET_DISPLAY_MODE])(
        session->ddraw, D32_WIDTH, D32_HEIGHT, bpp);
    wsprintfA(key, "%sSetModeHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0) {
        return 0;
    }
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    desc.dwBackBufferCount = 1ul;
    desc.ddsCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX |
                   DDSCAPS_3DDEVICE;
    d32_line(step, "create-surface");
    hr = ((d32_create_surface_fn)session->ddraw->vtbl[DD_CREATE_SURFACE])(
        session->ddraw, &desc, &session->primary, 0);
    if (hr == 0) {
        d32_line(step, "get-attached");
        caps = DDSCAPS_BACKBUFFER;
        hr = ((d32_get_attached_fn)
                  session->primary->vtbl[DDS_GET_ATTACHED_SURFACE])(
            session->primary, &caps, &session->back);
    }
    if (hr == 0) {
        d32_line(step, "query-d3d");
        hr = ((d32_query_fn)session->ddraw->vtbl[COM_QUERY_INTERFACE])(
            session->ddraw, &d32_iid_d3d2, (void **)&session->d3d);
    }
    wsprintfA(key, "%sSurfacesHr", prefix);
    d32_hx(key, (DWORD)hr);
    if (hr != 0) {
        return 0;
    }
    d32_line(step, "device");
    session->device = d32_device(session->d3d, session->back, D32_WIDTH,
                                 D32_HEIGHT, prefix);
    return session->device != 0;
}

static void d32_session_close(D32_SESSION *session)
{
    if (session->device != 0) {
        ((d32_release_fn)session->device->vtbl[COM_RELEASE])(session->device);
    }
    if (session->d3d != 0) {
        ((d32_release_fn)session->d3d->vtbl[COM_RELEASE])(session->d3d);
    }
    if (session->primary != 0) {
        ((d32_release_fn)session->primary->vtbl[COM_RELEASE])(
            session->primary);
    }
    if (session->ddraw != 0) {
        ((d32_restore_fn)session->ddraw->vtbl[DD_RESTORE_DISPLAY_MODE])(
            session->ddraw);
        ((d32_release_fn)session->ddraw->vtbl[COM_RELEASE])(session->ddraw);
    }
}

/* The child's whole run; never returns. */
static void d32_child(HWND window, DWORD bpp)
{
    D32_SESSION session;
    DWORD flip;
    DWORD rep;

    d32_line("Stage", "child-open");
    if (!d32_session_open(&session, window, bpp, "Child")) {
        d32_finish("CHILD-NO-DEVICE", 2u);
    }
    d32_volume_list(D32_VOLUME_LIST_TOP, 0xff00ff00ul);
    d32_line("Stage", "child-draw-and-flip");
    for (flip = 0ul; flip < D32_CHILD_FLIPS; ++flip) {
        d32_fill(session.back, DDBLT_COLORFILL, 0ul);
        for (rep = 0ul; rep < 8ul; ++rep) {
            d32_draw(session.device, d32_volume_vertices,
                     D32_VOLUME_VERTICES);
        }
        d32_hx("ChildFlipHr",
               (DWORD)((d32_flip_fn)session.primary->vtbl[DDS_FLIP])(
                   session.primary, 0, DDFLIP_WAIT));
    }
    /* /clean, the control: everything released and the mode restored. The
     * others leave less behind than the default does, to find which part
     * of what a dead program leaves breaks the next one: /endscene closes
     * its scene first, /release3d releases the device and IDirect3D2 too,
     * /nomode everything but the display mode. */
    if (d32_has_switch("/clean")) {
        d32_line("Stage", "child-exit-clean");
        d32_session_close(&session);
        d32_line("Result", "CHILD-EXITED-CLEAN");
        ExitProcess(D32_CHILD_EXIT_CODE);
    }
    if (d32_has_switch("/nomode")) {
        d32_line("Stage", "child-exit-no-mode-restore");
        ((d32_release_fn)session.device->vtbl[COM_RELEASE])(session.device);
        ((d32_release_fn)session.d3d->vtbl[COM_RELEASE])(session.d3d);
        ((d32_release_fn)session.primary->vtbl[COM_RELEASE])(
            session.primary);
        ((d32_release_fn)session.ddraw->vtbl[COM_RELEASE])(session.ddraw);
        d32_line("Result", "CHILD-EXITED-NO-MODE");
        ExitProcess(D32_CHILD_EXIT_CODE);
    }
    if (d32_has_switch("/release3d")) {
        d32_line("Stage", "child-exit-surfaces-left");
        ((d32_release_fn)session.device->vtbl[COM_RELEASE])(session.device);
        ((d32_release_fn)session.d3d->vtbl[COM_RELEASE])(session.d3d);
        d32_line("Result", "CHILD-EXITED-SURFACES-LEFT");
        ExitProcess(D32_CHILD_EXIT_CODE);
    }
    if (d32_has_switch("/endscene")) {
        d32_line("Stage", "child-exit-after-scene");
        d32_draw(session.device, d32_volume_vertices, D32_VOLUME_VERTICES);
        d32_line("Result", "CHILD-EXITED-AFTER-SCENE");
        ExitProcess(D32_CHILD_EXIT_CODE);
    }
    /* A scene left open, a batch in it, and out: no EndScene, no Release,
     * no mode restored - what a crashed or killed program leaves. */
    d32_line("Stage", "child-exit-mid-scene");
    ((d32_scene_fn)session.device->vtbl[D3DDEV2_BEGIN_SCENE])(session.device);
    ((d32_draw_fn)session.device->vtbl[D3DDEV2_DRAW_PRIMITIVE])(
        session.device, D3DPT_TRIANGLELIST, D3DVT_TLVERTEX,
        d32_volume_vertices, D32_VOLUME_VERTICES, 0ul);
    d32_ddi_restore();
    d32_line("Result", "CHILD-EXITED");
    ExitProcess(D32_CHILD_EXIT_CODE);
}

static DWORD d32_child_and_after(HWND window, DWORD bpp)
{
    char path[MAX_PATH];
    char command[MAX_PATH + 32];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    D32_SESSION session;
    D32_SURFACE_DESC desc;
    D32_TLVERTEX v[3];
    DWORD wait;
    DWORD code = 0xfffffffful;
    DWORD judged = 0ul;
    DWORD mismatches;
    DWORD failed;
    HRESULT hr;

    d32_line("Stage", "12-t14-child");
    if (GetModuleFileNameA(0, path, sizeof(path)) == 0ul) {
        d32_line("T14Result", "NO-PATH");
        return 1ul;
    }
    path[sizeof(path) - 1u] = '\0';
    /* /t14clean has the child exit cleanly, and /t14wait waits
     * D32_CHILD_SETTLE_MS before the reopen: the controls that tell a
     * driver fault from DirectDraw still cleaning up after the child. */
    wsprintfA(command, "\"%s\" /child%s%s", path,
              bpp == 16ul ? " /bpp16" : "",
              d32_has_switch("/t14clean") ? " /clean"
              : d32_has_switch("/t14nomode") ? " /nomode"
              : d32_has_switch("/t14release3d") ? " /release3d"
              : d32_has_switch("/t14endscene") ? " /endscene" : "");
    d32_zero(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    if (!CreateProcessA(0, command, 0, 0, FALSE, 0ul, 0, 0, &startup,
                        &process)) {
        d32_hx("T14CreateError", GetLastError());
        d32_line("T14Result", "NO-CHILD");
        return 1ul;
    }
    wait = WaitForSingleObject(process.hProcess, D32_CHILD_WAIT_MS);
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    d32_hx("T14ChildWait", wait);
    d32_hx("T14ChildExit", code);
    if (wait != WAIT_OBJECT_0) {
        d32_line("T14Result", "CHILD-HUNG");
        return 1ul;
    }

    if (d32_has_switch("/t14wait")) {
        Sleep(D32_CHILD_SETTLE_MS);
    }
    /* What the HAL's process watch saw while DirectDraw cleaned up after
     * the child, before this process's own calls can overwrite it: the
     * cleanup runs in DDHELP, which has been seen to exit there. */
    {
        D32_PATH watch_read;

        d32_path_read(&watch_read);
        if (watch_read.ok) {
            const V9X_WATCH *watch = &d32_trace.snapshot.d3d.watch;

            d32_hx("T14WatchFaultPid", watch->fault_pid);
            d32_hx("T14WatchFaultCode", watch->fault_code);
            d32_hx("T14WatchFaultAddress", watch->fault_address);
            d32_hx("T14WatchFaultModule", watch->fault_module);
            d32_hx("T14WatchExitPid", watch->exit_pid);
            d32_hx("T14WatchExitCode", watch->exit_code);
            d32_hx("T14WatchExitCaller", watch->exit_caller);
            d32_hx("T14WatchExitCallerModule", watch->exit_caller_module);
        }
    }
    d32_line("Stage", "12b-t14-after-child");
    if (!d32_session_open(&session, window, bpp, "T14")) {
        d32_session_close(&session);
        d32_line("T14Result", "NO-DEVICE-AFTER");
        return 1ul;
    }
    d32_hx("T14ClearHr", (DWORD)d32_fill(session.back, DDBLT_COLORFILL, 0ul));
    d32_vertex(&v[0], 8.0f, 8.0f, 0.5f, 0xff13579bul);
    d32_vertex(&v[1], 56.0f, 8.0f, 0.5f, 0xff13579bul);
    d32_vertex(&v[2], 8.0f, 56.0f, 0.5f, 0xff13579bul);
    d32_hx("T14DrawHr", (DWORD)d32_draw(session.device, v, 3ul));
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)session.back->vtbl[DDS_LOCK])(session.back, 0, &desc,
                                                     DDLOCK_WAIT, 0);
    d32_hx("T14LockHr", (DWORD)hr);
    mismatches = 1ul;
    failed = 1ul;
    if (hr == 0 && desc.lpSurface != 0) {
        mismatches = d32_flat_mismatches(&desc, 8ul, 8ul, 0x0013579bul,
                                         &judged);
        d32_flat_report("T14");
        failed = d32_flat_verdict("T14", mismatches);
        d32_hx("T14Pixel", d32_pixel(&desc, 16ul, 16ul));
        ((d32_unlock_fn)session.back->vtbl[DDS_UNLOCK])(session.back,
                                                        desc.lpSurface);
    }
    d32_hx("T14Judged", judged);
    d32_hx("T14Mismatches", mismatches);
    d32_session_close(&session);
    d32_line("T14Result", failed == 0ul ? "PASS" : "FAIL");
    return failed;
}

void WINAPI V9xD3d32ProbeEntry(void)
{
    HMODULE ddraw_module;
    d32_create_fn create;
    D32_OBJECT *ddraw = 0;
    D32_OBJECT *primary = 0;
    D32_OBJECT *back = 0;
    D32_OBJECT *zbuffer = 0;
    D32_OBJECT *offscreen = 0;
    D32_OBJECT *d3d = 0;
    D32_OBJECT *device = 0;
    D32_OBJECT *device2 = 0;
    D32_OBJECT *texture_surface = 0;
    D32_OBJECT *t20_surfaces[2] = { 0, 0 };
    D32_OBJECT *t21_surface = 0;
    D32_OBJECT *t22_surfaces[2] = { 0, 0 };
    DWORD t22_handles[2] = { 0ul, 0ul };
    DWORD handle = 0ul;
    D32_SURFACE_DESC desc;
    D32_ENUM_RESULT enumerated;
    D32_TLVERTEX v[6];
    WORD indices[6];
    WNDCLASSA window_class;
    HWND window;
    HRESULT hr;
    DWORD bpp;
    DWORD zbits;
    DWORD caps;
    DWORD judged;
    DWORD failures = 0ul;
    DWORD mismatches;
    D32_PATH run_before;
    D32_PATH run_after;
    D32_PATH t9_before;
    D32_PATH t9_after;

    CreateDirectoryA("C:\\V9XDIAG", 0);
    /* /t15bare has files of its own, so it can watch beside a full run. */
    if (d32_has_switch("/t15bare")) {
        d32_sentinel_path = D32_SENTINEL_BARE_PATH;
    }
    d32_file = CreateFileA(d32_has_switch("/child") ? D32_CHILD_TEXT_PATH
                           : d32_has_switch("/t15bare") ? D32_BARE_TEXT_PATH
                                                        : D32_TEXT_PATH,
                           GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, 0);
    d32_line("[V9xD3d32]Build", V9X_BUILD_ID);
    d32_report_switches();
    /* T14's child runs under its parent's lock, so it does not take one. */
    if (!d32_has_switch("/child") && !v9x_probe_lock_take()) {
        d32_finish("BUSY", 3u);
    }
    bpp = d32_has_switch("/bpp16") ? 16ul : 32ul;
    zbits = d32_has_switch("/z24") ? 32ul : 16ul;
    d32_hx("RequestBpp", bpp);
    d32_hx("RequestZBits", zbits);
    if (d32_has_switch("/ddi5")) {
        d32_ddi_apply("5");
    } else if (d32_has_switch("/ddi6")) {
        d32_ddi_apply("6");
    } else if (d32_has_switch("/ddi7")) {
        d32_ddi_apply("7");
    } else if (d32_has_switch("/ddi8")) {
        d32_ddi_apply("8");
    }
    d32_path_read(&run_before);
    d32_hx("TraceReadable", run_before.ok);
    /* /t15early lays T15's pattern before DirectDraw is loaded, so the
     * mode set and the enumeration are inside it too. */
    if (d32_has_switch("/t15early") && !d32_has_switch("/child")) {
        d32_sentinel_fill();
    }
    /* /t15bare, the control below /t15only: no DirectDraw at all, the
     * pattern laid, watched and checked. */
    if (d32_has_switch("/t15bare")) {
        DWORD started;

        if (d32_switch_number("/t15hunt=", 10ul) != 0ul) {
            d32_hunt(d32_switch_number("/t15hunt=", 10ul));
            d32_finish("HUNTED", 0u);
        }
        d32_sentinel_fill();
        if (d32_switch_number("/t15watch=", 10ul) != 0ul) {
            d32_sentinel_watch_hits(d32_switch_number("/t15watch=", 10ul));
        }
        started = GetTickCount();
        while (GetTickCount() - started < D32_SENTINEL_WATCH_MS) {
            Sleep(D32_SENTINEL_WATCH_STEP_MS);
            d32_line("Stage", "t15-bare-watch");
        }
        failures = d32_sentinel_verify();
        d32_hx("Failures", failures);
        d32_finish(failures == 0ul ? "PASS" : "FAIL",
                   failures == 0ul ? 0u : 1u);
    }

    d32_line("Stage", "1-directdrawcreate");
    ddraw_module = LoadLibraryA("DDRAW.DLL");
    create = ddraw_module != 0
        ? (d32_create_fn)GetProcAddress(ddraw_module, "DirectDrawCreate") : 0;
    if (create == 0) {
        d32_finish("NO-DDRAW", 2u);
    }
    d32_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = d32_window_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "Velocity9xD3d32ProbeWindow";
    RegisterClassA(&window_class);
    window = CreateWindowExA(0ul, window_class.lpszClassName,
                             "Velocity9x 32 bpp Direct3D probe", WS_POPUP,
                             0, 0, 64, 64, 0, 0, window_class.hInstance, 0);
    if (window == 0) {
        d32_finish("NO-WINDOW", 2u);
    }
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);
    if (d32_has_switch("/child")) {
        d32_child(window, bpp);
    }
    hr = create(0, &ddraw, 0);
    d32_hx("DirectDrawCreateHr", (DWORD)hr);
    if (hr != 0 || ddraw == 0) {
        d32_finish("REVIEW", 1u);
    }

    d32_line("Stage", "2-exclusive-setmode");
    hr = ((d32_coop_fn)ddraw->vtbl[DD_SET_COOPERATIVE_LEVEL])(
        ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    d32_hx("CooperativeHr", (DWORD)hr);
    hr = ((d32_set_mode_fn)ddraw->vtbl[DD_SET_DISPLAY_MODE])(
        ddraw, D32_WIDTH, D32_HEIGHT, bpp);
    d32_hx("SetModeHr", (DWORD)hr);
    if (hr != 0) {
        d32_finish("NO-MODE", 1u);
    }
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    ((d32_display_mode_fn)ddraw->vtbl[DD_GET_DISPLAY_MODE])(ddraw, &desc);
    d32_hx("ModeBpp", desc.ddpfPixelFormat[3]);
    d32_hx("ModeRMask", desc.ddpfPixelFormat[4]);
    d32_hx("ModeGMask", desc.ddpfPixelFormat[5]);
    d32_hx("ModeBMask", desc.ddpfPixelFormat[6]);
    d32_bytes = desc.ddpfPixelFormat[3] / 8ul;
    d32_masks[0] = desc.ddpfPixelFormat[4];
    d32_masks[1] = desc.ddpfPixelFormat[5];
    d32_masks[2] = desc.ddpfPixelFormat[6];
    d32_tolerance = d32_bytes == 4ul ? 0ul : 8ul;
    if (d32_bytes != bpp / 8ul) {
        d32_finish("WRONG-MODE", 1u);
    }

    d32_line("Stage", "3-enumerate");
    hr = ((d32_query_fn)ddraw->vtbl[COM_QUERY_INTERFACE])(
        ddraw, &d32_iid_d3d2, (void **)&d3d);
    d32_hx("D3DQueryHr", (DWORD)hr);
    if (hr != 0 || d3d == 0) {
        d32_finish("NO-D3D", 1u);
    }
    d32_zero(&enumerated, sizeof(enumerated));
    hr = ((d32_enum_devices_fn)d3d->vtbl[D3D2_ENUM_DEVICES])(
        d3d, d32_enum_device, &enumerated);
    d32_hx("EnumHr", (DWORD)hr);
    d32_hx("HalFound", enumerated.hal_found);
    d32_hx("HalRenderDepth", enumerated.render_depth);
    d32_hx("HalZDepth", enumerated.z_depth);
    d32_hx("HalTriMiscCaps", enumerated.tri_misc_caps);
    d32_tri_misc_caps = enumerated.tri_misc_caps;
    d32_hx("HalTriRasterCaps", enumerated.tri_raster_caps);
    d32_hx("HalTriTextureCaps", enumerated.tri_texture_caps);
    d32_hx("HalTriFilterCaps", enumerated.tri_filter_caps);
    d32_hx("HalTriBlendCaps", enumerated.tri_blend_caps);
    d32_tri_raster_caps = enumerated.tri_raster_caps;
    d32_tri_texture_caps = enumerated.tri_texture_caps;
    d32_tri_filter_caps = enumerated.tri_filter_caps;
    d32_tri_blend_caps = enumerated.tri_blend_caps;
    d32_hx("HalTriDestBlendCaps", enumerated.tri_dest_blend_caps);
    d32_hx("HalTriAlphaCmpCaps", enumerated.tri_alpha_cmp_caps);
    d32_tri_dest_blend_caps = enumerated.tri_dest_blend_caps;
    d32_tri_alpha_cmp_caps = enumerated.tri_alpha_cmp_caps;
    if (enumerated.hal_found == 0ul ||
        (enumerated.render_depth & (bpp == 32ul ? DDBD_32 : DDBD_16)) ==
            0ul) {
        d32_finish("NO-HAL-AT-DEPTH", 1u);
    }
    if ((enumerated.z_depth & (zbits == 32ul ? DDBD_32 : DDBD_16)) == 0ul) {
        d32_finish("NO-Z-AT-DEPTH", 1u);
    }

    if (!d32_has_switch("/t15early")) {
        d32_sentinel_fill();
    }
    /* /t15only, T15's control: the mode set and Direct3D enumerated as
     * always, then no surface and no draw, the pattern watched for
     * D32_SENTINEL_WATCH_MS and checked. A writer that still lands is not
     * reached through anything this program draws. */
    if (d32_has_switch("/t15only")) {
        DWORD started = GetTickCount();

        while (GetTickCount() - started < D32_SENTINEL_WATCH_MS) {
            Sleep(D32_SENTINEL_WATCH_STEP_MS);
            d32_sentinel_check("t15-watch");
        }
        failures = d32_sentinel_verify();
        ((d32_release_fn)d3d->vtbl[COM_RELEASE])(d3d);
        ((d32_restore_fn)ddraw->vtbl[DD_RESTORE_DISPLAY_MODE])(ddraw);
        ((d32_release_fn)ddraw->vtbl[COM_RELEASE])(ddraw);
        DestroyWindow(window);
        d32_hx("Failures", failures);
        d32_finish(failures == 0ul ? "PASS" : "FAIL",
                   failures == 0ul ? 0u : 1u);
    }

    d32_line("Stage", "4-surfaces");
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    desc.dwBackBufferCount = 1ul;
    desc.ddsCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX |
                   DDSCAPS_3DDEVICE;
    hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
        ddraw, &desc, &primary, 0);
    d32_hx("PrimaryHr", (DWORD)hr);
    if (hr == 0 && primary != 0) {
        caps = DDSCAPS_BACKBUFFER;
        hr = ((d32_get_attached_fn)primary->vtbl[DDS_GET_ATTACHED_SURFACE])(
            primary, &caps, &back);
        d32_hx("BackHr", (DWORD)hr);
    }
    if (hr == 0 && back != 0) {
        d32_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT |
                       DDSD_ZBUFFERBITDEPTH;
        desc.dwWidth = D32_WIDTH;
        desc.dwHeight = D32_HEIGHT;
        desc.dwMipMapCount = zbits;
        desc.ddsCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
        hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
            ddraw, &desc, &zbuffer, 0);
        d32_hx("ZCreateHr", (DWORD)hr);
        if (hr == 0 && zbuffer != 0) {
            hr = ((d32_attach_fn)back->vtbl[DDS_ADD_ATTACHED_SURFACE])(
                back, zbuffer);
            d32_hx("ZAttachHr", (DWORD)hr);
        }
    }
    if (hr != 0 || back == 0) {
        d32_finish("NO-SURFACES", 1u);
    }

    d32_line("Stage", "5-device");
    device = d32_device(d3d, back, D32_WIDTH, D32_HEIGHT, "Back");
    if (device == 0) {
        d32_finish("NO-DEVICE", 1u);
    }
    d32_hx("ClearHr", (DWORD)d32_fill(back, DDBLT_COLORFILL, 0ul));
    /* The far plane at the buffer's full scale, as Direct3D's own clear
     * sends it: 0xFFFF for 16 bits, 0xFFFFFFFF for a 32-bit buffer. */
    d32_hx("ZClearHr", (DWORD)d32_fill(zbuffer, DDBLT_DEPTHFILL,
                                       zbits == 32ul ? 0xfffffffful
                                                     : 0xfffful));
    d32_zstats(zbuffer, zbits, "ZClear");

    /* T1, flat. */
    d32_line("Stage", "6-t1-flat");
    d32_vertex(&v[0], 8.0f, 8.0f, 0.5f, 0xff13579bul);
    d32_vertex(&v[1], 56.0f, 8.0f, 0.5f, 0xff13579bul);
    d32_vertex(&v[2], 8.0f, 56.0f, 0.5f, 0xff13579bul);
    d32_hx("T1DrawHr", (DWORD)d32_draw(device, v, 3ul));

    /* T2, Gouraud: red, green and blue corners. */
    d32_line("Stage", "7-t2-gouraud");
    d32_vertex(&v[0], 108.0f, 8.0f, 0.5f, 0xffff0000ul);
    d32_vertex(&v[1], 156.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 108.0f, 56.0f, 0.5f, 0xff0000fful);
    d32_hx("T2DrawHr", (DWORD)d32_draw(device, v, 3ul));

    /* T3, depth: a green quad at 0.5, red behind it, blue in front of it
     * over the left half. */
    d32_line("Stage", "8-t3-depth");
    d32_state(device, D3DRENDERSTATE_ZENABLE, 1ul);
    d32_state(device, D3DRENDERSTATE_ZWRITEENABLE, 1ul);
    d32_state(device, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS);
    d32_vertex(&v[0], 200.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 264.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 200.0f, 72.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[3], 264.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[4], 264.0f, 72.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[5], 200.0f, 72.0f, 0.5f, 0xff00ff00ul);
    d32_hx("T3QuadHr", (DWORD)d32_draw(device, v, 6ul));
    d32_vertex(&v[0], 196.0f, 4.0f, 0.75f, 0xffff0000ul);
    d32_vertex(&v[1], 300.0f, 4.0f, 0.75f, 0xffff0000ul);
    d32_vertex(&v[2], 196.0f, 108.0f, 0.75f, 0xffff0000ul);
    d32_hx("T3BehindHr", (DWORD)d32_draw(device, v, 3ul));
    d32_vertex(&v[0], 196.0f, 4.0f, 0.25f, 0xff0000fful);
    d32_vertex(&v[1], 232.0f, 4.0f, 0.25f, 0xff0000fful);
    d32_vertex(&v[2], 196.0f, 108.0f, 0.25f, 0xff0000fful);
    d32_hx("T3FrontHr", (DWORD)d32_draw(device, v, 3ul));

    /*
     * T5, depth precision: a green quad at z = 16000.25 / 65535, then a red
     * one a tenth of a 16-bit step nearer (16000.15 / 65535). A 16-bit
     * buffer stores the green as step 16000 whether it rounds or truncates,
     * and the red fragment, still above 16000, fails LESS against it; a
     * 24-bit buffer stores them about 25 steps apart and draws the red.
     * Green with a 16-bit buffer and red with a 32-bit one is the test
     * discriminating.
     *
     * The first form put the green at 0.25, three quarters through a
     * 16-bit step: Gen3 drew the red at 16 bits too (netbook boot 211),
     * which says the stored value rounds up and the fragment is compared
     * at more than 16 bits, so a step's lower quarter is the place to test.
     */
    d32_line("Stage", "8b-t5-precision");
    d32_vertex(&v[0], 300.0f, 8.0f, 0.244148165f, 0xff00ff00ul);
    d32_vertex(&v[1], 364.0f, 8.0f, 0.244148165f, 0xff00ff00ul);
    d32_vertex(&v[2], 300.0f, 72.0f, 0.244148165f, 0xff00ff00ul);
    d32_vertex(&v[3], 364.0f, 8.0f, 0.244148165f, 0xff00ff00ul);
    d32_vertex(&v[4], 364.0f, 72.0f, 0.244148165f, 0xff00ff00ul);
    d32_vertex(&v[5], 300.0f, 72.0f, 0.244148165f, 0xff00ff00ul);
    d32_hx("T5BackHr", (DWORD)d32_draw(device, v, 6ul));
    d32_vertex(&v[0], 300.0f, 8.0f, 0.244146645f, 0xffff0000ul);
    d32_vertex(&v[1], 364.0f, 8.0f, 0.244146645f, 0xffff0000ul);
    d32_vertex(&v[2], 300.0f, 72.0f, 0.244146645f, 0xffff0000ul);
    d32_vertex(&v[3], 364.0f, 8.0f, 0.244146645f, 0xffff0000ul);
    d32_vertex(&v[4], 364.0f, 72.0f, 0.244146645f, 0xffff0000ul);
    d32_vertex(&v[5], 300.0f, 72.0f, 0.244146645f, 0xffff0000ul);
    d32_hx("T5FrontHr", (DWORD)d32_draw(device, v, 6ul));

    /*
     * T8, sloped depth: T3 and T5 hold z constant over each quad, which
     * checks only the constant term of the depth plane. Here a green quad
     * runs from z 0.2 to 0.8 and a red one from 0.8 to 0.2 over the same
     * pixels, so with LESS each colour wins on the side where it is nearer
     * and they cross at the centre. At (560, 8) the slope is along x; at
     * (560, 80) it is along y. Ironlake drew 3DMark 2000's helicopter
     * through a hill (2026-10-22); the depth slopes are the suspect.
     */
    d32_line("Stage", "8e-t8-sloped-depth");
    d32_vertex(&v[0], 560.0f, 8.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[1], 624.0f, 8.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[2], 560.0f, 72.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[3], 624.0f, 8.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[4], 624.0f, 72.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[5], 560.0f, 72.0f, 0.2f, 0xff00ff00ul);
    d32_hx("T8XGreenHr", (DWORD)d32_draw(device, v, 6ul));
    for (judged = 0ul; judged < 6ul; ++judged) {
        v[judged].sz = 1.0f - v[judged].sz;
        v[judged].color = 0xffff0000ul;
    }
    d32_hx("T8XRedHr", (DWORD)d32_draw(device, v, 6ul));
    d32_vertex(&v[0], 560.0f, 80.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[1], 624.0f, 80.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[2], 560.0f, 144.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[3], 624.0f, 80.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[4], 624.0f, 144.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[5], 560.0f, 144.0f, 0.8f, 0xff00ff00ul);
    d32_hx("T8YGreenHr", (DWORD)d32_draw(device, v, 6ul));
    for (judged = 0ul; judged < 6ul; ++judged) {
        v[judged].sz = 1.0f - v[judged].sz;
        v[judged].color = 0xffff0000ul;
    }
    d32_hx("T8YRedHr", (DWORD)d32_draw(device, v, 6ul));
    /* The x pair again at (560, 152) with rhw 1.0 on the left and 0.2 on
     * the right, as a perspective scene sends: screen z is still linear,
     * so the crossing must not move. */
    d32_vertex(&v[0], 560.0f, 152.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[1], 624.0f, 152.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[2], 560.0f, 216.0f, 0.2f, 0xff00ff00ul);
    d32_vertex(&v[3], 624.0f, 152.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[4], 624.0f, 216.0f, 0.8f, 0xff00ff00ul);
    d32_vertex(&v[5], 560.0f, 216.0f, 0.2f, 0xff00ff00ul);
    v[1].rhw = 0.2f;
    v[3].rhw = 0.2f;
    v[4].rhw = 0.2f;
    d32_hx("T8WGreenHr", (DWORD)d32_draw(device, v, 6ul));
    for (judged = 0ul; judged < 6ul; ++judged) {
        v[judged].sz = 1.0f - v[judged].sz;
        v[judged].color = 0xffff0000ul;
    }
    d32_hx("T8WRedHr", (DWORD)d32_draw(device, v, 6ul));
    d32_state(device, D3DRENDERSTATE_ZENABLE, 0ul);
    d32_zstats(zbuffer, zbits, "ZDepth");

    /* T6, a texture: the 8x8 quadrant map over a 64x64 quad at (400, 8),
     * DECAL and nearest, so each quadrant's centre is its texel. */
    d32_line("Stage", "8c-t6-texture");
    handle = d32_texture(ddraw, device, &texture_surface);
    if (handle != 0ul) {
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, handle);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAG, D3DFILTER_NEAREST);
        d32_state(device, D3DRENDERSTATE_TEXTUREMIN, D3DFILTER_NEAREST);
        d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_DECAL);
        d32_vertex(&v[0], 400.0f, 8.0f, 0.5f, 0xfffffffful);
        d32_vertex(&v[1], 464.0f, 8.0f, 0.5f, 0xfffffffful);
        d32_vertex(&v[2], 400.0f, 72.0f, 0.5f, 0xfffffffful);
        v[1].tu = 1.0f;
        v[2].tv = 1.0f;
        d32_vertex(&v[3], 464.0f, 8.0f, 0.5f, 0xfffffffful);
        d32_vertex(&v[4], 464.0f, 72.0f, 0.5f, 0xfffffffful);
        d32_vertex(&v[5], 400.0f, 72.0f, 0.5f, 0xfffffffful);
        v[3].tu = 1.0f;
        v[4].tu = 1.0f;
        v[4].tv = 1.0f;
        v[5].tv = 1.0f;
        d32_hx("T6DrawHr", (DWORD)d32_draw(device, v, 6ul));
        d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
    }

    /* T22, 32-bit textures: T6's quad and states over an A8R8G8B8 map at
     * (400, 100) and an X8R8G8B8 one at (480, 100). Only where the
     * driver publishes the formats; where it does not, CreateSurface
     * fails and T22 is skipped, not counted. */
    d32_line("Stage", "8c-t22-texture32");
    t22_surfaces[0] = d32_texture_surface32(ddraw, d32_quadrants32, "T22A",
                                            1);
    t22_surfaces[1] = d32_texture_surface32(ddraw, d32_quadrants32, "T22X",
                                            0);
    t22_handles[0] = d32_handle_of(t22_surfaces[0], device, "T22A");
    t22_handles[1] = d32_handle_of(t22_surfaces[1], device, "T22X");
    {
        DWORD form;

        for (form = 0ul; form < 2ul; ++form) {
            float x0 = 400.0f + 80.0f * (float)form;

            if (t22_handles[form] == 0ul) {
                continue;
            }
            d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE,
                      t22_handles[form]);
            d32_state(device, D3DRENDERSTATE_TEXTUREMAG, D3DFILTER_NEAREST);
            d32_state(device, D3DRENDERSTATE_TEXTUREMIN, D3DFILTER_NEAREST);
            d32_state(device, D3DRENDERSTATE_TEXTUREMAPBLEND,
                      D3DTBLEND_DECAL);
            d32_vertex(&v[0], x0, 100.0f, 0.5f, 0xfffffffful);
            d32_vertex(&v[1], x0 + 64.0f, 100.0f, 0.5f, 0xfffffffful);
            d32_vertex(&v[2], x0, 164.0f, 0.5f, 0xfffffffful);
            v[1].tu = 1.0f;
            v[2].tv = 1.0f;
            d32_vertex(&v[3], x0 + 64.0f, 100.0f, 0.5f, 0xfffffffful);
            d32_vertex(&v[4], x0 + 64.0f, 164.0f, 0.5f, 0xfffffffful);
            d32_vertex(&v[5], x0, 164.0f, 0.5f, 0xfffffffful);
            v[3].tu = 1.0f;
            v[4].tu = 1.0f;
            v[4].tv = 1.0f;
            v[5].tv = 1.0f;
            d32_hx(form == 0ul ? "T22ADrawHr" : "T22XDrawHr",
                   (DWORD)d32_draw(device, v, 6ul));
            d32_state(device, D3DRENDERSTATE_TEXTUREHANDLE, 0ul);
        }
    }

    /* T7, blending: opaque green, then red at alpha 0x80 with SRCALPHA
     * and INVSRCALPHA over it, at (480, 8). */
    d32_line("Stage", "8d-t7-blend");
    d32_vertex(&v[0], 480.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 544.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 480.0f, 72.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[3], 544.0f, 8.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[4], 544.0f, 72.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[5], 480.0f, 72.0f, 0.5f, 0xff00ff00ul);
    d32_hx("T7BackHr", (DWORD)d32_draw(device, v, 6ul));
    d32_state(device, D3DRENDERSTATE_ALPHABLENDENABLE, 1ul);
    d32_state(device, D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    d32_state(device, D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    for (judged = 0ul; judged < 6ul; ++judged) {
        v[judged].color = 0x80ff0000ul;
    }
    d32_hx("T7BlendHr", (DWORD)d32_draw(device, v, 6ul));
    d32_state(device, D3DRENDERSTATE_ALPHABLENDENABLE, 0ul);

    d32_t20_draw(ddraw, device, handle, t20_surfaces);
    d32_t21_draw(ddraw, device, &t21_surface);

    /* T9: DrawIndexedPrimitive under Direct3D's default culling (CCW).
     * With screen y down, a triangle whose (v1-v0) x (v2-v0) is positive
     * runs clockwise on the screen and is kept; a negative one is culled.
     * Two single triangles, one of each, then a quad of two triangles
     * sharing an edge through indices: the culling and the index handling,
     * whichever of the core or the hardware does them. */
    d32_line("Stage", "8f-t9-indexed-cull");
    d32_path_read(&t9_before);
    d32_state(device, D3DRENDERSTATE_CULLMODE, D3DCULL_CCW);
    d32_vertex(&v[0], 8.0f, 300.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 72.0f, 300.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 8.0f, 364.0f, 0.5f, 0xff00ff00ul);
    indices[0] = 0u;
    indices[1] = 1u;
    indices[2] = 2u;
    d32_hx("T9KeptHr", (DWORD)d32_draw_indexed(device, v, 3ul, indices, 3ul));
    d32_vertex(&v[0], 100.0f, 300.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 100.0f, 364.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 164.0f, 300.0f, 0.5f, 0xff00ff00ul);
    d32_hx("T9CulledHr",
           (DWORD)d32_draw_indexed(device, v, 3ul, indices, 3ul));
    d32_vertex(&v[0], 200.0f, 300.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 264.0f, 300.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 200.0f, 364.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[3], 264.0f, 364.0f, 0.5f, 0xff00ff00ul);
    indices[3] = 2u;
    indices[4] = 1u;
    indices[5] = 3u;
    d32_hx("T9QuadHr", (DWORD)d32_draw_indexed(device, v, 4ul, indices, 6ul));
    d32_state(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    d32_path_read(&t9_after);
    d32_path_write("T9", &t9_before, &t9_after);

    /* T10: triangles reaching off the target, inside a 2048 guard band.
     * Whether the core clips them or the engine draws them under its
     * scissor, the visible pixels must be the same: a band y 400-439
     * filled whole by one huge flat triangle, a Gouraud triangle crossing
     * three edges into y 440-479, and nothing above the band, nor in the
     * next row where a triangle past the right edge would wrap. */
    d32_line("Stage", "8g-t10-guard-band");
    d32_vertex(&v[0], -1500.0f, 400.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 2000.0f, 400.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 320.0f, 1800.0f, 0.5f, 0xff00ff00ul);
    d32_hx("T10FlatHr", (DWORD)d32_draw(device, v, 3ul));
    d32_vertex(&v[0], -800.0f, 440.0f, 0.5f, 0xffff0000ul);
    d32_vertex(&v[1], 1400.0f, 440.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 300.0f, 1600.0f, 0.5f, 0xff0000fful);
    d32_hx("T10GouraudHr", (DWORD)d32_draw(device, v, 3ul));
    /* Off the right edge only, rows 380-388, the row above the band. */
    d32_vertex(&v[0], 600.0f, 380.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[1], 760.0f, 380.0f, 0.5f, 0xff00ff00ul);
    d32_vertex(&v[2], 600.0f, 388.0f, 0.5f, 0xff00ff00ul);
    d32_hx("T10RightHr", (DWORD)d32_draw(device, v, 3ul));

    d32_line("Stage", "9-read-back");
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)back->vtbl[DDS_LOCK])(back, 0, &desc, DDLOCK_WAIT, 0);
    d32_hx("BackLockHr", (DWORD)hr);
    if (hr == 0 && desc.lpSurface != 0) {
        d32_hx("BackPitch", (DWORD)desc.lPitch);
        d32_hx("BackSurface", (DWORD)desc.lpSurface);
        mismatches = d32_flat_mismatches(&desc, 8ul, 8ul, 0x0013579bul,
                                         &judged);
        d32_hx("T1Pixel", d32_pixel(&desc, 16ul, 16ul));
        d32_hx("T1Judged", judged);
        d32_hx("T1Mismatches", mismatches);
        d32_flat_report("T1");
        failures += d32_flat_verdict("T1", mismatches);

        d32_hx("T2RedCorner", d32_pixel(&desc, 110ul, 10ul));
        d32_hx("T2GreenCorner", d32_pixel(&desc, 150ul, 10ul));
        d32_hx("T2BlueCorner", d32_pixel(&desc, 110ul, 50ul));
        d32_hx("T2Centre", d32_pixel(&desc, 124ul, 24ul));
        caps = (d32_dominant(d32_pixel(&desc, 110ul, 10ul), 0) ? 1ul : 0ul) |
               (d32_dominant(d32_pixel(&desc, 150ul, 10ul), 1) ? 2ul : 0ul) |
               (d32_dominant(d32_pixel(&desc, 110ul, 50ul), 2) ? 4ul : 0ul);
        d32_hx("T2CornersOk", caps);
        failures += caps != 7ul ? 1ul : 0ul;

        d32_hx("T3Front", d32_pixel(&desc, 204ul, 20ul));
        d32_hx("T3Kept", d32_pixel(&desc, 250ul, 20ul));
        caps = (d32_is_colour(d32_pixel(&desc, 204ul, 20ul), 0x000000fful)
                    ? 1ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 250ul, 20ul), 0x0000ff00ul)
                    ? 2ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 250ul, 66ul), 0x0000ff00ul)
                    ? 4ul : 0ul);
        d32_hx("T3Ok", caps);
        failures += caps != 7ul ? 1ul : 0ul;

        /* T9: the kept triangle drawn, the culled one not, both halves of
         * the indexed quad drawn. A device without CCW culling draws the
         * culled one too, and that is right for it. */
        d32_hx("T9Kept", d32_pixel(&desc, 16ul, 308ul));
        d32_hx("T9Culled", d32_pixel(&desc, 108ul, 308ul));
        d32_hx("T9QuadUpper", d32_pixel(&desc, 210ul, 310ul));
        d32_hx("T9QuadLower", d32_pixel(&desc, 254ul, 354ul));
        caps = (d32_is_colour(d32_pixel(&desc, 16ul, 308ul), 0x0000ff00ul)
                    ? 1ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 108ul, 308ul), 0x0000ff00ul)
                    == ((d32_tri_misc_caps & D3DPMISCCAPS_CULLCCW) == 0ul)
                    ? 2ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 210ul, 310ul), 0x0000ff00ul)
                    ? 4ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 254ul, 354ul), 0x0000ff00ul)
                    ? 8ul : 0ul);
        d32_hx("T9Ok", caps);
        failures += caps != 15ul ? 1ul : 0ul;

        /* T10: the band whole, its edges; the Gouraud samples, recorded so
         * two builds can be compared pixel for pixel; the right-edge piece
         * drawn, and nothing wrapped into the left of its rows or drawn
         * between it and the band. */
        d32_hx("T10BandLeft", d32_pixel(&desc, 0ul, 402ul));
        d32_hx("T10BandMiddle", d32_pixel(&desc, 320ul, 420ul));
        d32_hx("T10BandRight", d32_pixel(&desc, 639ul, 438ul));
        d32_hx("T10AboveBand", d32_pixel(&desc, 320ul, 396ul));
        d32_hx("T10Gouraud0", d32_pixel(&desc, 0ul, 445ul));
        d32_hx("T10Gouraud1", d32_pixel(&desc, 320ul, 460ul));
        d32_hx("T10Gouraud2", d32_pixel(&desc, 639ul, 478ul));
        d32_hx("T10RightPiece", d32_pixel(&desc, 630ul, 381ul));
        d32_hx("T10WrapRow", d32_pixel(&desc, 2ul, 382ul));
        caps = (d32_is_colour(d32_pixel(&desc, 0ul, 402ul), 0x0000ff00ul)
                    ? 1ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 320ul, 420ul), 0x0000ff00ul)
                    ? 2ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 639ul, 438ul), 0x0000ff00ul)
                    ? 4ul : 0ul) |
               (!d32_is_colour(d32_pixel(&desc, 320ul, 396ul), 0x0000ff00ul)
                    ? 8ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 630ul, 381ul), 0x0000ff00ul)
                    ? 16ul : 0ul) |
               (!d32_is_colour(d32_pixel(&desc, 2ul, 382ul), 0x0000ff00ul)
                    ? 32ul : 0ul);
        d32_hx("T10Ok", caps);
        failures += caps != 63ul ? 1ul : 0ul;

        d32_hx("T5Pixel", d32_pixel(&desc, 332ul, 40ul));
        caps = d32_is_colour(d32_pixel(&desc, 332ul, 40ul),
                             zbits == 32ul ? 0x00ff0000ul : 0x0000ff00ul)
                   ? 1ul : 0ul;
        d32_hx("T5Ok", caps);
        failures += caps != 1ul ? 1ul : 0ul;

        /* T8: green on the near side of each centre, red past it, and the
         * first red pixel along the slope - 592 and 112 when the planes
         * cross where their vertices say they do. */
        {
            DWORD at;
            DWORD cross;

            cross = 0ul;
            for (at = 560ul; at < 624ul; ++at) {
                if (d32_is_colour(d32_pixel(&desc, at, 40ul), 0x00ff0000ul)) {
                    cross = at;
                    break;
                }
            }
            d32_hx("T8XCross", cross);
            cross = 0ul;
            for (at = 80ul; at < 144ul; ++at) {
                if (d32_is_colour(d32_pixel(&desc, 592ul, at), 0x00ff0000ul)) {
                    cross = at;
                    break;
                }
            }
            d32_hx("T8YCross", cross);
            cross = 0ul;
            for (at = 560ul; at < 624ul; ++at) {
                if (d32_is_colour(d32_pixel(&desc, at, 184ul),
                                  0x00ff0000ul)) {
                    cross = at;
                    break;
                }
            }
            d32_hx("T8WCross", cross);
        }
        d32_hx("T8XNear", d32_pixel(&desc, 568ul, 40ul));
        d32_hx("T8XFar", d32_pixel(&desc, 616ul, 40ul));
        d32_hx("T8YNear", d32_pixel(&desc, 592ul, 88ul));
        d32_hx("T8YFar", d32_pixel(&desc, 592ul, 136ul));
        caps = (d32_is_colour(d32_pixel(&desc, 568ul, 40ul), 0x0000ff00ul)
                    ? 1ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 616ul, 40ul), 0x00ff0000ul)
                    ? 2ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 592ul, 88ul), 0x0000ff00ul)
                    ? 4ul : 0ul) |
               (d32_is_colour(d32_pixel(&desc, 592ul, 136ul), 0x00ff0000ul)
                    ? 8ul : 0ul);
        d32_hx("T8Ok", caps);
        failures += caps != 15ul ? 1ul : 0ul;

        /* T6: each quadrant's centre is its texel, within the expansion
         * of a 5-bit channel to the target's. */
        if (handle != 0ul) {
            d32_hx("T6Red", d32_pixel(&desc, 416ul, 24ul));
            d32_hx("T6Green", d32_pixel(&desc, 448ul, 24ul));
            d32_hx("T6Blue", d32_pixel(&desc, 416ul, 56ul));
            d32_hx("T6White", d32_pixel(&desc, 448ul, 56ul));
            caps = (d32_near(d32_pixel(&desc, 416ul, 24ul), 0x00ff0000ul,
                             8ul) ? 1ul : 0ul) |
                   (d32_near(d32_pixel(&desc, 448ul, 24ul), 0x0000ff00ul,
                             8ul) ? 2ul : 0ul) |
                   (d32_near(d32_pixel(&desc, 416ul, 56ul), 0x000000fful,
                             8ul) ? 4ul : 0ul) |
                   (d32_near(d32_pixel(&desc, 448ul, 56ul), 0x00fffffful,
                             8ul) ? 8ul : 0ul);
        } else {
            caps = 0ul;
        }
        d32_hx("T6Ok", caps);
        failures += caps != 15ul ? 1ul : 0ul;

        /* T22: the same at 32 bits a texel, A8R8G8B8 then X8R8G8B8, each
         * quadrant's centre its texel's colour within T6's tolerance. A
         * form whose texture was not made is skipped. */
        {
            DWORD form;
            DWORD q;

            for (form = 0ul; form < 2ul; ++form) {
                DWORD x0 = 400ul + 80ul * form;
                DWORD ok = 0ul;
                char key[32];

                if (t22_handles[form] == 0ul) {
                    continue;
                }
                for (q = 0ul; q < 4ul; ++q) {
                    DWORD px = d32_pixel(&desc, x0 + 16ul + 32ul * (q & 1ul),
                                         116ul + 32ul * (q >> 1));

                    wsprintfA(key, "T22%cPixel%lu", form == 0ul ? 'A' : 'X',
                              q);
                    d32_hx(key, px);
                    if (d32_near(px, d32_quadrants32[q] & 0x00fffffful,
                                 8ul)) {
                        ok |= 1ul << q;
                    }
                }
                d32_hx(form == 0ul ? "T22AOk" : "T22XOk", ok);
                failures += ok != 15ul ? 1ul : 0ul;
            }
        }

        /*
         * T7: half red over green, about 0x80 and 0x7F - averaged over an
         * 8x8 block, because an engine with no blender (the MGA-2164W)
         * draws source alpha as a half stipple, which is every other pixel
         * red and averages to the same colour a blend gives.
         */
        d32_hx("T7Pixel", d32_pixel(&desc, 512ul, 40ul));
        {
            DWORD sum[3];
            DWORD x;
            DWORD y;
            DWORD pixel;

            sum[0] = 0ul;
            sum[1] = 0ul;
            sum[2] = 0ul;
            for (y = 36ul; y < 44ul; ++y) {
                for (x = 508ul; x < 516ul; ++x) {
                    pixel = d32_pixel(&desc, x, y);
                    sum[0] += d32_channel(pixel, d32_masks[0]);
                    sum[1] += d32_channel(pixel, d32_masks[1]);
                    sum[2] += d32_channel(pixel, d32_masks[2]);
                }
            }
            /* Eight bits a channel already, so compared as they are and
             * not through the mode's masks. */
            pixel = ((sum[0] / 64ul) << 16) | ((sum[1] / 64ul) << 8) |
                    (sum[2] / 64ul);
            d32_hx("T7Average", pixel);
            /* The block itself, a row a line: which pixels differ from
             * the centre says what the average alone cannot. */
            for (y = 36ul; y < 44ul; ++y) {
                char key[8];
                char text[8ul * 9ul + 1ul];
                static const char digits[] = "0123456789ABCDEF";
                DWORD at = 0ul;
                DWORD nibble;

                key[0] = 'T';
                key[1] = '7';
                key[2] = 'R';
                key[3] = 'o';
                key[4] = 'w';
                key[5] = (char)('0' + (int)(y - 36ul));
                key[6] = '\0';
                for (x = 508ul; x < 516ul; ++x) {
                    pixel = d32_pixel(&desc, x, y);
                    for (nibble = 0ul; nibble < 8ul; ++nibble) {
                        text[at++] = digits[(pixel >> ((7ul - nibble) * 4ul)) &
                                            15ul];
                    }
                    text[at++] = ' ';
                }
                text[at - 1ul] = '\0';
                d32_line(key, text);
            }
            caps = d32_difference(sum[0] / 64ul, 0x80ul) <= 8ul &&
                           d32_difference(sum[1] / 64ul, 0x7ful) <= 8ul &&
                           sum[2] / 64ul <= 8ul
                       ? 1ul : 0ul;
        }
        d32_hx("T7Ok", caps);
        failures += caps != 1ul ? 1ul : 0ul;
        failures += d32_t20_judge(&desc);
        failures += d32_t21_judge(&desc);
        ((d32_unlock_fn)back->vtbl[DDS_UNLOCK])(back, desc.lpSurface);
    } else {
        ++failures;
    }

    /*
     * The Z buffer's own contents, recorded and not judged: whether the clear
     * and the depth tests wrote what they should can be told apart there. The
     * cell at each sample point is read twice - at the linear address, and
     * at the Y-tiled one (tiles of 128 bytes by 32 rows, sixteen-byte columns
     * of 32 rows inside) - because an engine may place its Z buffer either
     * way and this probe cannot ask which.
     */
    d32_line("Stage", "9b-z-read-back");
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = ((d32_lock_fn)zbuffer->vtbl[DDS_LOCK])(zbuffer, 0, &desc,
                                                DDLOCK_WAIT, 0);
    d32_hx("ZLockHr", (DWORD)hr);
    if (hr == 0 && desc.lpSurface != 0) {
        static const char *const names[5] = {
            "Origin", "T3Front", "T3Kept", "T5", "Untouched" };
        static const DWORD xs[5] = { 0ul, 204ul, 250ul, 332ul, 600ul };
        static const DWORD ys[5] = { 0ul, 20ul, 20ul, 40ul, 400ul };
        DWORD cell = zbits == 32ul ? 4ul : 2ul;
        DWORD pitch = (DWORD)desc.lPitch;
        DWORD point;

        d32_hx("ZPitch", pitch);
        for (point = 0ul; point < 5ul; ++point) {
            DWORD xb = xs[point] * cell;
            DWORD y = ys[point];
            DWORD linear = y * pitch + xb;
            DWORD tiled = (y / 32ul) * pitch * 32ul + (xb / 128ul) * 4096ul +
                          ((xb % 128ul) / 16ul) * 512ul + (y % 32ul) * 16ul +
                          (xb % 16ul);
            const BYTE *base = (const BYTE *)desc.lpSurface;
            char key[32];
            DWORD value;

            value = cell == 4ul ? *(const DWORD *)(base + linear)
                                : (DWORD)*(const WORD *)(base + linear);
            wsprintfA(key, "ZLinear%s", names[point]);
            d32_hx(key, value);
            value = cell == 4ul ? *(const DWORD *)(base + tiled)
                                : (DWORD)*(const WORD *)(base + tiled);
            wsprintfA(key, "ZTiled%s", names[point]);
            d32_hx(key, value);
        }
        ((d32_unlock_fn)zbuffer->vtbl[DDS_UNLOCK])(zbuffer, desc.lpSurface);
    }

    failures += d32_cull_matrix(device, back);
    failures += d32_volume(device, back);
    d32_texel_ties(ddraw, device, back);

    /* T4, an offscreen render target with a device of its own. */
    d32_line("Stage", "10-t4-offscreen");
    d32_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = 64ul;
    desc.dwHeight = 64ul;
    desc.ddsCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE |
                   DDSCAPS_VIDEOMEMORY;
    hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
        ddraw, &desc, &offscreen, 0);
    d32_hx("T4CreateHr", (DWORD)hr);
    if (hr == 0 && offscreen != 0) {
        device2 = d32_device(d3d, offscreen, 64ul, 64ul, "T4");
    }
    if (device2 != 0) {
        /* /t4prelock: the target before the clear. Its lock also waits for
         * the engine to go idle after T13, which a clear alone does not. */
        if (d32_has_switch("/t4prelock")) {
            d32_target_scan(offscreen, 0ul, "T4Before");
        }
        /* /t4predraw: a green triangle on the back buffer, through the
         * first device, as the last 3D work before the clear - so a stray
         * that follows the last 3D colour shows green, not T13's red. */
        if (d32_has_switch("/t4predraw")) {
            d32_vertex(&v[0], 600.0f, 400.0f, 0.5f, 0xff00ff00ul);
            d32_vertex(&v[1], 632.0f, 400.0f, 0.5f, 0xff00ff00ul);
            d32_vertex(&v[2], 600.0f, 432.0f, 0.5f, 0xff00ff00ul);
            d32_hx("T4PredrawHr", (DWORD)d32_draw(device, v, 3ul));
        }
        d32_hx("T4ClearHr", (DWORD)d32_fill(offscreen, DDBLT_COLORFILL, 0ul));
        /* Between the clear and the draw: whether a stray found after the
         * draw was there before it. */
        d32_target_scan(offscreen, 0ul, "T4Cleared");
        /* /t4refill: two more fills straight after, no 3D between - one in
         * a colour, to tell pixels the fill missed from pixels it painted
         * another colour, then zero again for the draw. */
        if (d32_has_switch("/t4refill")) {
            d32_hx("T4RefillHr", (DWORD)d32_fill(offscreen, DDBLT_COLORFILL,
                                                 D32_T4_REFILL_COLOUR));
            d32_target_scan(offscreen, D32_T4_REFILL_COLOUR, "T4Refill");
            d32_hx("T4Reclear", (DWORD)d32_fill(offscreen, DDBLT_COLORFILL,
                                                0ul));
            d32_target_scan(offscreen, 0ul, "T4Recleared");
        }
        d32_vertex(&v[0], 0.0f, 0.0f, 0.5f, 0xff2468acul);
        d32_vertex(&v[1], 48.0f, 0.0f, 0.5f, 0xff2468acul);
        d32_vertex(&v[2], 0.0f, 48.0f, 0.5f, 0xff2468acul);
        d32_hx("T4DrawHr", (DWORD)d32_draw(device2, v, 3ul));
        d32_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        hr = ((d32_lock_fn)offscreen->vtbl[DDS_LOCK])(offscreen, 0, &desc,
                                                      DDLOCK_WAIT, 0);
        d32_hx("T4LockHr", (DWORD)hr);
        if (hr == 0 && desc.lpSurface != 0) {
            mismatches = d32_flat_mismatches(&desc, 0ul, 0ul, 0x002468acul,
                                             &judged);
            d32_hx("T4Pixel", d32_pixel(&desc, 8ul, 8ul));
            d32_hx("T4Judged", judged);
            d32_hx("T4Mismatches", mismatches);
            d32_flat_report("T4");
            failures += d32_flat_verdict("T4", mismatches);
            ((d32_unlock_fn)offscreen->vtbl[DDS_UNLOCK])(offscreen,
                                                         desc.lpSurface);
        } else {
            ++failures;
        }
        ((d32_release_fn)device2->vtbl[COM_RELEASE])(device2);
    } else {
        ++failures;
    }

    /*
     * T4Copy: a surface-to-surface copy straight after 3D work. On the
     * ViRGE the first colour fill after S3D triangles paints part of its
     * first row in the last triangle's colour; this asks the same of a
     * copy, the blit a windowed game presents with. A 64x64 pattern is
     * copied into T4's target right after a green triangle on the back
     * buffer (T4Copy), then again with nothing between (T4Recopy, the
     * control, not judged).
     */
    if (offscreen != 0) {
        D32_OBJECT *source = 0;

        d32_line("Stage", "10b-t4-copy-after-3d");
        d32_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        desc.dwWidth = 64ul;
        desc.dwHeight = 64ul;
        desc.ddsCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
        hr = ((d32_create_surface_fn)ddraw->vtbl[DD_CREATE_SURFACE])(
            ddraw, &desc, &source, 0);
        d32_hx("T4CopySourceHr", (DWORD)hr);
        if (hr == 0 && source != 0) {
            /* Where the source lives, to set against T4ClearedSurface:
             * the GT218's copies into its engine-placed target read zeros
             * at 16 bpp and other data at 32 bpp. */
            d32_zero(&desc, sizeof(desc));
            desc.dwSize = sizeof(desc);
            if (((d32_lock_fn)source->vtbl[DDS_LOCK])(source, 0, &desc,
                                                      DDLOCK_WAIT, 0) == 0) {
                d32_hx("T4CopySourceSurface", (DWORD)desc.lpSurface);
                d32_hx("T4CopySourcePitch", (DWORD)desc.lPitch);
                ((d32_unlock_fn)source->vtbl[DDS_UNLOCK])(source,
                                                          desc.lpSurface);
            }
        }
        if (hr == 0 && source != 0 && d32_copy_paint(source)) {
            d32_hx("T4CopyClearHr",
                   (DWORD)d32_fill(offscreen, DDBLT_COLORFILL, 0ul));
            d32_vertex(&v[0], 600.0f, 400.0f, 0.5f, 0xff00ff00ul);
            d32_vertex(&v[1], 632.0f, 400.0f, 0.5f, 0xff00ff00ul);
            d32_vertex(&v[2], 600.0f, 432.0f, 0.5f, 0xff00ff00ul);
            d32_hx("T4CopyDrawHr", (DWORD)d32_draw(device, v, 3ul));
            d32_hx("T4CopyHr", (DWORD)((d32_blt_fn)offscreen->vtbl[DDS_BLT])(
                offscreen, 0, source, 0, DDBLT_WAIT, 0));
            failures += d32_copy_scan(offscreen, "T4Copy") != 0ul ? 1ul : 0ul;
            d32_hx("T4RecopyHr", (DWORD)((d32_blt_fn)offscreen->vtbl[DDS_BLT])(
                offscreen, 0, source, 0, DDBLT_WAIT, 0));
            (void)d32_copy_scan(offscreen, "T4Recopy");
        } else {
            ++failures;
        }
        if (source != 0) {
            ((d32_release_fn)source->vtbl[COM_RELEASE])(source);
        }
    }

    d32_line("Stage", "11-release");
    ((d32_release_fn)device->vtbl[COM_RELEASE])(device);
    /* T12 after the DX5 device is gone, on the same back buffer. */
    failures += d32_two_stage(ddraw, back, texture_surface);
    failures += d32_dx7(ddraw, back);
    failures += d32_stencil();
    failures += d32_tnl();
    failures += d32_flat();
    failures += d32_alpha_target();
    d32_d3d89();
    if (offscreen != 0) {
        ((d32_release_fn)offscreen->vtbl[COM_RELEASE])(offscreen);
    }
    if (t22_surfaces[0] != 0) {
        ((d32_release_fn)t22_surfaces[0]->vtbl[COM_RELEASE])(
            t22_surfaces[0]);
    }
    if (t22_surfaces[1] != 0) {
        ((d32_release_fn)t22_surfaces[1]->vtbl[COM_RELEASE])(
            t22_surfaces[1]);
    }
    if (texture_surface != 0) {
        ((d32_release_fn)texture_surface->vtbl[COM_RELEASE])(
            texture_surface);
    }
    if (t20_surfaces[0] != 0) {
        ((d32_release_fn)t20_surfaces[0]->vtbl[COM_RELEASE])(
            t20_surfaces[0]);
    }
    if (t20_surfaces[1] != 0) {
        ((d32_release_fn)t20_surfaces[1]->vtbl[COM_RELEASE])(
            t20_surfaces[1]);
    }
    if (t21_surface != 0) {
        ((d32_release_fn)t21_surface->vtbl[COM_RELEASE])(t21_surface);
    }
    if (zbuffer != 0) {
        ((d32_release_fn)zbuffer->vtbl[COM_RELEASE])(zbuffer);
    }
    ((d32_release_fn)primary->vtbl[COM_RELEASE])(primary);
    ((d32_release_fn)d3d->vtbl[COM_RELEASE])(d3d);
    ((d32_restore_fn)ddraw->vtbl[DD_RESTORE_DISPLAY_MODE])(ddraw);
    ((d32_release_fn)ddraw->vtbl[COM_RELEASE])(ddraw);
    failures += d32_child_and_after(window, bpp);
    failures += d32_sentinel_verify();
    DestroyWindow(window);
    /* The run's interface, by what it did: DrawPrimitives2 calls are DDI 6. */
    d32_path_read(&run_after);
    d32_hx("RunDp2Calls", run_after.dp2_calls - run_before.dp2_calls);
    d32_line("RunDdi", !run_before.ok || !run_after.ok ? "unknown"
                       : run_after.dp2_calls != run_before.dp2_calls ? "6"
                                                                     : "5");
    /* A wait the engine gave up on is a failure whatever the pixels say:
     * the driver drew the rest on the CPU and hid it. */
    if (run_before.ok && run_after.ok) {
        d32_hx("RunIdleTimeouts",
               run_after.idle_timeouts - run_before.idle_timeouts);
        d32_hx("RunFifoTimeouts",
               run_after.fifo_timeouts - run_before.fifo_timeouts);
        d32_hx("RunEngineFlags", run_after.engine_flags);
        failures += run_after.idle_timeouts != run_before.idle_timeouts ||
                    run_after.fifo_timeouts != run_before.fifo_timeouts
                        ? 1ul : 0ul;
    }
    /* T19 last: its windowed device needs the desktop's own mode, which
     * is back only now, and its draws stay out of the counters above, so
     * RunDdi and the timeouts describe the other tests as before. */
    failures += d32_ps11();
    d32_hx("Failures", failures);
    d32_finish(failures == 0ul ? "PASS" : "FAIL", failures == 0ul ? 0u : 1u);
}
