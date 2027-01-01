/*
 * V9XD9TR: a d3d9.dll that logs what a game asks of Direct3D 9 and what the
 * runtime answers, for a game that stops with no error from the driver
 * (GTA San Andreas on the Cezanne, docs\issues\2026-12-19-cezanne-gta-sa-
 * quits-before-menu.md). A measuring tool: dropped into the game's folder
 * as d3d9.dll for one run and removed after it, since a proxy left in place
 * changes what it measures (memory: a left-in d3d8 proxy made 3DMark fault
 * and run a third slower).
 *
 * It loads the real d3d9.dll from the system folder and passes
 * Direct3DCreate9 through. It then patches the vtables of the objects the
 * runtime returns (IDirect3D9, the device, textures, cube textures,
 * surfaces, vertex and index buffers): each method that returns an HRESULT
 * goes through a hook that calls the original and notes the answer. Every
 * creation, reset, device check and the first failures of every method go
 * to C:\V9XDIAG\V9XD9TR.LOG, one line each, with the call counts at exit.
 * Patching works because a game's d3d9.dll is private to its process (its
 * image base is 00400000, relocated); only this process's calls are seen.
 *
 * Every argument the hooked methods take is four bytes (pointers, DWORDs,
 * enums, a float as Clear's Z), so one hook shape per argument count
 * forwards them all. The first T_TRACE_CALLS device calls are all written;
 * F11 starts that again.
 */
#include <windows.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define T_LOG_PATH      V9X_DIAG_PATH("V9XD9TR.LOG")
#define T_LINES_MAX     160000ul
/* The first device calls, every one with its arguments: what a game draws
 * its first frames with (3DMark03's loading screen under the GPU vertex
 * path, docs\decisions\2026-12-21-gcn-hwvp-claim-first-3dmark03.md). */
#define T_TRACE_CALLS   15000ul
#define T_FAILS_LOGGED  20ul
/* A game may ask for a format every frame. */
#define T_CHECKS        300ul
#define T_PRESENT_EVERY 200ul

/* The classes whose vtables are patched, and their method counts. */
#define T_D3D   0u
#define T_DEV   1u
#define T_TEX   2u
#define T_CUBE  3u
#define T_SURF  4u
#define T_VB    5u
#define T_IB    6u
#define T_CLASSES 7u
#define T_METHODS 119u

static const char *const t_class_name[T_CLASSES] = {
    "d3d", "dev", "tex", "cube", "surf", "vb", "ib"
};
static const unsigned t_class_methods[T_CLASSES] = {
    17u, 119u, 22u, 22u, 17u, 14u, 14u
};

static void *t_orig[T_CLASSES][T_METHODS];
static void *t_hook[T_CLASSES][T_METHODS];
static void **t_vtable[T_CLASSES];
static DWORD t_calls[T_CLASSES][T_METHODS];
static DWORD t_fails[T_CLASSES][T_METHODS];

static HANDLE t_file = INVALID_HANDLE_VALUE;
static DWORD t_lines;
static DWORD t_presents;
static DWORD t_traced;
/* Set by a dynamic texture in video memory, what a film is played through:
 * from there every call of every class is written, T_FILM_CALLS of them
 * (Hitman: Blood Money ends at its first film, long after the first
 * T_TRACE_CALLS). */
#define T_FILM_CALLS    8000ul
#define T_USAGE_DYNAMIC 0x200ul
static int t_film;
static DWORD t_filmed;
/*
 * The last T_RING_ENTRIES calls, eight words each - a serial from 1, the
 * thread, class and method, the answer, four arguments - in a mapped file,
 * which Windows writes out even when the program is ended without a word
 * (tools\diag\d3d9_ring.py prints it).
 * The call it died in is not there: an entry is made as a call returns.
 */
#define T_RING_PATH     V9X_DIAG_PATH("V9XD9TR.RNG")
#define T_RING_ENTRIES  16384ul
static DWORD *t_ring;
static DWORD t_ring_next;

static void t_ring_open(void)
{
    HANDLE file = CreateFileA(T_RING_PATH, GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ, 0, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, 0);
    HANDLE map;

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    map = CreateFileMappingA(file, 0, PAGE_READWRITE, 0ul,
                             T_RING_ENTRIES * 32ul, 0);
    if (map != 0) {
        t_ring = (DWORD *)MapViewOfFile(map, FILE_MAP_WRITE, 0ul, 0ul, 0ul);
    }
}

/* The live device, whose table the runtime writes again at each state block
 * it records (F.E.A.R.), and how often it was hooked. */
static void *t_device;
static DWORD t_hooked;
static DWORD t_seconds;

static void t_patch(unsigned cls, void *object);
static CRITICAL_SECTION t_lock;
static HMODULE t_real;

static void t_write(const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    if (t_file == INVALID_HANDLE_VALUE || t_lines >= T_LINES_MAX) {
        return;
    }
    while (text[length] != '\0') {
        ++length;
    }
    EnterCriticalSection(&t_lock);
    ++t_lines;
    (void)WriteFile(t_file, text, length, &written, 0);
    LeaveCriticalSection(&t_lock);
}

static void t_line5(const char *what, DWORD hr, DWORD a, DWORD b, DWORD c,
                    DWORD d)
{
    char line[200];

    wsprintfA(line, "%lu %s hr=%08lX %08lX %08lX %08lX %08lX\r\n",
              GetTickCount(), what, hr, a, b, c, d);
    t_write(line);
}

/* Creations, resets and the device checks: every call. Others: failures,
 * the first T_FAILS_LOGGED of each method. */
static int t_always(unsigned cls, unsigned index)
{
    /* CheckDeviceFormat and CheckDeviceMultiSampleType go by T_CHECKS. */
    if (cls == T_D3D) {
        return (index != 10u && index != 11u) ||
               t_calls[cls][index] <= T_CHECKS;
    }
    if (cls == T_DEV) {
        return index == 13u || index == 16u || (index >= 23u && index <= 29u) ||
               index == 36u || index == 59u || index == 86u ||
               index == 91u || index == 106u || index == 118u;
    }
    return 0;
}

/*
 * The FPU as a call leaves it: its control word and, in the high half, the
 * tag word, FFFFh when its stack is empty; and MXCSR. A driver that leaves
 * them changed spoils the arithmetic of a program that says nothing.
 */
