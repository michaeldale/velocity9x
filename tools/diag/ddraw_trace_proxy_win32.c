/*
 * V9XDD.DLL: a ddraw.dll that logs what a game asks of DirectDraw and
 * Direct3D 3 to 6 before it says there is no Direct3D (Mortal Kombat 4 and
 * Tarzan on the RTX 3080, docs\issues\2026-12-28-rtx3080-first-games-
 * faults.md). A measuring tool: V9XDDTR.EXE
 * (ddraw_trace_start_win32.c) starts a program with it in place of the real
 * one, since a ddraw.dll in the program's folder is not used on Windows 98.
 *
 * It loads the real ddraw.dll from the system folder. That one is mapped
 * for every process at once on Windows 9x, so its vtables are not touched:
 * the DirectDraw object the game gets is a wrapper with a vtable of ours,
 * and every other export jumps to the real one. The Direct3D objects come
 * from d3dim.dll, private to the process, so their vtables are patched in
 * place, but only below 80000000h.
 *
 * The DLLs a program loads are followed too, as Hitman: Codename 47 draws
 * from one of its own.
 *
 * Surfaces are the real ones. A Direct3D device a DirectX 3 game gets by
 * QueryInterface on a surface is therefore not logged. The log is
 * C:\V9XDIAG\V9XDDTR.LOG, appended to.
 */
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "ddraw_trace_shared.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define T_LOG_PATH   V9X_DIAG_PATH("V9XDDTR.LOG")
#define T_LINES_MAX  20000ul
/* Where Windows 9x starts the memory every process shares. */
#define T_SHARED_ARENA 0x80000000ul

/* The first DWORD of each interface's IID, ddraw.h and d3d.h. */
#define T_IID_DD     0x6c14db80ul
#define T_IID_DD2    0xb3a6f3e0ul
#define T_IID_DD4    0x9c59509aul
#define T_IID_DD7    0x15e65ec0ul
#define T_IID_D3D    0x3bba0080ul
#define T_IID_D3D2   0x6aae1ec1ul
#define T_IID_D3D3   0xbb223240ul

/* DDSURFACEDESC and DDSURFACEDESC2 as DWORDs; the same up to the caps. */
#define T_SD_FLAGS   1u
#define T_SD_HEIGHT  2u
#define T_SD_WIDTH   3u
#define T_SD_BACK    5u
#define T_SD_ZBITS   6u
#define T_SD_PF      18u
#define T_SD_CAPS    26u

#define T_DD_METHODS 30u
#define T_D3D_KINDS  3u
#define T_DEV_KINDS  3u

typedef struct t_wrapper {
    void **vtable;
    void **real;
    DWORD version;
} T_WRAPPER;

typedef struct t_enum {
    void *callback;
    void *context;
    const char *what;
} T_ENUM;

static HANDLE t_file = INVALID_HANDLE_VALUE;
static DWORD t_lines;
static HMODULE t_real;
static void *t_dd_vtable[T_DD_METHODS];
static void *t_dd1_vtable[T_DD_METHODS];
static void **t_d3d_vtable[T_D3D_KINDS];
static void *t_d3d_enum[T_D3D_KINDS];
static void *t_d3d_find[T_D3D_KINDS];
static void *t_d3d_create[T_D3D_KINDS];
static void *t_d3d_zformats;
static void **t_dev_vtable[T_DEV_KINDS];
static void *t_dev_textures[T_DEV_KINDS];

static void t_write(const char *text)
{
    DWORD written;

    if (t_file == INVALID_HANDLE_VALUE || t_lines >= T_LINES_MAX) {
        return;
    }
    ++t_lines;
    (void)WriteFile(t_file, text, (DWORD)lstrlenA(text), &written, 0);
}

static void t_line(const char *what, DWORD hr, DWORD a, DWORD b, DWORD c,
                   DWORD d)
{
    char line[200];

    wsprintfA(line, "%lu %s hr=%08lX %08lX %08lX %08lX %08lX\r\n",
              GetTickCount(), what, hr, a, b, c, d);
    t_write(line);
}

static void t_surface_desc(const char *what, const DWORD *p)
{
    char line[320];

    if (p == 0 || IsBadReadPtr(p, 108u)) {
        return;
    }
    wsprintfA(line, "  %s size=%lu flags=%08lX %lux%lu back=%lu z/refresh=%lu "
              "caps=%08lX pf flags=%08lX fourcc=%08lX bits=%lu "
              "%08lX %08lX %08lX %08lX\r\n", what, p[0], p[T_SD_FLAGS],
              p[T_SD_WIDTH], p[T_SD_HEIGHT], p[T_SD_BACK], p[T_SD_ZBITS],
              p[T_SD_CAPS], p[T_SD_PF + 1u], p[T_SD_PF + 2u], p[T_SD_PF + 3u],
              p[T_SD_PF + 4u], p[T_SD_PF + 5u], p[T_SD_PF + 6u],
              p[T_SD_PF + 7u]);
    t_write(line);
}

static void t_dump(const char *what, const DWORD *p, DWORD bytes)
{
    DWORD i;

    if (p == 0 || IsBadReadPtr(p, bytes)) {
        return;
    }
    for (i = 0ul; i < bytes / 4ul; i += 4ul) {
        char line[120];
        DWORD left = bytes / 4ul - i;

        wsprintfA(line, "    %s+%02lX %08lX %08lX %08lX %08lX\r\n", what,
                  i * 4ul, p[i], left > 1ul ? p[i + 1ul] : 0ul,
                  left > 2ul ? p[i + 2ul] : 0ul,
                  left > 3ul ? p[i + 3ul] : 0ul);
        t_write(line);
    }
}

