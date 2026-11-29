/*
 * DDPROXY: a logging ddraw.dll for one game's folder (diagnostic only).
 *
 * Loads the real C:\WINDOWS\SYSTEM\DDRAW.DLL, wraps the IDirectDraw,
 * IDirectDraw2, IDirect3D and IDirect3D2 objects the game gets, and writes
 * every call on them with its arguments and result to DDPROXY.LOG beside
 * the game. Surfaces and devices are NOT wrapped: they are passed back into
 * DirectDraw, which expects its own pointers. A device's texture formats
 * are listed by calling the real device once, where one is visible.
 *
 * No C runtime: KERNEL32 and USER32 only, like the 3DCIF DLL.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef HRESULT (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F7)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);

#define KIND_DD1   1
#define KIND_DD2   2
#define KIND_D3D1  3
#define KIND_D3D2  4
#define KIND_DD4   5
#define KIND_D3D3  6
#define KIND_DEV3  7

typedef struct Wrap {
    void **vtbl;
    void *real;
    int kind;
} Wrap;

#define RVT(w, i) ((*(void ***)(w)->real)[i])

static HANDLE g_log = INVALID_HANDLE_VALUE;
static HMODULE g_real;
static HINSTANCE g_self;
static int g_pinned;

/* Hold a reference of our own so the game's FreeLibrary after it
 * enumerates leaves the CoCreateInstance hook in place. Taken outside
 * DllMain: a LoadLibrary from inside it did not hold on Windows 98. */
static void pin_self(void)
{
    char me[MAX_PATH];

    if (g_pinned || g_self == 0) {
        return;
    }
    g_pinned = 1;
    GetModuleFileNameA(g_self, me, sizeof(me));
    LoadLibraryA(me);
}
static DWORD g_seq;

/* ---- logging ------------------------------------------------------- */

static void log_line(const char *text)
{
    DWORD written;
    char stamp[24];

    if (g_log == INVALID_HANDLE_VALUE) {
        return;
    }
    wsprintfA(stamp, "%05lu %08lu ", ++g_seq, GetTickCount());
    WriteFile(g_log, stamp, lstrlenA(stamp), &written, 0);
    WriteFile(g_log, text, lstrlenA(text), &written, 0);
    WriteFile(g_log, "\r\n", 2, &written, 0);
    FlushFileBuffers(g_log);
}

static void log_open(HINSTANCE self)
{
    char path[MAX_PATH];
    int n;

    n = (int)GetModuleFileNameA(self, path, sizeof(path));
    while (n > 0 && path[n - 1] != '\\') {
        --n;
    }
    lstrcpyA(path + n, "DDPROXY.LOG");
    g_log = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, 0,
                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (g_log != INVALID_HANDLE_VALUE) {
        SetFilePointer(g_log, 0, 0, FILE_END);
    }
}

static void guid_text(const GUID *g, char *out)
{
    if (g == 0) {
        lstrcpyA(out, "null");
        return;
    }
    if ((DWORD)g < 0x10000ul) {
        wsprintfA(out, "#%lu", (DWORD)g);
        return;
    }
    wsprintfA(out, "%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
              g->Data1, g->Data2, g->Data3, g->Data4[0], g->Data4[1],
              g->Data4[2], g->Data4[3], g->Data4[4], g->Data4[5],
              g->Data4[6], g->Data4[7]);
}

/* A block of DWORDs, eight to a line, with its byte offset. */
static void log_dwords(const char *what, const void *p, DWORD bytes)
{
    char line[160];
    const DWORD *d = (const DWORD *)p;
    DWORD i;
    DWORD count = bytes / 4ul;

    if (p == 0) {
        wsprintfA(line, "  %s null", what);
        log_line(line);
        return;
    }
    if (count > 96ul) {
        count = 96ul;
    }
    for (i = 0; i < count; i += 8ul) {
        DWORD k;
        int n = wsprintfA(line, "  %s +%03lX:", what, i * 4ul);

        for (k = i; k < i + 8ul && k < count; ++k) {
            n += wsprintfA(line + n, " %08lX", d[k]);
        }
        log_line(line);
    }
}

/* DDSURFACEDESC as DX5 lays it out: 108 bytes. */
static void log_sdesc(const char *what, const DWORD *sd)
{
    char line[200];

    if (sd == 0) {
        wsprintfA(line, "  %s null", what);
        log_line(line);
        return;
    }
    wsprintfA(line,
              "  %s size=%lu flags=%08lX w=%lu h=%lu backbuf=%lu zbits/mips=%lu caps=%08lX caps2=%08lX",
              what, sd[0], sd[1], sd[3], sd[2], sd[5], sd[6], sd[26],
              sd[0] >= 124ul ? sd[27] : 0ul);
    log_line(line);
    wsprintfA(line,
              "  %s pf: size=%lu flags=%08lX fourcc=%08lX bits=%lu r=%08lX g=%08lX b=%08lX a=%08lX",
              what, sd[18], sd[19], sd[20], sd[21], sd[22], sd[23], sd[24], sd[25]);
    log_line(line);
}

/* ---- wrappers ------------------------------------------------------ */

static void **vt_for(int kind);

static Wrap *wrap_new(void *real, int kind)
{
    Wrap *w = (Wrap *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Wrap));

    if (w == 0) {
        return 0;
    }
    w->vtbl = vt_for(kind);
    w->real = real;
    w->kind = kind;
    return w;
}

static const GUID IID_DD1 = {0x6C14DB80,0xA733,0x11CE,{0xA5,0x21,0x00,0x20,0xAF,0x0B,0xE5,0x60}};
static const GUID IID_DD2 = {0xB3A6F3E0,0x2B43,0x11CF,{0xA2,0xDE,0x00,0xAA,0x00,0xB9,0x33,0x56}};
static const GUID IID_D3D1 = {0x3BBA0080,0x2421,0x11CF,{0xA3,0x1A,0x00,0xAA,0x00,0xB9,0x33,0x56}};
static const GUID IID_D3D2 = {0x6AAE1EC1,0x662A,0x11D0,{0x88,0x9D,0x00,0xAA,0x00,0xBB,0xB7,0x6A}};
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static const GUID IID_D3D3 = {0xBB223240,0xE72B,0x11D0,{0xA9,0xB4,0x00,0xAA,0x00,0xC0,0x99,0x3E}};