extern DWORD t_fpu_words(void);
#pragma aux t_fpu_words =           \
    "sub esp,28"                    \
    "fnstenv [esp]"                 \
    "fldenv [esp]"                  \
    "movzx eax,word ptr [esp]"      \
    "movzx edx,word ptr [esp+8]"    \
    "shl edx,16"                    \
    "or eax,edx"                    \
    "add esp,28"                    \
    __value [__eax] __modify [__edx];
extern DWORD t_mxcsr(void);
#pragma aux t_mxcsr =               \
    "push eax"                      \
    "db 0x0f,0xae,0x1c,0x24"        \
    "pop eax"                       \
    __value [__eax];

#ifdef V9X_TRACE_FPU
static void t_fpu(unsigned cls, unsigned index)
{
    static DWORD last = 0xfffffffful;
    static DWORD last_mxcsr = 0xfffffffful;
    static DWORD told;
    DWORD fpu = t_fpu_words();
    DWORD mxcsr = t_mxcsr() & ~0x3ful;  /* the sticky flags aside */

    if ((fpu != last || mxcsr != last_mxcsr) && told < 400ul) {
        ++told;
        t_line5("fpu now", (cls << 16) | index, last, fpu, last_mxcsr,
                mxcsr);
        last = fpu;
        last_mxcsr = mxcsr;
    }
}

#endif

static void t_note(unsigned cls, unsigned index, HRESULT hr, DWORD a,
                   DWORD b, DWORD c, DWORD d)
{
    char what[24];

#ifdef V9X_TRACE_FPU
    /* Off unless built in: F.E.A.R.'s PC stopped in the one run that had
     * it (2027-01-01), for a reason not known. */
    t_fpu(cls, index);
#endif
    if (t_ring != 0) {
        DWORD *entry = t_ring + 8ul * (t_ring_next++ % T_RING_ENTRIES);

        entry[0] = t_ring_next;
        entry[1] = GetCurrentThreadId();
        entry[2] = ((DWORD)cls << 16) | index;
        entry[3] = (DWORD)hr;
        entry[4] = a;
        entry[5] = b;
        entry[6] = c;
        entry[7] = d;
    }
    ++t_calls[cls][index];
    if (FAILED(hr)) {
        ++t_fails[cls][index];
    }
    if (cls != T_DEV && t_device != 0) {
        t_patch(T_DEV, t_device);
    }
    /* What is made after the film is for the scene behind it: the record
     * starts again, so that the first draws from it are in it. */
    if (t_film != 0 && cls == T_DEV &&
        ((index >= 25u && index <= 29u) || index == 86u || index == 91u ||
         index == 106u)) {
        t_filmed = 0ul;
    }
    /* TestCooperativeLevel answers lost devices: every one that is not OK. */
    if ((cls == T_DEV && index == 3u && hr != 0) || t_always(cls, index) ||
        (FAILED(hr) && t_fails[cls][index] <= T_FAILS_LOGGED) ||
        (t_film != 0 && t_filmed++ < T_FILM_CALLS) ||
        (cls == T_DEV && t_traced++ < T_TRACE_CALLS)) {
        wsprintfA(what, "%s.%u", t_class_name[cls], index);
        t_line5(what, (DWORD)hr, a, b, c, d);
        /* Within the traced calls: SetTransform's matrix (b) as float
         * bits, four rows; CreateVertexDeclaration's elements (a) as
         * D3DVERTEXELEMENT9 words, to D3DDECL_END (stream 0FFh). */
        if (cls == T_DEV && index == 44u && b != 0ul &&
            !IsBadReadPtr((const void *)b, 64u)) {
            const DWORD *m = (const DWORD *)b;
            unsigned r;

            for (r = 0u; r < 4u; ++r) {
                t_line5("  matrix", r, m[4u * r], m[4u * r + 1u],
                        m[4u * r + 2u], m[4u * r + 3u]);
            }
        }
        if (cls == T_DEV && index == 86u && a != 0ul) {
            const WORD *e = (const WORD *)a;
            unsigned n;

            for (n = 0u; n < 16u && !IsBadReadPtr(e, 8u); ++n, e += 4) {
                t_line5("  element", n, e[0], e[1], e[2] & 0xffu,
                        (DWORD)(e[2] >> 8) | ((DWORD)e[3] << 8));
                if (e[0] == 0xffu) {
                    break;
                }
            }
        }
    }
}

static void t_patch(unsigned cls, void *object)
{
    void **vtable;
    DWORD old;
    unsigned i;

    if (object == 0) {
        return;
    }
    vtable = *(void ***)object;
    /* By what is in it, not by its address: a device has its table in its
     * own memory, and F.E.A.R. makes one to measure the machine by, lets it
     * go and makes its real one in the same place (2027-01-01). */
    for (i = 0u; i < t_class_methods[cls]; ++i) {
        if (t_hook[cls][i] != 0) {
            if (vtable[i] == t_hook[cls][i]) {
                return;
            }
            break;
        }
    }
    if (t_vtable[cls] != 0 && t_vtable[cls] != vtable && cls != T_DEV) {
        if (t_seconds++ < 20ul) {
            t_line5("second-vtable", cls, (DWORD)vtable,
                    (DWORD)t_vtable[cls], 0ul, 0ul);
        }
        return;
    }
    if (!VirtualProtect(vtable, t_class_methods[cls] * sizeof(void *),
                        PAGE_READWRITE, &old)) {
        t_line5("protect-failed", cls, (DWORD)vtable, GetLastError(), 0ul,
                0ul);
        return;
    }
    for (i = 0u; i < t_class_methods[cls]; ++i) {
        if (t_hook[cls][i] != 0) {
            t_orig[cls][i] = vtable[i];
            vtable[i] = t_hook[cls][i];
        }
    }
    (void)VirtualProtect(vtable, t_class_methods[cls] * sizeof(void *), old,
                         &old);
    t_vtable[cls] = vtable;
    if (cls != T_DEV || t_hooked++ < 20ul) {
        t_line5("patched", cls, (DWORD)vtable, 0ul, 0ul, 0ul);
    }
}

/* Hook shapes: an HRESULT method of n four-byte arguments after `this`. */
#define T_ORIG(c, i) t_orig[c][i]
#define T_HOOK0(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *))T_ORIG(c, i))(s); \
  t_note(c, i, r, 0ul, 0ul, 0ul, 0ul); return r; }
#define T_HOOK1(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD))T_ORIG(c, i))(s, a); \
  t_note(c, i, r, a, 0ul, 0ul, 0ul); return r; }