/* The callbacks put between the runtime and the game. */
static HRESULT __stdcall t_mode_callback(DWORD *desc, T_ENUM *e)
{
    HRESULT r;

    t_surface_desc(e->what, desc);
    r = ((HRESULT (__stdcall *)(DWORD *, void *))e->callback)(desc,
                                                             e->context);
    if (r != 1) {
        t_line("  the game stopped the list", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    }
    return r;
}

/* IDirect3DDevice3's texture formats and IDirect3D3's Z formats. */
static HRESULT __stdcall t_format_callback(DWORD *pf, T_ENUM *e)
{
    HRESULT r;

    t_dump(e->what, pf, 32ul);
    r = ((HRESULT (__stdcall *)(DWORD *, void *))e->callback)(pf, e->context);
    if (r != 1) {
        t_line("  the game stopped the list", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    }
    return r;
}

static HRESULT __stdcall t_device_callback(DWORD *guid, char *description,
                                           char *name, DWORD *hal, DWORD *hel,
                                           T_ENUM *e)
{
    char line[200];
    HRESULT r;

    wsprintfA(line, "  device %08lX name=%.60s\r\n", guid != 0 ? *guid : 0ul,
              name != 0 ? name : "");
    t_write(line);
    if (hal != 0) {
        t_dump("hal", hal, hal[0] <= 256ul ? hal[0] : 256ul);
    }
    if (hel != 0) {
        t_dump("hel", hel, hel[0] <= 256ul ? hel[0] : 256ul);
    }
    r = ((HRESULT (__stdcall *)(DWORD *, char *, char *, DWORD *, DWORD *,
                                void *))e->callback)
            (guid, description, name, hal, hel, e->context);
    t_line("  the game's answer", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}

static int t_patchable(void **vtable, unsigned methods, DWORD *old)
{
    if ((DWORD)vtable >= T_SHARED_ARENA) {
        t_line("vtable-shared", (DWORD)vtable, 0ul, 0ul, 0ul, 0ul);
        return 0;
    }
    return VirtualProtect(vtable, methods * sizeof(void *), PAGE_READWRITE,
                          old) != 0;
}

/* IDirect3DDevice, 2 and 3: EnumTextureFormats at 15, 9 and 8. */
static HRESULT t_enum_textures(unsigned kind, void *s, void *callback,
                               void *context)
{
    T_ENUM e;
    HRESULT r;

    e.callback = callback;
    e.context = context;
    e.what = "texture";
    t_line("dev EnumTextureFormats", 0ul, kind + 1ul, 0ul, 0ul, 0ul);
    r = ((HRESULT (__stdcall *)(void *, void *, void *))
         t_dev_textures[kind])(s, kind == 2u ? (void *)t_format_callback
                                             : (void *)t_mode_callback, &e);
    t_line("dev EnumTextureFormats done", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}
static HRESULT __stdcall t_textures0(void *s, void *c, void *x)
{
    return t_enum_textures(0u, s, c, x);
}
static HRESULT __stdcall t_textures1(void *s, void *c, void *x)
{
    return t_enum_textures(1u, s, c, x);
}
static HRESULT __stdcall t_textures2(void *s, void *c, void *x)
{
    return t_enum_textures(2u, s, c, x);
}

/*
 * One frame's draws through IDirect3DDevice2 (slots 10, 11, 23, 29 and 30),
 * recorded while F9 is held: the render states as they stand, then every
 * state set and every vertex, in hex.
 */
#define T_STATES 64u
#define T_FRAMES 3ul
static void *t_dev2_real[33];
static DWORD t_state[T_STATES];
static int t_frame_on;
static DWORD t_frames;

static HRESULT __stdcall t_begin_scene(void *s)
{
    unsigned i;

    if (!t_frame_on && t_frames < T_FRAMES &&
        (GetAsyncKeyState(VK_F9) & 0x8000) != 0) {
        t_frame_on = 1;
        ++t_frames;
        t_line("frame", 0ul, t_frames, 0ul, 0ul, 0ul);
        for (i = 0u; i < T_STATES; ++i) {
            if (t_state[i] != 0ul) {
                t_line("  standing", 0ul, i, t_state[i], 0ul, 0ul);
            }
        }
    }
    return ((HRESULT (__stdcall *)(void *))t_dev2_real[10])(s);
}

static HRESULT __stdcall t_end_scene(void *s)
{
    if (t_frame_on) {
        t_frame_on = 0;
        t_line("frame end", 0ul, t_frames, 0ul, 0ul, 0ul);
    }
    return ((HRESULT (__stdcall *)(void *))t_dev2_real[11])(s);
}

static HRESULT __stdcall t_set_state(void *s, DWORD state, DWORD value)
{
    if (state < T_STATES) {
        t_state[state] = value;
    }
    if (t_frame_on) {
        t_line("  state", 0ul, state, value, 0ul, 0ul);
    }
    return ((HRESULT (__stdcall *)(void *, DWORD, DWORD))t_dev2_real[23])
            (s, state, value);
}

/* D3DVERTEX, D3DLVERTEX and D3DTLVERTEX are all eight dwords. */
static void t_vertices(const char *what, DWORD primitive, DWORD type,
                       const DWORD *v, DWORD count, const WORD *index,
                       DWORD indices)
{
    char line[128];
    DWORD i;

    t_line(what, 0ul, primitive, type, count, indices);
    for (i = 0ul; i < count && i < 64ul; ++i, v += 8) {
        wsprintfA(line, "    v %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX\r\n",
                  v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        t_write(line);
    }
    for (i = 0ul; i < indices && i < 96ul; ++i) {
        wsprintfA(line, i % 24ul == 23ul || i + 1ul == indices ? " %u\r\n"
                                                               : " %u",
                  (unsigned)index[i]);
        t_write(line);
    }
}

static HRESULT __stdcall t_draw(void *s, DWORD primitive, DWORD type,
                                const DWORD *v, DWORD count, DWORD flags)
{
    if (t_frame_on) {
        t_vertices("  draw", primitive, type, v, count, 0, 0ul);
    }
    return ((HRESULT (__stdcall *)(void *, DWORD, DWORD, const DWORD *, DWORD,
                                   DWORD))t_dev2_real[29])
            (s, primitive, type, v, count, flags);
}

static HRESULT __stdcall t_draw_indexed(void *s, DWORD primitive, DWORD type,
                                        const DWORD *v, DWORD count,
                                        const WORD *index, DWORD indices,
                                        DWORD flags)
{
    if (t_frame_on) {
        t_vertices("  indexed", primitive, type, v, count, index, indices);
    }
    return ((HRESULT (__stdcall *)(void *, DWORD, DWORD, const DWORD *, DWORD,
                                   const WORD *, DWORD, DWORD))
            t_dev2_real[30])
            (s, primitive, type, v, count, index, indices, flags);
}

static void t_patch_draws(void **vtable)
{
    static const unsigned slot[5] = { 10u, 11u, 23u, 29u, 30u };
    void *ours[5];
    DWORD old;
    unsigned i;

    ours[0] = (void *)t_begin_scene;
    ours[1] = (void *)t_end_scene;
    ours[2] = (void *)t_set_state;
    ours[3] = (void *)t_draw;
    ours[4] = (void *)t_draw_indexed;
    if (!VirtualProtect(vtable, 33u * sizeof(void *), PAGE_READWRITE, &old)) {
        return;
    }
    for (i = 0u; i < 5u; ++i) {
        t_dev2_real[slot[i]] = vtable[slot[i]];
        vtable[slot[i]] = ours[i];
    }
}

static void t_patch_device(unsigned kind, void **object)
{
    static const unsigned slot[T_DEV_KINDS] = { 15u, 9u, 8u };
    void **vtable = (void **)*object;
    DWORD old;

    if (t_dev_vtable[kind] == vtable || !t_patchable(vtable, 16u, &old)) {
        return;
    }
    t_dev_textures[kind] = vtable[slot[kind]];
    vtable[slot[kind]] = kind == 0u ? (void *)t_textures0
                       : kind == 1u ? (void *)t_textures1
                                    : (void *)t_textures2;
    if (kind == 1u) {
        t_patch_draws(vtable);
    }
    t_dev_vtable[kind] = vtable;
}

static HRESULT t_enum_devices(unsigned kind, void *s, void *callback,
                              void *context)
{
    T_ENUM e;
    HRESULT r;

    e.callback = callback;
    e.context = context;
    e.what = "";
    t_line("d3d EnumDevices", 0ul, kind + 1ul, 0ul, 0ul, 0ul);
    r = ((HRESULT (__stdcall *)(void *, void *, void *))t_d3d_enum[kind])
            (s, (void *)t_device_callback, &e);
    t_line("d3d EnumDevices done", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}
static HRESULT __stdcall t_enum0(void *s, void *c, void *x)
{
    return t_enum_devices(0u, s, c, x);
}
static HRESULT __stdcall t_enum1(void *s, void *c, void *x)
{
    return t_enum_devices(1u, s, c, x);
}
static HRESULT __stdcall t_enum2(void *s, void *c, void *x)
{
    return t_enum_devices(2u, s, c, x);
}

/* D3DFINDDEVICESEARCH: size, flags, hardware, colour model, GUID, caps. */
static HRESULT t_find_device(unsigned kind, void *s, DWORD *search,
                             DWORD *result)
{
    HRESULT r;

    if (search != 0) {
        t_dump("search", search, search[0] <= 256ul ? search[0] : 256ul);
    }
    r = ((HRESULT (__stdcall *)(void *, DWORD *, DWORD *))t_d3d_find[kind])
            (s, search, result);
    t_line("d3d FindDevice", (DWORD)r, kind + 1ul, 0ul, 0ul, 0ul);
    return r;
}
static HRESULT __stdcall t_find0(void *s, DWORD *a, DWORD *b)
{
    return t_find_device(0u, s, a, b);
}
static HRESULT __stdcall t_find1(void *s, DWORD *a, DWORD *b)
{
    return t_find_device(1u, s, a, b);
}
static HRESULT __stdcall t_find2(void *s, DWORD *a, DWORD *b)
{
    return t_find_device(2u, s, a, b);
}

static HRESULT __stdcall t_create1(void *s, DWORD *guid, void *surface,
                                   void ***device)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *, void *, void ***))
                 t_d3d_create[1])(s, guid, surface, device);

    t_line("d3d2 CreateDevice", (DWORD)r, guid != 0 ? *guid : 0ul, 0ul, 0ul,
           0ul);
    if (SUCCEEDED(r) && device != 0) {
        t_patch_device(1u, *device);
    }
    return r;
}
static HRESULT __stdcall t_create2(void *s, DWORD *guid, void *surface,
                                   void ***device, void *outer)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *, void *, void ***,
                                        void *))
                 t_d3d_create[2])(s, guid, surface, device, outer);

    t_line("d3d3 CreateDevice", (DWORD)r, guid != 0 ? *guid : 0ul, 0ul, 0ul,
           0ul);
    if (SUCCEEDED(r) && device != 0) {
        t_patch_device(2u, *device);
    }
    return r;
}
static HRESULT __stdcall t_zformats(void *s, DWORD *guid, void *callback,
                                    void *context)
{
    T_ENUM e;
    HRESULT r;

    e.callback = callback;
    e.context = context;
    e.what = "zformat";
    t_line("d3d3 EnumZBufferFormats", 0ul, guid != 0 ? *guid : 0ul, 0ul, 0ul,
           0ul);
    r = ((HRESULT (__stdcall *)(void *, DWORD *, void *, void *))
         t_d3d_zformats)(s, guid, (void *)t_format_callback, &e);
    t_line("d3d3 EnumZBufferFormats done", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}

/* IDirect3D: EnumDevices 4, FindDevice 8. 2 and 3: 3 and 7, CreateDevice 8,
 * and 3's EnumZBufferFormats 10. */
static void t_patch_d3d(unsigned kind, void **object)
{
    unsigned enumerate = kind == 0u ? 4u : 3u;
    unsigned find = kind == 0u ? 8u : 7u;
    void **vtable = (void **)*object;
    DWORD old;

    if (t_d3d_vtable[kind] == vtable ||
        !t_patchable(vtable, kind == 2u ? 12u : 9u, &old)) {
        return;
    }
    t_d3d_enum[kind] = vtable[enumerate];
    t_d3d_find[kind] = vtable[find];
    vtable[enumerate] = kind == 0u ? (void *)t_enum0
                      : kind == 1u ? (void *)t_enum1 : (void *)t_enum2;
    vtable[find] = kind == 0u ? (void *)t_find0
                 : kind == 1u ? (void *)t_find1 : (void *)t_find2;
    if (kind != 0u) {
        t_d3d_create[kind] = vtable[8];
        vtable[8] = kind == 1u ? (void *)t_create1 : (void *)t_create2;
    }
    if (kind == 2u) {
        t_d3d_zformats = vtable[10];
        vtable[10] = (void *)t_zformats;
    }
    t_d3d_vtable[kind] = vtable;
}

static T_WRAPPER *t_wrap(void **real, DWORD version)
{
    T_WRAPPER *w = (T_WRAPPER *)HeapAlloc(GetProcessHeap(), 0ul, sizeof(*w));

    if (w != 0) {
        w->vtable = t_dd_vtable;
        w->real = real;
        w->version = version;
    }
    return w;
}

#define T_REAL(w, i) (((void **)*(w)->real)[i])

static HRESULT __stdcall dd_query(T_WRAPPER *w, DWORD *iid, void **out)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *, void **))
                 T_REAL(w, 0))(w->real, iid, out);
    DWORD first = iid != 0 ? *iid : 0ul;
    DWORD version = first == T_IID_DD ? 1ul : first == T_IID_DD2 ? 2ul
                  : first == T_IID_DD4 ? 4ul : first == T_IID_DD7 ? 7ul : 0ul;

    t_line("dd QueryInterface", (DWORD)r, first, w->version, 0ul, 0ul);
    if (FAILED(r) || out == 0 || *out == 0) {
        return r;
    }
    if (version != 0ul) {
        T_WRAPPER *n = t_wrap((void **)*out, version);

        if (n != 0) {
            if (version == 1ul) {
                n->vtable = t_dd1_vtable;
            }
            *out = n;
        }
    } else if (first == T_IID_D3D) {
        t_patch_d3d(0u, (void **)*out);
    } else if (first == T_IID_D3D2) {
        t_patch_d3d(1u, (void **)*out);
    } else if (first == T_IID_D3D3) {
        t_patch_d3d(2u, (void **)*out);
    }
    return r;
}