static int same_guid(const GUID *a, const GUID *b)
{
    const DWORD *x = (const DWORD *)a;
    const DWORD *y = (const DWORD *)b;

    return x[0] == y[0] && x[1] == y[1] && x[2] == y[2] && x[3] == y[3];
}

static HRESULT __stdcall w_qi(Wrap *w, const GUID *riid, void **out)
{
    char g[48];
    char line[160];
    HRESULT hr = ((F2)RVT(w, 0))(w->real, (DWORD)riid, (DWORD)out);
    int kind = 0;

    guid_text(riid, g);
    if (hr == 0 && out != 0 && *out != 0) {
        if (same_guid(riid, &IID_DD1)) {
            kind = KIND_DD1;
        } else if (same_guid(riid, &IID_DD2)) {
            kind = KIND_DD2;
        } else if (same_guid(riid, &IID_D3D1)) {
            kind = KIND_D3D1;
        } else if (same_guid(riid, &IID_D3D2)) {
            kind = KIND_D3D2;
        } else if (same_guid(riid, &IID_DD4)) {
            kind = KIND_DD4;
        } else if (same_guid(riid, &IID_D3D3)) {
            kind = KIND_D3D3;
        }
        if (kind != 0) {
            Wrap *n = wrap_new(*out, kind);

            if (n != 0) {
                *out = n;
            }
        }
    }
    wsprintfA(line, "QueryInterface(kind %d on %08lX) iid=%s -> hr=%08lX wrapped-as=%d real=%08lX",
              w->kind, (DWORD)w->real, g, hr, kind,
              (hr == 0 && out != 0 && *out != 0) ? (kind ? (DWORD)((Wrap *)*out)->real : (DWORD)*out) : 0ul);
    log_line(line);
    return hr;
}

static ULONG __stdcall w_addref(Wrap *w)
{
    return (ULONG)((F0)RVT(w, 1))(w->real);
}

static ULONG __stdcall w_release(Wrap *w)
{
    char line[80];
    ULONG r = (ULONG)((F0)RVT(w, 2))(w->real);

    wsprintfA(line, "Release(kind %d) -> %lu", w->kind, r);
    log_line(line);
    if (r == 0) {
        HeapFree(GetProcessHeap(), 0, w);
    }
    return r;
}

/* Plain forwarders that log name, arguments and result. */
#define FWD(name, idx, nargs)                                          \
static HRESULT __stdcall name(Wrap *w, DWORD a, DWORD b, DWORD c,      \
                               DWORD d, DWORD e)                       \
{                                                                      \
    char line[200];                                                    \
    HRESULT hr;                                                        \
    switch (nargs) {                                                   \
    case 0: hr = ((F0)RVT(w, idx))(w->real); break;                    \
    case 1: hr = ((F1)RVT(w, idx))(w->real, a); break;                 \
    case 2: hr = ((F2)RVT(w, idx))(w->real, a, b); break;              \
    case 3: hr = ((F3)RVT(w, idx))(w->real, a, b, c); break;           \
    case 4: hr = ((F4)RVT(w, idx))(w->real, a, b, c, d); break;        \
    default: hr = ((F5)RVT(w, idx))(w->real, a, b, c, d, e); break;    \
    }                                                                  \
    wsprintfA(line, #name " %08lX %08lX %08lX %08lX %08lX -> hr=%08lX", \
              a, b, c, d, e, hr);                                      \
    log_line(line);                                                    \
    return hr;                                                         \
}

/*
 * __stdcall with a fixed five-argument signature would pop the wrong
 * number of bytes, so each forwarder gets its exact arity below. The
 * macro above is only used through these thin, correctly sized shims.
 */