#define T_HOOK2(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a, DWORD b) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD))T_ORIG(c, i)) \
      (s, a, b); \
  t_note(c, i, r, a, b, 0ul, 0ul); return r; }
#define T_HOOK3(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a, DWORD b, DWORD d3) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD)) \
      T_ORIG(c, i))(s, a, b, d3); \
  t_note(c, i, r, a, b, d3, 0ul); return r; }
#define T_HOOK4(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a, DWORD b, DWORD d3, \
                                  DWORD d4) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD)) \
      T_ORIG(c, i))(s, a, b, d3, d4); \
  t_note(c, i, r, a, b, d3, d4); return r; }
#define T_HOOK5(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a, DWORD b, DWORD d3, \
                                  DWORD d4, DWORD d5) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD, \
      DWORD))T_ORIG(c, i))(s, a, b, d3, d4, d5); \
  t_note(c, i, r, a, b, d3, d4); return r; }
#define T_HOOK6(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a, DWORD b, DWORD d3, \
                                  DWORD d4, DWORD d5, DWORD d6) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD, \
      DWORD, DWORD))T_ORIG(c, i))(s, a, b, d3, d4, d5, d6); \
  t_note(c, i, r, a, c == T_D3D ? d3 : b, c == T_D3D ? d5 : d3, \
         c == T_D3D ? d6 : d4); return r; }
#define T_HOOK8(c, n, i) \
static HRESULT __stdcall n##_h##i(void *s, DWORD a, DWORD b, DWORD d3, \
                                  DWORD d4, DWORD d5, DWORD d6, DWORD d7, \
                                  DWORD d8) \
{ HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD, \
      DWORD, DWORD, DWORD, DWORD))T_ORIG(c, i))(s, a, b, d3, d4, d5, d6, \
      d7, d8); \
  t_note(c, i, r, a, b, d3, d4); return r; }

/*
 * The generic hooks, by class: (index, argument count). The creations and
 * lookups that return an object to patch, Present, Reset and the counts
 * are written out below instead.
 */
#define T_D3D_LIST(X) \
    X(3, 1) X(5, 3) X(7, 4) X(8, 2) X(9, 5) X(10, 6) X(11, 6) X(12, 5) \
    X(13, 4)
#define T_DEV_LIST(X) \
    X(3, 0) X(5, 0) X(6, 1) X(8, 2) X(9, 1) X(10, 3) X(13, 2) \
    X(14, 2) X(19, 2) X(20, 1) X(30, 4) X(31, 2) X(32, 2) X(33, 2) \
    X(34, 5) X(35, 3) X(37, 2) X(39, 1) X(40, 1) X(41, 0) X(42, 0) X(43, 6) \
    X(44, 2) X(45, 2) X(46, 2) X(47, 1) X(48, 1) X(49, 1) X(50, 1) X(51, 2) \
    X(52, 2) X(53, 2) X(54, 2) X(55, 2) X(56, 2) X(57, 2) X(58, 2) X(59, 2) \
    X(60, 0) X(61, 1) X(62, 1) X(63, 1) X(64, 2) X(65, 2) X(66, 3) X(67, 3) \
    X(68, 3) X(69, 3) X(70, 1) X(71, 2) X(72, 2) X(73, 1) X(74, 1) X(75, 1) \
    X(76, 1) X(77, 1) X(79, 1) X(81, 3) X(82, 6) X(83, 4) X(84, 8) X(85, 6) \
    X(86, 2) X(87, 1) X(88, 1) X(89, 1) X(90, 1) X(91, 2) X(92, 1) X(93, 1) \
    X(94, 3) X(95, 3) X(96, 3) X(97, 3) X(98, 3) X(99, 3) X(100, 4) \
    X(101, 4) X(102, 2) X(103, 2) X(104, 1) X(105, 1) X(106, 2) X(107, 1) \
    X(108, 1) X(109, 3) X(110, 3) X(111, 3) X(112, 3) X(113, 3) X(114, 3) \
    X(115, 3) X(116, 3) X(117, 1) X(118, 2)
#define T_TEX_LIST(X)  X(14, 1) X(17, 2) X(19, 4) X(20, 1) X(21, 1)
#define T_CUBE_LIST(X) X(14, 1) X(17, 2) X(19, 5) X(20, 2) X(21, 2)
#define T_SURF_LIST(X) X(11, 2) X(12, 1) X(13, 3) X(14, 0) X(15, 1) X(16, 1)
#define T_VB_LIST(X)   X(11, 4) X(12, 0) X(13, 1)
#define T_IB_LIST(X)   X(11, 4) X(12, 0) X(13, 1)

#define T_DEF_D3D(i, k)  T_HOOK##k(T_D3D, d3d, i)
#define T_DEF_DEV(i, k)  T_HOOK##k(T_DEV, dev, i)
#define T_DEF_TEX(i, k)  T_HOOK##k(T_TEX, tex, i)
#define T_DEF_CUBE(i, k) T_HOOK##k(T_CUBE, cube, i)
#define T_DEF_SURF(i, k) T_HOOK##k(T_SURF, surf, i)
#define T_DEF_VB(i, k)   T_HOOK##k(T_VB, vb, i)
#define T_DEF_IB(i, k)   T_HOOK##k(T_IB, ib, i)
T_D3D_LIST(T_DEF_D3D)
T_DEV_LIST(T_DEF_DEV)
T_TEX_LIST(T_DEF_TEX)
T_CUBE_LIST(T_DEF_CUBE)
T_SURF_LIST(T_DEF_SURF)
T_VB_LIST(T_DEF_VB)
T_IB_LIST(T_DEF_IB)

/* D3DPRESENT_PARAMETERS as DWORDs: width, height, format, count, multi-
 * sample type and quality, swap effect, window, windowed, auto depth,
 * depth format, flags, refresh, interval. */
static void t_present_params(const char *what, HRESULT hr, const DWORD *p)
{
    char line[240];

    if (p == 0) {
        t_line5(what, (DWORD)hr, 0ul, 0ul, 0ul, 0ul);
        return;
    }
    wsprintfA(line, "%lu %s hr=%08lX %lux%lu fmt=%lu count=%lu ms=%lu/%lu "
              "swap=%lu windowed=%lu autodepth=%lu/%lu flags=%08lX "
              "refresh=%lu interval=%08lX\r\n",
              GetTickCount(), what, (DWORD)hr, p[0], p[1], p[2], p[3], p[4],
              p[5], p[6], p[8], p[9], p[10], p[11], p[12], p[13]);
    t_write(line);
}