static ULONG __stdcall dd_addref(T_WRAPPER *w)
{
    return ((ULONG (__stdcall *)(void *))T_REAL(w, 1))(w->real);
}

/* The wrapper is never freed: a game may still hold it, and it is small. */
static ULONG __stdcall dd_release(T_WRAPPER *w)
{
    ULONG r = ((ULONG (__stdcall *)(void *))T_REAL(w, 2))(w->real);

    t_line("dd Release", r, w->version, 0ul, 0ul, 0ul);
    return r;
}

/* Methods of n four-byte arguments, passed on and noted. */
#define T_DD0(i, name) \
static HRESULT __stdcall dd_h##i(T_WRAPPER *w) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *))T_REAL(w, i))(w->real); \
  t_line("dd " name, (DWORD)r, 0ul, 0ul, 0ul, 0ul); return r; }
#define T_DD1(i, name) \
static HRESULT __stdcall dd_h##i(T_WRAPPER *w, DWORD a) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD))T_REAL(w, i)) \
      (w->real, a); \
  t_line("dd " name, (DWORD)r, a, 0ul, 0ul, 0ul); return r; }
#define T_DD2(i, name) \
static HRESULT __stdcall dd_h##i(T_WRAPPER *w, DWORD a, DWORD b) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD))T_REAL(w, i)) \
      (w->real, a, b); \
  t_line("dd " name, (DWORD)r, a, b, 0ul, 0ul); return r; }