#define SHIM0(name, idx) \
FWD(name##_x, idx, 0) static HRESULT __stdcall name(Wrap *w) \
{ return name##_x(w, 0, 0, 0, 0, 0); }
#define SHIM1(name, idx) \
FWD(name##_x, idx, 1) static HRESULT __stdcall name(Wrap *w, DWORD a) \
{ return name##_x(w, a, 0, 0, 0, 0); }
#define SHIM2(name, idx) \
FWD(name##_x, idx, 2) static HRESULT __stdcall name(Wrap *w, DWORD a, DWORD b) \
{ return name##_x(w, a, b, 0, 0, 0); }
#define SHIM3(name, idx) \
FWD(name##_x, idx, 3) static HRESULT __stdcall name(Wrap *w, DWORD a, DWORD b, DWORD c) \
{ return name##_x(w, a, b, c, 0, 0); }
#define SHIM4(name, idx) \
FWD(name##_x, idx, 4) static HRESULT __stdcall name(Wrap *w, DWORD a, DWORD b, DWORD c, DWORD d) \
{ return name##_x(w, a, b, c, d, 0); }
#define SHIM5(name, idx) \
FWD(name##_x, idx, 5) static HRESULT __stdcall name(Wrap *w, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e) \
{ return name##_x(w, a, b, c, d, e); }
/* Seven arguments: the indexed draws. */
#define SHIM7(name, idx) \
static HRESULT __stdcall name(Wrap *w, DWORD a, DWORD b, DWORD c, DWORD d, \
                              DWORD e, DWORD f, DWORD g) \
{ \
    char line[220]; \
    HRESULT hr = ((F7)RVT(w, idx))(w->real, a, b, c, d, e, f, g); \
    wsprintfA(line, #name " %08lX %08lX %08lX %08lX %08lX %08lX %08lX -> hr=%08lX", \
              a, b, c, d, e, f, g, hr); \
    log_line(line); \
    return hr; \
}

/* IDirectDraw / IDirectDraw2 (same slots up to 22; DD2 adds 23). */
SHIM0(dd_Compact, 3)
SHIM3(dd_CreateClipper, 4)
SHIM4(dd_CreatePalette, 5)
SHIM2(dd_DuplicateSurface, 7)
SHIM0(dd_FlipToGDISurface, 10)
SHIM1(dd_GetDisplayMode, 12)
SHIM2(dd_GetFourCCCodes, 13)
SHIM1(dd_GetGDISurface, 14)
SHIM1(dd_GetMonitorFrequency, 15)
SHIM1(dd_GetScanLine, 16)
SHIM1(dd_GetVerticalBlankStatus, 17)
SHIM1(dd_Initialize, 18)
SHIM0(dd_RestoreDisplayMode, 19)
SHIM2(dd_SetCooperativeLevel, 20)
SHIM3(dd1_SetDisplayMode, 21)
SHIM5(dd2_SetDisplayMode, 21)
SHIM2(dd_WaitForVerticalBlank, 22)

static HRESULT __stdcall dd_EnumSurfaces(Wrap *w, DWORD a, DWORD b, DWORD c, DWORD d)
{
    char line[120];
    HRESULT hr = ((F4)RVT(w, 9))(w->real, a, b, c, d);

    wsprintfA(line, "EnumSurfaces flags=%08lX -> hr=%08lX", a, hr);
    log_line(line);
    return hr;
}

static HRESULT __stdcall dd2_GetAvailableVidMem(Wrap *w, DWORD caps, DWORD *total, DWORD *freemem)
{
    char line[160];
    HRESULT hr = ((F3)RVT(w, 23))(w->real, caps, (DWORD)total, (DWORD)freemem);

    wsprintfA(line, "GetAvailableVidMem caps=%08lX -> hr=%08lX total=%lu free=%lu",
              caps ? ((DWORD *)caps)[0] : 0ul, hr,
              total ? *total : 0ul, freemem ? *freemem : 0ul);
    log_line(line);
    return hr;
}

static HRESULT __stdcall dd_CreateSurface(Wrap *w, DWORD *sd, void **out, void *outer)
{
    char line[120];
    HRESULT hr;

    log_line("CreateSurface request:");
    log_sdesc("want", sd);
    hr = ((F3)RVT(w, 6))(w->real, (DWORD)sd, (DWORD)out, (DWORD)outer);
    wsprintfA(line, "CreateSurface on dd %08lX -> hr=%08lX surface=%08lX", (DWORD)w->real, hr,
              (hr == 0 && out) ? (DWORD)*out : 0ul);
    log_line(line);
    if (hr == 0 && out != 0 && *out != 0 && sd != 0) {
        DWORD got[31];
        int i;

        for (i = 0; i < 31; ++i) {
            got[i] = 0;
        }
        got[0] = sd[0];
        /* GetSurfaceDesc is slot 22 in every surface interface. */
        if (((F1)((*(void ***)*out)[22]))(*out, (DWORD)got) == 0) {
            wsprintfA(line, "  placed: caps=%08lX caps2=%08lX%s%s", got[26],
                      sd[0] >= 124ul ? got[27] : 0ul,
                      (got[26] & 0x4000ul) ? " VIDEOMEMORY" : "",
                      (got[26] & 0x800ul) ? " SYSTEMMEMORY" : "");
            log_line(line);
        }
    }
    return hr;
}

static HRESULT __stdcall dd_GetCaps(Wrap *w, DWORD *hal, DWORD *hel)
{
    char line[80];
    HRESULT hr = ((F2)RVT(w, 11))(w->real, (DWORD)hal, (DWORD)hel);

    wsprintfA(line, "GetCaps -> hr=%08lX", hr);
    log_line(line);
    if (hal) {
        log_dwords("halcaps", hal, hal[0]);
    }
    if (hel) {
        log_dwords("helcaps", hel, hel[0]);
    }
    return hr;
}

typedef struct ModeCtx {
    HRESULT (__stdcall *cb)(DWORD *, void *);
    void *ctx;
} ModeCtx;

static HRESULT __stdcall mode_cb(DWORD *sd, void *p)
{
    ModeCtx *m = (ModeCtx *)p;
    char line[120];
    HRESULT r = m->cb(sd, m->ctx);

    wsprintfA(line, "  mode %lux%lux%lu -> app returned %ld",
              sd[3], sd[2], sd[21], r);
    log_line(line);
    return r;
}

static HRESULT __stdcall dd_EnumDisplayModes(Wrap *w, DWORD flags, DWORD *sd, void *ctx, void *cb)
{
    char line[80];
    ModeCtx m;
    HRESULT hr;

    m.cb = (HRESULT (__stdcall *)(DWORD *, void *))cb;
    m.ctx = ctx;
    wsprintfA(line, "EnumDisplayModes flags=%08lX", flags);
    log_line(line);
    log_sdesc("filter", sd);
    hr = ((F4)RVT(w, 8))(w->real, flags, (DWORD)sd, (DWORD)&m, (DWORD)mode_cb);
    wsprintfA(line, "EnumDisplayModes -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

/* IDirect3D (v1) and IDirect3D2. */

typedef struct DevCtx {
    HRESULT (__stdcall *cb)(GUID *, char *, char *, DWORD *, DWORD *, void *);
    void *ctx;
} DevCtx;

static HRESULT __stdcall dev_cb(GUID *g, char *desc, char *name,
                                DWORD *hal, DWORD *hel, void *p)
{
    DevCtx *d = (DevCtx *)p;
    char gt[48];
    char line[300];
    HRESULT r;

    guid_text(g, gt);
    wsprintfA(line, "  device %s \"%s\" \"%s\"", gt, name ? name : "", desc ? desc : "");
    log_line(line);
    log_dwords("hal", hal, hal ? hal[0] : 0ul);
    log_dwords("hel", hel, hel ? hel[0] : 0ul);
    r = d->cb(g, desc, name, hal, hel, d->ctx);
    wsprintfA(line, "  device %s -> app returned %ld", gt, r);
    log_line(line);
    return r;
}

static HRESULT __stdcall d3d_EnumDevices(Wrap *w, void *cb, void *ctx)
{
    char line[80];
    DevCtx d;
    HRESULT hr;
    int idx = (w->kind == KIND_D3D1) ? 4 : 3;

    d.cb = (HRESULT (__stdcall *)(GUID *, char *, char *, DWORD *, DWORD *, void *))cb;
    d.ctx = ctx;
    log_line("EnumDevices:");
    hr = ((F2)RVT(w, idx))(w->real, (DWORD)dev_cb, (DWORD)&d);
    wsprintfA(line, "EnumDevices -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

SHIM2(d3d1_Initialize, 3)
SHIM2(d3d1_CreateLight, 5)
SHIM2(d3d1_CreateMaterial, 6)
SHIM2(d3d1_CreateViewport, 7)
SHIM2(d3d2_CreateLight, 4)
SHIM2(d3d2_CreateMaterial, 5)
SHIM2(d3d2_CreateViewport, 6)

static HRESULT __stdcall d3d_FindDevice(Wrap *w, DWORD *search, DWORD *result)
{
    char line[120];
    int idx = (w->kind == KIND_D3D1) ? 8 : 7;
    HRESULT hr = ((F2)RVT(w, idx))(w->real, (DWORD)search, (DWORD)result);

    log_dwords("findsearch", search, search ? search[0] : 0ul);
    wsprintfA(line, "FindDevice -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

static HRESULT __stdcall fmt_cb(DWORD *sd, void *ctx)
{
    (void)ctx;
    log_sdesc("texfmt", sd);
    return 1;   /* D3DENUMRET_OK */
}

static HRESULT __stdcall d3d2_CreateDevice(Wrap *w, GUID *g, void *surf, void **out)
{
    char gt[48];
    char line[160];
    HRESULT hr = ((F3)RVT(w, 8))(w->real, (DWORD)g, (DWORD)surf, (DWORD)out);

    guid_text(g, gt);
    wsprintfA(line, "CreateDevice %s surface=%08lX -> hr=%08lX", gt, (DWORD)surf, hr);
    log_line(line);
    if (hr == 0 && out != 0 && *out != 0) {
        /* IDirect3DDevice2::EnumTextureFormats is slot 9. */
        HRESULT f = ((F2)((*(void ***)*out)[9]))(*out, (DWORD)fmt_cb, 0);

        wsprintfA(line, "  EnumTextureFormats (proxy's own call) -> hr=%08lX", f);
        log_line(line);
    }
    return hr;
}

/* ---- DirectX 6: IDirectDraw4 and IDirect3D3 ------------------------ */

SHIM5(dd4_SetDisplayMode, 21)
SHIM0(dd4_RestoreAllSurfaces, 25)
SHIM0(dd4_TestCooperativeLevel, 26)

static HRESULT __stdcall dd4_GetSurfaceFromDC(Wrap *w, DWORD dc, DWORD out)
{
    char line[80];
    HRESULT hr = ((F2)RVT(w, 24))(w->real, dc, out);

    wsprintfA(line, "GetSurfaceFromDC -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

static HRESULT __stdcall dd4_GetDeviceIdentifier(Wrap *w, DWORD *id, DWORD flags)
{
    char line[160];
    HRESULT hr = ((F2)RVT(w, 27))(w->real, (DWORD)id, flags);

    wsprintfA(line, "GetDeviceIdentifier flags=%08lX -> hr=%08lX driver=\"%s\" desc=\"%s\"",
              flags, hr, (hr == 0 && id) ? (char *)id : "",
              (hr == 0 && id) ? (char *)id + 512 : "");
    log_line(line);
    return hr;
}

static HRESULT __stdcall pf_cb(DWORD *pf, void *ctx)
{
    char line[200];

    wsprintfA(line, "  %s: size=%lu flags=%08lX fourcc=%08lX bits=%lu r=%08lX g=%08lX b=%08lX a=%08lX",
              (char *)ctx, pf[0], pf[1], pf[2], pf[3], pf[4], pf[5], pf[6], pf[7]);
    log_line(line);
    return 1;   /* D3DENUMRET_OK */
}

typedef struct PfCtx {
    HRESULT (__stdcall *cb)(DWORD *, void *);
    void *ctx;
} PfCtx;

static HRESULT __stdcall zfmt_cb(DWORD *pf, void *p)
{
    PfCtx *z = (PfCtx *)p;
    char line[200];
    HRESULT r = z->cb(pf, z->ctx);

    wsprintfA(line, "  zformat flags=%08lX bits=%lu zmask=%08lX stencil=%08lX -> app returned %ld",
              pf[1], pf[3], pf[5], pf[4], r);
    log_line(line);
    return r;
}

static HRESULT __stdcall d3d3_EnumZBufferFormats(Wrap *w, GUID *g, void *cb, void *ctx)
{
    char gt[48];
    char line[120];
    PfCtx z;
    HRESULT hr;

    z.cb = (HRESULT (__stdcall *)(DWORD *, void *))cb;
    z.ctx = ctx;
    guid_text(g, gt);
    wsprintfA(line, "EnumZBufferFormats %s:", gt);
    log_line(line);
    hr = ((F3)RVT(w, 10))(w->real, (DWORD)g, (DWORD)zfmt_cb, (DWORD)&z);
    wsprintfA(line, "EnumZBufferFormats -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

static HRESULT __stdcall d3d3_CreateDevice(Wrap *w, GUID *g, void *surf, void **out, void *outer)
{
    char gt[48];
    char line[160];
    HRESULT hr = ((F4)RVT(w, 8))(w->real, (DWORD)g, (DWORD)surf, (DWORD)out, (DWORD)outer);

    guid_text(g, gt);
    wsprintfA(line, "CreateDevice(3) on d3d %08lX %s surface=%08lX -> hr=%08lX", (DWORD)w->real, gt, (DWORD)surf, hr);
    log_line(line);
    if (hr == 0 && out != 0 && *out != 0) {
        /* IDirect3DDevice3::EnumTextureFormats is slot 8. */
        HRESULT f = ((F2)((*(void ***)*out)[8]))(*out, (DWORD)pf_cb, (DWORD)"texfmt");
        Wrap *dw;

        wsprintfA(line, "  EnumTextureFormats (proxy's own call) -> hr=%08lX", f);
        log_line(line);
        dw = wrap_new(*out, KIND_DEV3);
        if (dw != 0) {
            *out = dw;
            log_line("  device wrapped (kind 7)");
        }
    }
    return hr;
}

/* ---- IDirect3DDevice3 ---------------------------------------------- */

SHIM1(dev_GetStats, 4)
SHIM1(dev_AddViewport, 5)
SHIM1(dev_DeleteViewport, 6)
SHIM3(dev_NextViewport, 7)
SHIM0(dev_BeginScene, 9)
SHIM0(dev_EndScene, 10)
SHIM1(dev_GetDirect3D, 11)
SHIM1(dev_SetCurrentViewport, 12)
SHIM1(dev_GetCurrentViewport, 13)
SHIM2(dev_SetRenderTarget, 14)
SHIM1(dev_GetRenderTarget, 15)
SHIM3(dev_Begin, 16)
SHIM5(dev_BeginIndexed, 17)
SHIM1(dev_Vertex, 18)
SHIM1(dev_Index, 19)
SHIM1(dev_End, 20)
SHIM2(dev_GetRenderState, 21)
SHIM2(dev_SetRenderState, 22)
SHIM2(dev_GetLightState, 23)
SHIM2(dev_SetLightState, 24)
SHIM2(dev_SetTransform, 25)
SHIM2(dev_GetTransform, 26)
SHIM2(dev_MultiplyTransform, 27)
SHIM5(dev_DrawPrimitive, 28)
SHIM7(dev_DrawIndexedPrimitive, 29)
SHIM1(dev_SetClipStatus, 30)
SHIM1(dev_GetClipStatus, 31)
SHIM5(dev_DrawPrimitiveStrided, 32)
SHIM7(dev_DrawIndexedPrimitiveStrided, 33)
SHIM5(dev_DrawPrimitiveVB, 34)
SHIM5(dev_DrawIndexedPrimitiveVB, 35)
SHIM5(dev_ComputeSphereVisibility, 36)
SHIM2(dev_GetTexture, 37)
SHIM2(dev_SetTexture, 38)
SHIM3(dev_GetTextureStageState, 39)
SHIM3(dev_SetTextureStageState, 40)
SHIM1(dev_ValidateDevice, 41)

static HRESULT __stdcall dev_GetCaps(Wrap *w, DWORD *hal, DWORD *hel)
{
    char line[80];
    HRESULT hr = ((F2)RVT(w, 3))(w->real, (DWORD)hal, (DWORD)hel);

    wsprintfA(line, "dev GetCaps -> hr=%08lX", hr);
    log_line(line);
    if (hr == 0) {
        log_dwords("devhal", hal, hal ? hal[0] : 0ul);
    }
    return hr;
}

typedef struct TfCtx {
    HRESULT (__stdcall *cb)(DWORD *, void *);
    void *ctx;
} TfCtx;

static HRESULT __stdcall tf_cb(DWORD *pf, void *p)
{
    TfCtx *t = (TfCtx *)p;
    char line[200];
    HRESULT r = t->cb(pf, t->ctx);

    wsprintfA(line, "  app texfmt flags=%08lX bits=%lu r=%08lX g=%08lX b=%08lX a=%08lX -> app returned %ld",
              pf[1], pf[3], pf[4], pf[5], pf[6], pf[7], r);
    log_line(line);
    return r;
}

static HRESULT __stdcall dev_EnumTextureFormats(Wrap *w, void *cb, void *ctx)
{
    char line[80];
    TfCtx t;
    HRESULT hr;

    t.cb = (HRESULT (__stdcall *)(DWORD *, void *))cb;
    t.ctx = ctx;
    log_line("dev EnumTextureFormats (app):");
    hr = ((F2)RVT(w, 8))(w->real, (DWORD)tf_cb, (DWORD)&t);
    wsprintfA(line, "dev EnumTextureFormats -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

SHIM2(d3d3_CreateLight, 4)
SHIM2(d3d3_CreateMaterial, 5)
SHIM2(d3d3_CreateViewport, 6)
SHIM4(d3d3_CreateVertexBuffer, 9)
SHIM0(d3d3_EvictManagedTextures, 11)

static void *vt_dd1[23];
static void *vt_dd2[24];
static void *vt_dd4[28];
static void *vt_d3d1[9];
static void *vt_d3d2[9];
static void *vt_d3d3[12];
static void *vt_dev3[42];

static void vt_fill(void)
{
    void **v;
    int k;

    for (k = 0; k < 2; ++k) {
        v = k ? vt_dd2 : vt_dd1;
        v[0] = (void *)w_qi;
        v[1] = (void *)w_addref;
        v[2] = (void *)w_release;
        v[3] = (void *)dd_Compact;
        v[4] = (void *)dd_CreateClipper;
        v[5] = (void *)dd_CreatePalette;
        v[6] = (void *)dd_CreateSurface;
        v[7] = (void *)dd_DuplicateSurface;
        v[8] = (void *)dd_EnumDisplayModes;
        v[9] = (void *)dd_EnumSurfaces;
        v[10] = (void *)dd_FlipToGDISurface;
        v[11] = (void *)dd_GetCaps;
        v[12] = (void *)dd_GetDisplayMode;
        v[13] = (void *)dd_GetFourCCCodes;
        v[14] = (void *)dd_GetGDISurface;
        v[15] = (void *)dd_GetMonitorFrequency;
        v[16] = (void *)dd_GetScanLine;
        v[17] = (void *)dd_GetVerticalBlankStatus;
        v[18] = (void *)dd_Initialize;
        v[19] = (void *)dd_RestoreDisplayMode;
        v[20] = (void *)dd_SetCooperativeLevel;
        v[21] = k ? (void *)dd2_SetDisplayMode : (void *)dd1_SetDisplayMode;
        v[22] = (void *)dd_WaitForVerticalBlank;
    }
    vt_dd2[23] = (void *)dd2_GetAvailableVidMem;

    for (k = 0; k < 23; ++k) {
        vt_dd4[k] = vt_dd2[k];
    }
    vt_dd4[21] = (void *)dd4_SetDisplayMode;
    vt_dd4[23] = (void *)dd2_GetAvailableVidMem;
    vt_dd4[24] = (void *)dd4_GetSurfaceFromDC;
    vt_dd4[25] = (void *)dd4_RestoreAllSurfaces;
    vt_dd4[26] = (void *)dd4_TestCooperativeLevel;
    vt_dd4[27] = (void *)dd4_GetDeviceIdentifier;

    vt_d3d3[0] = (void *)w_qi;
    vt_d3d3[1] = (void *)w_addref;
    vt_d3d3[2] = (void *)w_release;
    vt_d3d3[3] = (void *)d3d_EnumDevices;
    vt_d3d3[4] = (void *)d3d3_CreateLight;
    vt_d3d3[5] = (void *)d3d3_CreateMaterial;
    vt_d3d3[6] = (void *)d3d3_CreateViewport;
    vt_d3d3[7] = (void *)d3d_FindDevice;
    vt_d3d3[8] = (void *)d3d3_CreateDevice;
    vt_d3d3[9] = (void *)d3d3_CreateVertexBuffer;
    vt_d3d3[10] = (void *)d3d3_EnumZBufferFormats;
    vt_d3d3[11] = (void *)d3d3_EvictManagedTextures;

    vt_dev3[0] = (void *)w_qi;
    vt_dev3[1] = (void *)w_addref;
    vt_dev3[2] = (void *)w_release;
    vt_dev3[3] = (void *)dev_GetCaps;
    vt_dev3[4] = (void *)dev_GetStats;
    vt_dev3[5] = (void *)dev_AddViewport;
    vt_dev3[6] = (void *)dev_DeleteViewport;
    vt_dev3[7] = (void *)dev_NextViewport;
    vt_dev3[8] = (void *)dev_EnumTextureFormats;
    vt_dev3[9] = (void *)dev_BeginScene;
    vt_dev3[10] = (void *)dev_EndScene;
    vt_dev3[11] = (void *)dev_GetDirect3D;
    vt_dev3[12] = (void *)dev_SetCurrentViewport;
    vt_dev3[13] = (void *)dev_GetCurrentViewport;
    vt_dev3[14] = (void *)dev_SetRenderTarget;
    vt_dev3[15] = (void *)dev_GetRenderTarget;
    vt_dev3[16] = (void *)dev_Begin;
    vt_dev3[17] = (void *)dev_BeginIndexed;
    vt_dev3[18] = (void *)dev_Vertex;
    vt_dev3[19] = (void *)dev_Index;
    vt_dev3[20] = (void *)dev_End;
    vt_dev3[21] = (void *)dev_GetRenderState;
    vt_dev3[22] = (void *)dev_SetRenderState;
    vt_dev3[23] = (void *)dev_GetLightState;
    vt_dev3[24] = (void *)dev_SetLightState;
    vt_dev3[25] = (void *)dev_SetTransform;
    vt_dev3[26] = (void *)dev_GetTransform;
    vt_dev3[27] = (void *)dev_MultiplyTransform;
    vt_dev3[28] = (void *)dev_DrawPrimitive;
    vt_dev3[29] = (void *)dev_DrawIndexedPrimitive;
    vt_dev3[30] = (void *)dev_SetClipStatus;
    vt_dev3[31] = (void *)dev_GetClipStatus;
    vt_dev3[32] = (void *)dev_DrawPrimitiveStrided;
    vt_dev3[33] = (void *)dev_DrawIndexedPrimitiveStrided;
    vt_dev3[34] = (void *)dev_DrawPrimitiveVB;
    vt_dev3[35] = (void *)dev_DrawIndexedPrimitiveVB;
    vt_dev3[36] = (void *)dev_ComputeSphereVisibility;
    vt_dev3[37] = (void *)dev_GetTexture;
    vt_dev3[38] = (void *)dev_SetTexture;
    vt_dev3[39] = (void *)dev_GetTextureStageState;
    vt_dev3[40] = (void *)dev_SetTextureStageState;
    vt_dev3[41] = (void *)dev_ValidateDevice;

    vt_d3d1[0] = (void *)w_qi;
    vt_d3d1[1] = (void *)w_addref;
    vt_d3d1[2] = (void *)w_release;
    vt_d3d1[3] = (void *)d3d1_Initialize;
    vt_d3d1[4] = (void *)d3d_EnumDevices;
    vt_d3d1[5] = (void *)d3d1_CreateLight;
    vt_d3d1[6] = (void *)d3d1_CreateMaterial;
    vt_d3d1[7] = (void *)d3d1_CreateViewport;
    vt_d3d1[8] = (void *)d3d_FindDevice;

    vt_d3d2[0] = (void *)w_qi;
    vt_d3d2[1] = (void *)w_addref;
    vt_d3d2[2] = (void *)w_release;
    vt_d3d2[3] = (void *)d3d_EnumDevices;
    vt_d3d2[4] = (void *)d3d2_CreateLight;
    vt_d3d2[5] = (void *)d3d2_CreateMaterial;
    vt_d3d2[6] = (void *)d3d2_CreateViewport;
    vt_d3d2[7] = (void *)d3d_FindDevice;
    vt_d3d2[8] = (void *)d3d2_CreateDevice;
}

static void **vt_for(int kind)
{
    switch (kind) {
    case KIND_DD1: return vt_dd1;
    case KIND_DD2: return vt_dd2;
    case KIND_D3D1: return vt_d3d1;
    case KIND_DD4: return vt_dd4;
    case KIND_D3D3: return vt_d3d3;
    case KIND_DEV3: return vt_dev3;
    default: return vt_d3d2;
    }
}

/* ---- exports ------------------------------------------------------- */

static FARPROC real_proc(const char *name)
{
    if (g_real == 0) {
        char path[MAX_PATH];

        GetSystemDirectoryA(path, sizeof(path));
        lstrcatA(path, "\\DDRAW.DLL");
        g_real = LoadLibraryA(path);
    }
    return g_real ? GetProcAddress(g_real, name) : 0;
}

HRESULT __stdcall DirectDrawCreate(GUID *g, void **out, void *outer)
{
    typedef HRESULT (__stdcall *T)(GUID *, void **, void *);
    T f = (T)real_proc("DirectDrawCreate");
    char gt[48];
    char line[120];
    HRESULT hr = f ? f(g, out, outer) : (HRESULT)0x80004005ul;

    guid_text(g, gt);
    if (hr == 0 && out != 0 && *out != 0) {
        Wrap *w = wrap_new(*out, KIND_DD1);

        if (w != 0) {
            *out = w;
        }
    }
    wsprintfA(line, "DirectDrawCreate %s -> hr=%08lX", gt, hr);
    log_line(line);
    return hr;
}

HRESULT __stdcall DirectDrawCreateClipper(DWORD flags, void **out, void *outer)
{
    typedef HRESULT (__stdcall *T)(DWORD, void **, void *);
    T f = (T)real_proc("DirectDrawCreateClipper");

    return f ? f(flags, out, outer) : (HRESULT)0x80004005ul;
}

typedef struct EnumCtx {
    void *cb;
    void *ctx;
} EnumCtx;

static BOOL __stdcall enum_cb(GUID *g, char *desc, char *name, void *p)
{
    EnumCtx *e = (EnumCtx *)p;
    char gt[48];
    char line[300];
    BOOL r = ((BOOL (__stdcall *)(GUID *, char *, char *, void *))e->cb)(g, desc, name, e->ctx);

    guid_text(g, gt);
    wsprintfA(line, "  ddraw device %s \"%s\" \"%s\" -> app returned %d", gt,
              desc ? desc : "", name ? name : "", r);
    log_line(line);
    return r;
}

static BOOL __stdcall enum_ex_cb(GUID *g, char *desc, char *name, void *p, HANDLE mon)
{
    EnumCtx *e = (EnumCtx *)p;
    char gt[48];
    char line[300];
    BOOL r = ((BOOL (__stdcall *)(GUID *, char *, char *, void *, HANDLE))e->cb)(g, desc, name, e->ctx, mon);

    guid_text(g, gt);
    wsprintfA(line, "  ddraw device (ex) %s \"%s\" \"%s\" -> app returned %d", gt,
              desc ? desc : "", name ? name : "", r);
    log_line(line);
    return r;
}

HRESULT __stdcall DirectDrawEnumerateA(void *cb, void *ctx)
{
    typedef HRESULT (__stdcall *T)(void *, void *);
    T f = (T)real_proc("DirectDrawEnumerateA");
    EnumCtx e;
    char line[80];
    HRESULT hr;

    e.cb = cb;
    e.ctx = ctx;
    log_line("DirectDrawEnumerateA:");
    hr = f ? f((void *)enum_cb, &e) : (HRESULT)0x80004005ul;
    wsprintfA(line, "DirectDrawEnumerateA -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

HRESULT __stdcall DirectDrawEnumerateExA(void *cb, void *ctx, DWORD flags)
{
    typedef HRESULT (__stdcall *T)(void *, void *, DWORD);
    T f = (T)real_proc("DirectDrawEnumerateExA");
    EnumCtx e;
    char line[80];
    HRESULT hr;

    pin_self();
    e.cb = cb;
    e.ctx = ctx;
    wsprintfA(line, "DirectDrawEnumerateExA flags=%08lX:", flags);
    log_line(line);
    hr = f ? f((void *)enum_ex_cb, &e, flags) : (HRESULT)0x80004005ul;
    wsprintfA(line, "DirectDrawEnumerateExA -> hr=%08lX", hr);
    log_line(line);
    return hr;
}

/*
 * The game makes its real DirectDraw object with CoCreateInstance
 * (CLSID_DirectDraw), which loads the system DDRAW.DLL from the registry
 * and never comes here. So the main module's import of CoCreateInstance
 * is pointed at this hook, which wraps a DirectDraw object it returns.
 */
static const GUID CLSID_DD = {0xD7B70EE0,0x4340,0x11CF,{0xB0,0x63,0x00,0x20,0xAF,0xC2,0xCD,0x35}};
typedef HRESULT (__stdcall *CoCreateT)(const GUID *, void *, DWORD, const GUID *, void **);
static CoCreateT g_cocreate;
static FARPROC *g_slot;

static HRESULT __stdcall hook_cocreate(const GUID *clsid, void *outer, DWORD ctx,
                                       const GUID *riid, void **out)
{
    char c[48];
    char i[48];
    char line[200];
    HRESULT hr = g_cocreate(clsid, outer, ctx, riid, out);
    int kind = 0;

    guid_text(clsid, c);
    guid_text(riid, i);
    if (hr == 0 && out != 0 && *out != 0 && same_guid(clsid, &CLSID_DD)) {
        if (same_guid(riid, &IID_DD1)) {
            kind = KIND_DD1;
        } else if (same_guid(riid, &IID_DD2)) {
            kind = KIND_DD2;
        }
        if (kind != 0) {
            Wrap *w = wrap_new(*out, kind);

            if (w != 0) {
                *out = w;
            }
        }
    }
    wsprintfA(line, "CoCreateInstance clsid=%s iid=%s -> hr=%08lX wrapped-as=%d",
              c, i, hr, kind);
    log_line(line);
    return hr;
}

/* The game's file opens, with the result: what it looks for and misses. */
typedef HANDLE (__stdcall *CreateFileT)(LPCSTR, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
static CreateFileT g_createfile;

static HANDLE __stdcall hook_createfile(LPCSTR name, DWORD access, DWORD share,
                                        void *sa, DWORD disp, DWORD flags, HANDLE tmpl)
{
    char line[400];
    HANDLE h = g_createfile(name, access, share, sa, disp, flags, tmpl);
    DWORD err = (h == INVALID_HANDLE_VALUE) ? GetLastError() : 0ul;

    wsprintfA(line, "CreateFileA \"%s\" access=%08lX disp=%lu -> %s err=%lu",
              name ? name : "(null)", access, disp,
              h == INVALID_HANDLE_VALUE ? "FAILED" : "ok", err);
    log_line(line);
    SetLastError(err);
    return h;
}

static void hook_one(BYTE *base, const char *dll, const char *fn, FARPROC hook, FARPROC *saved)
{
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *imp;
    HMODULE m = GetModuleHandleA(dll);
    FARPROC target;
    char line[160];

    if (m == 0) {
        return;
    }
    target = GetProcAddress(m, fn);
    nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    imp = (IMAGE_IMPORT_DESCRIPTOR *)(base +
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        FARPROC *slot = (FARPROC *)(base + imp->FirstThunk);

        for (; *slot != 0; ++slot) {
            DWORD old;

            if (*slot != target) {
                continue;
            }
            *saved = target;
            VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old);
            *slot = hook;
            VirtualProtect(slot, sizeof(*slot), old, &old);
            wsprintfA(line, "hook: %s import hooked", fn);
            log_line(line);
            return;
        }
    }
}

/* Why the game leaves: its debug text, message boxes and ExitProcess. */
typedef void (__stdcall *OdsT)(LPCSTR);
typedef int (__stdcall *MbT)(HWND, LPCSTR, LPCSTR, UINT);
typedef void (__stdcall *ExitT)(UINT);
static OdsT g_ods;
static MbT g_mb;
static ExitT g_exit;

static void __stdcall hook_ods(LPCSTR s)
{
    char line[300];

    wsprintfA(line, "OutputDebugString: %.250s", s ? s : "(null)");
    log_line(line);
    g_ods(s);
}

static int __stdcall hook_mb(HWND w, LPCSTR text, LPCSTR cap, UINT type)
{
    char line[400];

    wsprintfA(line, "MessageBoxA \"%.80s\": %.250s", cap ? cap : "", text ? text : "");
    log_line(line);
    return g_mb(w, text, cap, type);
}

static void __stdcall hook_exit(UINT code)
{
    char line[120];
    DWORD *frame;
    DWORD ret;

    /* The return address sits above the saved frame pointer. */
    __asm {
        mov frame, ebp
    }
    ret = frame[1];
    wsprintfA(line, "ExitProcess(%u) called from %08lX (exe base %08lX)", code, ret,
              (DWORD)GetModuleHandleA(0));
    log_line(line);
    g_exit(code);
}

static LONG __stdcall crash_filter(EXCEPTION_POINTERS *ep)
{
    char line[300];
    CONTEXT *c = ep->ContextRecord;
    BYTE *ip = (BYTE *)ep->ExceptionRecord->ExceptionAddress;

    wsprintfA(line, "EXCEPTION %08lX at %08lX eax=%08lX ebx=%08lX ecx=%08lX edx=%08lX esi=%08lX edi=%08lX ebp=%08lX esp=%08lX",
              ep->ExceptionRecord->ExceptionCode, (DWORD)ip, c->Eax, c->Ebx, c->Ecx,
              c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    log_line(line);
    if (!IsBadReadPtr(ip, 16)) {
        wsprintfA(line, "  code: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                  ip[0], ip[1], ip[2], ip[3], ip[4], ip[5], ip[6], ip[7], ip[8], ip[9], ip[10], ip[11]);
        log_line(line);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void hook_imports(void)
{
    SetUnhandledExceptionFilter(crash_filter);
    hook_one((BYTE *)GetModuleHandleA(0), "KERNEL32.DLL", "CreateFileA",
             (FARPROC)hook_createfile, (FARPROC *)&g_createfile);
    hook_one((BYTE *)GetModuleHandleA(0), "KERNEL32.DLL", "OutputDebugStringA",
             (FARPROC)hook_ods, (FARPROC *)&g_ods);
    hook_one((BYTE *)GetModuleHandleA(0), "USER32.DLL", "MessageBoxA",
             (FARPROC)hook_mb, (FARPROC *)&g_mb);
    hook_one((BYTE *)GetModuleHandleA(0), "KERNEL32.DLL", "ExitProcess",
             (FARPROC)hook_exit, (FARPROC *)&g_exit);
    {
    BYTE *base = (BYTE *)GetModuleHandleA(0);
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *imp;
    FARPROC target;
    HMODULE ole = GetModuleHandleA("OLE32.DLL");
    char line[120];

    if (ole == 0 || base == 0) {
        log_line("hook: OLE32 not loaded");
        return;
    }
    target = GetProcAddress(ole, "CoCreateInstance");
    nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    imp = (IMAGE_IMPORT_DESCRIPTOR *)(base +
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        FARPROC *slot = (FARPROC *)(base + imp->FirstThunk);

        for (; *slot != 0; ++slot) {
            DWORD old;

            if (*slot != target) {
                continue;
            }
            g_cocreate = (CoCreateT)target;
            g_slot = slot;
            VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old);
            *slot = (FARPROC)hook_cocreate;
            VirtualProtect(slot, sizeof(*slot), old, &old);
            wsprintfA(line, "hook: CoCreateInstance import at %08lX hooked", (DWORD)slot);
            log_line(line);
            return;
        }
    }
    log_line("hook: CoCreateInstance import not found");
    }
}

BOOL __stdcall V9xDdProxyEntry(HINSTANCE self, DWORD reason, LPVOID reserved)
{
    char line[160];
    char exe[MAX_PATH];
    char me[MAX_PATH];

    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        vt_fill();
        log_open(self);
        GetModuleFileNameA(0, exe, sizeof(exe));
        wsprintfA(line, "=== DDPROXY attached to %s", exe);
        log_line(line);
        g_self = self;
        (void)me;
        hook_imports();
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_slot != 0 && reserved == 0) {
            DWORD old;

            /* Freed while the process lives: put the import back. */
            VirtualProtect(g_slot, sizeof(*g_slot), PAGE_READWRITE, &old);
            *g_slot = (FARPROC)g_cocreate;
            VirtualProtect(g_slot, sizeof(*g_slot), old, &old);
            log_line("=== DDPROXY freed by the game: import restored");
        }
        log_line("=== DDPROXY detached");
        if (g_log != INVALID_HANDLE_VALUE) {
            CloseHandle(g_log);
        }
    }
    return TRUE;
}