/*
 * ValidateDevice, caught in the runtime's own code. D3DX asks it between two
 * rewrites of the device's table (ID3DXEffect::ValidateTechnique records a
 * state block first), where a hook in the table is gone. Each answer is a
 * line: the result, the passes, and the version of the vertex and the pixel
 * shader it was asked under; a refusal is followed by the code of both, for
 * the first few.
 */
static HRESULT (__stdcall *t_validate_real)(void *, DWORD *);
static DWORD t_validates;
static DWORD t_validates_refused;

static void t_shader_code(const char *what, void *shader, DWORD *version,
                          int whole)
{
    static DWORD code[2048];
    UINT bytes = sizeof(code);
    DWORD n;

    *version = 0ul;
    if (shader == 0) {
        return;
    }
    if (FAILED(((HRESULT (__stdcall *)(void *, void *, UINT *))
                (*(void ***)shader)[4])(shader, code, &bytes))) {
        *version = 1ul;
        return;
    }
    *version = code[0];
    if (whole) {
        for (n = 0ul; n < bytes / 4ul && n < 2040ul; n += 4ul) {
            t_line5(what, n, code[n], code[n + 1ul], code[n + 2ul],
                    code[n + 3ul]);
        }
    }
}

/*
 * Every state the runtime checks itself before it asks the driver: it
 * compares each render and sampler state with the caps and answers E_FAIL
 * for one the card does not claim (the code of d3d9.dll 4.09.00.0904).
 */
static void t_states(void *s)
{
    void **vtable = *(void ***)s;
    static DWORD caps[80];
    DWORD fog[3];
    DWORD stage;

    fog[0] = fog[1] = fog[2] = 0ul;
    (void)((HRESULT (__stdcall *)(void *, DWORD, DWORD *))vtable[58])(
        s, 36ul, &fog[0]);
    (void)((HRESULT (__stdcall *)(void *, DWORD, DWORD *))vtable[58])(
        s, 37ul, &fog[1]);
    (void)((HRESULT (__stdcall *)(void *, void *))vtable[7])(s, caps);
    t_line5("  fog-caps", caps[19], fog[0], fog[1], caps[16], caps[37]);
    for (stage = 0ul; stage < 76ul; stage += 4ul) {
        t_line5("  caps", stage, caps[stage], caps[stage + 1ul],
                caps[stage + 2ul], caps[stage + 3ul]);
    }
    for (stage = 0ul; stage < 212ul; stage += 4ul) {
        DWORD v[4];
        DWORD i;

        for (i = 0ul; i < 4ul; ++i) {
            v[i] = 0xeeeeeeeeul;
            (void)((HRESULT (__stdcall *)(void *, DWORD, DWORD *))vtable[58])(
                s, stage + i, &v[i]);
        }
        t_line5("  rs", stage, v[0], v[1], v[2], v[3]);
    }
    for (stage = 0ul; stage < 16ul; ++stage) {
        DWORD v[16];
        void *texture = 0;
        DWORD i;

        for (i = 0ul; i < 16ul; ++i) {
            v[i] = 0xeeeeeeeeul;
            if (i != 0ul && i < 14ul) {
                (void)((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD *))
                       vtable[68])(s, stage, i, &v[i]);
            }
        }
        (void)((HRESULT (__stdcall *)(void *, DWORD, void **))vtable[64])(
            s, stage, &texture);
        v[15] = (DWORD)texture;
        if (texture != 0) {
            (void)((ULONG (__stdcall *)(void *))(*(void ***)texture)[2])(
                texture);
        }
        for (i = 0ul; i < 16ul; i += 4ul) {
            t_line5("  ss", (stage << 8) | i, v[i], v[i + 1ul], v[i + 2ul],
                    v[i + 3ul]);
        }
    }
}

static HRESULT __stdcall t_validate(void *s, DWORD *passes)
{
    HRESULT r = t_validate_real(s, passes);
    void **vtable = *(void ***)s;
    void *vs = 0;
    void *ps = 0;
    DWORD vs_version;
    DWORD ps_version;
    int refused = FAILED(r);
    int whole = refused && t_validates_refused < 6ul;

    (void)((HRESULT (__stdcall *)(void *, void **))vtable[93])(s, &vs);
    (void)((HRESULT (__stdcall *)(void *, void **))vtable[108])(s, &ps);
    t_shader_code("  vs", vs, &vs_version, whole);
    t_shader_code("  ps", ps, &ps_version, whole);
    ++t_validates;
    if (refused) {
        ++t_validates_refused;
    }
    if (t_validates <= 4000ul) {
        t_line5("ValidateDevice", (DWORD)r, passes != 0 ? *passes : 0ul,
                vs_version, ps_version, t_validates_refused);
    }
    /* Every state at some refusals and some answers given. */
    if (refused ? (t_validates_refused <= 3ul ||
                   (t_validates_refused >= 12ul &&
                    (t_validates_refused % 24ul) == 12ul))
                : (t_validates - t_validates_refused) % 8ul == 1ul) {
        t_states(s);
    }
    if (vs != 0) {
        (void)((ULONG (__stdcall *)(void *))(*(void ***)vs)[2])(vs);
    }
    if (ps != 0) {
        (void)((ULONG (__stdcall *)(void *))(*(void ***)ps)[2])(ps);
    }
    return r;
}

/* As t_detour_create, for a device's ValidateDevice, once. */
static void t_detour_validate(void *device)
{
    static const BYTE prologue[5] = { 0x8b, 0xff, 0x55, 0x8b, 0xec };
    BYTE *target = (BYTE *)(*(void ***)device)[70];
    BYTE *trampoline;
    DWORD old;
    DWORD i;

    if (t_validate_real != 0) {
        if (target[0] != 0xe9) {
            t_line5("validate-other-target", 0ul, (DWORD)target, 0ul, 0ul,
                    0ul);
        }
        return;
    }
    for (i = 0ul; i < 5ul; ++i) {
        if (target[i] != prologue[i]) {
            t_line5("validate-prologue-differs", target[0], target[1],
                    target[2], target[3], target[4]);
            return;
        }
    }
    trampoline = (BYTE *)VirtualAlloc(0, 16ul, MEM_COMMIT | MEM_RESERVE,
                                      PAGE_EXECUTE_READWRITE);
    if (trampoline == 0 ||
        !VirtualProtect(target, 5ul, PAGE_EXECUTE_READWRITE, &old)) {
        t_line5("validate-not-detoured", GetLastError(), 0ul, 0ul, 0ul, 0ul);
        return;
    }
    for (i = 0ul; i < 5ul; ++i) {
        trampoline[i] = prologue[i];
    }
    trampoline[5] = 0xe9;
    *(DWORD *)(trampoline + 6) = (DWORD)((target + 5) - (trampoline + 10));
    t_validate_real = (HRESULT (__stdcall *)(void *, DWORD *))trampoline;
    target[0] = 0xe9;
    *(DWORD *)(target + 1) = (DWORD)((BYTE *)t_validate - (target + 5));
    (void)VirtualProtect(target, 5ul, old, &old);
    t_line5("validate-detoured", 0ul, (DWORD)target, (DWORD)trampoline, 0ul,
            0ul);
}