#define T_DD3(i, name) \
static HRESULT __stdcall dd_h##i(T_WRAPPER *w, DWORD a, DWORD b, DWORD c) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD)) \
      T_REAL(w, i))(w->real, a, b, c); \
  t_line("dd " name, (DWORD)r, a, b, c, 0ul); return r; }
#define T_DD4(i, name) \
static HRESULT __stdcall dd_h##i(T_WRAPPER *w, DWORD a, DWORD b, DWORD c, \
                                 DWORD d) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD)) \
      T_REAL(w, i))(w->real, a, b, c, d); \
  t_line("dd " name, (DWORD)r, a, b, c, d); return r; }

T_DD0(3, "Compact")
T_DD3(4, "CreateClipper")
T_DD4(5, "CreatePalette")
T_DD2(7, "DuplicateSurface")
T_DD4(9, "EnumSurfaces")
T_DD0(10, "FlipToGDISurface")
T_DD2(13, "GetFourCCCodes")
T_DD1(14, "GetGDISurface")
T_DD1(15, "GetMonitorFrequency")
T_DD1(18, "Initialize")
T_DD0(19, "RestoreDisplayMode")
T_DD2(20, "SetCooperativeLevel")
T_DD2(24, "GetSurfaceFromDC")
T_DD0(25, "RestoreAllSurfaces")
T_DD0(26, "TestCooperativeLevel")
T_DD2(27, "GetDeviceIdentifier")
T_DD3(28, "StartModeTest")
T_DD2(29, "EvaluateMode")

/* Called in loops: passed on, not noted. */
static HRESULT __stdcall dd_h16(T_WRAPPER *w, DWORD a)
{
    return ((HRESULT (__stdcall *)(void *, DWORD))T_REAL(w, 16))(w->real, a);
}
static HRESULT __stdcall dd_h17(T_WRAPPER *w, DWORD a)
{
    return ((HRESULT (__stdcall *)(void *, DWORD))T_REAL(w, 17))(w->real, a);
}
static HRESULT __stdcall dd_h22(T_WRAPPER *w, DWORD a, DWORD b)
{
    return ((HRESULT (__stdcall *)(void *, DWORD, DWORD))T_REAL(w, 22))
        (w->real, a, b);
}