/* The written-out hooks. */
static HRESULT __stdcall d3d_h16(void *s, DWORD adapter, DWORD type,
                                 DWORD window, DWORD behavior, DWORD *params,
                                 void **device)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        DWORD *, void **))
                 T_ORIG(T_D3D, 16))(s, adapter, type, window, behavior,
                                    params, device);

    t_line5("d3d.16 CreateDevice", (DWORD)r, adapter, type, behavior,
            device != 0 ? (DWORD)*device : 0ul);
    t_present_params("  params", r, params);
    if (SUCCEEDED(r) && device != 0) {
        t_device = *device;
        t_detour_validate(t_device);
        t_patch(T_DEV, t_device);
    }
    ++t_calls[T_D3D][16];
    return r;
}

/*
 * D3DCAPS9 as the game is to see it: C:\V9XDIAG\V9XD9TR.CAP's lines of a
 * DWORD's index and its value, both in hex, over what the runtime gave. To
 * find which cap a program's choice hangs on without a driver for each.
 */
#define T_CAPS_PATH   V9X_DIAG_PATH("V9XD9TR.CAP")
#define T_CAPS_DWORDS 76ul

static DWORD t_hex(const char **at)
{
    DWORD value = 0ul;

    while (**at == ' ' || **at == '\r' || **at == '\n' || **at == '\t') {
        ++*at;
    }
    for (;; ++*at) {
        char c = **at;

        if (c >= '0' && c <= '9') {
            value = (value << 4) | (DWORD)(c - '0');
        } else if ((c | 32) >= 'a' && (c | 32) <= 'f') {
            value = (value << 4) | (DWORD)((c | 32) - 'a' + 10);
        } else {
            return value;
        }
    }
}

static void t_caps(DWORD *caps)
{
    char text[1024];
    const char *at = text;
    DWORD got = 0ul;
    DWORD index;
    DWORD value;
    HANDLE file = CreateFileA(T_CAPS_PATH, GENERIC_READ, FILE_SHARE_READ, 0,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    (void)ReadFile(file, text, sizeof(text) - 1ul, &got, 0);
    CloseHandle(file);
    text[got] = '\0';
    while (*at != '\0') {
        index = t_hex(&at);
        value = t_hex(&at);
        if (index < T_CAPS_DWORDS) {
            t_line5("  cap", index, caps[index], value, 0ul, 0ul);
            caps[index] = value;
        }
        while (*at == ' ' || *at == '\r' || *at == '\n') {
            ++at;
        }
    }
}

static HRESULT __stdcall d3d_h14(void *s, DWORD adapter, DWORD type,
                                 DWORD *caps)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD *))
                 T_ORIG(T_D3D, 14))(s, adapter, type, caps);

    t_note(T_D3D, 14, r, adapter, type, (DWORD)caps, 0ul);
    if (SUCCEEDED(r)) {
        t_caps(caps);
    }
    return r;
}

static HRESULT __stdcall dev_h7(void *s, DWORD *caps)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *))
                 T_ORIG(T_DEV, 7))(s, caps);

    t_note(T_DEV, 7, r, (DWORD)caps, 0ul, 0ul, 0ul);
    if (SUCCEEDED(r)) {
        t_caps(caps);
    }
    return r;
}

static ULONG __stdcall d3d_h2(void *s)
{
    ULONG r = ((ULONG (__stdcall *)(void *))T_ORIG(T_D3D, 2))(s);

    t_line5("d3d.2 Release", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    return r;
}

static ULONG __stdcall dev_h2(void *s)
{
    ULONG r = ((ULONG (__stdcall *)(void *))T_ORIG(T_DEV, 2))(s);

    ++t_calls[T_DEV][2];
    if (r == 0ul && s == t_device) {
        t_device = 0;
    }
    if (r <= 2ul) {
        t_line5("dev.2 Release", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    }
    return r;
}

static UINT __stdcall dev_h4(void *s)
{
    UINT r = ((UINT (__stdcall *)(void *))T_ORIG(T_DEV, 4))(s);

    /* F.E.A.R. asks every frame, and filled the log with it. */
    if (++t_calls[T_DEV][4] <= 50ul) {
        t_line5("dev.4 AvailableTextureMem", (DWORD)r, 0ul, 0ul, 0ul, 0ul);
    }
    return r;
}

static HRESULT __stdcall dev_h16(void *s, DWORD *params)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD *))T_ORIG(T_DEV, 16))
        (s, params);

    ++t_calls[T_DEV][16];
    t_present_params("dev.16 Reset", r, params);
    return r;
}

static HRESULT __stdcall dev_h17(void *s, DWORD a, DWORD b, DWORD c, DWORD d)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD))
                 T_ORIG(T_DEV, 17))(s, a, b, c, d);

    ++t_presents;
    ++t_calls[T_DEV][17];
    /* F11 held at a Present starts the record of every call again: a frame
     * far into a game. */
    if (GetAsyncKeyState(VK_F11) != 0) {
        t_traced = 0ul;
        t_lines = 0ul;
        t_line5("F11: every call from here", 0ul, t_presents, 0ul, 0ul, 0ul);
    }
    if (FAILED(r)) {
        ++t_fails[T_DEV][17];
    }
    if (t_presents <= 5ul || (t_presents % T_PRESENT_EVERY) == 0ul ||
        (FAILED(r) && t_fails[T_DEV][17] <= T_FAILS_LOGGED)) {
        t_line5("dev.17 Present", (DWORD)r, t_presents, a, b, c);
    }
    return r;
}

/* The creations: logged with every argument that says what was asked for,
 * and the object's class patched. */
static HRESULT __stdcall dev_h18(void *s, DWORD swap, DWORD index,
                                 DWORD type, void **surface)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, void **))
                 T_ORIG(T_DEV, 18))(s, swap, index, type, surface);

    t_note(T_DEV, 18, r, swap, index, type, 0ul);
    if (SUCCEEDED(r) && surface != 0) {
        t_patch(T_SURF, *surface);
    }
    return r;
}

static HRESULT __stdcall dev_h23(void *s, DWORD w, DWORD h, DWORD levels,
                                 DWORD usage, DWORD format, DWORD pool,
                                 void **texture, DWORD shared)
{
    char line[200];
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        DWORD, DWORD, void **, DWORD))
                 T_ORIG(T_DEV, 23))(s, w, h, levels, usage, format, pool,
                                    texture, shared);

    ++t_calls[T_DEV][23];
    if (FAILED(r)) {
        ++t_fails[T_DEV][23];
    }
    if (t_film != 0) {
        t_filmed = 0ul;
    }
    wsprintfA(line, "%lu dev.23 CreateTexture hr=%08lX %lux%lu levels=%lu "
              "usage=%08lX fmt=%08lX pool=%lu\r\n", GetTickCount(), (DWORD)r,
              w, h, levels, usage, format, pool);
    t_write(line);
    if (SUCCEEDED(r) && (usage & T_USAGE_DYNAMIC) != 0ul && pool == 0ul) {
        t_film = 1;
        t_filmed = 0ul;
        t_line5("film texture by thread", 0ul, GetCurrentThreadId(), 0ul,
                0ul, 0ul);
    }
    if (SUCCEEDED(r) && texture != 0) {
        t_patch(T_TEX, *texture);
    }
    return r;
}

static HRESULT __stdcall dev_h25(void *s, DWORD edge, DWORD levels,
                                 DWORD usage, DWORD format, DWORD pool,
                                 void **cube, DWORD shared)
{
    char line[200];
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        DWORD, void **, DWORD))
                 T_ORIG(T_DEV, 25))(s, edge, levels, usage, format, pool,
                                    cube, shared);

    ++t_calls[T_DEV][25];
    wsprintfA(line, "%lu dev.25 CreateCubeTexture hr=%08lX edge=%lu "
              "levels=%lu usage=%08lX fmt=%08lX pool=%lu\r\n", GetTickCount(),
              (DWORD)r, edge, levels, usage, format, pool);
    t_write(line);
    if (SUCCEEDED(r) && cube != 0) {
        t_patch(T_CUBE, *cube);
    }
    return r;
}

static HRESULT __stdcall dev_h26(void *s, DWORD length, DWORD usage,
                                 DWORD fvf, DWORD pool, void **buffer,
                                 DWORD shared)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        void **, DWORD))
                 T_ORIG(T_DEV, 26))(s, length, usage, fvf, pool, buffer,
                                    shared);

    t_note(T_DEV, 26, r, length, usage, fvf, pool);
    if (SUCCEEDED(r) && buffer != 0) {
        t_patch(T_VB, *buffer);
    }
    return r;
}

static HRESULT __stdcall dev_h27(void *s, DWORD length, DWORD usage,
                                 DWORD format, DWORD pool, void **buffer,
                                 DWORD shared)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        void **, DWORD))
                 T_ORIG(T_DEV, 27))(s, length, usage, format, pool, buffer,
                                    shared);

    t_note(T_DEV, 27, r, length, usage, format, pool);
    if (SUCCEEDED(r) && buffer != 0) {
        t_patch(T_IB, *buffer);
    }
    return r;
}

/* CreateRenderTarget (28) and CreateDepthStencilSurface (29): width,
 * height, format, multisample, quality, lockable or discard. */
static HRESULT t_surface8(unsigned index, void *s, DWORD w, DWORD h,
                          DWORD format, DWORD ms, DWORD quality, DWORD flag,
                          void **surface, DWORD shared)
{
    char line[200];
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        DWORD, DWORD, void **, DWORD))
                 T_ORIG(T_DEV, index))(s, w, h, format, ms, quality, flag,
                                       surface, shared);

    ++t_calls[T_DEV][index];
    wsprintfA(line, "%lu dev.%u hr=%08lX %lux%lu fmt=%08lX ms=%lu/%lu "
              "flag=%lu\r\n", GetTickCount(), index, (DWORD)r, w, h, format,
              ms, quality, flag);
    t_write(line);
    if (SUCCEEDED(r) && surface != 0) {
        t_patch(T_SURF, *surface);
    }
    return r;
}

static HRESULT __stdcall dev_h28(void *s, DWORD w, DWORD h, DWORD format,
                                 DWORD ms, DWORD quality, DWORD flag,
                                 void **surface, DWORD shared)
{
    return t_surface8(28u, s, w, h, format, ms, quality, flag, surface,
                      shared);
}

static HRESULT __stdcall dev_h29(void *s, DWORD w, DWORD h, DWORD format,
                                 DWORD ms, DWORD quality, DWORD flag,
                                 void **surface, DWORD shared)
{
    return t_surface8(29u, s, w, h, format, ms, quality, flag, surface,
                      shared);
}

static HRESULT __stdcall dev_h36(void *s, DWORD w, DWORD h, DWORD format,
                                 DWORD pool, void **surface, DWORD shared)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD,
                                        void **, DWORD))
                 T_ORIG(T_DEV, 36))(s, w, h, format, pool, surface, shared);

    t_note(T_DEV, 36, r, w, h, format, pool);
    if (SUCCEEDED(r) && surface != 0) {
        t_patch(T_SURF, *surface);
    }
    return r;
}

static HRESULT __stdcall dev_h38(void *s, DWORD index, void **surface)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, void **))
                 T_ORIG(T_DEV, 38))(s, index, surface);

    t_note(T_DEV, 38, r, index, 0ul, 0ul, 0ul);
    if (SUCCEEDED(r) && surface != 0) {
        t_patch(T_SURF, *surface);
    }
    return r;
}

static HRESULT __stdcall tex_h18(void *s, DWORD level, void **surface)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, void **))
                 T_ORIG(T_TEX, 18))(s, level, surface);

    t_note(T_TEX, 18, r, level, 0ul, 0ul, 0ul);
    if (SUCCEEDED(r) && surface != 0) {
        t_patch(T_SURF, *surface);
    }
    return r;
}