static HRESULT __stdcall dd_h6(T_WRAPPER *w, DWORD *desc, void **out, DWORD c)
{
    HRESULT r;

    t_surface_desc("wanted", desc);
    r = ((HRESULT (__stdcall *)(void *, DWORD *, void **, DWORD))
         T_REAL(w, 6))(w->real, desc, out, c);
    t_line("dd CreateSurface", (DWORD)r, w->version, 0ul, 0ul, 0ul);
    return r;
}

static HRESULT __stdcall dd_h8(T_WRAPPER *w, DWORD flags, DWORD *desc,
                               void *context, void *callback)
{
    T_ENUM e;
    HRESULT r;

    e.callback = callback;
    e.context = context;
    e.what = "mode";
    t_line("dd EnumDisplayModes", 0ul, flags, (DWORD)desc, 0ul, 0ul);
    t_surface_desc("wanted", desc);
    r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD *, void *, void *))
         T_REAL(w, 8))(w->real, flags, desc, &e, (void *)t_mode_callback);
    t_line("dd EnumDisplayModes done", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}

static HRESULT __stdcall dd_h11(T_WRAPPER *w, DWORD *hal, DWORD *hel)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *, DWORD *))
                 T_REAL(w, 11))(w->real, hal, hel);

    t_line("dd GetCaps", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    if (SUCCEEDED(r) && hal != 0) {
        t_dump("caps", hal, hal[0] <= 384ul ? hal[0] : 384ul);
    }
    return r;
}

static HRESULT __stdcall dd_h12(T_WRAPPER *w, DWORD *desc)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *))T_REAL(w, 12))
                    (w->real, desc);

    t_line("dd GetDisplayMode", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    if (SUCCEEDED(r)) {
        t_surface_desc("mode now", desc);
    }
    return r;
}

/* IDirectDraw's SetDisplayMode takes three arguments, the later ones five;
 * the callee clears the stack, so each needs its own entry. */
static HRESULT __stdcall dd_mode3(T_WRAPPER *w, DWORD x, DWORD y, DWORD bits)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD))
                 T_REAL(w, 21))(w->real, x, y, bits);

    t_line("dd SetDisplayMode", (DWORD)r, x, y, bits, 0ul);
    return r;
}
static HRESULT __stdcall dd_mode5(T_WRAPPER *w, DWORD x, DWORD y, DWORD bits,
                                  DWORD refresh, DWORD flags)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        DWORD))
                 T_REAL(w, 21))(w->real, x, y, bits, refresh, flags);

    t_line("dd2 SetDisplayMode", (DWORD)r, x, y, bits, refresh);
    return r;
}

static HRESULT __stdcall dd_h23(T_WRAPPER *w, DWORD *caps, DWORD *total,
                                DWORD *available)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *, DWORD *, DWORD *))
                 T_REAL(w, 23))(w->real, caps, total, available);

    t_line("dd GetAvailableVidMem", (DWORD)r, caps != 0 ? *caps : 0ul,
           total != 0 ? *total : 0ul, available != 0 ? *available : 0ul, 0ul);
    return r;
}

static void t_fill(void)
{
    static void *const hooks[T_DD_METHODS] = {
        (void *)dd_query, (void *)dd_addref, (void *)dd_release,
        (void *)dd_h3, (void *)dd_h4, (void *)dd_h5, (void *)dd_h6,
        (void *)dd_h7, (void *)dd_h8, (void *)dd_h9, (void *)dd_h10,
        (void *)dd_h11, (void *)dd_h12, (void *)dd_h13, (void *)dd_h14,
        (void *)dd_h15, (void *)dd_h16, (void *)dd_h17, (void *)dd_h18,
        (void *)dd_h19, (void *)dd_h20, (void *)dd_mode5, (void *)dd_h22,
        (void *)dd_h23, (void *)dd_h24, (void *)dd_h25, (void *)dd_h26,
        (void *)dd_h27, (void *)dd_h28, (void *)dd_h29
    };
    unsigned i;

    for (i = 0u; i < T_DD_METHODS; ++i) {
        t_dd_vtable[i] = hooks[i];
        t_dd1_vtable[i] = hooks[i];
    }
    t_dd1_vtable[21] = (void *)dd_mode3;
}

static HRESULT t_created(const char *what, HRESULT r, void **out,
                         DWORD version)
{
    t_line(what, (DWORD)r, version, 0ul, 0ul, 0ul);
    if (SUCCEEDED(r) && out != 0 && *out != 0) {
        T_WRAPPER *w = t_wrap((void **)*out, version);

        if (w != 0) {
            if (version == 1ul) {
                w->vtable = t_dd1_vtable;
            }
            *out = w;
        }
    }
    return r;
}

HRESULT __stdcall V9xDdTraceCreate(void *guid, void **out, void *outer)
{
    FARPROC p = GetProcAddress(t_real, "DirectDrawCreate");

    return t_created("DirectDrawCreate",
                     ((HRESULT (__stdcall *)(void *, void **, void *))p)
                         (guid, out, outer), out, 1ul);
}

HRESULT __stdcall V9xDdTraceCreateEx(void *guid, void **out, void *iid,
                                     void *outer)
{
    FARPROC p = GetProcAddress(t_real, "DirectDrawCreateEx");

    return t_created("DirectDrawCreateEx",
                     ((HRESULT (__stdcall *)(void *, void **, void *, void *))
                      p)(guid, out, iid, outer), out, 7ul);
}

/* The other exports of DirectX 9's ddraw.dll on Windows 98, by name, since
 * all of a program's imports from ddraw.dll come here. */
#define T_FORWARDS(X) \
    X(0, AcquireDDThreadLock) X(1, D3DParseUnknownCommand) \
    X(2, DDGetAttachedSurfaceLcl) X(3, DDHAL32_VidMemAlloc) \
    X(4, DDHAL32_VidMemFree) X(5, DDInternalLock) X(6, DDInternalUnlock) \
    X(7, DSoundHelp) X(8, DirectDrawCreateClipper) \
    X(9, DirectDrawEnumerateA) X(10, DirectDrawEnumerateExA) \
    X(11, DirectDrawEnumerateExW) X(12, DirectDrawEnumerateW) \
    X(13, DllCanUnloadNow) X(14, DllGetClassObject) \
    X(15, GetAliasedVidMem) X(16, GetDDSurfaceLocal) X(17, GetNextMipMap) \
    X(18, GetOLEThunkData) X(19, GetSurfaceFromDC) \
    X(20, HeapVidMemAllocAligned) X(21, InternalLock) \
    X(22, InternalUnlock) X(23, LateAllocateSurfaceMem) \
    X(24, RegisterSpecialCase) X(25, ReleaseDDThreadLock) \
    X(26, VidMemAlloc) X(27, VidMemAmountFree) X(28, VidMemFini) \
    X(29, VidMemFree) X(30, VidMemInit) X(31, VidMemLargestFree)
#define T_FORWARD_COUNT 32u

FARPROC t_forward[T_FORWARD_COUNT];

#define T_STUB(i, name) \
__declspec(naked) void __stdcall V9xF_##name(void) \
{ __asm { jmp dword ptr t_forward[i * 4] } }
T_FORWARDS(T_STUB)

#define T_NAME(i, name) #name,
static const char *const t_forward_name[T_FORWARD_COUNT] = {
    T_FORWARDS(T_NAME)
};

/*
 * The Windows calls a game can decide by before it asks DirectDraw anything:
 * Mortal Kombat 4 says "Direct3D not available" without one DirectDraw call.
 * Each passes on to the real one, found through this DLL's own imports.
 */
static HRESULT __stdcall w_enumerate(void *callback, void *context)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, void *))
                 GetProcAddress(t_real, "DirectDrawEnumerateA"))
                    (callback, context);

    t_line("DirectDrawEnumerateA", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}

static void t_take_module(BYTE *base, int list);

static HMODULE __stdcall w_load(const char *name)
{
    HMODULE r = 0;
    char line[200];

    /* Glide hidden, for "V9XDDTR.EXE /noglide": a game that finds a Glide
     * chooses it before Direct3D. For "/sysglide" the one in the system
     * folder, where the program's own folder has another. */
    if (lstrcmpiA(name, "glide2x.dll") != 0 ||
        GetEnvironmentVariableA("V9XNOGLIDE", line, sizeof(line)) == 0ul) {
        r = LoadLibraryA(name);
    } else if (line[0] == '2') {
        GetSystemDirectoryA(line, sizeof(line) - 16u);
        lstrcatA(line, "\\GLIDE2X.DLL");
        r = LoadLibraryA(line);
    }

    wsprintfA(line, "%lu LoadLibraryA %.120s = %08lX\r\n", GetTickCount(),
              name, (DWORD)r);
    t_write(line);
    t_take_module((BYTE *)r, 0);
    /* Hitman's renderer is a DLL of the game's own. */
    t_take_module((BYTE *)GetModuleHandleA("RenderD3D.dll"), 0);
    return r;
}

static FARPROC __stdcall w_proc(HMODULE module, const char *name)
{
    FARPROC r = GetProcAddress(module, name);
    char line[200];

    wsprintfA(line, "%lu GetProcAddress %.120s = %08lX\r\n", GetTickCount(),
              (DWORD)name >= 0x10000ul ? name : "(ordinal)", (DWORD)r);
    t_write(line);
    if (r != 0 && (DWORD)name >= 0x10000ul) {
        if (lstrcmpA(name, "DirectDrawCreate") == 0) {
            return (FARPROC)V9xDdTraceCreate;
        }
        if (lstrcmpA(name, "DirectDrawEnumerateA") == 0) {
            return (FARPROC)w_enumerate;
        }
    }
    return r;
}

typedef struct t_import_hook {
    const char *module;
    const char *name;
    void *hook;
} T_IMPORT_HOOK;

typedef LONG (__stdcall *T_REG_QUERY)(HKEY, const char *, DWORD *, DWORD *,
                                      BYTE *, DWORD *);
typedef LONG (__stdcall *T_REG_OPEN)(HKEY, const char *, DWORD, DWORD,
                                     HKEY *);
typedef int (__stdcall *T_DEVICE_CAPS)(HDC, int);
typedef BOOL (__stdcall *T_MODES)(const char *, DWORD, DWORD *);
typedef LONG (__stdcall *T_CHANGE)(DWORD *, DWORD);
typedef HRESULT (__stdcall *T_COCREATE)(DWORD *, void *, DWORD, DWORD *,
                                        void **);

static FARPROC t_from(const char *module, const char *name)
{
    return GetProcAddress(GetModuleHandleA(module), name);
}

static LONG __stdcall w_reg_query(HKEY key, const char *name, DWORD *reserved,
                                  DWORD *type, BYTE *data, DWORD *bytes)
{
    LONG r = ((T_REG_QUERY)t_from("ADVAPI32.DLL", "RegQueryValueExA"))
                 (key, name, reserved, type, data, bytes);
    char line[200];

    wsprintfA(line, "%lu RegQueryValueExA %.100s = %ld bytes=%lu\r\n",
              GetTickCount(), name != 0 ? name : "", r,
              bytes != 0 ? *bytes : 0ul);
    t_write(line);
    return r;
}

static LONG __stdcall w_reg_open(HKEY key, const char *name, DWORD options,
                                 DWORD access, HKEY *out)
{
    LONG r = ((T_REG_OPEN)t_from("ADVAPI32.DLL", "RegOpenKeyExA"))
                 (key, name, options, access, out);
    char line[240];

    wsprintfA(line, "%lu RegOpenKeyExA %08lX %.150s = %ld\r\n",
              GetTickCount(), (DWORD)key, name != 0 ? name : "", r);
    t_write(line);
    return r;
}

static int __stdcall w_device_caps(HDC dc, int index)
{
    int r = ((T_DEVICE_CAPS)t_from("GDI32.DLL", "GetDeviceCaps"))(dc, index);

    t_line("GetDeviceCaps index,answer", 0ul, (DWORD)index, (DWORD)r, 0ul,
           0ul);
    return r;
}