static HRESULT __stdcall cube_h18(void *s, DWORD face, DWORD level,
                                  void **surface)
{
    HRESULT r = ((HRESULT (__stdcall *)(void *, DWORD, DWORD, void **))
                 T_ORIG(T_CUBE, 18))(s, face, level, surface);

    t_note(T_CUBE, 18, r, face, level, 0ul, 0ul);
    if (SUCCEEDED(r) && surface != 0) {
        t_patch(T_SURF, *surface);
    }
    return r;
}

#define T_SET_D3D(i, k)  t_hook[T_D3D][i] = (void *)d3d_h##i;
#define T_SET_DEV(i, k)  t_hook[T_DEV][i] = (void *)dev_h##i;
#define T_SET_TEX(i, k)  t_hook[T_TEX][i] = (void *)tex_h##i;
#define T_SET_CUBE(i, k) t_hook[T_CUBE][i] = (void *)cube_h##i;
#define T_SET_SURF(i, k) t_hook[T_SURF][i] = (void *)surf_h##i;
#define T_SET_VB(i, k)   t_hook[T_VB][i] = (void *)vb_h##i;
#define T_SET_IB(i, k)   t_hook[T_IB][i] = (void *)ib_h##i;

static void t_fill_hooks(void)
{
    T_D3D_LIST(T_SET_D3D)
    T_DEV_LIST(T_SET_DEV)
    T_TEX_LIST(T_SET_TEX)
    T_CUBE_LIST(T_SET_CUBE)
    T_SURF_LIST(T_SET_SURF)
    T_VB_LIST(T_SET_VB)
    T_IB_LIST(T_SET_IB)
    t_hook[T_D3D][2] = (void *)d3d_h2;
    t_hook[T_D3D][14] = (void *)d3d_h14;
    t_hook[T_D3D][16] = (void *)d3d_h16;
    t_hook[T_DEV][7] = (void *)dev_h7;
    t_hook[T_DEV][2] = (void *)dev_h2;
    t_hook[T_DEV][4] = (void *)dev_h4;
    t_hook[T_DEV][16] = (void *)dev_h16;
    t_hook[T_DEV][17] = (void *)dev_h17;
    t_hook[T_DEV][18] = (void *)dev_h18;
    t_hook[T_DEV][23] = (void *)dev_h23;
    t_hook[T_DEV][25] = (void *)dev_h25;
    t_hook[T_DEV][26] = (void *)dev_h26;
    t_hook[T_DEV][27] = (void *)dev_h27;
    t_hook[T_DEV][28] = (void *)dev_h28;
    t_hook[T_DEV][29] = (void *)dev_h29;
    t_hook[T_DEV][36] = (void *)dev_h36;
    t_hook[T_DEV][38] = (void *)dev_h38;
    t_hook[T_TEX][18] = (void *)tex_h18;
    t_hook[T_CUBE][18] = (void *)cube_h18;
}

/* The real d3d9.dll's entry, looked up by name. */
static FARPROC t_real_proc(const char *name)
{
    return t_real != 0 ? GetProcAddress(t_real, name) : 0;
}

/* The real Direct3DCreate9, kept before the export table is patched. */
static void *(__stdcall *t_real_create)(UINT);

void *__stdcall V9xTraceCreate9(UINT sdk);

/*
 * Point the real module's export of Direct3DCreate9 at the hook, so a
 * caller that finds the real module itself (GTA SA's packed executable
 * restores its imports at run time and RenderWare loads d3d9.dll from
 * code; boot 238's first run never called the proxy's export) gets the
 * hook from GetProcAddress too. An export's address is an RVA, so the
 * hook's address minus the module's base, which wraps to it.
 */
static void t_patch_export(void)
{
    BYTE *base = (BYTE *)t_real;
    IMAGE_NT_HEADERS *nt;
    IMAGE_EXPORT_DIRECTORY *exports;
    DWORD *names;
    WORD *ordinals;
    DWORD *functions;
    DWORD old;
    DWORD i;

    if (base == 0) {
        return;
    }
    nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    exports = (IMAGE_EXPORT_DIRECTORY *)(base +
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT]
            .VirtualAddress);
    names = (DWORD *)(base + exports->AddressOfNames);
    ordinals = (WORD *)(base + exports->AddressOfNameOrdinals);
    functions = (DWORD *)(base + exports->AddressOfFunctions);
    for (i = 0ul; i < exports->NumberOfNames; ++i) {
        if (lstrcmpA((const char *)(base + names[i]), "Direct3DCreate9") ==
            0) {
            DWORD *slot = &functions[ordinals[i]];

            t_real_create = (void *(__stdcall *)(UINT))(base + *slot);
            if (!VirtualProtect(slot, sizeof(DWORD), PAGE_READWRITE, &old)) {
                t_line5("export-protect-failed", GetLastError(), (DWORD)slot,
                        0ul, 0ul, 0ul);
                return;
            }
            *slot = (DWORD)((BYTE *)V9xTraceCreate9 - base);
            (void)VirtualProtect(slot, sizeof(DWORD), old, &old);
            t_line5("export-patched", 0ul, (DWORD)t_real_create,
                    (DWORD)V9xTraceCreate9, (DWORD)slot, 0ul);
            return;
        }
    }
    t_line5("export-not-found", 0ul, (DWORD)base, 0ul, 0ul, 0ul);
}

/*
 * Detour the real Direct3DCreate9 itself, for a caller that took its
 * address before this DLL patched the export (boot 238's second run:
 * "d3d9.dll" by name answered the real module, and the game never called
 * the patched export). The function starts with the hot-patch prologue,
 * mov edi,edi; push ebp; mov ebp,esp (8B FF 55 8B EC), five bytes that
 * move anywhere: they go to a trampoline that jumps back past them, and a
 * JMP to the hook takes their place. Any other prologue: left alone.
 */