/* DEVMODEA's bits, width, height and refresh at 104, 108, 112 and 120. */
static BOOL __stdcall w_modes(const char *device, DWORD number, DWORD *mode)
{
    BOOL r = ((T_MODES)t_from("USER32.DLL", "EnumDisplaySettingsA"))
                 (device, number, mode);

    t_line("EnumDisplaySettingsA", (DWORD)r, number, mode[27], mode[28],
           mode[26]);
    return r;
}

static LONG __stdcall w_change(DWORD *mode, DWORD flags)
{
    LONG r = ((T_CHANGE)t_from("USER32.DLL", "ChangeDisplaySettingsA"))
                 (mode, flags);

    t_line("ChangeDisplaySettingsA", (DWORD)r, mode != 0 ? mode[27] : 0ul,
           mode != 0 ? mode[28] : 0ul, mode != 0 ? mode[26] : 0ul, flags);
    return r;
}

static HRESULT __stdcall w_cocreate(DWORD *class, void *outer, DWORD context,
                                    DWORD *iid, void **out)
{
    HRESULT r = ((T_COCREATE)t_from("OLE32.DLL", "CoCreateInstance"))
                    (class, outer, context, iid, out);

    t_line("CoCreateInstance", (DWORD)r, class != 0 ? *class : 0ul,
           iid != 0 ? *iid : 0ul, 0ul, 0ul);
    return r;
}

/* Where a pause goes: file calls and CD audio, timed. Reads and seeks are
 * added up and written as one line at the next open, close or MCI call. */
typedef DWORD (__stdcall *T_MCI)(DWORD, UINT, DWORD, DWORD);

static DWORD t_io_calls;
static DWORD t_io_seeks;
static DWORD t_io_bytes;
static DWORD t_io_first;
static DWORD t_io_begin;
static DWORD t_io_read;
static DWORD t_io_seek;
static DWORD t_io_from[2];

/* The processor's counter over 4096: a step of about a microsecond, and over
 * an hour in 32 bits. */
static DWORD t_now(void);
#pragma aux t_now = \
    0x0f 0x31 \
    "shrd eax,edx,12" \
    value [eax] modify [edx];

static void t_io_note(DWORD begin, DWORD bytes, int seek, DWORD from)
{
    DWORD spent = t_now() - begin;

    if (t_io_calls++ == 0ul) {
        t_io_first = GetTickCount();
        t_io_begin = begin;
    }
    t_io_from[seek] = from;
    if (seek) {
        ++t_io_seeks;
        t_io_seek += spent;
    } else {
        t_io_bytes += bytes;
        t_io_read += spent;
    }
}

/* Counts are of 4096 cycles; the span's own tells how many are a second. */
static void t_io_flush(void)
{
    char line[200];

    if (t_io_calls == 0ul) {
        return;
    }
    wsprintfA(line, "%lu reads from %lu: calls=%lu seeks=%lu bytes=%lu "
              "span=%lu in reads=%lu in seeks=%lu from %08lX %08lX\r\n",
              GetTickCount(), t_io_first, t_io_calls, t_io_seeks, t_io_bytes,
              t_now() - t_io_begin, t_io_read, t_io_seek, t_io_from[0],
              t_io_from[1]);
    t_io_calls = 0ul;
    t_io_seeks = 0ul;
    t_io_bytes = 0ul;
    t_io_read = 0ul;
    t_io_seek = 0ul;
    t_write(line);
}

static BOOL __stdcall w_read(HANDLE file, void *to, DWORD bytes, DWORD *got,
                             OVERLAPPED *overlapped)
{
    DWORD begin = t_now();
    BOOL r = ReadFile(file, to, bytes, got, overlapped);

    t_io_note(begin, got != 0 ? *got : 0ul, 0, ((DWORD *)&file)[-1]);
    return r;
}

static DWORD __stdcall w_seek(HANDLE file, LONG low, LONG *high, DWORD method)
{
    DWORD begin = t_now();
    DWORD r = SetFilePointer(file, low, high, method);

    t_io_note(begin, 0ul, 1, ((DWORD *)&file)[-1]);
    return r;
}

static HANDLE __stdcall w_open(const char *name, DWORD access, DWORD share,
                               SECURITY_ATTRIBUTES *security, DWORD how,
                               DWORD flags, HANDLE template)
{
    DWORD begin;
    HANDLE r;
    char line[240];

    t_io_flush();
    begin = t_now();
    r = CreateFileA(name, access, share, security, how, flags, template);
    begin = t_now() - begin;
    wsprintfA(line, "%lu CreateFileA %.150s = %08lX kc=%lu\r\n",
              GetTickCount(), name != 0 ? name : "", (DWORD)r,
              begin);
    t_write(line);
    return r;
}

static BOOL __stdcall w_close(HANDLE handle)
{
    t_io_flush();
    return CloseHandle(handle);
}

static DWORD __stdcall w_mci(DWORD device, UINT message, DWORD flags,
                             DWORD parameters)
{
    DWORD begin;
    DWORD r;
    char line[160];

    t_io_flush();
    begin = t_now();
    r = ((T_MCI)t_from("WINMM.DLL", "mciSendCommandA"))
            (device, message, flags, parameters);
    begin = t_now() - begin;
    wsprintfA(line, "%lu mciSendCommandA device=%lu message=%03lX "
              "flags=%08lX = %lu kc=%lu\r\n", GetTickCount(), device,
              (DWORD)message, flags, r, begin);
    t_write(line);
    return r;
}