static void t_detour_create(void)
{
    static const BYTE prologue[5] = { 0x8b, 0xff, 0x55, 0x8b, 0xec };
    BYTE *target = (BYTE *)t_real_create;
    BYTE *trampoline;
    DWORD old;
    DWORD i;

    if (target == 0) {
        return;
    }
    for (i = 0ul; i < 5ul; ++i) {
        if (target[i] != prologue[i]) {
            t_line5("detour-prologue-differs", target[0], target[1],
                    target[2], target[3], target[4]);
            return;
        }
    }
    trampoline = (BYTE *)VirtualAlloc(0, 16ul, MEM_COMMIT | MEM_RESERVE,
                                      PAGE_EXECUTE_READWRITE);
    if (trampoline == 0) {
        t_line5("detour-alloc-failed", GetLastError(), 0ul, 0ul, 0ul, 0ul);
        return;
    }
    for (i = 0ul; i < 5ul; ++i) {
        trampoline[i] = prologue[i];
    }
    trampoline[5] = 0xe9;
    *(DWORD *)(trampoline + 6) = (DWORD)((target + 5) - (trampoline + 10));
    if (!VirtualProtect(target, 5ul, PAGE_EXECUTE_READWRITE, &old)) {
        t_line5("detour-protect-failed", GetLastError(), (DWORD)target, 0ul,
                0ul, 0ul);
        return;
    }
    target[0] = 0xe9;
    *(DWORD *)(target + 1) =
        (DWORD)((BYTE *)V9xTraceCreate9 - (target + 5));
    (void)VirtualProtect(target, 5ul, old, &old);
    t_real_create = (void *(__stdcall *)(UINT))trampoline;
    t_line5("detoured", 0ul, (DWORD)target, (DWORD)trampoline, 0ul, 0ul);
}

void *__stdcall V9xTraceCreate9(UINT sdk)
{
    void *(__stdcall *create)(UINT) = t_real_create;
    void *object;

    if (create == 0) {
        t_line5("no-real-Direct3DCreate9", 0ul, (DWORD)t_real, 0ul, 0ul, 0ul);
        return 0;
    }
    object = create(sdk);
    t_line5("Direct3DCreate9", 0ul, sdk, (DWORD)object, 0ul, 0ul);
    t_patch(T_D3D, object);
    return object;
}

/* D3DPERF: passed through for a game that asks for them by name. */
int __stdcall V9xTraceBeginEvent(DWORD colour, const WCHAR *name)
{
    int (__stdcall *f)(DWORD, const WCHAR *) =
        (int (__stdcall *)(DWORD, const WCHAR *))
        t_real_proc("D3DPERF_BeginEvent");

    return f != 0 ? f(colour, name) : 0;
}

int __stdcall V9xTraceEndEvent(void)
{
    int (__stdcall *f)(void) =
        (int (__stdcall *)(void))t_real_proc("D3DPERF_EndEvent");

    return f != 0 ? f() : 0;
}

DWORD __stdcall V9xTraceGetStatus(void)
{
    DWORD (__stdcall *f)(void) =
        (DWORD (__stdcall *)(void))t_real_proc("D3DPERF_GetStatus");

    return f != 0 ? f() : 0ul;
}

BOOL __stdcall V9xTraceQueryRepeatFrame(void)
{
    BOOL (__stdcall *f)(void) =
        (BOOL (__stdcall *)(void))t_real_proc("D3DPERF_QueryRepeatFrame");

    return f != 0 ? f() : FALSE;
}

void __stdcall V9xTraceSetMarker(DWORD colour, const WCHAR *name)
{
    void (__stdcall *f)(DWORD, const WCHAR *) =
        (void (__stdcall *)(DWORD, const WCHAR *))
        t_real_proc("D3DPERF_SetMarker");

    if (f != 0) {
        f(colour, name);
    }
}

void __stdcall V9xTraceSetOptions(DWORD options)
{
    void (__stdcall *f)(DWORD) =
        (void (__stdcall *)(DWORD))t_real_proc("D3DPERF_SetOptions");

    if (f != 0) {
        f(options);
    }
}

void __stdcall V9xTraceSetRegion(DWORD colour, const WCHAR *name)
{
    void (__stdcall *f)(DWORD, const WCHAR *) =
        (void (__stdcall *)(DWORD, const WCHAR *))
        t_real_proc("D3DPERF_SetRegion");

    if (f != 0) {
        f(colour, name);
    }
}

/* Every method called, with its failures, when the process ends. */
static void t_summary(void)
{
    char line[120];
    unsigned c;
    unsigned i;

    t_write("summary class.method calls fails\r\n");
    for (c = 0u; c < T_CLASSES; ++c) {
        for (i = 0u; i < t_class_methods[c]; ++i) {
            if (t_calls[c][i] != 0ul) {
                wsprintfA(line, "  %s.%u %lu %lu\r\n", t_class_name[c], i,
                          t_calls[c][i], t_fails[c][i]);
                t_write(line);
            }
        }
    }
}

BOOL __stdcall V9xTraceEntry(HINSTANCE instance, DWORD reason, LPVOID unused)
{
    char path[MAX_PATH];
    char line[MAX_PATH + 64];
    UINT length;

    (void)instance;
    (void)unused;
    if (reason == DLL_PROCESS_ATTACH) {
        InitializeCriticalSection(&t_lock);
        CreateDirectoryA(V9X_DIAG_DIR, 0);
        t_ring_open();
        t_file =CreateFileA(T_LOG_PATH, GENERIC_WRITE, FILE_SHARE_READ, 0,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (t_file != INVALID_HANDLE_VALUE) {
            (void)SetFilePointer(t_file, 0l, 0, FILE_END);
        }
        length = GetSystemDirectoryA(path, (UINT)sizeof(path) - 10u);
        lstrcpyA(path + length, "\\d3d9.dll");
        t_real = LoadLibraryA(path);
        wsprintfA(line, "%lu attach build=%s real=%s at %08lX self=%08lX "
                  "byname=%08lX cmd=%s\r\n",
                  GetTickCount(), V9X_BUILD_ID, path, (DWORD)t_real,
                  (DWORD)instance, (DWORD)GetModuleHandleA("d3d9.dll"),
                  GetCommandLineA());
        t_write(line);
        t_fill_hooks();
        if (t_real != 0 && t_real != (HMODULE)instance) {
            /* Pinned first: the game loads d3d9.dll once to check for it
             * and frees it, and the patches below must not outlive this
             * DLL. Boot 238's second run did, and the game jumped into
             * freed memory at the patched export (invalid page fault at
             * 030138C0, the owner's screenshot). A second reference that
             * is never released keeps it to the end of the process. */
            char self[MAX_PATH];

            if (GetModuleFileNameA((HMODULE)instance, self,
                                   (DWORD)sizeof(self)) != 0ul) {
                (void)LoadLibraryA(self);
            }
            t_patch_export();
            t_detour_create();
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        t_summary();
        t_write("detach\r\n");
        if (t_file != INVALID_HANDLE_VALUE) {
            CloseHandle(t_file);
            t_file = INVALID_HANDLE_VALUE;
        }
    }
    return TRUE;
}