static const T_IMPORT_HOOK t_import_hooks[] = {
    { "KERNEL32.DLL", "ReadFile", (void *)w_read },
    { "KERNEL32.DLL", "SetFilePointer", (void *)w_seek },
    { "KERNEL32.DLL", "CreateFileA", (void *)w_open },
    { "KERNEL32.DLL", "CloseHandle", (void *)w_close },
    { "WINMM.DLL", "mciSendCommandA", (void *)w_mci },
    { "DDRAW.DLL", "DirectDrawEnumerateA", (void *)w_enumerate },
    { "KERNEL32.DLL", "LoadLibraryA", (void *)w_load },
    { "KERNEL32.DLL", "GetProcAddress", (void *)w_proc },
    { "ADVAPI32.DLL", "RegQueryValueExA", (void *)w_reg_query },
    { "ADVAPI32.DLL", "RegOpenKeyExA", (void *)w_reg_open },
    { "GDI32.DLL", "GetDeviceCaps", (void *)w_device_caps },
    { "USER32.DLL", "EnumDisplaySettingsA", (void *)w_modes },
    { "USER32.DLL", "ChangeDisplaySettingsA", (void *)w_change },
    { "OLE32.DLL", "CoCreateInstance", (void *)w_cocreate }
};

/* Our entry for an address in the real ddraw.dll or of a hooked call, or 0. */
static void *t_ours(DWORD address)
{
    unsigned i;

    for (i = 0u; i < sizeof(t_import_hooks) / sizeof(t_import_hooks[0]); ++i) {
        FARPROC real = t_from(t_import_hooks[i].module,
                              t_import_hooks[i].name);

        if (real != 0 && address == (DWORD)real) {
            return t_import_hooks[i].hook;
        }
    }
    if (address == (DWORD)GetProcAddress(t_real, "DirectDrawCreate")) {
        return (void *)V9xDdTraceCreate;
    }
    if (address == (DWORD)GetProcAddress(t_real, "DirectDrawCreateEx")) {
        return (void *)V9xDdTraceCreateEx;
    }
    return 0;
}

/* The program's first instruction back, then its imports from the real
 * ddraw.dll to ours, found by address. */
static void t_take_imports(void)
{
    BYTE *base = (BYTE *)GetModuleHandleA(0);
    V9X_DDTRACE_NOTE *note = (V9X_DDTRACE_NOTE *)(base + V9X_DDTRACE_OFFSET);
    DWORD old;
    unsigned i;

    if (IsBadReadPtr(note, sizeof(*note)) ||
        note->magic != V9X_DDTRACE_MAGIC) {
        return;
    }
    if (VirtualProtect((void *)note->entry, V9X_DDTRACE_JUMP_BYTES,
                       PAGE_EXECUTE_READWRITE, &old)) {
        for (i = 0u; i < V9X_DDTRACE_JUMP_BYTES; ++i) {
            ((BYTE *)note->entry)[i] = note->covered[i];
        }
    }
    note->magic = 0ul;
    t_take_module(base, 1);
}

/* A module's imports from the real ddraw.dll and of the hooked calls to
 * ours: the program's own, and each DLL it loads, but none that every
 * process shares. A slot already ours is left. */
static void t_take_module(BYTE *base, int list)
{
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *import;
    DWORD directory;
    DWORD old;

    if (base == 0 || (DWORD)base >= T_SHARED_ARENA) {
        return;
    }
    nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]
                    .VirtualAddress;
    if (directory == 0ul) {
        return;
    }
    for (import = (IMAGE_IMPORT_DESCRIPTOR *)(base + directory);
         import->Name != 0ul; ++import) {
        DWORD *slot = (DWORD *)(base + (DWORD)import->FirstThunk);
        DWORD *name = import->OriginalFirstThunk != 0ul
            ? (DWORD *)(base + (DWORD)import->OriginalFirstThunk) : 0;
        char line[200];

        for (; *slot != 0ul; ++slot) {
            void *ours = t_ours(*slot);

            /* What the program imports, by name. */
            if (list && name != 0) {
                wsprintfA(line, "import %.40s %.100s\r\n",
                          (char *)(base + (DWORD)import->Name),
                          (*name & 0x80000000ul) != 0ul ? "(ordinal)"
                              : (char *)(base + *name + 2ul));
                t_write(line);
                ++name;
            }
            if (ours != 0 && VirtualProtect(slot, sizeof(*slot),
                                            PAGE_READWRITE, &old)) {
                t_line("import taken", 0ul, (DWORD)slot, *slot, (DWORD)ours,
                       0ul);
                *slot = (DWORD)ours;
            }
        }
    }
}

BOOL __stdcall V9xDdTraceEntry(HINSTANCE instance, DWORD reason, LPVOID unused)
{
    char path[MAX_PATH];
    char line[MAX_PATH + 160];
    UINT length;
    unsigned i;

    (void)unused;
    if (reason == DLL_PROCESS_ATTACH) {
        CreateDirectoryA(V9X_DIAG_DIR, 0);
        t_file = CreateFileA(T_LOG_PATH, GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (t_file != INVALID_HANDLE_VALUE) {
            (void)SetFilePointer(t_file, 0l, 0, FILE_END);
        }
        length = GetSystemDirectoryA(path, (UINT)sizeof(path) - 11u);
        lstrcpyA(path + length, "\\ddraw.dll");
        t_real = LoadLibraryA(path);
        wsprintfA(line, "%lu attach build=%s real=%08lX self=%08lX "
                  "cmd=%.200s\r\n", GetTickCount(), V9X_BUILD_ID,
                  (DWORD)t_real, (DWORD)instance, GetCommandLineA());
        t_write(line);
        if (t_real == 0 || t_real == (HMODULE)instance) {
            return FALSE;
        }
        for (i = 0u; i < T_FORWARD_COUNT; ++i) {
            t_forward[i] = GetProcAddress(t_real, t_forward_name[i]);
            if (t_forward[i] == 0) {
                t_line(t_forward_name[i], 0ul, 0ul, 0ul, 0ul, 0ul);
            }
        }
        t_fill();
        t_take_imports();
    } else if (reason == DLL_PROCESS_DETACH) {
        t_write("detach\r\n");
        if (t_file != INVALID_HANDLE_VALUE) {
            CloseHandle(t_file);
            t_file = INVALID_HANDLE_VALUE;
        }
    }
    return TRUE;
}
