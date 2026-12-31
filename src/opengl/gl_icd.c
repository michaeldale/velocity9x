/*
 * V9XGL.DLL, the OpenGL installable client driver
 * (docs\plans\opengl-1.1-icd.md, Phase 3).
 *
 * The Drv* exports OPENGL32 calls, the contexts they create, and the GL
 * commands that are implemented so far: glClear through the HAL's render
 * interface, glFinish and glFlush likewise, and the state commands whose
 * whole effect is in src\opengl\gl_state.c (clear colour and depth,
 * viewport, scissor, masks, enables, errors). Every other slot of the
 * generated 336-entry table is a typed stub that records GL_INVALID_OPERATION
 * on the current context: a development placeholder, tracked in
 * docs\plans\opengl-1.1-requirements.md, never a silent success.
 *
 * Contexts come from DrvCreateLayerContext(hdc, 0) on 98SE (measured,
 * Phase 0.9) and DrvCreateContext elsewhere. One context is current per
 * thread, through the ICD's own TLS slot; a context current on another
 * thread cannot be made current here. A critical section guards the context
 * table and the device; GL commands on the current context take it too,
 * which is the plan's lock order: the ICD's section, then the Win16 mutex
 * inside each render-interface call, never the reverse.
 *
 * Pixel formats: the desktop's layout as the HAL's describe offers it
 * (565, 555 or X8R8G8B8), double-buffered, no alpha or accumulation;
 * format 1 with 16-bit depth, format 2 with the deeper depth buffer where
 * the engine takes a 32-bit cell (24 bits on Intel, 32 on the MGA-2164W),
 * and format 3 that cell with an 8-bit stencil where the engine has one
 * (Gen3, D24S8), and format 4 format 3 with 8 alpha bits where the engine
 * keeps a back buffer's alpha (render ABI 10's alpha_targets: the HD
 * 4600). When the engine offers no layout - the ViRGE on a 565
 * desktop - the ICD lists no formats and OPENGL32 serves its generic ones.
 *
 * Every Drv* call and every first call of a stub is appended to
 * C:\V9XDIAG\V9XGL.LOG with its process id. Per process, not shared.
 * Imports KERNEL32 and USER32 only; DirectDraw is loaded at run time.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/build.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/debug_switch.h"
#include "velocity9x/diag_log.h"
#include "gl_state.h"
#include "gl_surface.h"
#include "velocity9x/r3d_storage.h"
#include "gl_prim.h"
#include "gl_texture.h"
#include "gl_combine.h"
#include "gl_get.h"
#include "gl_pixels.h"
#include "gl_varray.h"
#include "gl_attrib.h"
#include "gl_dlist.h"

#define V9X_GL_API __stdcall
static void v9x_gl_stub_called(unsigned int slot);
#define V9X_GL_STUB_HOOK(slot) v9x_gl_stub_called(slot)
#define V9X_GL_DEFINE_STUBS
/* The census (v9x_gl_install_census): calls per implemented slot, and the
 * implementation each forwarder calls on. Sized before the header gives
 * the count; the assertion below holds them equal. */
#define V9X_GL_CENSUS_SLOTS 336u
static DWORD v9x_gl_census_calls[V9X_GL_CENSUS_SLOTS];
static void (V9X_GL_API *v9x_gl_census_targets[V9X_GL_CENSUS_SLOTS])(void);
/* The slot of the last command an application called, for naming the
 * command that raised an error (v9x_gl_error_seen). A display list's
 * replay is not counted, so an error inside one names glCallList(s). */
static unsigned int v9x_gl_census_last;
/* And the eight before it, oldest first from v9x_gl_census_ring_at: what
 * left the state the failing command met. */
#define V9X_GL_CENSUS_RING 8u
static unsigned short v9x_gl_census_ring[V9X_GL_CENSUS_RING];
static unsigned int v9x_gl_census_ring_at;
#define V9X_GL_CENSUS_HOOK(slot) \
    (v9x_gl_census_ring[v9x_gl_census_ring_at++ & \
                        (V9X_GL_CENSUS_RING - 1u)] = \
         (unsigned short)v9x_gl_census_last, \
     v9x_gl_census_last = (slot), ++v9x_gl_census_calls[slot])
#define V9X_GL_CENSUS_TARGET(slot) v9x_gl_census_targets[slot]
#define V9X_GL_DEFINE_CENSUS
/*
 * Display lists (docs\plans\opengl-display-lists-and-texgen.md): each
 * census forwarder of a compiled slot first offers the call to the
 * generated v9x_gl_save_<name>, which copies it into the list being
 * compiled (gl_dlist.c), and under GL_COMPILE returns without executing.
 * Outside glNewList/glEndList the cost is the one test of
 * V9X_GL_SAVING(). Replay calls the slot's implementation directly, so a
 * replayed call is neither counted again nor compiled again.
 */
static V9X_GL_DLISTS v9x_gl_dlists;
static void v9x_gl_dlist_copy(void *to, const void *from, v9x_u32 bytes);
static void v9x_gl_dlist_uncompiled(unsigned int slot);
/* What replay calls for each slot: its implementation, or its stub; set
 * with the census (v9x_gl_install_census). */
static void (V9X_GL_API *v9x_gl_replay_targets[V9X_GL_CENSUS_SLOTS])(void);
static void v9x_gl_replay_special(v9x_u32 slot, const v9x_u32 *args,
                                  v9x_u32 words);
static void v9x_gl_dlist_log(void);
static void v9x_gl_dlist_extension(unsigned int which, const char *name);
#define V9X_GL_DEFINE_SAVE
#define V9X_GL_SAVING() (v9x_gl_dlists.compiling_name != 0u)
#define V9X_GL_DLIST_NODE(slot, words) \
    v9x_gl_dlists_node(&v9x_gl_dlists, (slot), (words))
#define V9X_GL_DLIST_COPY(to, from, n) v9x_gl_dlist_copy((to), (from), (n))
#define V9X_GL_DLIST_COMPILE_ONLY() \
    (v9x_gl_dlists.compiling_mode == V9X_GL_COMPILE)
#define V9X_GL_DLIST_UNCOMPILED(slot) v9x_gl_dlist_uncompiled(slot)
#define V9X_GL_REPLAY_TARGET(slot) v9x_gl_replay_targets[slot]
#define V9X_GL_REPLAY_SPECIAL(slot, args, words) \
    v9x_gl_replay_special((slot), (args), (words))
#include "gl_dispatch_gen.h"

typedef char v9x_gl_assert_census_slots[
    V9X_GL_CENSUS_SLOTS == V9X_GL_SLOT_COUNT ? 1 : -1];

/* The ICD-side names of the runtime's types (Mesa gldrv.h, ReactOS icd.h). */
typedef ULONG V9X_DHGLRC;
typedef struct v9x_glcltproctable {
    int cEntries;
    V9X_GL_PROC entries[V9X_GL_SLOT_COUNT];
} V9X_GLCLTPROCTABLE;
typedef void (__stdcall *V9X_PFN_SETPROCTABLE)(V9X_GLCLTPROCTABLE *table);

#define V9X_GL_VENDOR     0x1F00u
#define V9X_GL_RENDERER   0x1F01u
#define V9X_GL_VERSION    0x1F02u
#define V9X_GL_EXTENSIONS 0x1F03u

#define V9X_GL_CONTEXTS_MAX 16u

/*
 * Triangles held across glEnd while nothing they are drawn with changes:
 * Quake 2 ends a primitive every two or three triangles, and each batch
 * through the render interface costs a lock, a validation and a
 * submission whatever its size. The batch keeps its own copy of the
 * texture description (its levels point at the object's images, which do
 * not change before it is drawn: every texture command, clear, read,
 * finish, flush, swap and context change draws it first) and the texture's
 * name, so its hardware copy is found by name when it is drawn.
 */
typedef struct v9x_gl_pending {
    V9X_R3D_ABI_TEXTURE texture;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    /* The second unit (GL_SGIS_multitexture), storage NONE without one,
     * kept the same way, and its s and t two floats a vertex. */
    V9X_R3D_ABI_TEXTURE texture1;
    V9X_R3D_ABI_LEVEL levels1[V9X_GL_TEXTURE_LEVELS];
    GLuint texture1_name;
    GLfloat texcoords1[2u * 3u * V9X_R3D_ABI_BATCH_MAX];
    V9X_R3D_ABI_STATE state;
    GLuint texture_name;
    unsigned int targets;
    /* Whether the batch's fragment alpha is read (alpha test, a source
     * alpha blend factor): what a texture stored with alpha one may
     * substitute for it (v9x_gl_tex_as_1555). */
    int alpha_used;
    v9x_u32 triangles;
    V9X_R3D_ABI_VERTEX vertices[3u * V9X_R3D_ABI_BATCH_MAX];
    /* Hardware T&L (docs\plans\hardware-tnl.md, step 3): the held batch is
     * the context's V9X_GL_TNL_HOLD, not `vertices`, when tnl is set;
     * `triangles` then counts its indices in threes. */
    int tnl;
} V9X_GL_PENDING;

/*
 * A held T&L batch, indexed: each vertex once, a list of indices into
 * them. Batches merge, as screen batches do, only under the same key,
 * viewport and cull, which are kept here because the state they came from
 * may change before the flush. When the engine refuses it, the CPU draws
 * it from these object vertices, 64 triangles at a time
 * (v9x_gl_prim_tnl_screen). scaled is where a hardware texture's
 * coordinate scale and REPLACE-as-MODULATE write their copies. One per
 * context, on the heap, made at the first make-current that wants T&L:
 * about 150 KB a context in the DLL's file otherwise, where Open Watcom
 * keeps the static contexts, and the S3 floppy's first disk has no room
 * for that. capture and elements are the pipeline's own capture storage
 * and element cache, and draws and requests the flush's segment records,
 * kept here for the same reason.
 *
 * Step 3b: a held batch is up to V9X_R3D_ABI_TNL_SEGMENTS_MAX segments,
 * each a run of batches drawn the same way - texture, fragment state and
 * constants - over its own ranges of the indices and vertices. The engine
 * draws them in one submission: Quake 3's T&L batches broke on texture or
 * state 54,943 times in one timedemo, each a batch of its own.
 */
typedef struct v9x_gl_tnl_segment {
    V9X_R3D_ABI_TEXTURE texture;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    GLuint texture_name;
    V9X_R3D_ABI_STATE state;
    int alpha_used;
    V9X_R3D_TNL_CONSTANTS constants;
    v9x_u32 first_index;
    v9x_u32 index_count;
    v9x_u32 first_vertex;
    v9x_u32 vertex_count;
} V9X_GL_TNL_SEGMENT;

typedef struct v9x_gl_tnl_hold {
    V9X_R3D_TNL_KEY key;
    V9X_R3D_ABI_TNL_DRAW frame;
    V9X_GL_TNL_SEGMENT segment[V9X_R3D_ABI_TNL_SEGMENTS_MAX];
    v9x_u32 segment_count;
    v9x_u32 vertex_count;
    v9x_u32 index_count;
    V9X_R3D_ABI_VERTEX vertices[V9X_R3D_ABI_TNL_VERTICES_MAX];
    V9X_R3D_ABI_VERTEX scaled[V9X_R3D_ABI_TNL_VERTICES_MAX];
    v9x_u16 indices[V9X_R3D_ABI_TNL_INDICES_MAX];
    /* A held batch's draws, one per segment, and the request's segment
     * records: built at flush, under the lock. */
    V9X_R3D_ABI_DRAW draws[V9X_R3D_ABI_TNL_SEGMENTS_MAX];
    V9X_R3D_ABI_TNL_SEGMENT requests[V9X_R3D_ABI_TNL_SEGMENTS_MAX];
    /* The pipeline's capture storage (gl_prim.h, tnl_vertices). */
    V9X_R3D_ABI_VERTEX capture[V9X_GL_TNL_VERTICES];
    v9x_u16 capture_indices[V9X_GL_TNL_INDICES];
    V9X_GL_TNL_ELEMENT elements[V9X_GL_TNL_ELEMENTS];
    /* Step 4: the normals beside capture and beside vertices, three floats
     * a vertex; the held ones are sent when the key is lit. */
    GLfloat capture_normals[V9X_GL_TNL_VERTICES * 3u];
    GLfloat normals[V9X_R3D_ABI_TNL_VERTICES_MAX * 3u];
} V9X_GL_TNL_HOLD;

typedef struct v9x_gl_context {
    int in_use;
    /* The thread it is current on, or zero. */
    DWORD owner;
    V9X_GL_DRAWABLE *drawable;
    int bound_once;
    V9X_GL_STATE state;
    V9X_GL_PIPELINE pipeline;
    V9X_GL_TEXTURES textures;
    /* Client state (2.8): the vertex arrays. */
    V9X_GL_ARRAYS arrays;
    /* The held T&L batch's storage (V9X_GL_TNL_HOLD), or null before the
     * context's first captured batch. */
    V9X_GL_TNL_HOLD *tnl_hold;
    /* Lighting state (gl_light.h), from the heap at the first glLight,
     * glLightModel, glMaterial or glColorMaterial; null is the initial
     * state. About 1 KB, kept out of the static contexts as the hold is. */
    V9X_GL_LIGHTING *lighting;
    /* The CPU path's lighting key and constants (gl_prim.h,
     * V9X_GL_CPU_LIGHT), about 1.5 KB from the heap at the first
     * make-current; null draws lit primitives off T&L unlit. */
    V9X_GL_CPU_LIGHT *cpu_light;
    /* glPushAttrib's and glPushClientAttrib's stacks, about 10 KB, from the
     * heap at the first push: in the context table they would be zeros in
     * the DLL's image, sixteen times over (the linker writes _BSS out;
     * docs/issues/2026-09-26-floppy-over-capacity-with-opengl-icd.md).
     * Their depths are in the state. */
    V9X_GL_ATTRIB_STACK *attribs;
    V9X_GL_PENDING pending;
    /* The levels a batch's texture names, valid for the draw call, and its
     * second unit's. */
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    V9X_R3D_ABI_LEVEL levels1[V9X_GL_TEXTURE_LEVELS];
} V9X_GL_CONTEXT;

static const char v9x_gl_build_id[] = "V9XGL build=" V9X_BUILD_ID;
static const char *const v9x_gl_slot_names[V9X_GL_SLOT_COUNT] = V9X_GL_SLOT_NAMES;
static V9X_GLCLTPROCTABLE v9x_gl_table = { V9X_GL_SLOT_COUNT, V9X_GL_DISPATCH_INIT };
static DWORD v9x_gl_slot_calls[V9X_GL_SLOT_COUNT];
static DWORD v9x_gl_sequence;

/* Texture copies made and refilled, failed batches by result, and the
 * time of the last periodic report. */
static DWORD v9x_gl_hw_creates;
static DWORD v9x_gl_hw_create_failures;
static DWORD v9x_gl_hw_uploads;
/* Of those, the ones that refilled only what changed. */
static DWORD v9x_gl_hw_partial_uploads;
static DWORD v9x_gl_hw_upload_kb;
/* Draws that sampled a square copy of a non-square or too-small image. */
static DWORD v9x_gl_hw_squared_draws;
/* Batches sent without an alpha test that could discard nothing. */
static DWORD v9x_gl_alpha_tests_dropped;
/* Triangles drawn unfogged because the engine refused their fog. */
static DWORD v9x_gl_fog_dropped;
static DWORD v9x_gl_stub_total;
/* A squared copy's draw: the batch with s and t scaled to the square, and
 * the second unit's coordinates scaled to its own. */
static V9X_R3D_ABI_VERTEX v9x_gl_scaled_vertices[3u * V9X_R3D_ABI_BATCH_MAX];
static GLfloat v9x_gl_scaled_tex1[2u * 3u * V9X_R3D_ABI_BATCH_MAX];
/* Batches and triangles drawn with two units, and the SGIS and ARB entry
 * points' first calls (logged once each). */
static DWORD v9x_gl_mtex_batches;
static DWORD v9x_gl_mtex_triangles;
/* Two-unit batches drawn in single-unit passes because nothing took them
 * whole, and those v9x_gl_prim_split could not split exactly. */
static DWORD v9x_gl_split_batches;
static DWORD v9x_gl_split_triangles;
static DWORD v9x_gl_split_declined;
static int v9x_gl_mtex_select_seen;
static int v9x_gl_mtex_coord_seen;
static int v9x_gl_arb_active_seen;
static int v9x_gl_arb_client_seen;
static int v9x_gl_arb_coord_seen;
#define V9X_GL_RESULT_SLOTS 10u
static DWORD v9x_gl_draw_failures[V9X_GL_RESULT_SLOTS];
static DWORD v9x_gl_failures_dumped;
/* Clears the interface did not do, by result, and how many were logged. */
static DWORD v9x_gl_clear_failures[V9X_GL_RESULT_SLOTS];
static DWORD v9x_gl_clear_failures_logged;
/* Drawable surfaces the HAL refused as a target (v9x_gl_target_recover),
 * and of those, the ones made again wider. */
static DWORD v9x_gl_targets_refused;
static DWORD v9x_gl_targets_padded;
static DWORD v9x_gl_report_last;
#define V9X_GL_REPORT_MS 10000ul

/*
 * Where a frame's time goes, per report interval: swaps (frames), and the
 * performance-counter ticks spent presenting, in the interface's draw and
 * in texture uploads. Only the low 32 bits of the counter are used; a
 * difference between two reads is right across one wrap, an hour at the
 * 1.19 MHz a Win98 PC counts at.
 */
static DWORD v9x_gl_swaps;
static DWORD v9x_gl_present_ticks;
static DWORD v9x_gl_upload_ticks;

static DWORD v9x_gl_ticks(void)
{
    LARGE_INTEGER now;

    if (!QueryPerformanceCounter(&now)) {
        return 0ul;
    }
    return now.LowPart;
}

/* Ticks as milliseconds without 64-bit arithmetic. */
static DWORD v9x_gl_ticks_ms(DWORD ticks)
{
    LARGE_INTEGER frequency;
    DWORD per_ms;

    if (!QueryPerformanceFrequency(&frequency) || frequency.HighPart != 0 ||
        frequency.LowPart < 1000ul) {
        return 0ul;
    }
    per_ms = frequency.LowPart / 1000ul;
    return ticks / per_ms;
}

/*
 * Where an OpenGL frame's time goes, by TSC (2026-10-01): the vertex
 * entry points (which include any flush a full batch triggers), every
 * flush, and inside a flush the window re-bind and the render
 * interface's draw; plus glBegin/glEnd and the swap. Half-Life's OpenGL
 * renderer ran at 40% of its Direct3D one on the netbook with the HAL
 * only a quarter of the frame; these say where the rest is.
 *
 * RDTSC as opcode bytes, like the HAL's (ddhal_internal.h), and only
 * after CPUID says the CPU has a TSC, with EFLAGS.ID probed first so a
 * CPU without CPUID is never asked. Each bucket is a lo/hi pair of
 * low-dword deltas, every one under a batch or a frame. The wall bucket
 * advances at every flush and swap, never seconds apart while drawing,
 * so it does not wrap either; the report converts with it.
 */
static DWORD v9x_gl_rdtsc_low(void);
#pragma aux v9x_gl_rdtsc_low = 0x0f 0x31 value [eax] modify exact [eax edx];
static DWORD v9x_gl_cpuid_present(void);
#pragma aux v9x_gl_cpuid_present = \
    0x9c 0x58 0x8b 0xc8 0x35 0x00 0x00 0x20 0x00 0x50 0x9d 0x9c 0x58 \
    0x51 0x9d 0x33 0xc1 0xc1 0xe8 0x15 0x83 0xe0 0x01 \
    value [eax] modify exact [eax ecx];
static DWORD v9x_gl_cpuid1_edx(void);
#pragma aux v9x_gl_cpuid1_edx = \
    0x53 0xb8 0x01 0x00 0x00 0x00 0x0f 0xa2 0x5b \
    value [edx] modify exact [eax ecx edx];
#define V9X_GL_CPUID1_EDX_TSC 0x00000010ul
/* A non-negative double as a DWORD, through fistp as gl_prim.c does: no
 * C runtime, so no __CHP. */
static long v9x_gl_tsc_to_long(double value);
#pragma aux v9x_gl_tsc_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];

#define V9X_GL_TSC_WALL            0u
#define V9X_GL_TSC_VERTEX          1u
#define V9X_GL_TSC_FLUSH           2u
#define V9X_GL_TSC_FLUSH_IN_VERTEX 3u
#define V9X_GL_TSC_BIND            4u
#define V9X_GL_TSC_IFACE           5u
#define V9X_GL_TSC_BEGINEND        6u
#define V9X_GL_TSC_SWAP            7u
#define V9X_GL_TSC_SINK            8u
#define V9X_GL_TSC_SINK_PREP       9u
/* The batch sink and Begin split further (2026-10-01): glBegin alone; in
 * the sink, the held batch drawn because this one differs or it is full,
 * the hold and vertex copy, and the prep's three parts. */
#define V9X_GL_TSC_BEGIN           10u
#define V9X_GL_TSC_SINK_FLUSH      11u
#define V9X_GL_TSC_SINK_COPY       12u
#define V9X_GL_TSC_PREP_TEXTURE    13u
#define V9X_GL_TSC_PREP_STATE      14u
#define V9X_GL_TSC_PREP_SAME       15u
/* The hardware copy (create, evict, upload) and render-interface draws
 * whose texture went to the CPU instead (2026-10-02, Serious Sam). */
#define V9X_GL_TSC_HWTEX           16u
#define V9X_GL_TSC_IFACE_CPU       17u
/* Entry points by kind (2026-10-05, Half-Life under multitexture): each
 * texture command whole, the held batch it draws first, the SGIS calls and
 * glEnable/glDisable/glIsEnabled. Each with a call count (entry line). The
 * ARB unit selections and glMultiTexCoord count with the SGIS ones. */
#define V9X_GL_TSC_TEXSUB          18u
#define V9X_GL_TSC_TEXIMAGE        19u
#define V9X_GL_TSC_TEXBIND         20u
#define V9X_GL_TSC_TEXPARAM        21u
#define V9X_GL_TSC_TEXENV          22u
#define V9X_GL_TSC_TEXOTHER        23u
#define V9X_GL_TSC_TEXFLUSH        24u
#define V9X_GL_TSC_SGIS_SELECT     25u
#define V9X_GL_TSC_SGIS_COORD      26u
#define V9X_GL_TSC_ENABLE          27u
#define V9X_GL_TSC_BUCKETS         28u

/* Why v9x_gl_hw_texture answered no, counted per call (2026-10-02) and
 * logged as the hwno line: the batch is then drawn from its CPU copy. */
#define V9X_GL_HWNO_NOT_CPU      0u   /* no CPU image, or no hw textures */
#define V9X_GL_HWNO_SQUARE_SIDE  1u   /* no square copy fits the limits  */
#define V9X_GL_HWNO_TOO_BIG      2u   /* past hw_texture_size_max        */
#define V9X_GL_HWNO_FORMAT       3u   /* a format the engine cannot take */
#define V9X_GL_HWNO_NO_OBJECT    4u
#define V9X_GL_HWNO_NO_RECORD    5u   /* HeapAlloc of the record failed  */
#define V9X_GL_HWNO_TABLE_FULL   6u   /* V9X_GL_HWTEX_MAX live records   */
#define V9X_GL_HWNO_UNUSABLE     7u   /* an earlier upload failed        */
#define V9X_GL_HWNO_BACKOFF      8u   /* waiting V9X_GL_HWTEX_RETRY uses */
#define V9X_GL_HWNO_MAKE_FAILED  9u   /* no surface even after evicting  */
#define V9X_GL_HWNO_SQUARE_ALLOC 10u
#define V9X_GL_HWNO_UPLOAD       11u
#define V9X_GL_HWNO_COUNT        12u
static DWORD v9x_gl_hwno[V9X_GL_HWNO_COUNT];
static DWORD v9x_gl_count_sinks;
static DWORD v9x_gl_tsc_state;  /* 0 unknown, 1 usable, 2 absent */
static DWORD v9x_gl_tsc[V9X_GL_TSC_BUCKETS * 2u];
/* Calls per bucket, for the entry line; reset with the buckets. */
static DWORD v9x_gl_tsc_calls[V9X_GL_TSC_BUCKETS];
/* The vertex pipeline's stage profile (V9X_GL_PIPELINE.profile), shared by
 * every context of the process and reported and cleared with the tsc line. */
static v9x_u32 v9x_gl_prim_profile[V9X_GL_PRIM_PROF_DWORDS];
static DWORD v9x_gl_tsc_wall_last;
static DWORD v9x_gl_tsc_wall_valid;
static DWORD v9x_gl_in_vertex;
static DWORD v9x_gl_count_vertices;
static DWORD v9x_gl_count_flushes;
static DWORD v9x_gl_count_draws;

static int v9x_gl_tsc_usable(void)
{
    if (v9x_gl_tsc_state == 0ul) {
        v9x_gl_tsc_state = 2ul;
        if (v9x_gl_cpuid_present() != 0ul &&
            (v9x_gl_cpuid1_edx() & V9X_GL_CPUID1_EDX_TSC) != 0ul) {
            v9x_gl_tsc_state = 1ul;
        }
    }
    return v9x_gl_tsc_state == 1ul;
}

static DWORD v9x_gl_tsc_begin(void)
{
    return v9x_gl_tsc_usable() ? v9x_gl_rdtsc_low() : 0ul;
}

static void v9x_gl_tsc_add(unsigned int bucket, DWORD delta)
{
    v9x_gl_tsc[bucket * 2u] += delta;
    if (v9x_gl_tsc[bucket * 2u] < delta) {
        ++v9x_gl_tsc[bucket * 2u + 1u];
    }
}

static void v9x_gl_tsc_end(unsigned int bucket, DWORD started)
{
    if (v9x_gl_tsc_usable()) {
        v9x_gl_tsc_add(bucket, v9x_gl_rdtsc_low() - started);
    }
}

/* Advance the wall bucket to now. */
static void v9x_gl_tsc_wall(void)
{
    DWORD now;

    if (!v9x_gl_tsc_usable()) {
        return;
    }
    now = v9x_gl_rdtsc_low();
    if (v9x_gl_tsc_wall_valid) {
        v9x_gl_tsc_add(V9X_GL_TSC_WALL, now - v9x_gl_tsc_wall_last);
    }
    v9x_gl_tsc_wall_last = now;
    v9x_gl_tsc_wall_valid = 1ul;
}

/* A bucket in milliseconds of the interval whose wall cycles and
 * GetTickCount milliseconds are given. */
static DWORD v9x_gl_tsc_ms(unsigned int bucket, double wall,
                           DWORD interval_ms)
{
    double cycles = (double)v9x_gl_tsc[bucket * 2u + 1u] * 4294967296.0 +
                    (double)v9x_gl_tsc[bucket * 2u];

    if (wall <= 0.0) {
        return 0ul;
    }
    return (DWORD)v9x_gl_tsc_to_long(cycles * (double)interval_ms / wall);
}

/* The same, for a vertex pipeline stage. */
static DWORD v9x_gl_prim_profile_ms(unsigned int stage, double wall,
                                    DWORD interval_ms)
{
    double cycles =
        (double)v9x_gl_prim_profile[stage * 2u + 1u] * 4294967296.0 +
        (double)v9x_gl_prim_profile[stage * 2u];

    if (wall <= 0.0) {
        return 0ul;
    }
    return (DWORD)v9x_gl_tsc_to_long(cycles * (double)interval_ms / wall);
}

static double v9x_gl_tsc_wall_cycles(void)
{
    v9x_gl_tsc_wall();
    return (double)v9x_gl_tsc[V9X_GL_TSC_WALL * 2u + 1u] * 4294967296.0 +
           (double)v9x_gl_tsc[V9X_GL_TSC_WALL * 2u];
}

static DWORD v9x_gl_tsc_bucket_ms(unsigned int bucket, DWORD interval_ms)
{
    if (!v9x_gl_tsc_usable()) {
        return 0ul;
    }
    return v9x_gl_tsc_ms(bucket, v9x_gl_tsc_wall_cycles(), interval_ms);
}

static void v9x_gl_tsc_log(DWORD interval_ms, DWORD swaps)
{
    /* The entry line is the longest: about 200 characters of format and
     * twenty numbers of up to ten digits. */
    char text[480];
    double wall;
    unsigned int i;

    if (!v9x_gl_tsc_usable()) {
        return;
    }
    wall = v9x_gl_tsc_wall_cycles();
    wsprintfA(text, "tsc frames=%lu wall-ms=%lu vertex-ms=%lu "
              "flush-in-vertex-ms=%lu flush-other-ms=%lu bind-ms=%lu "
              "iface-ms=%lu beginend-ms=%lu swap-ms=%lu vertices=%lu "
              "flushes=%lu draws=%lu sink-ms=%lu sink-prep-ms=%lu sinks=%lu",
              swaps,
              v9x_gl_tsc_ms(V9X_GL_TSC_WALL, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_VERTEX, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_FLUSH_IN_VERTEX, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_FLUSH, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_BIND, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_IFACE, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_BEGINEND, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_SWAP, wall, interval_ms),
              v9x_gl_count_vertices, v9x_gl_count_flushes,
              v9x_gl_count_draws,
              v9x_gl_tsc_ms(V9X_GL_TSC_SINK, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_SINK_PREP, wall, interval_ms),
              v9x_gl_count_sinks);
    v9x_gl_log(text);
    wsprintfA(text, "sink begin-ms=%lu flush-ms=%lu copy-ms=%lu "
              "prep-texture-ms=%lu prep-state-ms=%lu prep-same-ms=%lu",
              v9x_gl_tsc_ms(V9X_GL_TSC_BEGIN, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_SINK_FLUSH, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_SINK_COPY, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_PREP_TEXTURE, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_PREP_STATE, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_PREP_SAME, wall, interval_ms));
    v9x_gl_log(text);
    wsprintfA(text, "hwno hwtex-ms=%lu iface-cpu-ms=%lu not-cpu=%lu "
              "square-side=%lu too-big=%lu format=%lu no-object=%lu "
              "no-record=%lu table-full=%lu unusable=%lu backoff=%lu "
              "make-failed=%lu square-alloc=%lu upload=%lu",
              v9x_gl_tsc_ms(V9X_GL_TSC_HWTEX, wall, interval_ms),
              v9x_gl_tsc_ms(V9X_GL_TSC_IFACE_CPU, wall, interval_ms),
              v9x_gl_hwno[0], v9x_gl_hwno[1], v9x_gl_hwno[2],
              v9x_gl_hwno[3], v9x_gl_hwno[4], v9x_gl_hwno[5],
              v9x_gl_hwno[6], v9x_gl_hwno[7], v9x_gl_hwno[8],
              v9x_gl_hwno[9], v9x_gl_hwno[10], v9x_gl_hwno[11]);
    v9x_gl_log(text);
    for (i = 0u; i < V9X_GL_HWNO_COUNT; ++i) {
        v9x_gl_hwno[i] = 0ul;
    }
    wsprintfA(text, "prim transform-ms=%lu inside-ms=%lu window-ms=%lu "
              "assemble-ms=%lu history-ms=%lu fast=%lu clipped=%lu "
              "culled=%lu",
              v9x_gl_prim_profile_ms(V9X_GL_PRIM_PROF_TRANSFORM, wall,
                                     interval_ms),
              v9x_gl_prim_profile_ms(V9X_GL_PRIM_PROF_INSIDE, wall,
                                     interval_ms),
              v9x_gl_prim_profile_ms(V9X_GL_PRIM_PROF_WINDOW, wall,
                                     interval_ms),
              v9x_gl_prim_profile_ms(V9X_GL_PRIM_PROF_ASSEMBLE, wall,
                                     interval_ms),
              v9x_gl_prim_profile_ms(V9X_GL_PRIM_PROF_HISTORY, wall,
                                     interval_ms),
              v9x_gl_prim_profile[V9X_GL_PRIM_PROF_FAST],
              v9x_gl_prim_profile[V9X_GL_PRIM_PROF_CLIPPED],
              v9x_gl_prim_profile[V9X_GL_PRIM_PROF_CULLED]);
    v9x_gl_log(text);
    for (i = 0u; i < V9X_GL_PRIM_PROF_DWORDS; ++i) {
        v9x_gl_prim_profile[i] = 0ul;
    }
    wsprintfA(text, "entry texsub-ms=%lu/%lu teximage-ms=%lu/%lu "
              "bind-ms=%lu/%lu param-ms=%lu/%lu env-ms=%lu/%lu "
              "other-ms=%lu/%lu tex-flush-ms=%lu/%lu select-ms=%lu/%lu "
              "mtexcoord-ms=%lu/%lu enable-ms=%lu/%lu",
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXSUB, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXSUB],
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXIMAGE, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXIMAGE],
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXBIND, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXBIND],
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXPARAM, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXPARAM],
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXENV, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXENV],
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXOTHER, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXOTHER],
              v9x_gl_tsc_ms(V9X_GL_TSC_TEXFLUSH, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_TEXFLUSH],
              v9x_gl_tsc_ms(V9X_GL_TSC_SGIS_SELECT, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_SGIS_SELECT],
              v9x_gl_tsc_ms(V9X_GL_TSC_SGIS_COORD, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_SGIS_COORD],
              v9x_gl_tsc_ms(V9X_GL_TSC_ENABLE, wall, interval_ms),
              v9x_gl_tsc_calls[V9X_GL_TSC_ENABLE]);
    v9x_gl_log(text);
    for (i = 0u; i < V9X_GL_TSC_BUCKETS * 2u; ++i) {
        v9x_gl_tsc[i] = 0ul;
    }
    for (i = 0u; i < V9X_GL_TSC_BUCKETS; ++i) {
        v9x_gl_tsc_calls[i] = 0ul;
    }
    v9x_gl_count_vertices = 0ul;
    v9x_gl_count_flushes = 0ul;
    v9x_gl_count_draws = 0ul;
    v9x_gl_count_sinks = 0ul;
}
#define V9X_GL_FAILURES_DUMPED_MAX 6ul

static int v9x_gl_overrides_installed;
static CRITICAL_SECTION v9x_gl_lock;
static DWORD v9x_gl_tls = 0xfffffffful;
static V9X_GL_CONTEXT v9x_gl_contexts[V9X_GL_CONTEXTS_MAX];

/* The debug output switch (velocity9x\debug_switch.h): 0 until read, 1 off,
 * 2 on. */
static v9x_u32 v9x_gl_debug_state;

/* One line, appended: sequence, process, text. Open/append/close each time
 * so a process that dies mid-run leaves everything it logged. The file
 * rolls over to V9XGL.OLD at V9X_DIAG_LOG_LIMIT (diag_log.h). */
void v9x_gl_log(const char *text)
{
    HANDLE file;
    /* The longest text (the tsc entry line, under 480) plus the prefix. */
    char line[520];
    char old_path[MAX_PATH];
    DWORD written;
    int length;

    if (v9x_gl_debug_state == 0ul) {
        v9x_gl_debug_state = V9X_DEBUG_OUTPUT_READ() ? 2ul : 1ul;
    }
    if (v9x_gl_debug_state == 1ul) {
        return;
    }

    length = wsprintfA(line, "%lu pid=%08lX %s\r\n", ++v9x_gl_sequence,
                       GetCurrentProcessId(), text);
    file = CreateFileA(V9X_DIAG_GL_LOG, GENERIC_WRITE, FILE_SHARE_READ, 0,
                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    if (v9x_diag_log_must_roll(GetFileSize(file, 0), (v9x_u32)length,
                               V9X_DIAG_LOG_LIMIT)) {
        /* Renamed aside, or emptied when the rename fails, so the file
         * stays bounded either way. */
        CloseHandle(file);
        if (v9x_diag_log_old_path(V9X_DIAG_GL_LOG, old_path,
                                  sizeof(old_path))) {
            DeleteFileA(old_path);
            MoveFileA(V9X_DIAG_GL_LOG, old_path);
        }
        file = CreateFileA(V9X_DIAG_GL_LOG, GENERIC_WRITE, FILE_SHARE_READ, 0,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (file == INVALID_HANDLE_VALUE) {
            return;
        }
    }
    SetFilePointer(file, 0, 0, FILE_END);
    WriteFile(file, line, (DWORD)length, &written, 0);
    CloseHandle(file);
}

void v9x_gl_log3(const char *format, v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    char text[256];

    wsprintfA(text, format, a, b, c);
    v9x_gl_log(text);
}

/*
 * GL errors by the command that raised them (v9x_gl_error_hook): the
 * first of each (error, command) pair logged as it happens, "gl-error
 * 0502 in glPopMatrix", with the eight commands before it on a
 * "gl-error-before" line (what left the state it met), and every pair's
 * count at process exit. Until
 * 2026-12-03 an application's GL errors left no trace here: Minecraft
 * 1.0 on an HD 2500 printed INVALID_OPERATION after every frame, and
 * nothing said which command (report V9X-SEW31Q).
 */
#define V9X_GL_ERROR_PAIRS 32u

typedef struct v9x_gl_error_pair {
    unsigned int slot;
    GLenum error;
    DWORD count;
} V9X_GL_ERROR_PAIR;

static V9X_GL_ERROR_PAIR v9x_gl_error_pairs[V9X_GL_ERROR_PAIRS];
static unsigned int v9x_gl_error_pair_count;
static DWORD v9x_gl_errors_unlisted;

static void v9x_gl_error_seen(GLenum error)
{
    char text[96];
    unsigned int slot = v9x_gl_census_last;
    unsigned int index;

    for (index = 0u; index < v9x_gl_error_pair_count; ++index) {
        if (v9x_gl_error_pairs[index].slot == slot &&
            v9x_gl_error_pairs[index].error == error) {
            ++v9x_gl_error_pairs[index].count;
            return;
        }
    }
    if (v9x_gl_error_pair_count == V9X_GL_ERROR_PAIRS) {
        ++v9x_gl_errors_unlisted;
        return;
    }
    v9x_gl_error_pairs[v9x_gl_error_pair_count].slot = slot;
    v9x_gl_error_pairs[v9x_gl_error_pair_count].error = error;
    v9x_gl_error_pairs[v9x_gl_error_pair_count].count = 1ul;
    ++v9x_gl_error_pair_count;
    wsprintfA(text, "gl-error %04X in %s", (unsigned int)error,
              slot < V9X_GL_SLOT_COUNT ? v9x_gl_slot_names[slot] : "?");
    v9x_gl_log(text);
    {
        char before[400];
        int length = wsprintfA(before, "gl-error-before");
        unsigned int k;

        for (k = 0u; k < V9X_GL_CENSUS_RING; ++k) {
            unsigned int s = v9x_gl_census_ring[(v9x_gl_census_ring_at + k) &
                                                (V9X_GL_CENSUS_RING - 1u)];

            length += wsprintfA(before + length, " %s",
                                s < V9X_GL_SLOT_COUNT ? v9x_gl_slot_names[s]
                                                      : "-");
        }
        v9x_gl_log(before);
    }
}

static void v9x_gl_errors_log(void)
{
    char text[96];
    unsigned int index;

    for (index = 0u; index < v9x_gl_error_pair_count; ++index) {
        wsprintfA(text, "gl-errors %04X in %s count=%lu",
                  (unsigned int)v9x_gl_error_pairs[index].error,
                  v9x_gl_error_pairs[index].slot < V9X_GL_SLOT_COUNT
                      ? v9x_gl_slot_names[v9x_gl_error_pairs[index].slot]
                      : "?",
                  v9x_gl_error_pairs[index].count);
        v9x_gl_log(text);
    }
    if (v9x_gl_errors_unlisted != 0ul) {
        v9x_gl_log3("gl-errors unlisted=%lu", v9x_gl_errors_unlisted, 0ul,
                    0ul);
    }
}

/* The census at process exit: "census name=calls ..." for every
 * implemented slot that was called, as many lines as it takes, then the
 * count of them. A name is at most 26 characters and a count 10, so a
 * line is closed once it passes V9X_GL_CENSUS_LINE and stays inside
 * v9x_gl_log's 520. */
#define V9X_GL_CENSUS_LINE 400

static void v9x_gl_census_log(void)
{
    char text[480];
    int length = 0;
    DWORD slot;
    DWORD distinct = 0ul;

    for (slot = 0ul; slot < V9X_GL_SLOT_COUNT; ++slot) {
        if (v9x_gl_census_calls[slot] == 0ul) {
            continue;
        }
        ++distinct;
        if (length == 0) {
            length = wsprintfA(text, "census");
        }
        length += wsprintfA(text + length, " %s=%lu", v9x_gl_slot_names[slot],
                            v9x_gl_census_calls[slot]);
        if (length > V9X_GL_CENSUS_LINE) {
            v9x_gl_log(text);
            length = 0;
        }
    }
    if (length != 0) {
        v9x_gl_log(text);
    }
    v9x_gl_log3("census implemented-slots-called=%lu", distinct, 0ul, 0ul);
}

static V9X_GL_CONTEXT *v9x_gl_current(void)
{
    if (v9x_gl_tls == 0xfffffffful) {
        return 0;
    }
    return (V9X_GL_CONTEXT *)TlsGetValue(v9x_gl_tls);
}

static void v9x_gl_stub_called(unsigned int slot)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    /* A stub is not wrapped by the census, so it names itself, or its
     * INVALID_OPERATION would be laid on the command before it (it was,
     * on glBindTexture, for Minecraft's glCopyTexSubImage2D). */
    v9x_gl_census_ring[v9x_gl_census_ring_at++ & (V9X_GL_CENSUS_RING - 1u)] =
        (unsigned short)v9x_gl_census_last;
    v9x_gl_census_last = slot;
    if (context != 0) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
    }
    if (slot >= V9X_GL_SLOT_COUNT) {
        return;
    }
    ++v9x_gl_stub_total;
    if (v9x_gl_slot_calls[slot]++ == 0ul) {
        char text[128];

        wsprintfA(text, "stub first-call slot=%u %s", slot,
                  v9x_gl_slot_names[slot]);
        v9x_gl_log(text);
    }
}

/* ---- GL commands --------------------------------------------------- */

/* Whether the engine combines two textures in a draw, which is when
 * GL_SGIS_multitexture and GL_ARB_multitexture are offered
 * (docs\plans\gen3-sgis-multitexture.md,
 * docs\plans\opengl-arb-multitexture.md). */
static int v9x_gl_two_units(void)
{
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();

    return description != 0 && description->texture_units >= 2ul;
}

static const GLubyte * V9X_GL_API v9x_gl_get_string(GLenum name)
{
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();

    if (v9x_gl_current() == 0) {
        return 0;
    }
    switch (name) {
    case V9X_GL_VENDOR:
        return (const GLubyte *)"Velocity9x";
    case V9X_GL_RENDERER:
        return (const GLubyte *)(description != 0 ? description->renderer
                                                  : "Velocity9x");
    case V9X_GL_VERSION:
        return (const GLubyte *)"1.1.0";
    case V9X_GL_EXTENSIONS:
        /* With the trailing space: GLQuake looks for the name followed by
         * one (gl_vidnt.c:580), so it must not end the string bare.
         * GL_EXT_compiled_vertex_array needs nothing from the engine and is
         * offered on every one, as is GL_EXT_packed_pixels, which is
         * conversion at upload (gl_texture.c). Descent 3 uploads whole mip
         * chains only when it is offered; without it, five levels that
         * stop at 8x8, so its world drew untextured (issue 36). Only the
         * texture uploads take the packed types; glDrawPixels takes
         * UNSIGNED_BYTE alone, as before. Cube maps, combine and dot3
         * where the engine has the render interface's shader draw (render
         * ABI 11, docs\plans\opengl-doom3-arb-path.md step 4): drawn
         * there, they need no entry point of their own. GL_ARB_texture_
         * env_add is not offered: GL_ADD as a GL 1.1 mode is not taken. */
        if (v9x_gl_two_units() && description != 0 &&
            description->shader_stages != 0ul) {
            return (const GLubyte *)"GL_ARB_multitexture "
                                    "GL_ARB_texture_cube_map "
                                    "GL_ARB_texture_env_combine "
                                    "GL_ARB_texture_env_dot3 "
                                    "GL_EXT_compiled_vertex_array "
                                    "GL_EXT_packed_pixels "
                                    "GL_SGIS_multitexture ";
        }
        return (const GLubyte *)(v9x_gl_two_units()
                                     ? "GL_ARB_multitexture "
                                       "GL_EXT_compiled_vertex_array "
                                       "GL_EXT_packed_pixels "
                                       "GL_SGIS_multitexture "
                                     : "GL_EXT_compiled_vertex_array "
                                       "GL_EXT_packed_pixels ");
    default:
        v9x_gl_state_error(&v9x_gl_current()->state, V9X_GL_INVALID_ENUM);
        return 0;
    }
}

static GLenum V9X_GL_API v9x_gl_get_error(void)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    return context != 0 ? v9x_gl_state_get_error(&context->state)
                        : V9X_GL_NO_ERROR;
}

static void V9X_GL_API v9x_gl_clear_color(GLclampf red, GLclampf green,
                                          GLclampf blue, GLclampf alpha)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0) {
        v9x_gl_state_clear_color(&context->state, red, green, blue, alpha);
    }
}

static void V9X_GL_API v9x_gl_clear_depth(GLclampd depth)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0) {
        v9x_gl_state_clear_depth(&context->state, depth);
    }
}

static void V9X_GL_API v9x_gl_viewport(GLint x, GLint y, GLsizei width,
                                       GLsizei height)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0) {
        v9x_gl_state_viewport(&context->state, x, y, width, height);
    }
}

static void V9X_GL_API v9x_gl_scissor(GLint x, GLint y, GLsizei width,
                                      GLsizei height)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0) {
        v9x_gl_state_scissor(&context->state, x, y, width, height);
    }
}

static void V9X_GL_API v9x_gl_color_mask(GLboolean red, GLboolean green,
                                         GLboolean blue, GLboolean alpha)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0) {
        v9x_gl_state_color_mask(&context->state, red, green, blue, alpha);
    }
}

static void V9X_GL_API v9x_gl_depth_mask(GLboolean flag)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0) {
        v9x_gl_state_depth_mask(&context->state, flag);
    }
}

static void V9X_GL_API v9x_gl_enable(GLenum cap)
{
    DWORD started = v9x_gl_tsc_begin();
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 &&
        !v9x_gl_tex_enable_selected(&context->textures, cap, 1)) {
        v9x_gl_state_enable(&context->state, cap, 1);
    }
    ++v9x_gl_tsc_calls[V9X_GL_TSC_ENABLE];
    v9x_gl_tsc_end(V9X_GL_TSC_ENABLE, started);
}

static void V9X_GL_API v9x_gl_disable(GLenum cap)
{
    DWORD started = v9x_gl_tsc_begin();
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 &&
        !v9x_gl_tex_enable_selected(&context->textures, cap, 0)) {
        v9x_gl_state_enable(&context->state, cap, 0);
    }
    ++v9x_gl_tsc_calls[V9X_GL_TSC_ENABLE];
    v9x_gl_tsc_end(V9X_GL_TSC_ENABLE, started);
}

static GLboolean V9X_GL_API v9x_gl_is_enabled(GLenum cap)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    GLboolean enabled;

    if (context == 0) {
        return 0;
    }
    /* The client arrays are glIsEnabled's too (2.8), but not glEnable's. */
    if (v9x_gl_arrays_is_enabled(&context->arrays, cap, &enabled) ||
        v9x_gl_tex_is_enabled_selected(&context->textures, cap, &enabled)) {
        return enabled;
    }
    return v9x_gl_state_is_enabled(&context->state, cap);
}

/*
 * Re-bind the current context's window: the client area may have changed
 * size, and the surfaces with it. The first bind of a context also sets its
 * viewport and scissor (gl_state.c).
 */
static V9X_GL_DRAWABLE *v9x_gl_bind_window(V9X_GL_CONTEXT *context,
                                           HWND window)
{
    V9X_GL_DRAWABLE *drawable;
    v9x_u32 width;
    v9x_u32 height;
    int resized;

    drawable = v9x_gl_drawable_bind(window, &resized);
    if (drawable == 0) {
        return 0;
    }
    v9x_gl_drawable_size(drawable, &width, &height);
    v9x_gl_state_drawable(&context->state, width, height,
                          v9x_gl_device_format(), !context->bound_once);
    v9x_gl_state_depth_bits(&context->state,
                            v9x_gl_drawable_depth_bits(drawable));
    v9x_gl_state_stencil_bits(&context->state,
                              v9x_gl_drawable_stencil_bits(drawable));
    v9x_gl_state_alpha_bits(&context->state,
                            v9x_gl_drawable_alpha_bits(drawable));
    context->bound_once = 1;
    context->drawable = drawable;
    return drawable;
}

/* The window a drawable belongs to is the one DrvSetContext was handed; it
 * is kept on the context so a command can re-bind after a resize. */
static HWND v9x_gl_context_window(const V9X_GL_CONTEXT *context);

/* describe again after a mode change, dropping every texture copy. */
static int v9x_gl_redescribe_all(void);
/* Draw the context's held batch, if any. */
static void v9x_gl_pending_flush(V9X_GL_CONTEXT *context);
static int v9x_gl_flush_tnl(V9X_GL_CONTEXT *context, V9X_GL_PENDING *pending);
/* The surface a colour buffer (V9X_GL_DRAW_*) is drawn in. */
static void *v9x_gl_drawable_target(V9X_GL_DRAWABLE *drawable,
                                    unsigned int which);

/*
 * After a clear or draw came back INVALID: whether the HAL refuses the
 * drawable's surface as a target, and if so its surfaces made again wider
 * (v9x_gl_drawable_pad), for the caller to retry. Non-zero when they were.
 *
 * INVALID is the interface's answer to a malformed request, and also the
 * HAL's to a target its engine will not bind (v9x_r3d_bind); Trinity's
 * 360-pixel 16 bpp back buffer got it at every clear and draw, all
 * dropped (2026-11-08). The two are told apart by a clear that writes
 * nothing: no colour, no depth, the target alone, which the HAL binds and
 * then leaves untouched (r3d_clear.c). Only a refusal of that pads, so a
 * malformed batch never costs the back buffer's contents.
 */
static int v9x_gl_target_recover(V9X_GL_DRAWABLE *drawable, unsigned int which)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_R3D_ABI_CLEAR probe;
    unsigned int i;

    if (iface == 0 || description == 0 || drawable == 0) {
        return 0;
    }
    for (i = 0u; i < sizeof(probe); ++i) {
        ((BYTE *)&probe)[i] = 0u;
    }
    probe.struct_bytes = sizeof(probe);
    probe.generation = description->generation;
    probe.target.surface = v9x_gl_drawable_target(drawable, which);
    if (probe.target.surface == 0 ||
        iface->clear(&probe) != V9X_R3D_RESULT_INVALID) {
        return 0;
    }
    ++v9x_gl_targets_refused;
    if (!v9x_gl_drawable_pad(drawable)) {
        return 0;
    }
    ++v9x_gl_targets_padded;
    return 1;
}

static void V9X_GL_API v9x_gl_clear(GLbitfield mask)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_GL_DRAWABLE *drawable;
    V9X_GL_CLEAR_PLAN plan;
    V9X_R3D_ABI_CLEAR clear;
    V9X_R3D_ABI_RECT rect;
    v9x_u32 result;
    unsigned int targets;
    unsigned int pass;
    v9x_u32 depth_pending;
    v9x_u32 stencil_pending;

    if (context == 0 || iface == 0) {
        return;
    }
    v9x_gl_pending_flush(context);
    EnterCriticalSection(&v9x_gl_lock);
    drawable = v9x_gl_bind_window(context, v9x_gl_context_window(context));
    if (drawable == 0) {
        v9x_gl_state_error(&context->state, V9X_GL_OUT_OF_MEMORY);
        LeaveCriticalSection(&v9x_gl_lock);
        return;
    }
    if (!v9x_gl_state_clear(&context->state, mask, 1, &plan)) {
        LeaveCriticalSection(&v9x_gl_lock);
        return;
    }
    rect.left = plan.rect_left;
    rect.top = plan.rect_top;
    rect.right = plan.rect_right;
    rect.bottom = plan.rect_bottom;
    clear.struct_bytes = sizeof(clear);
    clear.color_value = plan.color_value;
    clear.depth_value = plan.depth_value;
    clear.write_mask = plan.write_mask;
    clear.rects = &rect;
    clear.rect_count = 1ul;
    /* ABI 9: the stencil's value and write mask, as the buffer's bits hold
     * them (v9x_gl_state_clear). */
    clear.clear_stencil = 0ul;
    clear.stencil_value = plan.stencil_value;
    clear.stencil_write_mask = plan.stencil_write_mask;

    /*
     * Each colour buffer the draw buffer names (4.2.3 clears those), the
     * shared depth buffer with the first of them only. With GL_NONE the
     * colour is not cleared but the depth still is, against the back
     * buffer's surface, which the interface needs as a target.
     */
    targets = v9x_gl_state_draw_targets(&context->state);
    depth_pending = plan.clear_depth;
    /* The stencil lives in the depth buffer's cells and goes with it. */
    stencil_pending = plan.clear_stencil;
    for (pass = 0u; pass < 2u; ++pass) {
        unsigned int which = pass == 0u ? V9X_GL_DRAW_BACK
                                        : V9X_GL_DRAW_FRONT;
        int colour = (targets & which) != 0u && plan.clear_color != 0ul;

        if (!colour && !(pass == 1u && (depth_pending != 0ul ||
                                        stencil_pending != 0ul))) {
            continue;
        }
        clear.generation = description->generation;
        clear.target.surface = colour
            ? v9x_gl_drawable_target(drawable, which)
            : v9x_gl_drawable_back(drawable);
        clear.depth.surface = v9x_gl_drawable_depth(drawable);
        clear.clear_color = colour ? 1ul : 0ul;
        clear.clear_depth = depth_pending;
        clear.write_depth = depth_pending;
        clear.clear_stencil = stencil_pending;
        if (clear.target.surface == 0) {
            v9x_gl_state_error(&context->state, V9X_GL_OUT_OF_MEMORY);
            continue;
        }
        if (clear.clear_color == 0ul && clear.clear_depth == 0ul &&
            clear.clear_stencil == 0ul) {
            continue;
        }
        result = iface->clear(&clear);
        if (result == V9X_R3D_RESULT_STALE && v9x_gl_redescribe_all()) {
            /* A mode change: new generation, and the surfaces made again. */
            drawable = v9x_gl_bind_window(context,
                                          v9x_gl_context_window(context));
            if (drawable == 0) {
                break;
            }
            clear.generation = description->generation;
            clear.target.surface = colour
                ? v9x_gl_drawable_target(drawable, which)
                : v9x_gl_drawable_back(drawable);
            clear.depth.surface = v9x_gl_drawable_depth(drawable);
            result = clear.target.surface != 0 ? iface->clear(&clear)
                                               : V9X_R3D_RESULT_NO_MEMORY;
        }
        if (result == V9X_R3D_RESULT_INVALID &&
            v9x_gl_target_recover(drawable, colour ? which
                                                   : V9X_GL_DRAW_BACK)) {
            clear.target.surface = colour
                ? v9x_gl_drawable_target(drawable, which)
                : v9x_gl_drawable_back(drawable);
            clear.depth.surface = v9x_gl_drawable_depth(drawable);
            result = clear.target.surface != 0 ? iface->clear(&clear)
                                               : V9X_R3D_RESULT_NO_MEMORY;
        }
        if (result != V9X_R3D_RESULT_OK) {
            /* Counted, and the first few logged: a clear the HAL refuses
             * is refused every frame. */
            ++v9x_gl_clear_failures[result < V9X_GL_RESULT_SLOTS ? result
                                                                 : 0u];
            if (v9x_gl_clear_failures_logged < V9X_GL_FAILURES_DUMPED_MAX) {
                ++v9x_gl_clear_failures_logged;
                v9x_gl_log3("glClear result=%lu mask=%08lX", result,
                            (v9x_u32)mask, 0ul);
            }
            continue;
        }
        depth_pending = 0ul;
        stencil_pending = 0ul;
        if (colour && which == V9X_GL_DRAW_FRONT) {
            v9x_gl_drawable_show_front(drawable);
        }
    }
    LeaveCriticalSection(&v9x_gl_lock);
}

static void V9X_GL_API v9x_gl_finish(void)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    v9x_u32 result;

    if (v9x_gl_current() == 0 || iface == 0) {
        return;
    }
    v9x_gl_pending_flush(v9x_gl_current());
    result = iface->finish(description->generation);
    if (result != V9X_R3D_RESULT_OK) {
        v9x_gl_log3("glFinish result=%lu", result, 0ul, 0ul);
    }
}

/*
 * glReadPixels (4.3.2) from the back buffer. glEnd hands every batched
 * triangle to the interface and the call is an error inside glBegin, so
 * nothing is held here; finish makes the submitted work complete, and the
 * Lock's HAL side drains again before the CPU reads. READ_BUFFER FRONT
 * reads the back buffer too: after SwapBuffers the two hold the same
 * image, and the window's pixels on the primary may be covered.
 */
static void V9X_GL_API v9x_gl_read_pixels(GLint x, GLint y, GLsizei width,
                                          GLsizei height, GLenum format,
                                          GLenum type, GLvoid *pixels)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_GL_DRAWABLE *drawable;
    V9X_GL_READ_PLAN plan;
    const void *surface;
    v9x_u32 pitch;
    v9x_u32 surface_width;
    v9x_u32 surface_height;
    v9x_u32 result;
    int front;

    if (context == 0 || iface == 0) {
        return;
    }
    if (!v9x_gl_read_plan(&context->state, &context->textures, x, y, width,
                          height, format, type, &plan)) {
        return;
    }
    v9x_gl_pending_flush(context);
    EnterCriticalSection(&v9x_gl_lock);
    drawable = v9x_gl_bind_window(context, v9x_gl_context_window(context));
    if (drawable == 0) {
        v9x_gl_state_error(&context->state, V9X_GL_OUT_OF_MEMORY);
        LeaveCriticalSection(&v9x_gl_lock);
        return;
    }
    result = iface->finish(description->generation);
    if (result != V9X_R3D_RESULT_OK) {
        v9x_gl_log3("glReadPixels finish result=%lu", result, 0ul, 0ul);
    }
    front = v9x_gl_state_reads_front(&context->state) &&
            v9x_gl_drawable_front_existing(drawable) != 0;
    if (!v9x_gl_drawable_lock(drawable, front, &surface, &pitch)) {
        LeaveCriticalSection(&v9x_gl_lock);
        return;
    }
    v9x_gl_drawable_size(drawable, &surface_width, &surface_height);
    v9x_gl_read_convert(&plan, surface, pitch, surface_width, surface_height,
                        v9x_gl_device_format(), pixels);
    v9x_gl_drawable_unlock(drawable, front);
    LeaveCriticalSection(&v9x_gl_lock);
}

/*
 * glCopyTexImage2D and glCopyTexSubImage2D (3.8.2): the rectangle read
 * from the framebuffer as glReadPixels reads it, then specified as the
 * texture image or the part of one, through the same paths as
 * glTexImage2D and glTexSubImage2D, so their errors and conversions are
 * theirs. The application's pack and unpack state is set aside for the
 * copy: the spec's copy takes neither. They were stubs until 2026-12-03,
 * and Minecraft 1.0 copies the frame into a texture every frame at its
 * title screen, so it got INVALID_OPERATION each frame and nothing
 * copied (report V9X-SEW31Q, an HD 2500).
 */
static void V9X_GL_API v9x_gl_api_tex_image_2d(GLenum target, GLint level,
                                           GLint internal_format,
                                           GLsizei width, GLsizei height,
                                           GLint border, GLenum format,
                                           GLenum type, const GLvoid *pixels);
static void V9X_GL_API v9x_gl_api_tex_sub_image_2d(GLenum target, GLint level,
                                               GLint xoffset, GLint yoffset,
                                               GLsizei width, GLsizei height,
                                               GLenum format, GLenum type,
                                               const GLvoid *pixels);

static void v9x_gl_copy_to_texture(GLenum target, GLint level,
                                   GLint internal_format, GLint xoffset,
                                   GLint yoffset, GLint x, GLint y,
                                   GLsizei width, GLsizei height,
                                   GLint border, int whole)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_TEXTURES *textures;
    GLint pack[6];
    GLint unpack[5];
    void *pixels;
    unsigned int i;

    if (context == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    if (width < 0 || height < 0) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_VALUE);
        return;
    }
    pixels = HeapAlloc(GetProcessHeap(), 0,
                       (DWORD)width * (DWORD)height * 4ul + 4ul);
    if (pixels == 0) {
        v9x_gl_state_error(&context->state, V9X_GL_OUT_OF_MEMORY);
        return;
    }
    textures = &context->textures;
    for (i = 0u; i < 6u; ++i) {
        pack[i] = textures->pack[i];
        textures->pack[i] = i == 5u ? 4 : 0;   /* PACK_ALIGNMENT 4 */
    }
    unpack[0] = textures->unpack_alignment;
    unpack[1] = textures->unpack_swap_bytes;
    unpack[2] = textures->unpack_row_length;
    unpack[3] = textures->unpack_skip_rows;
    unpack[4] = textures->unpack_skip_pixels;
    textures->unpack_alignment = 4;
    textures->unpack_swap_bytes = 0;
    textures->unpack_row_length = 0;
    textures->unpack_skip_rows = 0;
    textures->unpack_skip_pixels = 0;

    if (width != 0 && height != 0) {
        v9x_gl_read_pixels(x, y, width, height, V9X_GL_RGBA,
                           V9X_GL_UNSIGNED_BYTE, pixels);
    }
    if (whole) {
        v9x_gl_api_tex_image_2d(target, level, internal_format, width,
                                height, border, V9X_GL_RGBA,
                                V9X_GL_UNSIGNED_BYTE, pixels);
    } else {
        v9x_gl_api_tex_sub_image_2d(target, level, xoffset, yoffset, width,
                                    height, V9X_GL_RGBA,
                                    V9X_GL_UNSIGNED_BYTE, pixels);
    }

    for (i = 0u; i < 6u; ++i) {
        textures->pack[i] = pack[i];
    }
    textures->unpack_alignment = unpack[0];
    textures->unpack_swap_bytes = unpack[1];
    textures->unpack_row_length = unpack[2];
    textures->unpack_skip_rows = unpack[3];
    textures->unpack_skip_pixels = unpack[4];
    HeapFree(GetProcessHeap(), 0, pixels);
}

static void V9X_GL_API v9x_gl_copy_tex_image_2d(GLenum target, GLint level,
                                                GLenum internal_format,
                                                GLint x, GLint y,
                                                GLsizei width, GLsizei height,
                                                GLint border)
{
    v9x_gl_copy_to_texture(target, level, (GLint)internal_format, 0, 0, x,
                           y, width, height, border, 1);
}

static void V9X_GL_API v9x_gl_copy_tex_sub_image_2d(GLenum target,
                                                    GLint level,
                                                    GLint xoffset,
                                                    GLint yoffset, GLint x,
                                                    GLint y, GLsizei width,
                                                    GLsizei height)
{
    v9x_gl_copy_to_texture(target, level, 0, xoffset, yoffset, x, y, width,
                           height, 0, 0);
}

static void V9X_GL_API v9x_gl_flush(void)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();

    if (v9x_gl_current() == 0 || iface == 0) {
        return;
    }
    v9x_gl_pending_flush(v9x_gl_current());
    (void)iface->flush(description->generation);
}

/* ---- Matrix commands (2.10.2), through gl_matrix.c ------------------ */

#define V9X_GL_WITH_CONTEXT(call) do { \
    V9X_GL_CONTEXT *context_ = v9x_gl_current(); \
    if (context_ != 0) { \
        call; \
    } \
} while (0)

static void V9X_GL_API v9x_gl_matrix_mode(GLenum mode)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_matrix_mode(&context_->state, mode));
}

static void V9X_GL_API v9x_gl_load_identity(void)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_load_identity(&context_->state));
}

static void V9X_GL_API v9x_gl_load_matrixf(const GLfloat *m)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_load_matrix(&context_->state, m));
}

static void V9X_GL_API v9x_gl_mult_matrixf(const GLfloat *m)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_mult_matrix(&context_->state, m));
}

/* The double forms convert on entry: the stacks are single precision, which
 * is what the specification's implementation latitude allows (2.10.2). */
static void v9x_gl_to_floats(const GLdouble *in, GLfloat *out)
{
    unsigned int index;

    for (index = 0u; index < 16u; ++index) {
        out[index] = (GLfloat)in[index];
    }
}

static void V9X_GL_API v9x_gl_load_matrixd(const GLdouble *m)
{
    GLfloat f[16];

    v9x_gl_to_floats(m, f);
    V9X_GL_WITH_CONTEXT(v9x_gl_state_load_matrix(&context_->state, f));
}

static void V9X_GL_API v9x_gl_mult_matrixd(const GLdouble *m)
{
    GLfloat f[16];

    v9x_gl_to_floats(m, f);
    V9X_GL_WITH_CONTEXT(v9x_gl_state_mult_matrix(&context_->state, f));
}

static void V9X_GL_API v9x_gl_translatef(GLfloat x, GLfloat y, GLfloat z)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_translate(&context_->state, x, y, z));
}

static void V9X_GL_API v9x_gl_translated(GLdouble x, GLdouble y, GLdouble z)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_translate(&context_->state, (GLfloat)x,
                                               (GLfloat)y, (GLfloat)z));
}

static void V9X_GL_API v9x_gl_scalef(GLfloat x, GLfloat y, GLfloat z)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_scale(&context_->state, x, y, z));
}

static void V9X_GL_API v9x_gl_scaled(GLdouble x, GLdouble y, GLdouble z)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_scale(&context_->state, (GLfloat)x,
                                           (GLfloat)y, (GLfloat)z));
}

static void V9X_GL_API v9x_gl_rotatef(GLfloat angle, GLfloat x, GLfloat y,
                                      GLfloat z)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_rotate(&context_->state, angle, x, y,
                                            z));
}

static void V9X_GL_API v9x_gl_rotated(GLdouble angle, GLdouble x,
                                      GLdouble y, GLdouble z)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_rotate(&context_->state, (GLfloat)angle,
                                            (GLfloat)x, (GLfloat)y,
                                            (GLfloat)z));
}

static void V9X_GL_API v9x_gl_frustum(GLdouble left, GLdouble right,
                                      GLdouble bottom, GLdouble top,
                                      GLdouble near_plane, GLdouble far_plane)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_frustum(&context_->state, left, right,
                                             bottom, top, near_plane,
                                             far_plane));
}

static void V9X_GL_API v9x_gl_ortho(GLdouble left, GLdouble right,
                                    GLdouble bottom, GLdouble top,
                                    GLdouble near_plane, GLdouble far_plane)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_ortho(&context_->state, left, right,
                                           bottom, top, near_plane,
                                           far_plane));
}

static void V9X_GL_API v9x_gl_push_matrix(void)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_push_matrix(&context_->state));
}

static void V9X_GL_API v9x_gl_pop_matrix(void)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_pop_matrix(&context_->state));
}

/* ---- Textures (3.8), through gl_texture.c --------------------------- */

/* A float as a whole number, rounded to nearest, without the C runtime a
 * cast would call (__CHP): the float forms of the integer commands carry
 * enums and counts as whole numbers (2.3). */
static long v9x_gl_whole(GLfloat value);
#pragma aux v9x_gl_whole =     "sub esp,4"     "fistp dword ptr [esp]"     "pop eax"     parm [8087] value [eax] modify exact [eax];

/* The textures' storage, the tables of them included. */
static void *v9x_gl_texture_alloc(v9x_u32 bytes)
{
    return v9x_r3d_storage_take(v9x_gl_device_interface(), bytes);
}

static void v9x_gl_texture_release(void *memory)
{
    v9x_r3d_storage_give(memory);
}

/* Everything else's: the process heap, which the ICD owns. */
static void *v9x_gl_heap_alloc(v9x_u32 bytes)
{
    return HeapAlloc(GetProcessHeap(), 0, bytes);
}

static void v9x_gl_heap_free(void *memory)
{
    HeapFree(GetProcessHeap(), 0, memory);
}

/* Every texture command draws the held batch first: its levels point at
 * images these commands replace, delete or rebind. */
#define V9X_GL_WITH_TEXTURES_IN(bucket, call) do { \
    DWORD entry_started_ = v9x_gl_tsc_begin(); \
    V9X_GL_CONTEXT *context_ = v9x_gl_current(); \
    if (context_ != 0) { \
        DWORD flush_started_ = v9x_gl_tsc_begin(); \
        if (context_->pending.triangles != 0ul) { \
            ++v9x_gl_tsc_calls[V9X_GL_TSC_TEXFLUSH]; \
        } \
        v9x_gl_pending_flush(context_); \
        v9x_gl_tsc_end(V9X_GL_TSC_TEXFLUSH, flush_started_); \
        call; \
    } \
    ++v9x_gl_tsc_calls[bucket]; \
    v9x_gl_tsc_end(bucket, entry_started_); \
} while (0)
#define V9X_GL_WITH_TEXTURES(call) \
    V9X_GL_WITH_TEXTURES_IN(V9X_GL_TSC_TEXOTHER, call)

/*
 * A texture command that changes no texel storage - binding, parameters,
 * the environment, pixel store, name generation - without drawing the held
 * batch first. The batch carries its own copy of everything it was
 * described with (the combine, environment colour, filters, the levels'
 * pointers) and reaches its object only by name for the hardware copy, so
 * none of these can change what it draws. The commands that do change or
 * free texels - glTexImage2D, glTexSubImage2D, glDeleteTextures - still
 * draw it first. Half-Life calls glTexEnv about 540 times a frame under
 * multitexture and glBindTexture about 80, and flushing on each made
 * nearly every one of its ~427 draws a frame (2026-10-05).
 */
#define V9X_GL_WITH_TEXTURE_STATE_IN(bucket, call) do { \
    DWORD entry_started_ = v9x_gl_tsc_begin(); \
    V9X_GL_CONTEXT *context_ = v9x_gl_current(); \
    if (context_ != 0) { \
        call; \
    } \
    ++v9x_gl_tsc_calls[bucket]; \
    v9x_gl_tsc_end(bucket, entry_started_); \
} while (0)

static void V9X_GL_API v9x_gl_gen_textures(GLsizei n, GLuint *names)
{
    V9X_GL_WITH_TEXTURE_STATE_IN(V9X_GL_TSC_TEXOTHER,
        v9x_gl_tex_gen(&context_->state, &context_->textures,
                                        n, names));
}

static void V9X_GL_API v9x_gl_delete_textures(GLsizei n, const GLuint *names)
{
    V9X_GL_WITH_TEXTURES(v9x_gl_tex_delete(&context_->state,
                                           &context_->textures, n, names));
}

static GLboolean V9X_GL_API v9x_gl_is_texture(GLuint name)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    return context != 0 ? v9x_gl_tex_is(&context->state, &context->textures,
                                        name)
                        : 0;
}

static void V9X_GL_API v9x_gl_bind_texture(GLenum target, GLuint name)
{
    V9X_GL_WITH_TEXTURE_STATE_IN(V9X_GL_TSC_TEXBIND,
        v9x_gl_tex_bind(&context_->state,
                                         &context_->textures, target, name));
}

static void V9X_GL_API v9x_gl_tex_parameteri(GLenum target, GLenum pname,
                                             GLint value)
{
    V9X_GL_WITH_TEXTURE_STATE_IN(V9X_GL_TSC_TEXPARAM,
        v9x_gl_tex_parameter(&context_->state,
                                              &context_->textures, target,
                                              pname, value));
}

/* The float and vector forms carry enums as whole numbers (2.3). */
static void V9X_GL_API v9x_gl_tex_parameterf(GLenum target, GLenum pname,
                                             GLfloat value)
{
    v9x_gl_tex_parameteri(target, pname, (GLint)v9x_gl_whole(value));
}

static void V9X_GL_API v9x_gl_tex_parameteriv(GLenum target, GLenum pname,
                                              const GLint *values)
{
    v9x_gl_tex_parameteri(target, pname, values[0]);
}

static void V9X_GL_API v9x_gl_tex_parameterfv(GLenum target, GLenum pname,
                                              const GLfloat *values)
{
    v9x_gl_tex_parameteri(target, pname, (GLint)v9x_gl_whole(values[0]));
}

static void V9X_GL_API v9x_gl_tex_envfv(GLenum target, GLenum pname,
                                        const GLfloat *values)
{
    V9X_GL_WITH_TEXTURE_STATE_IN(V9X_GL_TSC_TEXENV,
        v9x_gl_tex_env(&context_->state,
                                        &context_->textures, target, pname,
                                        values));
}

static void V9X_GL_API v9x_gl_tex_envf(GLenum target, GLenum pname,
                                       GLfloat value)
{
    GLfloat values[4];

    values[0] = value;
    values[1] = 0.0f;
    values[2] = 0.0f;
    values[3] = 0.0f;
    v9x_gl_tex_envfv(target, pname, values);
}

static void V9X_GL_API v9x_gl_tex_envi(GLenum target, GLenum pname,
                                       GLint value)
{
    v9x_gl_tex_envf(target, pname, (GLfloat)value);
}

/* Integer colours map to [0,1] linearly from the full range (2.3); an
 * integer mode is the enum itself. */
static void V9X_GL_API v9x_gl_tex_enviv(GLenum target, GLenum pname,
                                        const GLint *values)
{
    GLfloat converted[4];
    unsigned int i;

    for (i = 0u; i < 4u; ++i) {
        converted[i] = pname == V9X_GL_TEXTURE_ENV_COLOR
            ? (GLfloat)((double)values[i] / 2147483647.0)
            : (GLfloat)values[i];
        if (pname != V9X_GL_TEXTURE_ENV_COLOR) {
            break;
        }
    }
    v9x_gl_tex_envfv(target, pname, converted);
}

static void V9X_GL_API v9x_gl_pixel_storei(GLenum pname, GLint value)
{
    V9X_GL_WITH_TEXTURE_STATE_IN(V9X_GL_TSC_TEXOTHER,
        v9x_gl_pixel_store(&context_->state,
                                            &context_->textures, pname,
                                            value));
}

static void V9X_GL_API v9x_gl_pixel_storef(GLenum pname, GLfloat value)
{
    v9x_gl_pixel_storei(pname, (GLint)v9x_gl_whole(value));
}

static void V9X_GL_API v9x_gl_api_tex_image_2d(GLenum target, GLint level,
                                           GLint internal_format,
                                           GLsizei width, GLsizei height,
                                           GLint border, GLenum format,
                                           GLenum type, const GLvoid *pixels)
{
    V9X_GL_WITH_TEXTURES_IN(V9X_GL_TSC_TEXIMAGE,
        v9x_gl_tex_image_2d(&context_->state,
                                             &context_->textures, target,
                                             level, internal_format, width,
                                             height, border, format, type,
                                             pixels));
}

static void V9X_GL_API v9x_gl_api_tex_sub_image_2d(GLenum target, GLint level,
                                               GLint xoffset, GLint yoffset,
                                               GLsizei width, GLsizei height,
                                               GLenum format, GLenum type,
                                               const GLvoid *pixels)
{
    V9X_GL_WITH_TEXTURES_IN(V9X_GL_TSC_TEXSUB,
        v9x_gl_tex_sub_image_2d(&context_->state,
                                                 &context_->textures, target,
                                                 level, xoffset, yoffset,
                                                 width, height, format, type,
                                                 pixels));
}

/* ---- Geometry (2.6-2.11), through gl_prim.c ------------------------- */

/*
 * The pipeline's sink: one batch of up to 64 screen-space triangles to the
 * render interface, drawn into the context's back and depth buffers with
 * its fragment state. A batch only ever holds triangles from one
 * glBegin/glEnd, and no state command is legal between those, so the state
 * read here is the state the triangles were made with.
 */
/* ---- Hardware textures: GL images as surfaces the engine samples ---- */

/*
 * The ICD's copy of one texture object's images in video memory. Made when
 * the engine describes surface textures and the object fits them, filled
 * again whenever the object's images change (its revision), and dropped
 * with the object, the context, or a mode change. `unusable` remembers an
 * upload that failed, so it is not retried each draw.
 *
 * Video memory is small (about 5 MB free on the 945GSE netbook), and a
 * game's textures are not: every live copy is in one table, stamped with
 * the use clock, and when DirectDraw cannot make a new one the least
 * recently used are evicted - surface released, record kept - until it
 * can. An evicted copy is made again on its next use. A copy that still
 * cannot be made waits V9X_GL_HWTEX_RETRY uses of the clock before it is
 * tried again, and until then the texture is drawn from its CPU copy.
 * Releasing a surface mid-frame is safe: the HAL's DestroySurface drains
 * the engine before the memory goes back.
 */
typedef struct v9x_gl_hwtex {
    void *surface;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 levels;
    v9x_u32 format;
    v9x_u32 revision;
    int filled;
    int unusable;
    v9x_u32 last_used;
    v9x_u32 retry_at;
    unsigned int slot;
    /* A square copy (gl_texture.h v9x_gl_tex_square_fill) of an image that
     * is not one: its padding follows the address mode it was built for. */
    int squared;
    int clamp;
    /* A cube map copy (v9x_gl_hwtex_create_cube, slice 4b of docs\plans\
     * opengl-doom3-arb-path.md): six faces of width, levels each. */
    int cube;
} V9X_GL_HWTEX;

#define V9X_GL_HWTEX_MAX      2048u

static int v9x_gl_hw_no(unsigned int reason)
{
    ++v9x_gl_hwno[reason];
    return 0;
}
#define V9X_GL_HWTEX_RETRY    256ul
#define V9X_GL_HWTEX_EVICT_MAX 64u

static V9X_GL_HWTEX *v9x_gl_hwtex_live[V9X_GL_HWTEX_MAX];
static unsigned int v9x_gl_hwtex_count;
static v9x_u32 v9x_gl_hwtex_clock;
static DWORD v9x_gl_hw_evictions;
/* Copies found lost (v9x_gl_hwtex_lost) and made again. */
static DWORD v9x_gl_hw_lost;

/* V9X_GL_TEXTURES.hw_release: the surface, the table entry, the record. */
static void v9x_gl_hwtex_free(void *memory)
{
    V9X_GL_HWTEX *hw = (V9X_GL_HWTEX *)memory;
    unsigned int last;

    v9x_gl_hwtex_release(hw->surface);
    if (hw->slot < v9x_gl_hwtex_count && v9x_gl_hwtex_live[hw->slot] == hw) {
        last = v9x_gl_hwtex_count - 1u;
        v9x_gl_hwtex_live[hw->slot] = v9x_gl_hwtex_live[last];
        v9x_gl_hwtex_live[hw->slot]->slot = hw->slot;
        v9x_gl_hwtex_count = last;
    }
    HeapFree(GetProcessHeap(), 0, hw);
}

/* A copy the draw being built already names - unit 0's, while unit 1's is
 * made - which eviction must not release under it. */
static const V9X_GL_HWTEX *v9x_gl_hwtex_pinned;

/* The least recently used copy that holds a surface, other than `keep` and
 * the pinned one. */
static V9X_GL_HWTEX *v9x_gl_hwtex_oldest(const V9X_GL_HWTEX *keep)
{
    V9X_GL_HWTEX *oldest = 0;
    unsigned int i;

    for (i = 0u; i < v9x_gl_hwtex_count; ++i) {
        V9X_GL_HWTEX *candidate = v9x_gl_hwtex_live[i];

        if (candidate != keep && candidate != v9x_gl_hwtex_pinned &&
            candidate->surface != 0 &&
            (oldest == 0 || candidate->last_used < oldest->last_used)) {
            oldest = candidate;
        }
    }
    return oldest;
}

/* Make `hw`'s surface, evicting the least recently used copies while
 * DirectDraw has no room. Non-zero when it exists. */
static int v9x_gl_hwtex_make(V9X_GL_HWTEX *hw)
{
    unsigned int evicted;

    for (evicted = 0u; ; ++evicted) {
        V9X_GL_HWTEX *victim;

        hw->surface = hw->cube
            ? v9x_gl_hwtex_create_cube(hw->width, hw->levels, hw->format)
            : v9x_gl_hwtex_create(hw->width, hw->height, hw->levels,
                                  hw->format);
        ++v9x_gl_hw_creates;
        if (hw->surface != 0) {
            hw->filled = 0;
            return 1;
        }
        ++v9x_gl_hw_create_failures;
        victim = evicted < V9X_GL_HWTEX_EVICT_MAX ? v9x_gl_hwtex_oldest(hw)
                                                  : 0;
        if (victim == 0) {
            hw->retry_at = v9x_gl_hwtex_clock + V9X_GL_HWTEX_RETRY;
            return 0;
        }
        v9x_gl_hwtex_release(victim->surface);
        victim->surface = 0;
        victim->filled = 0;
        ++v9x_gl_hw_evictions;
    }
}

/* After a mode change every surface is lost: forget every copy, in every
 * context, then describe again. */
static int v9x_gl_redescribe_all(void)
{
    unsigned int index;

    for (index = 0u; index < V9X_GL_CONTEXTS_MAX; ++index) {
        if (v9x_gl_contexts[index].in_use) {
            v9x_gl_textures_drop_hw(&v9x_gl_contexts[index].textures);
        }
    }
    return v9x_gl_device_redescribe();
}

/* A unit's bound texture as the interface's CPU description, its alpha op
 * normalised when nothing reads the fragment's alpha (gl_texture.h). */
static void v9x_gl_describe_texture(V9X_GL_CONTEXT *context, v9x_u32 unit,
                                    V9X_R3D_ABI_TEXTURE *texture,
                                    V9X_R3D_ABI_LEVEL *levels)
{
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();

    v9x_gl_tex_describe_unit(&context->state, &context->textures, unit,
                             texture, levels);
    /* Past the interface's largest texture the draw is refused as
     * invalid and not drawn (a 512x256 on the Rage XL, 2026-10-03). */
    if (description != 0) {
        v9x_gl_tex_fit(&context->textures, unit, texture, levels,
                       description->texture_size_max);
    }
    if (!v9x_gl_prim_fragment_alpha_used(&context->state,
                                         &context->pipeline)) {
        v9x_gl_tex_fragment_alpha_unused(texture);
    }
}

/*
 * The square copy's levels, built from the image's: level n is side >> n
 * square from the image's level n, or its last once the image's chain is
 * shorter (a copy grown to the sampler's minimum has more levels). Heap
 * storage the caller frees; zero when it cannot be had.
 */
static v9x_u16 *v9x_gl_hwtex_square(const V9X_R3D_ABI_TEXTURE *texture,
                                    v9x_u32 side, v9x_u32 levels, int clamp,
                                    V9X_R3D_ABI_LEVEL *out)
{
    v9x_u32 bytes = 0ul;
    v9x_u32 level;
    v9x_u16 *storage;
    v9x_u16 *at;

    for (level = 0ul; level < levels; ++level) {
        bytes += (side >> level) * (side >> level) * 2ul;
    }
    storage = (v9x_u16 *)HeapAlloc(GetProcessHeap(), 0, bytes);
    if (storage == 0) {
        return 0;
    }
    at = storage;
    for (level = 0ul; level < levels; ++level) {
        const V9X_R3D_ABI_LEVEL *source = &texture->levels[
            level < texture->level_count ? level : texture->level_count - 1ul];
        v9x_u32 edge = side >> level;

        v9x_gl_tex_square_fill((const v9x_u16 *)source->pixels,
                               source->pitch, source->width, source->height,
                               at, edge, clamp);
        out[level].pixels = at;
        out[level].width = edge;
        out[level].height = edge;
        out[level].pitch = edge * 2ul;
        out[level].bytes = edge * edge * 2ul;
        at += edge * edge;
    }
    return storage;
}

/*
 * Replace a CPU description with the object's surface when the engine
 * samples surfaces and the object fits what describe allows, squaring it
 * for an engine that samples only squares (or a minimum edge). Non-zero
 * when `texture` now names a surface; then *scale_s and *scale_t are what
 * the draw's s and t must be multiplied by, 1 unless the copy is squared.
 * Runs under the ICD's critical section.
 */
/*
 * A complete cube object as the render interface's hardware texture, for
 * the shader draw (slice 4b of docs\plans\opengl-doom3-arb-path.md): its
 * copy made through IDirectDraw7 and refilled whole when the object's
 * revision moves. Only what needs nothing done to it: faces inside the
 * engine's size limits, in a layout it samples as stored, no squaring or
 * conversion. 1 with `out` filled; 0 counted as a 2D copy's refusal is.
 */
static int v9x_gl_hw_cube(V9X_GL_TEXOBJ *object, V9X_R3D_ABI_TEXTURE *out)
{
    static V9X_R3D_ABI_LEVEL faces[6u * V9X_GL_TEXTURE_LEVELS];
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_GL_HWTEX *hw;
    v9x_u32 levels;
    v9x_u32 edge;
    v9x_u32 face;
    v9x_u32 level;

    levels = object != 0 ? v9x_gl_tex_cube_complete(object) : 0ul;
    if (levels == 0ul || description == 0 ||
        description->hw_texture_size_max == 0ul) {
        return v9x_gl_hw_no(V9X_GL_HWNO_NOT_CPU);
    }
    edge = object->levels[0].width;
    if (edge > description->hw_texture_size_max ||
        edge < description->hw_texture_size_min) {
        return v9x_gl_hw_no(V9X_GL_HWNO_TOO_BIG);
    }
    if ((description->texture_formats & (1ul << object->storage_format)) ==
        0ul) {
        return v9x_gl_hw_no(V9X_GL_HWNO_FORMAT);
    }
    hw = (V9X_GL_HWTEX *)object->hw;
    if (hw != 0 && (!hw->cube || hw->width != edge || hw->levels != levels ||
                    hw->format != object->storage_format)) {
        v9x_gl_hwtex_free(hw);
        object->hw = 0;
        hw = 0;
    }
    if (hw == 0) {
        if (v9x_gl_hwtex_count >= V9X_GL_HWTEX_MAX) {
            return v9x_gl_hw_no(V9X_GL_HWNO_TABLE_FULL);
        }
        hw = (V9X_GL_HWTEX *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                       sizeof(V9X_GL_HWTEX));
        if (hw == 0) {
            return v9x_gl_hw_no(V9X_GL_HWNO_NO_RECORD);
        }
        hw->width = edge;
        hw->height = edge;
        hw->levels = levels;
        hw->format = object->storage_format;
        hw->cube = 1;
        hw->slot = v9x_gl_hwtex_count;
        v9x_gl_hwtex_live[v9x_gl_hwtex_count++] = hw;
        object->hw = hw;
    }
    ++v9x_gl_hwtex_clock;
    if (hw->unusable) {
        return v9x_gl_hw_no(V9X_GL_HWNO_UNUSABLE);
    }
    if (hw->surface != 0 && v9x_gl_hwtex_lost(hw->surface)) {
        v9x_gl_hwtex_release(hw->surface);
        hw->surface = 0;
        hw->filled = 0;
        hw->retry_at = 0ul;
        ++v9x_gl_hw_lost;
    }
    if (hw->surface == 0) {
        if (v9x_gl_hwtex_clock < hw->retry_at) {
            return v9x_gl_hw_no(V9X_GL_HWNO_BACKOFF);
        }
        if (!v9x_gl_hwtex_make(hw)) {
            return v9x_gl_hw_no(V9X_GL_HWNO_MAKE_FAILED);
        }
    }
    hw->last_used = v9x_gl_hwtex_clock;
    if (!hw->filled || hw->revision != object->revision) {
        for (face = 0ul; face < 6ul; ++face) {
            for (level = 0ul; level < levels; ++level) {
                const V9X_GL_TEXLEVEL *image =
                    v9x_gl_tex_face_level(object, face, level);
                V9X_R3D_ABI_LEVEL *to = &faces[face * levels + level];

                to->pixels = image->texels;
                to->width = image->width;
                to->height = image->height;
                to->pitch = image->width * 2ul;
                to->bytes = image->width * image->height * 2ul;
            }
        }
        if (!v9x_gl_hwtex_upload_cube(hw->surface, levels, faces)) {
            hw->unusable = 1;
            return v9x_gl_hw_no(V9X_GL_HWNO_UPLOAD);
        }
        hw->filled = 1;
        hw->revision = object->revision;
    }

    for (level = 0ul; level < sizeof(*out); ++level) {
        ((BYTE *)out)[level] = 0u;
    }
    out->storage = V9X_R3D_ABI_TEXTURE_HW;
    out->format = hw->format;
    out->surface.surface = hw->surface;
    /* A hardware texture's chain is its surface's attachments, so no level
     * count; and some combine, which the shader draw's stages replace but
     * the validator still reads (v9x_r3d_validate_texture). */
    out->color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    out->alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    out->mag_filter = object->mag_filter == V9X_GL_LINEAR
        ? V9X_R3D_ABI_FILTER_LINEAR : V9X_R3D_ABI_FILTER_NEAREST;
    out->min_filter = (object->min_filter == V9X_GL_LINEAR ||
                       object->min_filter == V9X_GL_LINEAR_MIPMAP_NEAREST ||
                       object->min_filter == V9X_GL_LINEAR_MIPMAP_LINEAR)
        ? V9X_R3D_ABI_FILTER_LINEAR : V9X_R3D_ABI_FILTER_NEAREST;
    if (levels == 1ul || object->min_filter == V9X_GL_NEAREST ||
        object->min_filter == V9X_GL_LINEAR) {
        out->mip = V9X_R3D_ABI_MIP_NONE;
    } else if (object->min_filter == V9X_GL_NEAREST_MIPMAP_NEAREST ||
               object->min_filter == V9X_GL_LINEAR_MIPMAP_NEAREST) {
        out->mip = V9X_R3D_ABI_MIP_POINT;
    } else {
        out->mip = V9X_R3D_ABI_MIP_LINEAR;
    }
    out->address = object->wrap_s == V9X_GL_CLAMP
        ? V9X_R3D_ABI_ADDRESS_CLAMP : V9X_R3D_ABI_ADDRESS_WRAP;
    return 1;
}

static int v9x_gl_hw_texture(V9X_GL_CONTEXT *context, GLuint name,
                             int alpha_used, V9X_R3D_ABI_TEXTURE *texture,
                             float *scale_s, float *scale_t)
{
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_R3D_ABI_LEVEL squared_levels[V9X_GL_TEXTURE_LEVELS];
    const V9X_R3D_ABI_LEVEL *upload_levels;
    V9X_GL_TEXOBJ *object;
    V9X_GL_HWTEX *hw;
    v9x_u16 *squared_storage = 0;
    v9x_u32 hw_format;
    int to_1555;
    int squared;
    int clamp;
    v9x_u32 level;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 side;
    v9x_u32 levels;
    DWORD upload_start;
    int uploaded;
    /* A refill of only the rectangles that changed (below). */
    V9X_GL_TEXRECT rects[V9X_GL_TEXTURE_LEVELS];
    int partial = 0;

    *scale_s = 1.0f;
    *scale_t = 1.0f;
    if (texture->storage != V9X_R3D_ABI_TEXTURE_CPU ||
        description->hw_texture_size_max == 0ul) {
        return v9x_gl_hw_no(V9X_GL_HWNO_NOT_CPU);
    }
    width = texture->levels[0].width;
    height = texture->levels[0].height;
    clamp = texture->address == V9X_R3D_ABI_ADDRESS_CLAMP;
    squared = (description->hw_texture_shape &
               V9X_R3D_ABI_HWTEX_SQUARE) != 0ul && height != width;
    if (width < description->hw_texture_size_min ||
        height < description->hw_texture_size_min) {
        squared = 1;
    }
    side = width;
    levels = texture->level_count;
    if (squared) {
        side = v9x_gl_tex_square_side(width, height,
                                      description->hw_texture_size_min,
                                      description->hw_texture_size_max);
        if (side == 0ul) {
            return v9x_gl_hw_no(V9X_GL_HWNO_SQUARE_SIDE);
        }
        /* A chain runs to 1x1, so the square one has log2(side) + 1. */
        if (levels > 1ul) {
            levels = 1ul;
            while ((side >> (levels - 1ul)) > 1ul) {
                ++levels;
            }
        }
    } else if (width > description->hw_texture_size_max ||
               height > description->hw_texture_size_max) {
        return v9x_gl_hw_no(V9X_GL_HWNO_TOO_BIG);
    } else if (levels > 1ul && width != height) {
        /*
         * A non-square chain stops where the shorter side reaches 1: 64x16
         * has five levels, not GL's seven. Asking for seven was refused
         * with E_INVALIDARG on the GitHub issue 16 HD 5570 (0.40.0), and
         * every draw with such a texture was then dropped: 42 % of Quake
         * 2's triangles
         * (docs\issues\2026-11-11-evergreen-gl-nonsquare-mip-textures-dropped.md).
         * Our R3E's DirectDraw takes seven; five works on both. The levels
         * left off are smaller than 4x1, so only extreme minification
         * samples the last level kept instead.
         */
        v9x_u32 shorter = width < height ? width : height;
        v9x_u32 cap = 1ul;

        while ((shorter >> (cap - 1ul)) > 1ul) {
            ++cap;
        }
        if (levels > cap) {
            levels = cap;
        }
    }
    /*
     * The layout the engine samples: the image's own; for an RGB image on
     * an engine without 565 (the ViRGE), 1555 with alpha one; for a 4444
     * image on an engine without 4444 (the MGA-2164W), 1555 when level 0's
     * alpha is all or nothing, which one bit holds exactly. Half-Life
     * OpenGL's fences are such images: drawn from the CPU with their
     * lightmap pass from the engine, they came out solid where Direct3D,
     * which keys them on the engine, cuts them out (A8U4I5, 2026-10-19).
     * A lower level's averaged alpha rounds at 8; the 2164W samples the
     * top level only. Not for a level 0 v9x_gl_tex_fit reduced, whose
     * box filter the check did not see.
     */
    hw_format = texture->format;
    to_1555 = V9X_GL_TO_1555_NONE;
    if ((description->texture_formats & (1ul << hw_format)) == 0ul) {
        if ((description->texture_formats &
             (1ul << V9X_R3D_ABI_FORMAT_ARGB1555)) == 0ul) {
            return v9x_gl_hw_no(V9X_GL_HWNO_FORMAT);
        }
        if (hw_format == V9X_R3D_ABI_FORMAT_RGB565) {
            to_1555 = V9X_GL_TO_1555_FROM_565;
        } else if (hw_format == V9X_R3D_ABI_FORMAT_ARGB4444) {
            object = v9x_gl_tex_object(&context->textures, name);
            if (object == 0 ||
                texture->levels[0].pixels != object->levels[0].texels ||
                !v9x_gl_tex_alpha_binary(object)) {
                return v9x_gl_hw_no(V9X_GL_HWNO_FORMAT);
            }
            to_1555 = V9X_GL_TO_1555_FROM_4444;
        } else {
            return v9x_gl_hw_no(V9X_GL_HWNO_FORMAT);
        }
        hw_format = V9X_R3D_ABI_FORMAT_ARGB1555;
    }
    /* GL 1.1 textures are powers of two already (gl_texture.c refuses any
     * other size), so V9X_R3D_ABI_HWTEX_POW2 always holds here. */

    object = v9x_gl_tex_object(&context->textures, name);
    if (object == 0) {
        return v9x_gl_hw_no(V9X_GL_HWNO_NO_OBJECT);
    }
    hw = (V9X_GL_HWTEX *)object->hw;
    if (hw != 0 && (hw->width != side || hw->height != (squared ? side
                                                                : height) ||
                    hw->levels != levels || hw->format != hw_format ||
                    hw->squared != squared ||
                    (squared && hw->clamp != clamp))) {
        v9x_gl_hwtex_free(hw);
        object->hw = 0;
        hw = 0;
    }
    if (hw == 0) {
        hw = (V9X_GL_HWTEX *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                       sizeof(V9X_GL_HWTEX));
        if (hw == 0) {
            return v9x_gl_hw_no(V9X_GL_HWNO_NO_RECORD);
        }
        if (v9x_gl_hwtex_count >= V9X_GL_HWTEX_MAX) {
            HeapFree(GetProcessHeap(), 0, hw);
            return v9x_gl_hw_no(V9X_GL_HWNO_TABLE_FULL);
        }
        hw->width = side;
        hw->height = squared ? side : height;
        hw->levels = levels;
        hw->format = hw_format;
        hw->squared = squared;
        hw->clamp = clamp;
        hw->slot = v9x_gl_hwtex_count;
        v9x_gl_hwtex_live[v9x_gl_hwtex_count++] = hw;
        object->hw = hw;
    }
    ++v9x_gl_hwtex_clock;
    if (hw->unusable) {
        return v9x_gl_hw_no(V9X_GL_HWNO_UNUSABLE);
    }
    /*
     * A surface DirectDraw took back is made again and refilled. Half-Life
     * OpenGL's Multiplayer menu left every one invalidated (fpVidMem 0,
     * DDRAWISURF_INVALID, DDRAWISURFGBL_MEMFREE) with no mode change the
     * interface reports, and drawing them from the CPU from then on took it
     * from about 11.6 to 0.6 fps (A8U4I5, boots 499-500).
     */
    if (hw->surface != 0 && v9x_gl_hwtex_lost(hw->surface)) {
        v9x_gl_hwtex_release(hw->surface);
        hw->surface = 0;
        hw->filled = 0;
        hw->retry_at = 0ul;
        ++v9x_gl_hw_lost;
    }
    if (hw->surface == 0) {
        if (v9x_gl_hwtex_clock < hw->retry_at) {
            return v9x_gl_hw_no(V9X_GL_HWNO_BACKOFF);
        }
        if (!v9x_gl_hwtex_make(hw)) {
            return v9x_gl_hw_no(V9X_GL_HWNO_MAKE_FAILED);
        }
    }
    hw->last_used = v9x_gl_hwtex_clock;
    if (!hw->filled || hw->revision != object->revision) {
        upload_levels = texture->levels;
        if (squared) {
            squared_storage = v9x_gl_hwtex_square(texture, side, levels,
                                                  clamp, squared_levels);
            if (squared_storage == 0) {
                return v9x_gl_hw_no(V9X_GL_HWNO_SQUARE_ALLOC);
            }
            upload_levels = squared_levels;
        }
        /*
         * Only what changed, when the copy can be brought up that way: it
         * was filled, it is not a square copy (whose texels are a
         * rearrangement), and its levels are the object's own from level 0
         * (v9x_gl_tex_fit did not drop any). Every level it would lock is
         * a drain of the GPU, so a level nothing touched is not locked.
         * Quake 2 and Half-Life update a lightmap a surface at a time under
         * multitexture, and refilling the whole 32 KB page each time was
         * most of what made it slower (2026-10-05).
         */
        partial = hw->filled && !squared &&
                  levels == texture->level_count &&
                  texture->levels[0].pixels == object->levels[0].texels;
        for (level = 0ul; partial && level < levels; ++level) {
            if (!v9x_gl_tex_dirty_rect(object, hw->revision, level,
                                       &rects[level])) {
                partial = 0;
            }
        }
        upload_start = v9x_gl_ticks();
        uploaded = 0;
        if (partial) {
            uploaded = v9x_gl_hwtex_upload_rects(hw->surface, levels,
                                                 upload_levels, rects,
                                                 to_1555);
            if (uploaded) {
                ++v9x_gl_hw_partial_uploads;
            } else {
                /* A level that would not lock (lost, restored): whole. */
                partial = 0;
            }
        }
        if (!partial) {
            uploaded = v9x_gl_hwtex_upload(hw->surface, levels,
                                           upload_levels, to_1555);
        }
        v9x_gl_upload_ticks += v9x_gl_ticks() - upload_start;
        if (!uploaded) {
            if (squared_storage != 0) {
                HeapFree(GetProcessHeap(), 0, squared_storage);
            }
            v9x_gl_hwtex_release(hw->surface);
            hw->surface = 0;
            hw->unusable = 1;
            return v9x_gl_hw_no(V9X_GL_HWNO_UPLOAD);
        }
        hw->revision = object->revision;
        hw->filled = 1;
        /* The one copy is current: changes count from here. */
        v9x_gl_tex_dirty_reset(object);
        ++v9x_gl_hw_uploads;
        for (level = 0ul; !partial && level < levels; ++level) {
            v9x_gl_hw_upload_kb += upload_levels[level].bytes / 1024ul;
        }
        if (squared_storage != 0) {
            HeapFree(GetProcessHeap(), 0, squared_storage);
        }
    }
    if (squared) {
        ++v9x_gl_hw_squared_draws;
        *scale_s = (float)(v9x_s32)width / (float)(v9x_s32)side;
        *scale_t = (float)(v9x_s32)height / (float)(v9x_s32)side;
    }

    if (to_1555 == V9X_GL_TO_1555_FROM_565) {
        v9x_gl_tex_as_1555(texture, alpha_used);
    } else if (to_1555 == V9X_GL_TO_1555_FROM_4444) {
        /* The same alphas, 0 or one, so the same ops. */
        texture->format = V9X_R3D_ABI_FORMAT_ARGB1555;
    }
    texture->storage = V9X_R3D_ABI_TEXTURE_HW;
    texture->surface.surface = hw->surface;
    texture->levels = 0;
    texture->level_count = 0ul;
    return 1;
}

/*
 * The first draws of each distinct state, logged once each: what a game
 * actually asks for, in the terms the render interface is given, so two
 * engines' runs of the same scene can be compared entry by entry. Bounded
 * by the table, so a long session writes a few dozen lines, not one a draw.
 */
#define V9X_GL_STATE_SEEN_MAX 48u

static v9x_u32 v9x_gl_state_seen[V9X_GL_STATE_SEEN_MAX][5];
static unsigned int v9x_gl_state_seen_count;
/* The same, for the states the engine refused: what a game asks for that
 * sends it to the CPU. */
static v9x_u32 v9x_gl_refused_seen[V9X_GL_STATE_SEEN_MAX][5];
static unsigned int v9x_gl_refused_seen_count;

static void v9x_gl_note_state_in(v9x_u32 (*seen)[5], unsigned int *count,
                                 const char *tag,
                                 const V9X_GL_CONTEXT *context,
                                 const V9X_R3D_ABI_DRAW *draw);

static void v9x_gl_note_state(const V9X_GL_CONTEXT *context,
                              const V9X_R3D_ABI_DRAW *draw)
{
    v9x_gl_note_state_in(v9x_gl_state_seen, &v9x_gl_state_seen_count,
                         "state", context, draw);
}

static void v9x_gl_note_refused(const V9X_GL_CONTEXT *context,
                                const V9X_R3D_ABI_DRAW *draw)
{
    v9x_gl_note_state_in(v9x_gl_refused_seen, &v9x_gl_refused_seen_count,
                         "refused", context, draw);
}

static void v9x_gl_note_state_in(v9x_u32 (*seen)[5], unsigned int *count,
                                 const char *tag,
                                 const V9X_GL_CONTEXT *context,
                                 const V9X_R3D_ABI_DRAW *draw)
{
    const V9X_R3D_ABI_TEXTURE *texture = &draw->texture;
    const V9X_R3D_ABI_TEXTURE *texture1 = &draw->texture1;
    v9x_u32 key[5];
    v9x_u32 edge = 0ul;
    unsigned int i;
    char text[240];

    /* The size from the batch's CPU description, which a surface
     * texture's does not carry. */
    if (context->pending.texture.storage == V9X_R3D_ABI_TEXTURE_CPU &&
        context->pending.texture.levels != 0) {
        edge = (context->pending.texture.levels[0].width << 16) |
               context->pending.texture.levels[0].height;
    }
    key[0] = context->pending.texture_name;
    key[1] = (texture->storage << 24) | (texture->format << 16) |
             (texture->color_op << 8) | texture->alpha_op;
    key[2] = (draw->state.blend_enable << 24) | (draw->state.src_blend << 16) |
             (draw->state.dst_blend << 8) | draw->state.alpha_test_enable;
    key[3] = (draw->state.depth_enable << 24) | (draw->state.depth_func << 16) |
             (draw->state.depth_write << 8) | texture->mip;
    /* The second unit's combine: which env modes a game sets on it is
     * what the plan's census asks (gen3-sgis-multitexture.md). */
    key[4] = (texture1->storage << 24) | (texture1->format << 16) |
             (texture1->color_op << 8) | texture1->alpha_op;
    for (i = 0u; i < *count; ++i) {
        if (seen[i][0] == key[0] && seen[i][1] == key[1] &&
            seen[i][2] == key[2] && seen[i][3] == key[3] &&
            seen[i][4] == key[4]) {
            return;
        }
    }
    if (*count >= V9X_GL_STATE_SEEN_MAX) {
        return;
    }
    for (i = 0u; i < 5u; ++i) {
        seen[*count][i] = key[i];
    }
    ++*count;
    wsprintfA(text, "%s tex=%lu size=%08lX tex=%08lX blend=%08lX "
              "depth=%08lX colour=%08lX mask=%lX scissor=%lu,%lu,%lu,%lu "
              "fog=%lu tex1=%lu/%08lX env1=%06lX",
              tag, key[0], edge, key[1], key[2], key[3],
              draw->vertices != 0 ? draw->vertices[0].color : 0ul,
              draw->state.write_mask, draw->state.scissor_left,
              draw->state.scissor_top, draw->state.scissor_right,
              draw->state.scissor_bottom, draw->state.fog_enable,
              (DWORD)context->pending.texture1_name, key[4],
              texture1->env_color);
    v9x_gl_log(text);
}

/*
 * Where the process's batches went, logged when a context is deleted: the
 * numbers that say which remaining path costs a game its frame rate.
 * Batches and triangles for each of: untextured; a texture the engine
 * sampled from its own surface; a texture sent as CPU levels because it
 * does not fit the engine's surface rules (non-square counted apart); and
 * a surface texture the engine refused, sent again as CPU levels.
 */
#define V9X_GL_PATH_UNTEXTURED   0u
#define V9X_GL_PATH_HW_TEXTURE   1u
#define V9X_GL_PATH_CPU_TEXTURE  2u
#define V9X_GL_PATH_CPU_NONSQUARE 3u
#define V9X_GL_PATH_HW_REFUSED   4u
#define V9X_GL_PATH_COUNT        5u

static DWORD v9x_gl_path_batches[V9X_GL_PATH_COUNT];
static DWORD v9x_gl_path_triangles[V9X_GL_PATH_COUNT];

/* Hardware T&L's batches (v9x_gl_draw_tnl_batch), and the constant block
 * each new batch is built in before it is compared with the held one's:
 * 1440 bytes, kept off the stack. */
static V9X_R3D_TNL_CONSTANTS v9x_gl_tnl_constants_scratch;
/* Why a T&L batch did not join the one held: a screen batch was held, the
 * targets, texture or fragment state differed, the key or frame differed,
 * the constants differed, or there was no room. Measurement only. */
static DWORD v9x_gl_tnl_break[5];
static DWORD v9x_gl_tnl_batches;
static DWORD v9x_gl_tnl_triangles;
static DWORD v9x_gl_tnl_refused;
static DWORD v9x_gl_tnl_failed;

/* Batches drawn with the stencil test on, those with every colour channel
 * masked (stencil-only passes, as shadow volumes draw), and those the HAL
 * did not take: whether a program uses its stencil at all, which the
 * call census at exit also says but only on a clean exit. Measurement
 * only; logged beside the paths. */
static DWORD v9x_gl_stencil_batches;
static DWORD v9x_gl_stencil_masked;
static DWORD v9x_gl_stencil_failed;
/* The shader draw's batches (v9x_gl_draw_shader_batch): drawn, their
 * triangles, and those that fell back, unmapped or declined. */
static DWORD v9x_gl_shader_batches;
static DWORD v9x_gl_shader_triangles;
static DWORD v9x_gl_shader_unmapped;
static DWORD v9x_gl_shader_declined;

static void v9x_gl_path_note(unsigned int path, v9x_u32 triangles)
{
    ++v9x_gl_path_batches[path];
    v9x_gl_path_triangles[path] += triangles;
}

static void v9x_gl_path_log(void);

static void v9x_gl_counters_log(void)
{
    /* Fifteen counters of up to ten digits past a 190-character format. */
    char text[400];
    V9X_GL_CONTEXT *context;

    v9x_gl_path_log();
    v9x_gl_dlist_log();
    wsprintfA(text, "counters hwtex lost=%lu", v9x_gl_hw_lost);
    v9x_gl_log(text);
    /* Hardware T&L (step 3): batches and triangles the engine drew, ones
     * it refused (the CPU drew them), and failures after submission. */
    wsprintfA(text, "counters tnl batches=%lu triangles=%lu refused=%lu "
              "failed=%lu", v9x_gl_tnl_batches, v9x_gl_tnl_triangles,
              v9x_gl_tnl_refused, v9x_gl_tnl_failed);
    v9x_gl_log(text);
    /* The current context's capture (step 3b, gl_prim.h): triangles the
     * CPU's cull kept from the engine, captures a q other than 1 ended,
     * vertex array elements from the cache, batches the sink declined. */
    context = v9x_gl_current();
    if (context != 0) {
        wsprintfA(text, "counters tnl-capture culled=%lu abandoned=%lu "
                  "cached=%lu declined=%lu", context->pipeline.tnl_culled,
                  context->pipeline.tnl_abandoned,
                  context->pipeline.tnl_cached,
                  context->pipeline.tnl_declined);
        v9x_gl_log(text);
    }
    wsprintfA(text, "counters tnl-hold flush-for-screen=%lu new-segment=%lu "
              "flush-for-frame=%lu joined=%lu flush-segments-full=%lu",
              v9x_gl_tnl_break[0], v9x_gl_tnl_break[1], v9x_gl_tnl_break[2],
              v9x_gl_tnl_break[3], v9x_gl_tnl_break[4]);
    v9x_gl_log(text);
    wsprintfA(text, "counters hwtex live=%lu creates=%lu create-failed=%lu "
              "evictions=%lu uploads=%lu partial=%lu "
              "upload-kb=%lu squared=%lu alpha-dropped=%lu fog-dropped=%lu "
              "stubs=%lu failed r4=%lu r7=%lu r8=%lu other=%lu",
              (DWORD)v9x_gl_hwtex_count, v9x_gl_hw_creates,
              v9x_gl_hw_create_failures, v9x_gl_hw_evictions,
              v9x_gl_hw_uploads, v9x_gl_hw_partial_uploads,
              v9x_gl_hw_upload_kb,
              v9x_gl_hw_squared_draws, v9x_gl_alpha_tests_dropped,
              v9x_gl_fog_dropped, v9x_gl_stub_total,
              v9x_gl_draw_failures[4], v9x_gl_draw_failures[7],
              v9x_gl_draw_failures[8],
              v9x_gl_draw_failures[0] + v9x_gl_draw_failures[1] +
                  v9x_gl_draw_failures[2] + v9x_gl_draw_failures[3] +
                  v9x_gl_draw_failures[5] + v9x_gl_draw_failures[6] +
                  v9x_gl_draw_failures[9]);
    v9x_gl_log(text);
    /* What used to be dropped unseen: draws failed INVALID (a target the
     * HAL refused, until v9x_gl_target_recover), clears that failed, and
     * the targets refused and padded. */
    wsprintfA(text, "counters refused draw-invalid=%lu clear-invalid=%lu "
              "clear-other=%lu targets-refused=%lu targets-padded=%lu",
              v9x_gl_draw_failures[1], v9x_gl_clear_failures[1],
              v9x_gl_clear_failures[0] + v9x_gl_clear_failures[2] +
                  v9x_gl_clear_failures[3] + v9x_gl_clear_failures[4] +
                  v9x_gl_clear_failures[5] + v9x_gl_clear_failures[6] +
                  v9x_gl_clear_failures[7] + v9x_gl_clear_failures[8] +
                  v9x_gl_clear_failures[9],
              v9x_gl_targets_refused, v9x_gl_targets_padded);
    v9x_gl_log(text);
}

/* Every ten seconds while drawing: a game that runs slowly is measured
 * while it runs, not only when it exits. */
static void v9x_gl_counters_tick(void)
{
    DWORD now = GetTickCount();

    if (now - v9x_gl_report_last >= V9X_GL_REPORT_MS) {
        char text[160];

        wsprintfA(text, "time interval-ms=%lu swaps=%lu present-ms=%lu "
                  "draw-ms=%lu upload-ms=%lu",
                  now - v9x_gl_report_last, v9x_gl_swaps,
                  v9x_gl_ticks_ms(v9x_gl_present_ticks),
                  v9x_gl_tsc_bucket_ms(V9X_GL_TSC_IFACE,
                                       now - v9x_gl_report_last),
                  v9x_gl_ticks_ms(v9x_gl_upload_ticks));
        v9x_gl_log(text);
        v9x_gl_tsc_log(now - v9x_gl_report_last, v9x_gl_swaps);
        v9x_gl_swaps = 0ul;
        v9x_gl_present_ticks = 0ul;
        v9x_gl_upload_ticks = 0ul;
        v9x_gl_report_last = now;
        v9x_gl_counters_log();
    }
}

/* A float's bits, for a log line wsprintf cannot print as a float. */
static DWORD v9x_gl_bits(float value)
{
    return *(const DWORD *)&value;
}

/*
 * A failed batch: counted by result, and the first few dumped with the
 * first triangle's vertices as raw bits (sx sy sz rhw tu tv), which is
 * what an engine's range checks read. After that only the count, so a game
 * that fails a batch every frame does not also open the log every frame.
 */
static void v9x_gl_note_failure(v9x_u32 result, const V9X_GL_PENDING *pending,
                                v9x_u32 submitted)
{
    char text[240];
    unsigned int i;

    ++v9x_gl_draw_failures[result < V9X_GL_RESULT_SLOTS ? result : 0u];
    if (v9x_gl_failures_dumped >= V9X_GL_FAILURES_DUMPED_MAX) {
        return;
    }
    ++v9x_gl_failures_dumped;
    v9x_gl_log3("draw result=%lu triangles=%lu submitted=%lu", result,
                pending->triangles, submitted);
    for (i = 0u; i < 3u && i < pending->triangles * 3ul; ++i) {
        const V9X_R3D_ABI_VERTEX *v = &pending->vertices[i];

        wsprintfA(text, "  v%u sx=%08lX sy=%08lX sz=%08lX rhw=%08lX "
                  "tu=%08lX tv=%08lX", i, v9x_gl_bits(v->sx),
                  v9x_gl_bits(v->sy), v9x_gl_bits(v->sz),
                  v9x_gl_bits(v->rhw), v9x_gl_bits(v->tu),
                  v9x_gl_bits(v->tv));
        v9x_gl_log(text);
    }
}

static void v9x_gl_path_log(void)
{
    char text[320];

    wsprintfA(text, "paths batches/triangles untextured=%lu/%lu "
              "hw=%lu/%lu cpu=%lu/%lu cpu-nonsquare=%lu/%lu "
              "hw-refused=%lu/%lu two-units=%lu/%lu split=%lu/%lu "
              "split-declined=%lu",
              v9x_gl_path_batches[0], v9x_gl_path_triangles[0],
              v9x_gl_path_batches[1], v9x_gl_path_triangles[1],
              v9x_gl_path_batches[2], v9x_gl_path_triangles[2],
              v9x_gl_path_batches[3], v9x_gl_path_triangles[3],
              v9x_gl_path_batches[4], v9x_gl_path_triangles[4],
              v9x_gl_mtex_batches, v9x_gl_mtex_triangles,
              v9x_gl_split_batches, v9x_gl_split_triangles,
              v9x_gl_split_declined);
    v9x_gl_log(text);
    wsprintfA(text, "stencil batches=%lu colour-masked=%lu failed=%lu",
              v9x_gl_stencil_batches, v9x_gl_stencil_masked,
              v9x_gl_stencil_failed);
    v9x_gl_log(text);
    wsprintfA(text, "shader batches=%lu triangles=%lu unmapped=%lu "
              "declined=%lu", v9x_gl_shader_batches,
              v9x_gl_shader_triangles, v9x_gl_shader_unmapped,
              v9x_gl_shader_declined);
    v9x_gl_log(text);
}

/* The surface a colour buffer is drawn in: the back, or the front made on
 * first use. */
static void *v9x_gl_drawable_target(V9X_GL_DRAWABLE *drawable,
                                    unsigned int which)
{
    return which == V9X_GL_DRAW_FRONT ? v9x_gl_drawable_front(drawable)
                                      : v9x_gl_drawable_back(drawable);
}

static v9x_u32 v9x_gl_draw_split(V9X_GL_CONTEXT *context,
                                 const V9X_GL_PENDING *pending,
                                 unsigned int which,
                                 V9X_R3D_ABI_OUTCOME *outcome);

/*
 * A held batch into one colour buffer. The front's result is shown on the
 * window at once: GL_FRONT drawing is what the application means to be
 * seen without a swap, and nothing else would put it there. `split`
 * allows a two-unit batch no engine takes to be drawn in single-unit
 * passes; the passes themselves are drawn with it clear.
 */
static v9x_u32 v9x_gl_draw_into(V9X_GL_CONTEXT *context,
                                const V9X_GL_PENDING *pending,
                                unsigned int which,
                                V9X_R3D_ABI_OUTCOME *outcome, int split)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_GL_DRAWABLE *drawable;
    V9X_R3D_ABI_DRAW draw;
    /* The draw as first sent, for the unfogged retry. */
    V9X_R3D_ABI_DRAW first;
    v9x_u32 result;
    unsigned int i;
    unsigned int path;
    int hardware;
    int two_units = pending->texture1.storage != V9X_R3D_ABI_TEXTURE_NONE;
    float scale_s;
    float scale_t;
    float scale_s1 = 1.0f;
    float scale_t1 = 1.0f;
    DWORD draw_start;
    V9X_R3D_ABI_LEVEL cpu_levels[V9X_GL_TEXTURE_LEVELS];
    V9X_R3D_ABI_LEVEL cpu_levels1[V9X_GL_TEXTURE_LEVELS];

    draw_start = v9x_gl_tsc_begin();
    drawable = v9x_gl_bind_window(context, v9x_gl_context_window(context));
    v9x_gl_tsc_end(V9X_GL_TSC_BIND, draw_start);
    if (drawable == 0) {
        return V9X_R3D_RESULT_NO_MEMORY;
    }
    for (i = 0u; i < sizeof(draw); ++i) {
        ((BYTE *)&draw)[i] = 0u;
    }
    draw.struct_bytes = sizeof(draw);
    draw.generation = description->generation;
    draw.target.surface = v9x_gl_drawable_target(drawable, which);
    draw.depth.surface = v9x_gl_drawable_depth(drawable);
    if (draw.target.surface == 0) {
        return V9X_R3D_RESULT_NO_MEMORY;
    }
    draw.texture = pending->texture;
    draw.state = pending->state;
    draw.vertices = pending->vertices;
    draw.triangle_count = pending->triangles;
    if (two_units) {
        draw.texture1 = pending->texture1;
        draw.texcoords1 = pending->texcoords1;
        ++v9x_gl_mtex_batches;
        v9x_gl_mtex_triangles += pending->triangles;
    }
    v9x_gl_note_state(context, &draw);
    if (draw.texture.storage == V9X_R3D_ABI_TEXTURE_NONE) {
        path = V9X_GL_PATH_UNTEXTURED;
    } else {
        path = draw.texture.levels[0].width != draw.texture.levels[0].height
            ? V9X_GL_PATH_CPU_NONSQUARE : V9X_GL_PATH_CPU_TEXTURE;
    }
    draw_start = v9x_gl_tsc_begin();
    hardware = v9x_gl_hw_texture(context, pending->texture_name,
                                 pending->alpha_used, &draw.texture,
                                 &scale_s, &scale_t);
    /* Both units on surfaces or both on the CPU: an engine that samples
     * surfaces refuses CPU levels, and the software fallback takes no
     * surface, so a draw with one of each could be drawn by neither. */
    if (two_units) {
        const V9X_GL_TEXOBJ *object0 =
            v9x_gl_tex_object(&context->textures, pending->texture_name);
        int hardware1;

        v9x_gl_hwtex_pinned = hardware && object0 != 0
            ? (const V9X_GL_HWTEX *)object0->hw : 0;
        hardware1 = v9x_gl_hw_texture(context, pending->texture1_name,
                                      pending->alpha_used, &draw.texture1,
                                      &scale_s1, &scale_t1);
        v9x_gl_hwtex_pinned = 0;
        if (hardware1 != hardware) {
            draw.texture = pending->texture;
            draw.texture1 = pending->texture1;
            hardware = 0;
        }
    }
    v9x_gl_tsc_end(V9X_GL_TSC_HWTEX, draw_start);
    /* Drawn from the CPU: what the software rasterizer takes, from a copy
     * of the levels, so a texture past 512 (accepted since 2026-12-09)
     * is drawn reduced rather than refused (gl_texture.h). */
    if (!hardware) {
        v9x_gl_tex_fit_cpu(&context->textures, pending->texture_name,
                           &draw.texture, cpu_levels);
        if (two_units) {
            v9x_gl_tex_fit_cpu(&context->textures, pending->texture1_name,
                               &draw.texture1, cpu_levels1);
        }
    }
    if (hardware) {
        path = V9X_GL_PATH_HW_TEXTURE;
        if (scale_s != 1.0f || scale_t != 1.0f) {
            for (i = 0u; i < pending->triangles * 3ul; ++i) {
                v9x_gl_scaled_vertices[i] = pending->vertices[i];
                v9x_gl_scaled_vertices[i].tu *= scale_s;
                v9x_gl_scaled_vertices[i].tv *= scale_t;
            }
            draw.vertices = v9x_gl_scaled_vertices;
        }
        if (two_units && (scale_s1 != 1.0f || scale_t1 != 1.0f)) {
            for (i = 0u; i < pending->triangles * 3ul; ++i) {
                v9x_gl_scaled_tex1[i * 2u] =
                    pending->texcoords1[i * 2u] * scale_s1;
                v9x_gl_scaled_tex1[i * 2u + 1u] =
                    pending->texcoords1[i * 2u + 1u] * scale_t1;
            }
            draw.texcoords1 = v9x_gl_scaled_tex1;
        }
    }
    /* An alpha test that can discard nothing is not sent (gl_prim.h). The
     * test reads unit 0's alpha only, so a second unit keeps it. */
    if (!two_units &&
        v9x_gl_prim_alpha_test_passes(&draw.state, &draw.texture,
                                      draw.vertices,
                                      pending->triangles * 3ul)) {
        draw.state.alpha_test_enable = 0ul;
        ++v9x_gl_alpha_tests_dropped;
        /* The texture's alpha op was chosen with the test reading the
         * fragment's alpha; without it, and with no alpha blend factor,
         * nothing does, so it takes the form every engine has. */
        if (!v9x_gl_prim_blend_reads_alpha(&draw.state)) {
            v9x_gl_tex_fragment_alpha_unused(&draw.texture);
        }
    }
    /* A surface texture's ops reach a one-unit engine as a Direct3D
     * texture op, and REPLACE beside the fragment's alpha is none: Tux
     * Racer's fogged, blended sky was refused as it on the HD 4600, and
     * neither retry below could draw it (V9X-YP59WN). MODULATE by white
     * vertices is the same pixel, the rewrite the CIF wrapper makes. */
    if (hardware && !two_units &&
        v9x_gl_tex_replace_as_modulate(&draw.texture, draw.vertices,
                                       v9x_gl_scaled_vertices,
                                       pending->triangles * 3ul)) {
        draw.vertices = v9x_gl_scaled_vertices;
    }
    first = draw;
    draw_start = v9x_gl_tsc_begin();
    result = iface->draw(&draw, outcome);
    v9x_gl_tsc_end(V9X_GL_TSC_IFACE, draw_start);
    if (!hardware && draw.texture.storage == V9X_R3D_ABI_TEXTURE_CPU) {
        v9x_gl_tsc_end(V9X_GL_TSC_IFACE_CPU, draw_start);
    }
        ++v9x_gl_count_draws;
    if (result == V9X_R3D_RESULT_UNSUPPORTED && hardware) {
        /* Refused before anything was emitted: the same batch with the CPU
         * copy, which the software fallback draws, at its own s and t. */
        path = V9X_GL_PATH_HW_REFUSED;
        v9x_gl_note_refused(context, &draw);
        draw.texture = pending->texture;
        draw.vertices = pending->vertices;
        if (two_units) {
            draw.texture1 = pending->texture1;
            draw.texcoords1 = pending->texcoords1;
        }
        draw_start = v9x_gl_tsc_begin();
        result = iface->draw(&draw, outcome);
        v9x_gl_tsc_end(V9X_GL_TSC_IFACE, draw_start);
        ++v9x_gl_count_draws;
    }
    /*
     * An engine without fog (the ViRGE's S3D refuses it, d3d_virge.c) and
     * no software fallback draws the batch unfogged rather than not at
     * all, counted: the Glide wrapper's rule (glide_dll.c). It retries the
     * first form - the hardware texture, if there was one - since the CPU
     * copy is what such an engine refuses as well.
     */
    if (result == V9X_R3D_RESULT_UNSUPPORTED &&
        first.state.fog_enable != 0ul) {
        draw = first;
        draw.state.fog_enable = 0ul;
        draw.state.fog_color = 0ul;
        v9x_gl_fog_dropped += pending->triangles;
        draw_start = v9x_gl_tsc_begin();
        result = iface->draw(&draw, outcome);
        v9x_gl_tsc_end(V9X_GL_TSC_IFACE, draw_start);
        ++v9x_gl_count_draws;
    }
    v9x_gl_path_note(path, pending->triangles);
    if (draw.state.stencil_enable != 0ul) {
        ++v9x_gl_stencil_batches;
        if (draw.state.write_mask == 0ul) {
            ++v9x_gl_stencil_masked;
        }
        if (result != V9X_R3D_RESULT_OK) {
            ++v9x_gl_stencil_failed;
        }
    }
    if (result == V9X_R3D_RESULT_STALE && v9x_gl_redescribe_all()) {
        drawable = v9x_gl_bind_window(context,
                                      v9x_gl_context_window(context));
        if (drawable == 0) {
            return V9X_R3D_RESULT_NO_MEMORY;
        }
        draw.generation = description->generation;
        draw.target.surface = v9x_gl_drawable_target(drawable, which);
        draw.depth.surface = v9x_gl_drawable_depth(drawable);
        if (draw.target.surface == 0) {
            return V9X_R3D_RESULT_NO_MEMORY;
        }
        draw.texture = pending->texture;
        draw.vertices = pending->vertices;
        if (two_units) {
            draw.texture1 = pending->texture1;
            draw.texcoords1 = pending->texcoords1;
        }
        draw_start = v9x_gl_tsc_begin();
        result = iface->draw(&draw, outcome);
        v9x_gl_tsc_end(V9X_GL_TSC_IFACE, draw_start);
        ++v9x_gl_count_draws;
    }
    /* A target the HAL will not bind: the same draw into wider surfaces.
     * INVALID is a refusal before submission, so nothing is drawn twice. */
    if (result == V9X_R3D_RESULT_INVALID &&
        v9x_gl_target_recover(drawable, which)) {
        draw.target.surface = v9x_gl_drawable_target(drawable, which);
        draw.depth.surface = v9x_gl_drawable_depth(drawable);
        if (draw.target.surface == 0) {
            return V9X_R3D_RESULT_NO_MEMORY;
        }
        draw_start = v9x_gl_tsc_begin();
        result = iface->draw(&draw, outcome);
        v9x_gl_tsc_end(V9X_GL_TSC_IFACE, draw_start);
        ++v9x_gl_count_draws;
    }
    if (result == V9X_R3D_RESULT_UNSUPPORTED && two_units && split) {
        return v9x_gl_draw_split(context, pending, which, outcome);
    }
    if (result == V9X_R3D_RESULT_OK && which == V9X_GL_DRAW_BACK) {
        v9x_gl_drawable_note_draw(drawable);
    }
    if (result == V9X_R3D_RESULT_OK && which == V9X_GL_DRAW_FRONT) {
        v9x_gl_drawable_show_front(drawable);
    }
    return result;
}

/*
 * A two-unit batch that neither the engine nor the software fallback took
 * - on the Mach64, which has no fallback, a unit-1 combine its composite
 * does not have - drawn as the single-unit passes the application would
 * have drawn without GL_SGIS_multitexture (v9x_gl_prim_split). Without
 * them such a batch drew nothing, where the application not offered the
 * extension drew it. A unit-1 pass is unit 1's texture at unit 1's
 * coordinates, built in a copy of the batch.
 */
static V9X_GL_PENDING v9x_gl_split_pending;

static v9x_u32 v9x_gl_draw_split(V9X_GL_CONTEXT *context,
                                 const V9X_GL_PENDING *pending,
                                 unsigned int which,
                                 V9X_R3D_ABI_OUTCOME *outcome)
{
    V9X_GL_SPLIT_PASS passes[V9X_GL_SPLIT_PASSES_MAX];
    V9X_GL_PENDING *copy = &v9x_gl_split_pending;
    v9x_u32 count;
    v9x_u32 pass;
    v9x_u32 i;
    v9x_u32 result = V9X_R3D_RESULT_UNSUPPORTED;

    count = v9x_gl_prim_split(&pending->state, &pending->texture1, passes);
    if (count == 0ul) {
        ++v9x_gl_split_declined;
        return V9X_R3D_RESULT_UNSUPPORTED;
    }
    ++v9x_gl_split_batches;
    v9x_gl_split_triangles += pending->triangles;
    for (pass = 0ul; pass < count; ++pass) {
        *copy = *pending;
        copy->texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
        copy->state = passes[pass].state;
        if (passes[pass].unit != 0ul) {
            copy->texture = pending->texture1;
            copy->texture.color_op = passes[pass].color_op;
            /* MODULATE over a texture without alpha is the stage that
             * keeps the fragment's (v9x_r3d_texture_op); the passes read
             * no alpha but DECALALPHA's, which is a REPLACE. */
            copy->texture.alpha_op =
                passes[pass].color_op == V9X_R3D_ABI_COLOROP_MODULATE &&
                pending->texture1.format == V9X_R3D_ABI_FORMAT_RGB565
                    ? V9X_R3D_ABI_ALPHAOP_FRAGMENT : passes[pass].alpha_op;
            copy->texture_name = pending->texture1_name;
            copy->alpha_used = v9x_gl_prim_blend_reads_alpha(&copy->state);
            for (i = 0ul; i < pending->triangles * 3ul; ++i) {
                copy->vertices[i].tu = pending->texcoords1[i * 2ul];
                copy->vertices[i].tv = pending->texcoords1[i * 2ul + 1ul];
                if (passes[pass].env_colour != 0ul) {
                    copy->vertices[i].color =
                        0xFF000000ul | pending->texture1.env_color;
                }
            }
        }
        result = v9x_gl_draw_into(context, copy, which, outcome, 0);
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
    }
    return result;
}

/* The held screen batch into each colour buffer it is drawn in. */
static void v9x_gl_pending_passes(V9X_GL_CONTEXT *context,
                                  V9X_GL_PENDING *pending)
{
    V9X_R3D_ABI_OUTCOME outcome;
    unsigned int pass;
    v9x_u32 result;

    for (pass = 0u; pass < 2u; ++pass) {
        unsigned int which = pass == 0u ? V9X_GL_DRAW_BACK
                                        : V9X_GL_DRAW_FRONT;

        if ((pending->targets & which) == 0u) {
            continue;
        }
        outcome.submitted = 0ul;
        result = v9x_gl_draw_into(context, pending, which, &outcome, 1);
        if (result != V9X_R3D_RESULT_OK) {
            v9x_gl_note_failure(result, pending, outcome.submitted);
        }
    }
}

static void v9x_gl_pending_flush(V9X_GL_CONTEXT *context)
{
    V9X_GL_PENDING *pending;
    DWORD flush_started;

    if (context == 0 || context->pending.triangles == 0ul ||
        v9x_gl_device_interface() == 0) {
        return;
    }
    flush_started = v9x_gl_tsc_begin();
    pending = &context->pending;
    EnterCriticalSection(&v9x_gl_lock);
    /*
     * A held T&L batch the engine refuses is drawn by the CPU instead: each
     * segment's triangles transformed, clipped and windowed from the held
     * object vertices under the constants and frame they were captured
     * with (v9x_gl_prim_tnl_screen), and sent the ordinary way a batch at a
     * time under the segment's texture and state.
     */
    if (pending->tnl) {
        const V9X_GL_TNL_HOLD *hold = context->tnl_hold;
        v9x_u32 n;

        pending->tnl = 0;
        pending->triangles = 0ul;
        if (!v9x_gl_flush_tnl(context, pending)) {
            for (n = 0ul; n < hold->segment_count; ++n) {
                const V9X_GL_TNL_SEGMENT *seg = &hold->segment[n];
                v9x_u32 next = seg->first_index;

                pending->texture = seg->texture;
                pending->texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
                pending->texture_name = seg->texture_name;
                pending->texture1_name = 0u;
                pending->state = seg->state;
                pending->alpha_used = seg->alpha_used;
                while (next + 3ul <= seg->first_index + seg->index_count) {
                    pending->triangles = v9x_gl_prim_tnl_screen(
                        &seg->constants, &hold->frame, &seg->state,
                        hold->vertices, hold->indices,
                        seg->first_index + seg->index_count, &next,
                        pending->vertices, V9X_R3D_ABI_BATCH_MAX);
                    if (pending->triangles != 0ul) {
                        v9x_gl_pending_passes(context, pending);
                    }
                }
            }
            pending->triangles = 0ul;
        }
    }
    if (pending->triangles != 0ul) {
        v9x_gl_pending_passes(context, pending);
    }
    pending->tnl = 0;
    pending->triangles = 0ul;
    ++v9x_gl_count_flushes;
    v9x_gl_tsc_end(v9x_gl_in_vertex ? V9X_GL_TSC_FLUSH_IN_VERTEX
                                    : V9X_GL_TSC_FLUSH, flush_started);
    v9x_gl_tsc_wall();
    v9x_gl_counters_tick();
    LeaveCriticalSection(&v9x_gl_lock);
}

/*
 * The render interface's shader draw (slice 4c of docs\plans\
 * opengl-doom3-arb-path.md, render ABI 11): a batch whose units combine
 * (ARB_texture_env_combine) or sample a cube map is drawn as Direct3D
 * stages the HAL makes a pixel shader of, with both units' s t r q from
 * the pipeline's batch_wide. Batches drawn so, triangles, and batches
 * that fell back to the ordinary draw: unmapped (an environment
 * gl_combine.c does not map, or two different CONSTANTs), declined (no
 * hardware copy, a squared copy, or the HAL said UNSUPPORTED); the
 * counters are declared with the other batch counters.
 */

/* Whether unit `u` draws: a 2D texture enabled (unit 0's by the state's
 * capability) or a cube map enabled. */
static int v9x_gl_shader_unit_on(const V9X_GL_CONTEXT *context, v9x_u32 u)
{
    const V9X_GL_TEXUNIT *unit = &context->textures.units[u];

    if (unit->cube_enabled) {
        return 1;
    }
    return u == 0ul ? v9x_gl_state_cap(&context->state, V9X_GL_TEXTURE_2D)
                    : unit->enabled;
}

/* The shader draw is wanted: the engine has it, and an enabled unit
 * combines or samples a cube. */
static int v9x_gl_shader_wanted(const V9X_GL_CONTEXT *context)
{
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    v9x_u32 u;

    if (description == 0 || description->shader_stages == 0ul) {
        return 0;
    }
    for (u = 0ul; u < V9X_GL_TEXTURE_UNITS; ++u) {
        const V9X_GL_TEXUNIT *unit = &context->textures.units[u];

        if (v9x_gl_shader_unit_on(context, u) &&
            (unit->cube_enabled || unit->env_mode == V9X_GL_COMBINE_ARB)) {
            return 1;
        }
    }
    return 0;
}

/* Whether a stage reads the texture factor. */
static int v9x_gl_shader_reads_factor(const V9X_GL_STAGE *stage)
{
    return stage->color_arg1 == V9X_GL_D3DTA_TFACTOR ||
           stage->color_arg2 == V9X_GL_D3DTA_TFACTOR ||
           stage->alpha_arg1 == V9X_GL_D3DTA_TFACTOR ||
           stage->alpha_arg2 == V9X_GL_D3DTA_TFACTOR;
}

/* A D3DCOLOR channel as 0 to 1. */
static float v9x_gl_shader_channel(DWORD colour, unsigned int shift)
{
    return (float)((colour >> shift) & 0xfful) / 255.0f;
}

static V9X_R3D_ABI_SHADER_DRAW v9x_gl_shader_draw;
static float v9x_gl_shader_vertices[3u * V9X_R3D_ABI_BATCH_MAX *
                                    V9X_R3D_ABI_SHADER_FLOATS];

/*
 * The batch through the shader draw, into every buffer it targets; the
 * held batch is drawn first so order is kept. 1 when drawn; 0, with
 * nothing emitted, for the caller to draw it the ordinary way.
 */
static int v9x_gl_draw_shader_batch(V9X_GL_CONTEXT *context,
                                    const V9X_R3D_ABI_VERTEX *vertices,
                                    v9x_u32 triangle_count,
                                    unsigned int targets)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_R3D_ABI_SHADER_DRAW *sd = &v9x_gl_shader_draw;
    const GLfloat *wide = context->pipeline.batch_wide;
    V9X_GL_DRAWABLE *drawable;
    V9X_R3D_ABI_OUTCOME outcome;
    v9x_u32 factor = 0ul;
    int factor_set = 0;
    int drawn = 0;
    unsigned int pass;
    v9x_u32 count = 0ul;
    v9x_u32 u;
    v9x_u32 i;
    v9x_u32 result;

    if (iface == 0 || iface->draw_shader == 0 ||
        !context->pipeline.wide_on) {
        ++v9x_gl_shader_declined;
        return 0;
    }
    for (i = 0ul; i < sizeof(*sd); ++i) {
        ((BYTE *)sd)[i] = 0u;
    }
    v9x_gl_hwtex_pinned = 0;
    for (u = 0ul; u < V9X_GL_TEXTURE_UNITS; ++u) {
        const V9X_GL_TEXUNIT *unit = &context->textures.units[u];
        V9X_R3D_ABI_SHADER_STAGE *stage = &sd->stages[count];
        V9X_GL_STAGE ops;
        V9X_GL_TEXOBJ *object;

        if (!v9x_gl_shader_unit_on(context, u)) {
            break;
        }
        if (unit->cube_enabled) {
            object = unit->bound_cube == 0u
                         ? &context->textures.default_cube_object
                         : v9x_gl_tex_object(&context->textures,
                                             unit->bound_cube);
        } else {
            object = v9x_gl_tex_object(&context->textures, unit->bound);
        }
        if (object == 0 ||
            !v9x_gl_combine_stage(unit, object->base_format, &ops)) {
            ++v9x_gl_shader_unmapped;
            return 0;
        }
        if (v9x_gl_shader_reads_factor(&ops)) {
            if (factor_set && factor != unit->env_color_argb) {
                ++v9x_gl_shader_unmapped;
                return 0;
            }
            factor = unit->env_color_argb;
            factor_set = 1;
        }
        if (unit->cube_enabled) {
            if (!v9x_gl_hw_cube(object, &stage->texture)) {
                ++v9x_gl_shader_declined;
                return 0;
            }
        } else {
            V9X_R3D_ABI_LEVEL *levels = u == 0ul ? context->levels
                                                 : context->levels1;
            float scale_s;
            float scale_t;

            v9x_gl_describe_texture(context, u, &stage->texture, levels);
            if (stage->texture.storage == V9X_R3D_ABI_TEXTURE_NONE ||
                !v9x_gl_hw_texture(context, unit->bound, 1, &stage->texture,
                                   &scale_s, &scale_t) ||
                scale_s != 1.0f || scale_t != 1.0f) {
                ++v9x_gl_shader_declined;
                return 0;
            }
        }
        /* Unit 1's copy must not evict unit 0's. */
        v9x_gl_hwtex_pinned = (const V9X_GL_HWTEX *)object->hw;
        stage->color_op = ops.color_op;
        stage->color_arg1 = ops.color_arg1;
        stage->color_arg2 = ops.color_arg2;
        stage->alpha_op = ops.alpha_op;
        stage->alpha_arg1 = ops.alpha_arg1;
        stage->alpha_arg2 = ops.alpha_arg2;
        ++count;
    }
    v9x_gl_hwtex_pinned = 0;
    /* Unit 1 alone (unit 0 off) is the ordinary path's case. */
    if (count == 0ul || count > description->shader_stages) {
        ++v9x_gl_shader_declined;
        return 0;
    }

    /* The engine's wide vertex: position with the true rhw (the emit
     * multiplied it by unit 0's q, which the shader divides itself), the
     * colours as floats, fog in specular's alpha, then each unit's s t r
     * q undivided. */
    for (i = 0ul; i < triangle_count * 3ul; ++i) {
        const V9X_R3D_ABI_VERTEX *from = &vertices[i];
        const GLfloat *w = &wide[i * 8ul];
        float *to = &v9x_gl_shader_vertices[i * V9X_R3D_ABI_SHADER_FLOATS];
        float rhw = from->rhw;
        unsigned int k;

        if (w[3] != 0.0f && w[3] != 1.0f) {
            rhw /= w[3];
        }
        to[0] = from->sx;
        to[1] = from->sy;
        to[2] = from->sz;
        to[3] = rhw;
        to[4] = v9x_gl_shader_channel(from->color, 16u);
        to[5] = v9x_gl_shader_channel(from->color, 8u);
        to[6] = v9x_gl_shader_channel(from->color, 0u);
        to[7] = v9x_gl_shader_channel(from->color, 24u);
        to[8] = v9x_gl_shader_channel(from->specular, 16u);
        to[9] = v9x_gl_shader_channel(from->specular, 8u);
        to[10] = v9x_gl_shader_channel(from->specular, 0u);
        to[11] = v9x_gl_shader_channel(from->specular, 24u);
        for (k = 0u; k < 8u; ++k) {
            to[12u + k] = w[k];
        }
        for (k = 20u; k < V9X_R3D_ABI_SHADER_FLOATS; ++k) {
            to[k] = (k & 3u) == 3u ? 1.0f : 0.0f;
        }
    }

    sd->struct_bytes = sizeof(*sd);
    sd->generation = description->generation;
    v9x_gl_prim_abi_state(&context->state, &context->pipeline, &sd->state);
    sd->stage_count = count;
    sd->texture_factor = factor;
    sd->specular = 0ul;
    sd->vertices = v9x_gl_shader_vertices;
    sd->triangle_count = triangle_count;

    v9x_gl_pending_flush(context);
    drawable = v9x_gl_bind_window(context, v9x_gl_context_window(context));
    if (drawable == 0) {
        ++v9x_gl_shader_declined;
        return 0;
    }
    sd->depth.surface = v9x_gl_drawable_depth(drawable);
    for (pass = 0u; pass < 2u; ++pass) {
        unsigned int which = pass == 0u ? V9X_GL_DRAW_BACK
                                        : V9X_GL_DRAW_FRONT;

        if ((targets & which) == 0u) {
            continue;
        }
        sd->target.surface = v9x_gl_drawable_target(drawable, which);
        if (sd->target.surface == 0) {
            continue;
        }
        outcome.submitted = 0ul;
        result = iface->draw_shader(sd, &outcome);
        ++v9x_gl_count_draws;
        if (result == V9X_R3D_RESULT_OK && which == V9X_GL_DRAW_BACK) {
            v9x_gl_drawable_note_draw(drawable);
        }
        /* Refused before anything was drawn: the ordinary way instead. A
         * refusal on the second buffer after the first was drawn cannot
         * be undone there; it is noted with the draws that failed. */
        if (result == V9X_R3D_RESULT_UNSUPPORTED && outcome.submitted == 0ul &&
            drawn == 0) {
            ++v9x_gl_shader_declined;
            return 0;
        }
        if (result != V9X_R3D_RESULT_OK) {
            ++v9x_gl_draw_failures[result < V9X_GL_RESULT_SLOTS ? result
                                                                : 0u];
        }
        drawn = 1;
    }
    ++v9x_gl_shader_batches;
    v9x_gl_shader_triangles += triangle_count;
    return 1;
}

/*
 * The pipeline's sink: the batch joins the held one when it is drawn the
 * same way into the same buffers and fits, and otherwise the held one is
 * drawn and this one held in its place. GL_NONE holds nothing.
 */
static int v9x_gl_draw_batch_body(V9X_GL_CONTEXT *context,
                                  const V9X_R3D_ABI_VERTEX *vertices,
                                  const GLfloat *texcoords1,
                                  v9x_u32 triangle_count,
                                  DWORD *prep_started);

static int v9x_gl_draw_batch(void *user, const V9X_R3D_ABI_VERTEX *vertices,
                             const GLfloat *texcoords1,
                             v9x_u32 triangle_count)
{
    V9X_GL_CONTEXT *context = (V9X_GL_CONTEXT *)user;

    DWORD sink_started = v9x_gl_tsc_begin();
    DWORD prep_started;
    int result;

    ++v9x_gl_count_sinks;
    result = v9x_gl_draw_batch_body(context, vertices, texcoords1,
                                    triangle_count, &prep_started);
    v9x_gl_tsc_end(V9X_GL_TSC_SINK, sink_started);
    return result;
}

static int v9x_gl_draw_batch_body(V9X_GL_CONTEXT *context,
                                  const V9X_R3D_ABI_VERTEX *vertices,
                                  const GLfloat *texcoords1,
                                  v9x_u32 triangle_count,
                                  DWORD *prep_started)
{
    V9X_GL_PENDING *pending = &context->pending;
    V9X_R3D_ABI_TEXTURE texture;
    V9X_R3D_ABI_TEXTURE texture1;
    V9X_R3D_ABI_STATE state;
    unsigned int targets;
    v9x_u32 i;
    v9x_u32 level;
    int same;
    /* Unit 1 enabled with unit 0 off: its texture is the draw's one, in
     * the interface's unit 0, with its coordinates as tu/tv. */
    int unit1_alone = 0;
    GLuint name0 = context->textures.units[0].bound;
    DWORD part_started;

    if (v9x_gl_device_interface() == 0) {
        return 0;
    }
    targets = v9x_gl_state_draw_targets(&context->state);
    if (targets == 0u || triangle_count == 0ul) {
        return 1;
    }
    *prep_started = v9x_gl_tsc_begin();
    /* Combine or a cube map: the shader draw, and the ordinary draw below
     * when it is not taken (counted there). */
    if (v9x_gl_shader_wanted(context) &&
        v9x_gl_draw_shader_batch(context, vertices, triangle_count,
                                 targets)) {
        return 1;
    }
    v9x_gl_describe_texture(context, 0ul, &texture, context->levels);
    texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
    if (texcoords1 != 0) {
        v9x_gl_describe_texture(context, 1ul, &texture1, context->levels1);
        if (texture1.storage == V9X_R3D_ABI_TEXTURE_NONE) {
            texcoords1 = 0;
        } else if (texture.storage == V9X_R3D_ABI_TEXTURE_NONE) {
            texture = texture1;
            texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
            name0 = context->textures.units[1].bound;
            unit1_alone = 1;
        }
    }
    part_started = v9x_gl_tsc_begin();
    v9x_gl_tsc_end(V9X_GL_TSC_PREP_TEXTURE, *prep_started);
    v9x_gl_prim_abi_state(&context->state, &context->pipeline, &state);
    v9x_gl_tsc_end(V9X_GL_TSC_PREP_STATE, part_started);
    part_started = v9x_gl_tsc_begin();
    /* A held T&L batch never takes screen triangles: its vertices are in
     * another space (v9x_gl_draw_tnl_batch). */
    same = pending->triangles == 0ul ||
           (!pending->tnl && pending->targets == targets &&
            pending->triangles + triangle_count <= V9X_R3D_ABI_BATCH_MAX &&
            v9x_gl_prim_same_draw(&pending->texture, &pending->state,
                                  &texture, &state) &&
            pending->texture1.storage == texture1.storage &&
            (texture1.storage == V9X_R3D_ABI_TEXTURE_NONE ||
             v9x_gl_prim_same_draw(&pending->texture1, &pending->state,
                                   &texture1, &state)));
    v9x_gl_tsc_end(V9X_GL_TSC_PREP_SAME, part_started);
    v9x_gl_tsc_end(V9X_GL_TSC_SINK_PREP, *prep_started);
    if (!same) {
        part_started = v9x_gl_tsc_begin();
        v9x_gl_pending_flush(context);
        v9x_gl_tsc_end(V9X_GL_TSC_SINK_FLUSH, part_started);
    }
    part_started = v9x_gl_tsc_begin();
    if (pending->triangles == 0ul) {
        pending->texture = texture;
        if (texture.storage == V9X_R3D_ABI_TEXTURE_CPU) {
            for (level = 0ul; level < texture.level_count; ++level) {
                pending->levels[level] = texture.levels[level];
            }
            pending->texture.levels = pending->levels;
        }
        pending->texture1 = texture1;
        if (texture1.storage == V9X_R3D_ABI_TEXTURE_CPU) {
            for (level = 0ul; level < texture1.level_count; ++level) {
                pending->levels1[level] = texture1.levels[level];
            }
            pending->texture1.levels = pending->levels1;
        }
        pending->texture1_name = context->textures.units[1].bound;
        pending->state = state;
        pending->targets = targets;
        pending->texture_name = name0;
        pending->alpha_used =
            v9x_gl_prim_fragment_alpha_used(&context->state,
                                            &context->pipeline);
    }
    for (i = 0ul; i < triangle_count * 3ul; ++i) {
        pending->vertices[pending->triangles * 3ul + i] = vertices[i];
    }
    if (unit1_alone) {
        for (i = 0ul; i < triangle_count * 3ul; ++i) {
            pending->vertices[pending->triangles * 3ul + i].tu =
                texcoords1[i * 2ul];
            pending->vertices[pending->triangles * 3ul + i].tv =
                texcoords1[i * 2ul + 1ul];
        }
    } else if (texture1.storage != V9X_R3D_ABI_TEXTURE_NONE) {
        for (i = 0ul; i < triangle_count * 6ul; ++i) {
            pending->texcoords1[pending->triangles * 6ul + i] = texcoords1[i];
        }
    }
    pending->triangles += triangle_count;
    v9x_gl_tsc_end(V9X_GL_TSC_SINK_COPY, part_started);
    if (pending->triangles == V9X_R3D_ABI_BATCH_MAX) {
        part_started = v9x_gl_tsc_begin();
        v9x_gl_pending_flush(context);
        v9x_gl_tsc_end(V9X_GL_TSC_SINK_FLUSH, part_started);
    }
    return 1;
}

/* ---- Hardware T&L (docs\plans\hardware-tnl.md, step 3) --------------- */

/*
 * Whether this context's primitives are captured for the engine: the HAL
 * said its engine runs T&L (describe's tnl, ABI 7), and the environment
 * does not say V9XGL_TNL=0. The variable is a measuring switch for the
 * A/B comparison against the CPU path the plan's step 3 gate needs - the
 * default, with it unset, is on.
 */
static int v9x_gl_tnl_wanted(void)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    char value[4];

    if (iface == 0 || description == 0 || description->tnl == 0ul ||
        iface->draw_tnl == 0) {
        return 0;
    }
    if (GetEnvironmentVariableA("V9XGL_TNL", value, sizeof(value)) != 0ul &&
        value[0] == '0') {
        return 0;
    }
    return 1;
}

/*
 * One target's draw of a captured batch: the ordinary draw's description
 * - the target, depth, hardware texture with its scale, the alpha test
 * dropped when it cannot fail, REPLACE drawn as MODULATE - then the key,
 * constants and viewport, through draw_tnl. A texture that is not on a
 * surface is left to the CPU path whole: UNSUPPORTED, nothing emitted.
 * STALE is answered the same way, so the CPU path's redescribe handles it.
 */
static v9x_u32 v9x_gl_draw_tnl_into(V9X_GL_CONTEXT *context,
                                    const V9X_GL_PENDING *pending,
                                    unsigned int which,
                                    V9X_R3D_ABI_OUTCOME *outcome)
{
    V9X_GL_TNL_HOLD *hold = context->tnl_hold;
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_GL_DRAWABLE *drawable;
    V9X_R3D_ABI_TNL_DRAW tnl;
    v9x_u32 result;
    unsigned int i;
    v9x_u32 n;

    (void)pending;
    drawable = v9x_gl_bind_window(context, v9x_gl_context_window(context));
    if (drawable == 0) {
        return V9X_R3D_RESULT_NO_MEMORY;
    }
    /* Every segment's vertices from the copy the scale and REPLACE rewrite
     * may change; untouched where neither applies. */
    for (i = 0u; i < hold->vertex_count; ++i) {
        hold->scaled[i] = hold->vertices[i];
    }
    for (n = 0ul; n < hold->segment_count; ++n) {
        V9X_GL_TNL_SEGMENT *seg = &hold->segment[n];
        V9X_R3D_ABI_DRAW *draw = &hold->draws[n];
        V9X_R3D_ABI_VERTEX *vertices = hold->scaled + seg->first_vertex;
        int hardware;
        float scale_s = 1.0f;
        float scale_t = 1.0f;

        for (i = 0u; i < sizeof(*draw); ++i) {
            ((BYTE *)draw)[i] = 0u;
        }
        draw->struct_bytes = sizeof(*draw);
        draw->generation = description->generation;
        draw->target.surface = v9x_gl_drawable_target(drawable, which);
        draw->depth.surface = v9x_gl_drawable_depth(drawable);
        if (draw->target.surface == 0) {
            return V9X_R3D_RESULT_NO_MEMORY;
        }
        /* An indexed draw: the inner draw's triangle count is 1
         * (r3d_abi.h). */
        draw->texture = seg->texture;
        draw->state = seg->state;
        draw->vertices = hold->scaled;
        draw->triangle_count = 1ul;
        hardware = v9x_gl_hw_texture(context, seg->texture_name,
                                     seg->alpha_used, &draw->texture,
                                     &scale_s, &scale_t);
        if (seg->texture.storage != V9X_R3D_ABI_TEXTURE_NONE && !hardware) {
            return V9X_R3D_RESULT_UNSUPPORTED;
        }
        if (hardware && (scale_s != 1.0f || scale_t != 1.0f)) {
            for (i = 0u; i < seg->vertex_count; ++i) {
                vertices[i].tu *= scale_s;
                vertices[i].tv *= scale_t;
            }
        }
        if (v9x_gl_prim_alpha_test_passes(&draw->state, &draw->texture,
                                          vertices, seg->vertex_count)) {
            draw->state.alpha_test_enable = 0ul;
            ++v9x_gl_alpha_tests_dropped;
            if (!v9x_gl_prim_blend_reads_alpha(&draw->state)) {
                v9x_gl_tex_fragment_alpha_unused(&draw->texture);
            }
        }
        if (hardware) {
            (void)v9x_gl_tex_replace_as_modulate(&draw->texture, vertices,
                                                 vertices,
                                                 seg->vertex_count);
        }
        hold->requests[n].draw = draw;
        hold->requests[n].constants = &seg->constants;
        hold->requests[n].first_index = seg->first_index;
        hold->requests[n].index_count = seg->index_count;
    }

    /* The frame as the batch was captured under, not the state now. One
     * segment goes as a plain draw under its constants. */
    tnl = hold->frame;
    tnl.draw = &hold->draws[0];
    tnl.key = &hold->key;
    tnl.constants = &hold->segment[0].constants;
    tnl.indices = hold->indices;
    tnl.index_count = hold->index_count;
    tnl.vertex_count = hold->vertex_count;
    tnl.segments = hold->segment_count > 1ul ? hold->requests : 0;
    tnl.segment_count = hold->segment_count > 1ul ? hold->segment_count : 0ul;
    tnl.normals = (hold->key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul
        ? hold->normals : 0;
    result = iface->draw_tnl(&tnl, outcome);
    ++v9x_gl_count_draws;
    if (result == V9X_R3D_RESULT_OK && which == V9X_GL_DRAW_BACK) {
        v9x_gl_drawable_note_draw(drawable);
    }
    if (result == V9X_R3D_RESULT_STALE) {
        return V9X_R3D_RESULT_UNSUPPORTED;
    }
    if (result == V9X_R3D_RESULT_OK && which == V9X_GL_DRAW_FRONT) {
        v9x_gl_drawable_show_front(drawable);
    }
    return result;
}

/*
 * A held T&L batch's draw, from v9x_gl_pending_flush under the lock. Zero
 * when the first target refused it with nothing emitted: the caller then
 * draws the CPU's twin in its place. Otherwise it is drawn, or failed
 * after submission and is counted as a screen batch's failure is.
 */
static int v9x_gl_flush_tnl(V9X_GL_CONTEXT *context, V9X_GL_PENDING *pending)
{
    V9X_R3D_ABI_OUTCOME outcome;
    v9x_u32 result;
    unsigned int pass;
    int drawn = 0;

    for (pass = 0u; pass < 2u; ++pass) {
        unsigned int which = pass == 0u ? V9X_GL_DRAW_BACK
                                        : V9X_GL_DRAW_FRONT;

        if ((pending->targets & which) == 0u) {
            continue;
        }
        outcome.submitted = 0ul;
        result = v9x_gl_draw_tnl_into(context, pending, which, &outcome);
        if (result == V9X_R3D_RESULT_UNSUPPORTED && !drawn) {
            ++v9x_gl_tnl_refused;
            return 0;
        }
        if (result != V9X_R3D_RESULT_OK) {
            ++v9x_gl_tnl_failed;
            v9x_gl_note_failure(result, pending, outcome.submitted);
        }
        drawn = 1;
    }
    ++v9x_gl_tnl_batches;
    v9x_gl_tnl_triangles += context->tnl_hold->index_count / 3ul;
    return 1;
}

/* The same bytes: keys, constant blocks and frames are compared whole. */
static int v9x_gl_same_bytes(const void *a, const void *b, unsigned int bytes)
{
    const BYTE *x = (const BYTE *)a;
    const BYTE *y = (const BYTE *)b;
    unsigned int i;

    for (i = 0u; i < bytes; ++i) {
        if (x[i] != y[i]) {
            return 0;
        }
    }
    return 1;
}

/*
 * The pipeline's T&L sink (gl_prim.h): held, as the screen sink holds its
 * batches, and merged with the batch already held when that one is a T&L
 * batch drawn the same way into the same buffers - the same texture and
 * fragment state, and the same key, constants, viewport and cull - with
 * room for its vertices and indices. Half-Life begins a primitive per
 * polygon: drawn one batch each, its timedemo ran at 24 fps against the
 * CPU path's 85 (the 4570, boot 84).
 */
static int v9x_gl_draw_tnl_batch(void *user, const V9X_R3D_ABI_VERTEX *object,
                                 const GLfloat *normals,
                                 v9x_u32 vertex_count,
                                 const v9x_u16 *indices,
                                 v9x_u32 index_count)
{
    V9X_GL_CONTEXT *context = (V9X_GL_CONTEXT *)user;
    V9X_GL_PENDING *pending = &context->pending;
    V9X_GL_TNL_HOLD *hold;
    V9X_GL_TNL_SEGMENT *last;
    V9X_R3D_ABI_TEXTURE texture;
    V9X_R3D_ABI_STATE state;
    V9X_R3D_ABI_TNL_DRAW frame;
    V9X_R3D_TNL_KEY key;
    unsigned int targets;
    v9x_u32 i;
    int same;
    int extend;

    if (v9x_gl_device_interface() == 0 || index_count == 0ul ||
        vertex_count > V9X_R3D_ABI_TNL_VERTICES_MAX ||
        index_count > V9X_R3D_ABI_TNL_INDICES_MAX) {
        return 0;
    }
    /* Made at make-current (DrvSetContext), which captures nothing
     * without it. */
    if (context->tnl_hold == 0) {
        return 0;
    }
    hold = context->tnl_hold;
    targets = v9x_gl_state_draw_targets(&context->state);
    if (targets == 0u) {
        return 1;
    }
    v9x_gl_describe_texture(context, 0ul, &texture, context->levels);
    v9x_gl_prim_abi_state(&context->state, &context->pipeline, &state);
    /* The engine cuts only to the viewport: the draw rectangle the CPU
     * path cuts its geometry to goes as the scissor. */
    v9x_gl_prim_tnl_scissor(&context->state, &state);
    v9x_gl_prim_tnl_constants(&context->state, &context->pipeline, &key,
                              &v9x_gl_tnl_constants_scratch);
    /* A lit key reads normals; a capture made without them is not drawn
     * by the engine (gl_prim.c keeps lit primitives from being captured
     * then). */
    if ((key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul && normals == 0) {
        return 0;
    }
    for (i = 0ul; i < sizeof(frame); ++i) {
        ((BYTE *)&frame)[i] = 0u;
    }
    frame.struct_bytes = sizeof(frame);
    v9x_gl_prim_tnl_viewport(&context->state, &context->pipeline, &frame);
    frame.cull = v9x_gl_prim_tnl_cull(&context->state, &context->pipeline);
    /* OpenGL's flat shading takes the last vertex; captured primitives
     * are smooth, so it is stated rather than used. */
    frame.provoking = 2ul;

    /* Into the held batch when it is a T&L batch of the same frame - the
     * buffers, key, viewport and cull - with room, and its scissor and
     * depth enable, which the batch has one of. Then the last segment
     * grows if this batch is drawn as it is, and a new segment starts
     * otherwise, while there is one to start. */
    same = pending->triangles == 0ul ||
           (pending->tnl && pending->targets == targets &&
            hold->vertex_count + vertex_count <=
                V9X_R3D_ABI_TNL_VERTICES_MAX &&
            hold->index_count + index_count <= V9X_R3D_ABI_TNL_INDICES_MAX &&
            v9x_gl_same_bytes(&hold->key, &key, sizeof(key)) &&
            v9x_gl_same_bytes(&hold->frame, &frame, sizeof(frame)) &&
            state.depth_enable == hold->segment[0].state.depth_enable &&
            state.scissor_left == hold->segment[0].state.scissor_left &&
            state.scissor_top == hold->segment[0].state.scissor_top &&
            state.scissor_right == hold->segment[0].state.scissor_right &&
            state.scissor_bottom == hold->segment[0].state.scissor_bottom);
    last = pending->triangles != 0ul && pending->tnl
        ? &hold->segment[hold->segment_count - 1ul] : 0;
    extend = same && last != 0 &&
             last->texture_name == context->textures.units[0].bound &&
             v9x_gl_prim_same_draw(&last->texture, &last->state, &texture,
                                   &state) &&
             v9x_gl_same_bytes(&last->constants,
                               &v9x_gl_tnl_constants_scratch,
                               sizeof(last->constants));
    if (same && last != 0 && !extend &&
        hold->segment_count >= V9X_R3D_ABI_TNL_SEGMENTS_MAX) {
        ++v9x_gl_tnl_break[4];
        v9x_gl_pending_flush(context);
        last = 0;
    }
    if (!same) {
        /* Held was a screen batch, or a T&L batch of another frame, scissor
         * or depth enable, or one with no room. */
        ++v9x_gl_tnl_break[pending->tnl ? 2u : 0u];
        v9x_gl_pending_flush(context);
        last = 0;
        extend = 0;
    }
    if (pending->triangles == 0ul) {
        pending->tnl = 1;
        pending->targets = targets;
        hold->key = key;
        hold->frame = frame;
        hold->segment_count = 0ul;
        hold->vertex_count = 0ul;
        hold->index_count = 0ul;
    }
    if (!extend) {
        V9X_GL_TNL_SEGMENT *seg;

        if (hold->segment_count != 0ul) {
            ++v9x_gl_tnl_break[1];
        }
        seg = &hold->segment[hold->segment_count++];

        /* The texture as described here is the CPU copy; whether it is
         * drawn from a surface is decided at the flush
         * (v9x_gl_draw_tnl_into). Its level table is kept with the
         * segment, as a held screen batch keeps its own, so the CPU can
         * still draw the segment from it after context->levels is
         * reused. */
        seg->texture = texture;
        if (texture.storage == V9X_R3D_ABI_TEXTURE_CPU) {
            v9x_u32 level;

            for (level = 0ul; level < texture.level_count; ++level) {
                seg->levels[level] = texture.levels[level];
            }
            seg->texture.levels = seg->levels;
        }
        seg->texture_name = context->textures.units[0].bound;
        seg->state = state;
        seg->alpha_used =
            v9x_gl_prim_fragment_alpha_used(&context->state,
                                            &context->pipeline);
        seg->constants = v9x_gl_tnl_constants_scratch;
        seg->first_index = hold->index_count;
        seg->index_count = 0ul;
        seg->first_vertex = hold->vertex_count;
        seg->vertex_count = 0ul;
        last = seg;
    } else {
        ++v9x_gl_tnl_break[3];
    }
    last->index_count += index_count;
    last->vertex_count += vertex_count;
    /* This batch's indices rebased past the vertices already held. */
    for (i = 0ul; i < vertex_count; ++i) {
        hold->vertices[hold->vertex_count + i] = object[i];
    }
    if ((key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul) {
        for (i = 0ul; i < vertex_count * 3ul; ++i) {
            hold->normals[hold->vertex_count * 3ul + i] = normals[i];
        }
    }
    for (i = 0ul; i < index_count; ++i) {
        hold->indices[hold->index_count + i] =
            (v9x_u16)(indices[i] + hold->vertex_count);
    }
    hold->vertex_count += vertex_count;
    hold->index_count += index_count;
    pending->triangles = hold->index_count / 3ul;
    return 1;
}

#define V9X_GL_WITH_PIPELINE(call) do { \
    V9X_GL_CONTEXT *context_ = v9x_gl_current(); \
    if (context_ != 0) { \
        call; \
    } \
} while (0)

/* Unit 1's coordinates are carried only when they can be drawn; its
 * enable cannot change before glEnd. Before every glBegin and glRect. */
static void v9x_gl_begin_units(V9X_GL_CONTEXT *context)
{
    if (context != 0 && !context->state.in_begin) {
        int shader = v9x_gl_shader_wanted(context);

        /* Under the shader draw unit 1 is carried when it samples a cube
         * too, and both units' s t r q go in batch_wide (slice 4c). */
        v9x_gl_pipeline_units(&context->pipeline,
                              (context->textures.units[1].enabled ||
                               (shader &&
                                context->textures.units[1].cube_enabled)) &&
                                      v9x_gl_two_units()
                                  ? 2ul : 1ul);
        v9x_gl_pipeline_wide(&context->pipeline, shader);
        v9x_gl_pipeline_texgen1(&context->pipeline,
                                context->textures.units[1].gen_enabled);
    }
}

static void V9X_GL_API v9x_gl_begin(GLenum mode)
{
    DWORD started = v9x_gl_tsc_begin();

    v9x_gl_begin_units(v9x_gl_current());
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_begin(&context_->state,
                                           &context_->pipeline, mode));
    v9x_gl_tsc_end(V9X_GL_TSC_BEGINEND, started);
    v9x_gl_tsc_end(V9X_GL_TSC_BEGIN, started);
}

static void V9X_GL_API v9x_gl_end(void)
{
    DWORD started = v9x_gl_tsc_begin();

    V9X_GL_WITH_PIPELINE(v9x_gl_prim_end(&context_->state,
                                         &context_->pipeline));
    v9x_gl_tsc_end(V9X_GL_TSC_BEGINEND, started);
}

static void v9x_gl_vertex4(GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    DWORD started = v9x_gl_tsc_begin();

    v9x_gl_in_vertex = 1ul;
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_vertex(&context_->state,
                                            &context_->pipeline, x, y, z,
                                            w));
    v9x_gl_in_vertex = 0ul;
    ++v9x_gl_count_vertices;
    v9x_gl_tsc_end(V9X_GL_TSC_VERTEX, started);
}

static void V9X_GL_API v9x_gl_vertex2f(GLfloat x, GLfloat y)
{
    v9x_gl_vertex4(x, y, 0.0f, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex2fv(const GLfloat *v)
{
    v9x_gl_vertex4(v[0], v[1], 0.0f, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex2i(GLint x, GLint y)
{
    v9x_gl_vertex4((GLfloat)x, (GLfloat)y, 0.0f, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex2d(GLdouble x, GLdouble y)
{
    v9x_gl_vertex4((GLfloat)x, (GLfloat)y, 0.0f, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex3f(GLfloat x, GLfloat y, GLfloat z)
{
    v9x_gl_vertex4(x, y, z, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex3fv(const GLfloat *v)
{
    v9x_gl_vertex4(v[0], v[1], v[2], 1.0f);
}

static void V9X_GL_API v9x_gl_vertex3i(GLint x, GLint y, GLint z)
{
    v9x_gl_vertex4((GLfloat)x, (GLfloat)y, (GLfloat)z, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex3d(GLdouble x, GLdouble y, GLdouble z)
{
    v9x_gl_vertex4((GLfloat)x, (GLfloat)y, (GLfloat)z, 1.0f);
}

static void V9X_GL_API v9x_gl_vertex4f(GLfloat x, GLfloat y, GLfloat z,
                                       GLfloat w)
{
    v9x_gl_vertex4(x, y, z, w);
}

static void V9X_GL_API v9x_gl_vertex4fv(const GLfloat *v)
{
    v9x_gl_vertex4(v[0], v[1], v[2], v[3]);
}

static void v9x_gl_color4(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_color(&context_->pipeline, r, g, b, a));
}

/* Unsigned bytes map c / 255 (table 2.6). */
#define V9X_GL_UB(value) ((GLfloat)(value) * (1.0f / 255.0f))

static void V9X_GL_API v9x_gl_color3f(GLfloat r, GLfloat g, GLfloat b)
{
    v9x_gl_color4(r, g, b, 1.0f);
}

static void V9X_GL_API v9x_gl_color3fv(const GLfloat *v)
{
    v9x_gl_color4(v[0], v[1], v[2], 1.0f);
}

static void V9X_GL_API v9x_gl_color3d(GLdouble r, GLdouble g, GLdouble b)
{
    v9x_gl_color4((GLfloat)r, (GLfloat)g, (GLfloat)b, 1.0f);
}

static void V9X_GL_API v9x_gl_color4f(GLfloat r, GLfloat g, GLfloat b,
                                      GLfloat a)
{
    v9x_gl_color4(r, g, b, a);
}

static void V9X_GL_API v9x_gl_color4fv(const GLfloat *v)
{
    v9x_gl_color4(v[0], v[1], v[2], v[3]);
}

static void V9X_GL_API v9x_gl_color3ub(GLubyte r, GLubyte g, GLubyte b)
{
    v9x_gl_color4(V9X_GL_UB(r), V9X_GL_UB(g), V9X_GL_UB(b), 1.0f);
}

static void V9X_GL_API v9x_gl_color3ubv(const GLubyte *v)
{
    v9x_gl_color4(V9X_GL_UB(v[0]), V9X_GL_UB(v[1]), V9X_GL_UB(v[2]), 1.0f);
}

static void V9X_GL_API v9x_gl_color4ub(GLubyte r, GLubyte g, GLubyte b,
                                       GLubyte a)
{
    v9x_gl_color4(V9X_GL_UB(r), V9X_GL_UB(g), V9X_GL_UB(b), V9X_GL_UB(a));
}

static void V9X_GL_API v9x_gl_color4ubv(const GLubyte *v)
{
    v9x_gl_color4(V9X_GL_UB(v[0]), V9X_GL_UB(v[1]), V9X_GL_UB(v[2]),
                  V9X_GL_UB(v[3]));
}

static void V9X_GL_API v9x_gl_texcoord2f(GLfloat s, GLfloat t)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_texcoord(&context_->pipeline, s, t,
                                              0.0f, 1.0f));
}

static void V9X_GL_API v9x_gl_texcoord2fv(const GLfloat *v)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_texcoord(&context_->pipeline, v[0], v[1],
                                              0.0f, 1.0f));
}

/*
 * The remaining forms of glColor, glTexCoord, glVertex and glNormal (2.7):
 * each gathers its components and converts them with the vertex arrays'
 * conversion (v9x_gl_arrays_component), colours and normals by table 2.6,
 * so an immediate-mode call and the equivalent array element agree. The
 * forms are generated per type; a scalar form stores its arguments in an
 * array of its own type first.
 */
static void v9x_gl_gather(const void *v, GLenum type, unsigned int count,
                          int normalize, GLfloat *out)
{
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        out[i] = v9x_gl_arrays_component(v, type, i, normalize);
    }
}

static void v9x_gl_color_from(const void *v, GLenum type, unsigned int count)
{
    GLfloat c[4];

    c[3] = 1.0f;
    v9x_gl_gather(v, type, count, 1, c);
    v9x_gl_color4(c[0], c[1], c[2], c[3]);
}

static void v9x_gl_texcoord_from(const void *v, GLenum type,
                                 unsigned int count)
{
    GLfloat c[4];

    c[1] = 0.0f;
    c[2] = 0.0f;
    c[3] = 1.0f;
    v9x_gl_gather(v, type, count, 0, c);
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_texcoord(&context_->pipeline, c[0], c[1],
                                              c[2], c[3]));
}

static void v9x_gl_vertex_from(const void *v, GLenum type,
                               unsigned int count)
{
    GLfloat c[4];

    c[2] = 0.0f;
    c[3] = 1.0f;
    v9x_gl_gather(v, type, count, 0, c);
    v9x_gl_vertex4(c[0], c[1], c[2], c[3]);
}

static void v9x_gl_normal_from(const void *v, GLenum type)
{
    GLfloat c[3];

    v9x_gl_gather(v, type, 3u, 1, c);
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_normal(&context_->pipeline, c[0], c[1],
                                            c[2]));
}

/* glColor3 and glColor4, scalar and vector, for one type. */
#define V9X_GL_COLOR_FORMS(sfx, ctype, type) \
static void V9X_GL_API v9x_gl_color3##sfx(ctype r, ctype g, ctype b) \
{ \
    ctype v[3]; \
    v[0] = r; \
    v[1] = g; \
    v[2] = b; \
    v9x_gl_color_from(v, type, 3u); \
} \
static void V9X_GL_API v9x_gl_color3##sfx##v(const ctype *v) \
{ \
    v9x_gl_color_from(v, type, 3u); \
} \
static void V9X_GL_API v9x_gl_color4##sfx(ctype r, ctype g, ctype b, \
                                          ctype a) \
{ \
    ctype v[4]; \
    v[0] = r; \
    v[1] = g; \
    v[2] = b; \
    v[3] = a; \
    v9x_gl_color_from(v, type, 4u); \
} \
static void V9X_GL_API v9x_gl_color4##sfx##v(const ctype *v) \
{ \
    v9x_gl_color_from(v, type, 4u); \
}

V9X_GL_COLOR_FORMS(b, GLbyte, V9X_GL_BYTE)
V9X_GL_COLOR_FORMS(s, GLshort, V9X_GL_SHORT)
V9X_GL_COLOR_FORMS(i, GLint, V9X_GL_INT)
V9X_GL_COLOR_FORMS(us, GLushort, V9X_GL_UNSIGNED_SHORT)
V9X_GL_COLOR_FORMS(ui, GLuint, V9X_GL_UNSIGNED_INT)

/* The double forms glColor3d did not already have. */
static void V9X_GL_API v9x_gl_color3dv(const GLdouble *v)
{
    v9x_gl_color_from(v, V9X_GL_DOUBLE, 3u);
}

static void V9X_GL_API v9x_gl_color4d(GLdouble r, GLdouble g, GLdouble b,
                                      GLdouble a)
{
    v9x_gl_color4((GLfloat)r, (GLfloat)g, (GLfloat)b, (GLfloat)a);
}

static void V9X_GL_API v9x_gl_color4dv(const GLdouble *v)
{
    v9x_gl_color_from(v, V9X_GL_DOUBLE, 4u);
}

/* glTexCoord1..4 and glVertex2..4, scalar and vector, for one type. */
#define V9X_GL_COORD1(base, from, sfx, ctype, type) \
static void V9X_GL_API v9x_gl_##base##1##sfx(ctype a) \
{ \
    from(&a, type, 1u); \
} \
static void V9X_GL_API v9x_gl_##base##1##sfx##v(const ctype *v) \
{ \
    from(v, type, 1u); \
}

#define V9X_GL_COORD2(base, from, sfx, ctype, type) \
static void V9X_GL_API v9x_gl_##base##2##sfx(ctype a, ctype b) \
{ \
    ctype v[2]; \
    v[0] = a; \
    v[1] = b; \
    from(v, type, 2u); \
}

#define V9X_GL_COORD2V(base, from, sfx, ctype, type) \
static void V9X_GL_API v9x_gl_##base##2##sfx##v(const ctype *v) \
{ \
    from(v, type, 2u); \
}

#define V9X_GL_COORD3(base, from, sfx, ctype, type) \
static void V9X_GL_API v9x_gl_##base##3##sfx(ctype a, ctype b, ctype c) \
{ \
    ctype v[3]; \
    v[0] = a; \
    v[1] = b; \
    v[2] = c; \
    from(v, type, 3u); \
}

#define V9X_GL_COORD3V(base, from, sfx, ctype, type) \
static void V9X_GL_API v9x_gl_##base##3##sfx##v(const ctype *v) \
{ \
    from(v, type, 3u); \
}

#define V9X_GL_COORD4(base, from, sfx, ctype, type) \
static void V9X_GL_API v9x_gl_##base##4##sfx(ctype a, ctype b, ctype c, \
                                             ctype d) \
{ \
    ctype v[4]; \
    v[0] = a; \
    v[1] = b; \
    v[2] = c; \
    v[3] = d; \
    from(v, type, 4u); \
} \
static void V9X_GL_API v9x_gl_##base##4##sfx##v(const ctype *v) \
{ \
    from(v, type, 4u); \
}

V9X_GL_COORD1(texcoord, v9x_gl_texcoord_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD1(texcoord, v9x_gl_texcoord_from, f, GLfloat, V9X_GL_FLOAT)
V9X_GL_COORD1(texcoord, v9x_gl_texcoord_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD1(texcoord, v9x_gl_texcoord_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD2(texcoord, v9x_gl_texcoord_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD2V(texcoord, v9x_gl_texcoord_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD2(texcoord, v9x_gl_texcoord_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD2V(texcoord, v9x_gl_texcoord_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD2(texcoord, v9x_gl_texcoord_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD2V(texcoord, v9x_gl_texcoord_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD3(texcoord, v9x_gl_texcoord_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD3V(texcoord, v9x_gl_texcoord_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD3(texcoord, v9x_gl_texcoord_from, f, GLfloat, V9X_GL_FLOAT)
V9X_GL_COORD3V(texcoord, v9x_gl_texcoord_from, f, GLfloat, V9X_GL_FLOAT)
V9X_GL_COORD3(texcoord, v9x_gl_texcoord_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD3V(texcoord, v9x_gl_texcoord_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD3(texcoord, v9x_gl_texcoord_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD3V(texcoord, v9x_gl_texcoord_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD4(texcoord, v9x_gl_texcoord_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD4(texcoord, v9x_gl_texcoord_from, f, GLfloat, V9X_GL_FLOAT)
V9X_GL_COORD4(texcoord, v9x_gl_texcoord_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD4(texcoord, v9x_gl_texcoord_from, s, GLshort, V9X_GL_SHORT)

/* glVertex2/3 f, i and d scalar forms and the float vectors exist. */
V9X_GL_COORD2V(vertex, v9x_gl_vertex_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD2V(vertex, v9x_gl_vertex_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD2(vertex, v9x_gl_vertex_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD2V(vertex, v9x_gl_vertex_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD3V(vertex, v9x_gl_vertex_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD3V(vertex, v9x_gl_vertex_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD3(vertex, v9x_gl_vertex_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD3V(vertex, v9x_gl_vertex_from, s, GLshort, V9X_GL_SHORT)
V9X_GL_COORD4(vertex, v9x_gl_vertex_from, d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_COORD4(vertex, v9x_gl_vertex_from, i, GLint, V9X_GL_INT)
V9X_GL_COORD4(vertex, v9x_gl_vertex_from, s, GLshort, V9X_GL_SHORT)

/* glNormal3, scalar and vector, for one type. */
#define V9X_GL_NORMAL_FORMS(sfx, ctype, type) \
static void V9X_GL_API v9x_gl_normal3##sfx(ctype x, ctype y, ctype z) \
{ \
    ctype v[3]; \
    v[0] = x; \
    v[1] = y; \
    v[2] = z; \
    v9x_gl_normal_from(v, type); \
} \
static void V9X_GL_API v9x_gl_normal3##sfx##v(const ctype *v) \
{ \
    v9x_gl_normal_from(v, type); \
}

V9X_GL_NORMAL_FORMS(b, GLbyte, V9X_GL_BYTE)
V9X_GL_NORMAL_FORMS(d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_NORMAL_FORMS(i, GLint, V9X_GL_INT)
V9X_GL_NORMAL_FORMS(s, GLshort, V9X_GL_SHORT)

/* glRect (2.9), by corners or by two corner vectors. */
static void v9x_gl_rect(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    v9x_gl_begin_units(context);
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_rect(&context_->state,
                                          &context_->pipeline, x1, y1, x2,
                                          y2));
}

#define V9X_GL_RECT_FORMS(sfx, ctype) \
static void V9X_GL_API v9x_gl_rect##sfx(ctype x1, ctype y1, ctype x2, \
                                        ctype y2) \
{ \
    v9x_gl_rect((GLfloat)x1, (GLfloat)y1, (GLfloat)x2, (GLfloat)y2); \
} \
static void V9X_GL_API v9x_gl_rect##sfx##v(const ctype *v1, \
                                           const ctype *v2) \
{ \
    v9x_gl_rect((GLfloat)v1[0], (GLfloat)v1[1], (GLfloat)v2[0], \
                (GLfloat)v2[1]); \
}

V9X_GL_RECT_FORMS(d, GLdouble)
V9X_GL_RECT_FORMS(f, GLfloat)
V9X_GL_RECT_FORMS(i, GLint)
V9X_GL_RECT_FORMS(s, GLshort)

/* glEdgeFlag and the colour index (2.7), held for their queries. */
static void V9X_GL_API v9x_gl_edge_flag(GLboolean flag)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_edge_flag(&context_->pipeline, flag));
}

static void V9X_GL_API v9x_gl_edge_flagv(const GLboolean *flag)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_edge_flag(&context_->pipeline, *flag));
}

#define V9X_GL_INDEX_FORMS(sfx, ctype) \
static void V9X_GL_API v9x_gl_index##sfx(ctype c) \
{ \
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_index(&context_->pipeline, \
                                           (GLfloat)c)); \
} \
static void V9X_GL_API v9x_gl_index##sfx##v(const ctype *c) \
{ \
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_index(&context_->pipeline, \
                                           (GLfloat)*c)); \
}

V9X_GL_INDEX_FORMS(d, GLdouble)
V9X_GL_INDEX_FORMS(f, GLfloat)
V9X_GL_INDEX_FORMS(i, GLint)
V9X_GL_INDEX_FORMS(s, GLshort)
V9X_GL_INDEX_FORMS(ub, GLubyte)

static void V9X_GL_API v9x_gl_index_mask(GLuint mask)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_index_mask(&context_->state, mask));
}

static void V9X_GL_API v9x_gl_clear_index(GLfloat c)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_clear_index(&context_->state, c));
}

/* glFog (3.9). The integer vector form converts a colour by table 2.6, as
 * glColor4iv does, and everything else directly. */
static void V9X_GL_API v9x_gl_fogf(GLenum pname, GLfloat param)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_fog(&context_->state,
                                         &context_->pipeline, pname, &param,
                                         0));
}

static void V9X_GL_API v9x_gl_fogfv(GLenum pname, const GLfloat *params)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_fog(&context_->state,
                                         &context_->pipeline, pname, params,
                                         1));
}

static void V9X_GL_API v9x_gl_fogi(GLenum pname, GLint param)
{
    GLfloat value = (GLfloat)param;

    V9X_GL_WITH_PIPELINE(v9x_gl_prim_fog(&context_->state,
                                         &context_->pipeline, pname, &value,
                                         0));
}

static void V9X_GL_API v9x_gl_fogiv(GLenum pname, const GLint *params)
{
    GLfloat values[4];

    if (pname == V9X_GL_FOG_COLOR) {
        v9x_gl_gather(params, V9X_GL_INT, 4u, 1, values);
    } else {
        values[0] = (GLfloat)params[0];
    }
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_fog(&context_->state,
                                         &context_->pipeline, pname, values,
                                         1));
}

/*
 * GL_SGIS_multitexture, through DrvGetProcAddress: glSelectTextureSGIS and
 * glMTexCoord2f(v)SGIS, the three the census found GLQuake and Quake 2
 * load. Unit 0's coordinate is glTexCoord's; unit 1's is its own. A target
 * that is neither unit is INVALID_ENUM.
 */
static void V9X_GL_API v9x_gl_select_texture_sgis(GLenum target)
{
    DWORD started = v9x_gl_tsc_begin();
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (V9X_GL_SAVING()) {
        v9x_gl_dlist_extension(0u, "glSelectTextureSGIS");
    }
    if (!v9x_gl_mtex_select_seen) {
        v9x_gl_mtex_select_seen = 1;
        v9x_gl_log3("sgis first glSelectTextureSGIS target=%04lX",
                    (DWORD)target, 0ul, 0ul);
    }
    if (context != 0) {
        v9x_gl_tex_select(&context->state, &context->textures, target);
    }
    ++v9x_gl_tsc_calls[V9X_GL_TSC_SGIS_SELECT];
    v9x_gl_tsc_end(V9X_GL_TSC_SGIS_SELECT, started);
}

static void v9x_gl_mtexcoord_body(GLenum target, GLfloat s, GLfloat t);

static void v9x_gl_mtexcoord(GLenum target, GLfloat s, GLfloat t)
{
    DWORD started = v9x_gl_tsc_begin();

    v9x_gl_mtexcoord_body(target, s, t);
    ++v9x_gl_tsc_calls[V9X_GL_TSC_SGIS_COORD];
    v9x_gl_tsc_end(V9X_GL_TSC_SGIS_COORD, started);
}

static void v9x_gl_mtexcoord_body(GLenum target, GLfloat s, GLfloat t)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (V9X_GL_SAVING()) {
        v9x_gl_dlist_extension(1u, "glMTexCoord2fSGIS");
    }
    if (!v9x_gl_mtex_coord_seen) {
        v9x_gl_mtex_coord_seen = 1;
        v9x_gl_log3("sgis first glMTexCoord2fSGIS target=%04lX",
                    (DWORD)target, 0ul, 0ul);
    }
    if (context == 0) {
        return;
    }
    if (target == V9X_GL_TEXTURE0_SGIS) {
        v9x_gl_prim_texcoord(&context->pipeline, s, t, 0.0f, 1.0f);
    } else if (target == V9X_GL_TEXTURE1_SGIS) {
        v9x_gl_prim_texcoord1(&context->pipeline, s, t);
    } else {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_ENUM);
    }
}

static void V9X_GL_API v9x_gl_mtexcoord2f_sgis(GLenum target, GLfloat s,
                                               GLfloat t)
{
    v9x_gl_mtexcoord(target, s, t);
}

static void V9X_GL_API v9x_gl_mtexcoord2fv_sgis(GLenum target,
                                                const GLfloat *v)
{
    v9x_gl_mtexcoord(target, v[0], v[1]);
}

/*
 * GL_ARB_multitexture (docs\plans\opengl-arb-multitexture.md):
 * glActiveTextureARB selects the unit glSelectTextureSGIS does, and
 * glClientActiveTextureARB the unit the texture-coordinate array calls
 * address. glMultiTexCoord's unit 0 is glTexCoord's; unit 1 keeps s and t
 * only, as glMTexCoord2fSGIS's does (V9X_GL_VERTEX.tex1).
 */
static void V9X_GL_API v9x_gl_active_texture_arb(GLenum target)
{
    DWORD started = v9x_gl_tsc_begin();

    if (V9X_GL_SAVING()) {
        v9x_gl_dlist_extension(2u, "glActiveTextureARB");
    }
    if (!v9x_gl_arb_active_seen) {
        v9x_gl_arb_active_seen = 1;
        v9x_gl_log3("arb first glActiveTextureARB target=%04lX",
                    (DWORD)target, 0ul, 0ul);
    }
    V9X_GL_WITH_CONTEXT(v9x_gl_tex_active(&context_->state,
                                          &context_->textures, target));
    ++v9x_gl_tsc_calls[V9X_GL_TSC_SGIS_SELECT];
    v9x_gl_tsc_end(V9X_GL_TSC_SGIS_SELECT, started);
}

static void V9X_GL_API v9x_gl_client_active_texture_arb(GLenum target)
{
    if (!v9x_gl_arb_client_seen) {
        v9x_gl_arb_client_seen = 1;
        v9x_gl_log3("arb first glClientActiveTextureARB target=%04lX",
                    (DWORD)target, 0ul, 0ul);
    }
    V9X_GL_WITH_CONTEXT(v9x_gl_arrays_client_active(&context_->state,
                                                    &context_->arrays,
                                                    target));
}

/*
 * GL_EXT_compiled_vertex_array: glLockArraysEXT and glUnlockArraysEXT,
 * offered on every engine because they need nothing from one - the lock
 * is state and a promise (gl_varray.h), and a locked draw is drawn as an
 * unlocked one. The first lock is logged, so V9XGL.LOG says whether a
 * program uses the extension at all.
 */
static int v9x_gl_cva_seen;

static void V9X_GL_API v9x_gl_lock_arrays_ext(GLint first, GLsizei count)
{
    if (!v9x_gl_cva_seen) {
        v9x_gl_cva_seen = 1;
        v9x_gl_log3("cva first glLockArraysEXT first=%lu count=%lu",
                    (DWORD)first, (DWORD)count, 0ul);
    }
    V9X_GL_WITH_CONTEXT(v9x_gl_arrays_lock(&context_->state,
                                           &context_->arrays, first, count));
}

static void V9X_GL_API v9x_gl_unlock_arrays_ext(void)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_arrays_unlock(&context_->state,
                                             &context_->arrays));
}

static void v9x_gl_multitexcoord_body(GLenum target, const void *v,
                                      GLenum type, unsigned int count)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    GLfloat c[4];

    if (V9X_GL_SAVING()) {
        v9x_gl_dlist_extension(3u, "glMultiTexCoordARB");
    }
    if (!v9x_gl_arb_coord_seen) {
        v9x_gl_arb_coord_seen = 1;
        v9x_gl_log3("arb first glMultiTexCoordARB target=%04lX count=%lu",
                    (DWORD)target, (DWORD)count, 0ul);
    }
    if (context == 0) {
        return;
    }
    c[1] = 0.0f;
    c[2] = 0.0f;
    c[3] = 1.0f;
    v9x_gl_gather(v, type, count, 0, c);
    if (target == V9X_GL_TEXTURE0_ARB) {
        v9x_gl_prim_texcoord(&context->pipeline, c[0], c[1], c[2], c[3]);
    } else if (target == V9X_GL_TEXTURE1_ARB) {
        v9x_gl_prim_texcoord1_4(&context->pipeline, c[0], c[1], c[2],
                                c[3]);
    } else {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_ENUM);
    }
}

static void v9x_gl_multitexcoord_from(GLenum target, const void *v,
                                      GLenum type, unsigned int count)
{
    DWORD started = v9x_gl_tsc_begin();

    v9x_gl_multitexcoord_body(target, v, type, count);
    ++v9x_gl_tsc_calls[V9X_GL_TSC_SGIS_COORD];
    v9x_gl_tsc_end(V9X_GL_TSC_SGIS_COORD, started);
}

/* glMultiTexCoord1..4 for one type, scalar and vector: the 32 forms. */
#define V9X_GL_MULTITEXCOORD_FORMS(sfx, ctype, type) \
static void V9X_GL_API v9x_gl_multitexcoord1##sfx(GLenum target, ctype a) \
{ \
    v9x_gl_multitexcoord_from(target, &a, type, 1u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord1##sfx##v(GLenum target, \
                                                     const ctype *v) \
{ \
    v9x_gl_multitexcoord_from(target, v, type, 1u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord2##sfx(GLenum target, ctype a, \
                                                  ctype b) \
{ \
    ctype v[2]; \
    v[0] = a; \
    v[1] = b; \
    v9x_gl_multitexcoord_from(target, v, type, 2u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord2##sfx##v(GLenum target, \
                                                     const ctype *v) \
{ \
    v9x_gl_multitexcoord_from(target, v, type, 2u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord3##sfx(GLenum target, ctype a, \
                                                  ctype b, ctype c) \
{ \
    ctype v[3]; \
    v[0] = a; \
    v[1] = b; \
    v[2] = c; \
    v9x_gl_multitexcoord_from(target, v, type, 3u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord3##sfx##v(GLenum target, \
                                                     const ctype *v) \
{ \
    v9x_gl_multitexcoord_from(target, v, type, 3u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord4##sfx(GLenum target, ctype a, \
                                                  ctype b, ctype c, \
                                                  ctype d) \
{ \
    ctype v[4]; \
    v[0] = a; \
    v[1] = b; \
    v[2] = c; \
    v[3] = d; \
    v9x_gl_multitexcoord_from(target, v, type, 4u); \
} \
static void V9X_GL_API v9x_gl_multitexcoord4##sfx##v(GLenum target, \
                                                     const ctype *v) \
{ \
    v9x_gl_multitexcoord_from(target, v, type, 4u); \
}

V9X_GL_MULTITEXCOORD_FORMS(d, GLdouble, V9X_GL_DOUBLE)
V9X_GL_MULTITEXCOORD_FORMS(f, GLfloat, V9X_GL_FLOAT)
V9X_GL_MULTITEXCOORD_FORMS(i, GLint, V9X_GL_INT)
V9X_GL_MULTITEXCOORD_FORMS(s, GLshort, V9X_GL_SHORT)

/* The extension entry points DrvGetProcAddress answers, when two units
 * are drawn. */
typedef struct v9x_gl_extension_proc {
    const char *name;
    PROC proc;
} V9X_GL_EXTENSION_PROC;

#define V9X_GL_MULTITEXCOORD_NAMES(n, sfx) \
    { "glMultiTexCoord" #n #sfx "ARB", \
      (PROC)v9x_gl_multitexcoord##n##sfx }, \
    { "glMultiTexCoord" #n #sfx "vARB", \
      (PROC)v9x_gl_multitexcoord##n##sfx##v }

static const V9X_GL_EXTENSION_PROC v9x_gl_extension_procs[] = {
    { "glSelectTextureSGIS", (PROC)v9x_gl_select_texture_sgis },
    { "glMTexCoord2fSGIS", (PROC)v9x_gl_mtexcoord2f_sgis },
    { "glMTexCoord2fvSGIS", (PROC)v9x_gl_mtexcoord2fv_sgis },
    { "glActiveTextureARB", (PROC)v9x_gl_active_texture_arb },
    { "glClientActiveTextureARB", (PROC)v9x_gl_client_active_texture_arb },
    V9X_GL_MULTITEXCOORD_NAMES(1, d), V9X_GL_MULTITEXCOORD_NAMES(1, f),
    V9X_GL_MULTITEXCOORD_NAMES(1, i), V9X_GL_MULTITEXCOORD_NAMES(1, s),
    V9X_GL_MULTITEXCOORD_NAMES(2, d), V9X_GL_MULTITEXCOORD_NAMES(2, f),
    V9X_GL_MULTITEXCOORD_NAMES(2, i), V9X_GL_MULTITEXCOORD_NAMES(2, s),
    V9X_GL_MULTITEXCOORD_NAMES(3, d), V9X_GL_MULTITEXCOORD_NAMES(3, f),
    V9X_GL_MULTITEXCOORD_NAMES(3, i), V9X_GL_MULTITEXCOORD_NAMES(3, s),
    V9X_GL_MULTITEXCOORD_NAMES(4, d), V9X_GL_MULTITEXCOORD_NAMES(4, f),
    V9X_GL_MULTITEXCOORD_NAMES(4, i), V9X_GL_MULTITEXCOORD_NAMES(4, s)
};

#define V9X_GL_EXTENSION_PROC_COUNT \
    (sizeof(v9x_gl_extension_procs) / sizeof(v9x_gl_extension_procs[0]))

/* The extension entry points DrvGetProcAddress answers on every engine:
 * those that need nothing from the engine. */
static const V9X_GL_EXTENSION_PROC v9x_gl_shared_extension_procs[] = {
    { "glLockArraysEXT", (PROC)v9x_gl_lock_arrays_ext },
    { "glUnlockArraysEXT", (PROC)v9x_gl_unlock_arrays_ext }
};

#define V9X_GL_SHARED_EXTENSION_PROC_COUNT \
    (sizeof(v9x_gl_shared_extension_procs) / \
     sizeof(v9x_gl_shared_extension_procs[0]))

static void V9X_GL_API v9x_gl_shade_model(GLenum mode)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_shade_model(&context_->state,
                                                 &context_->pipeline, mode));
}

static void V9X_GL_API v9x_gl_cull_face(GLenum mode)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_cull_face(&context_->state,
                                               &context_->pipeline, mode));
}

static void V9X_GL_API v9x_gl_front_face(GLenum mode)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_front_face(&context_->state,
                                                &context_->pipeline, mode));
}

static void V9X_GL_API v9x_gl_depth_func(GLenum func)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_depth_func(&context_->state,
                                                &context_->pipeline, func));
}

static void V9X_GL_API v9x_gl_blend_func(GLenum src, GLenum dst)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_blend_func(&context_->state,
                                                &context_->pipeline, src,
                                                dst));
}

static void V9X_GL_API v9x_gl_alpha_func(GLenum func, GLclampf ref)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_alpha_func(&context_->state,
                                                &context_->pipeline, func,
                                                ref));
}

static void V9X_GL_API v9x_gl_depth_range(GLclampd near_value,
                                          GLclampd far_value)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_depth_range(&context_->state,
                                                 &context_->pipeline,
                                                 near_value, far_value));
}

/* glPolygonOffset (3.5.5): applied as each triangle is emitted, so a batch
 * already held keeps the depths it was made with. */
static void V9X_GL_API v9x_gl_polygon_offset(GLfloat factor, GLfloat units)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_polygon_offset(&context_->state,
                                                    &context_->pipeline,
                                                    factor, units));
}

/* ---- Normals and vertex arrays (2.7, 2.8), gl_varray.c --------------- */

static void V9X_GL_API v9x_gl_normal3f(GLfloat x, GLfloat y, GLfloat z)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_normal(&context_->pipeline, x, y, z));
}

static void V9X_GL_API v9x_gl_normal3fv(const GLfloat *v)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_prim_normal(&context_->pipeline, v[0], v[1],
                                            v[2]));
}

static void V9X_GL_API v9x_gl_enable_client_state(GLenum cap)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_client_state(&context_->state,
                                                    &context_->arrays, cap,
                                                    1));
}

static void V9X_GL_API v9x_gl_disable_client_state(GLenum cap)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_client_state(&context_->state,
                                                    &context_->arrays, cap,
                                                    0));
}

static void V9X_GL_API v9x_gl_vertex_pointer(GLint size, GLenum type,
                                             GLsizei stride,
                                             const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_pointer(&context_->state,
                                               &context_->arrays,
                                               V9X_GL_ARRAY_VERTEX, size,
                                               type, stride, pointer));
}

static void V9X_GL_API v9x_gl_normal_pointer(GLenum type, GLsizei stride,
                                             const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_pointer(&context_->state,
                                               &context_->arrays,
                                               V9X_GL_ARRAY_NORMAL, 3, type,
                                               stride, pointer));
}

static void V9X_GL_API v9x_gl_color_pointer(GLint size, GLenum type,
                                            GLsizei stride,
                                            const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_pointer(&context_->state,
                                               &context_->arrays,
                                               V9X_GL_ARRAY_COLOR, size,
                                               type, stride, pointer));
}

static void V9X_GL_API v9x_gl_index_pointer(GLenum type, GLsizei stride,
                                            const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_pointer(&context_->state,
                                               &context_->arrays,
                                               V9X_GL_ARRAY_INDEX, 1, type,
                                               stride, pointer));
}

static void V9X_GL_API v9x_gl_texcoord_pointer(GLint size, GLenum type,
                                               GLsizei stride,
                                               const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_pointer(&context_->state,
                                               &context_->arrays,
                                               V9X_GL_ARRAY_TEXCOORD, size,
                                               type, stride, pointer));
}

static void V9X_GL_API v9x_gl_edge_flag_pointer(GLsizei stride,
                                                const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_edge_flag_pointer(&context_->state,
                                                         &context_->arrays,
                                                         stride, pointer));
}

static void V9X_GL_API v9x_gl_get_pointerv(GLenum pname, GLvoid **out)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_get_pointer(&context_->state,
                                                   &context_->arrays, pname,
                                                   out));
}

static void V9X_GL_API v9x_gl_array_element(GLint index)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_element(&context_->state,
                                               &context_->pipeline,
                                               &context_->arrays, index));
}

static void V9X_GL_API v9x_gl_draw_arrays(GLenum mode, GLint first,
                                          GLsizei count)
{
    v9x_gl_begin_units(v9x_gl_current());
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_draw(&context_->state,
                                            &context_->pipeline,
                                            &context_->arrays, mode, first,
                                            count));
}

static void V9X_GL_API v9x_gl_draw_elements(GLenum mode, GLsizei count,
                                            GLenum type,
                                            const GLvoid *indices)
{
    v9x_gl_begin_units(v9x_gl_current());
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_draw_elements(&context_->state,
                                                     &context_->pipeline,
                                                     &context_->arrays, mode,
                                                     count, type, indices));
}

static void V9X_GL_API v9x_gl_interleaved_arrays(GLenum format,
                                                 GLsizei stride,
                                                 const GLvoid *pointer)
{
    V9X_GL_WITH_PIPELINE(v9x_gl_arrays_interleaved(&context_->state,
                                                   &context_->arrays, format,
                                                   stride, pointer));
}

/* ---- Display lists (5.4), gl_dlist.c ----------------------------------- */

#define V9X_GL_SLOT_ARRAY_ELEMENT 306u
#define V9X_GL_SLOT_DRAW_ARRAYS   310u
#define V9X_GL_SLOT_DRAW_ELEMENTS 311u
/* The arrays an array draw's node copies: vertex, normal, colour, and
 * units 0 and 1's texture coordinates. The index and edge-flag arrays are
 * never read (gl_varray.h). */
#define V9X_GL_DLIST_ARRAYS       5u
/* A node's words before its arrays: mode, elements, index count. */
#define V9X_GL_DLIST_DRAW_HEAD    3u

static DWORD v9x_gl_dlist_compiles;
static DWORD v9x_gl_dlist_calls;
static DWORD v9x_gl_dlist_array_draws;
static DWORD v9x_gl_dlist_uncompiled_calls;
static DWORD v9x_gl_dlist_uncompiled_seen[(V9X_GL_SLOT_COUNT + 31u) / 32u];
static DWORD v9x_gl_dlist_extension_calls;
static DWORD v9x_gl_dlist_extension_seen;

/* No C runtime: dwords while both ends are aligned, then bytes. */
static void v9x_gl_dlist_copy(void *to, const void *from, v9x_u32 bytes)
{
    unsigned char *t = (unsigned char *)to;
    const unsigned char *f = (const unsigned char *)from;

    if ((((DWORD)t | (DWORD)f) & 3ul) == 0ul) {
        while (bytes >= 4ul) {
            *(DWORD *)t = *(const DWORD *)f;
            t += 4;
            f += 4;
            bytes -= 4ul;
        }
    }
    while (bytes != 0ul) {
        *t++ = *f++;
        --bytes;
    }
}

/* A Deferred slot (gl_dlist_rules.psd1) reached while compiling: it runs
 * now instead of going in the list. Logged once a slot, so a field log
 * says which of them a program needs compiled. */
static void v9x_gl_dlist_uncompiled(unsigned int slot)
{
    char text[160];
    DWORD bit;

    ++v9x_gl_dlist_uncompiled_calls;
    if (slot >= V9X_GL_SLOT_COUNT) {
        return;
    }
    bit = 1ul << (slot & 31u);
    if ((v9x_gl_dlist_uncompiled_seen[slot >> 5] & bit) != 0ul) {
        return;
    }
    v9x_gl_dlist_uncompiled_seen[slot >> 5] |= bit;
    wsprintfA(text, "dlist executed-not-compiled slot=%u %s list=%lu",
              slot, v9x_gl_slot_names[slot],
              (DWORD)v9x_gl_dlists.compiling_name);
    v9x_gl_log(text);
}

/* The same for the extension entry points, which OPENGL32 hands out by
 * DrvGetProcAddress and which no census forwarder stands in front of. */
static void v9x_gl_dlist_extension(unsigned int which, const char *name)
{
    char text[160];

    ++v9x_gl_dlist_extension_calls;
    if ((v9x_gl_dlist_extension_seen & (1ul << which)) != 0ul) {
        return;
    }
    v9x_gl_dlist_extension_seen |= 1ul << which;
    wsprintfA(text, "dlist executed-not-compiled extension %s list=%lu",
              name, (DWORD)v9x_gl_dlists.compiling_name);
    v9x_gl_log(text);
}

/* With the other counters: lists begun, glCallList calls (nested ones
 * too), array draws copied into lists, and calls that ran instead of
 * being compiled - Deferred slots and extensions. */
static void v9x_gl_dlist_log(void)
{
    char text[200];

    wsprintfA(text, "counters dlist compiles=%lu calls=%lu array-draws=%lu "
              "not-compiled=%lu extensions-not-compiled=%lu",
              v9x_gl_dlist_compiles, v9x_gl_dlist_calls,
              v9x_gl_dlist_array_draws, v9x_gl_dlist_uncompiled_calls,
              v9x_gl_dlist_extension_calls);
    v9x_gl_log(text);
}

static void v9x_gl_dlist_node(void *user, v9x_u32 slot, const v9x_u32 *args,
                              v9x_u32 words)
{
    (void)user;
    v9x_gl_dlist_replay_node(slot, args, words);
}

static V9X_GL_ARRAY *v9x_gl_dlist_array(V9X_GL_ARRAYS *arrays,
                                        unsigned int k)
{
    switch (k) {
    case 0u:
        return &arrays->array[V9X_GL_ARRAY_VERTEX];
    case 1u:
        return &arrays->array[V9X_GL_ARRAY_NORMAL];
    case 2u:
        return &arrays->array[V9X_GL_ARRAY_COLOR];
    case 3u:
        return &arrays->array[V9X_GL_ARRAY_TEXCOORD];
    default:
        return &arrays->texcoord1;
    }
}

static v9x_u32 v9x_gl_dlist_type_bytes(GLenum type)
{
    switch (type) {
    case V9X_GL_BYTE:
    case V9X_GL_UNSIGNED_BYTE:
        return 1ul;
    case V9X_GL_SHORT:
    case V9X_GL_UNSIGNED_SHORT:
        return 2ul;
    case V9X_GL_INT:
    case V9X_GL_UNSIGNED_INT:
    case V9X_GL_FLOAT:
        return 4ul;
    case V9X_GL_DOUBLE:
        return 8ul;
    default:
        return 0ul;
    }
}

/* Index i of glDrawElements' indices of `type`. */
static v9x_u32 v9x_gl_dlist_index(const GLvoid *indices, GLenum type,
                                  v9x_u32 i)
{
    if (type == V9X_GL_UNSIGNED_BYTE) {
        return ((const GLubyte *)indices)[i];
    }
    if (type == V9X_GL_UNSIGNED_SHORT) {
        return ((const GLushort *)indices)[i];
    }
    return ((const v9x_u32 *)indices)[i];
}

/*
 * An array draw compiled (5.4: the arrays are dereferenced when the
 * command is compiled): the enabled arrays' elements lo to lo + n - 1,
 * each packed tight, and for glDrawElements its indices less lo. Replay
 * (v9x_gl_replay_special) points the arrays at the copy and makes the
 * same draw, so a list's arrays still reach the pipeline as one draw.
 * Zero, so the call is executed (and makes its error), when an array has
 * a type the copy does not know.
 */
static int v9x_gl_dlist_save_draw(v9x_u32 slot, GLenum mode, v9x_u32 lo,
                                  v9x_u32 n, v9x_u32 index_count,
                                  GLenum index_type, const GLvoid *indices)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    v9x_u32 element_bytes[V9X_GL_DLIST_ARRAYS];
    v9x_u32 words = V9X_GL_DLIST_DRAW_HEAD + index_count;
    v9x_u32 *node;
    v9x_u32 at;
    v9x_u32 i;
    unsigned int k;

    if (context == 0) {
        return 0;
    }
    for (k = 0u; k < V9X_GL_DLIST_ARRAYS; ++k) {
        const V9X_GL_ARRAY *a = v9x_gl_dlist_array(&context->arrays, k);

        element_bytes[k] = 0ul;
        if (a->enabled) {
            v9x_u32 type_bytes = v9x_gl_dlist_type_bytes(a->type);

            if (type_bytes == 0ul || a->size < 1 || a->pointer == 0) {
                return 0;
            }
            element_bytes[k] = (v9x_u32)a->size * type_bytes;
        }
        words += 4ul + ((element_bytes[k] * n + 3ul) >> 2);
    }
    node = V9X_GL_DLIST_NODE(slot, words);
    if (node == 0) {
        return V9X_GL_DLIST_COMPILE_ONLY();
    }
    node[0] = (v9x_u32)mode;
    node[1] = n;
    node[2] = index_count;
    at = V9X_GL_DLIST_DRAW_HEAD;
    for (k = 0u; k < V9X_GL_DLIST_ARRAYS; ++k) {
        const V9X_GL_ARRAY *a = v9x_gl_dlist_array(&context->arrays, k);
        v9x_u32 stride;

        node[at] = element_bytes[k] != 0ul ? 1ul : 0ul;
        node[at + 1ul] = (v9x_u32)a->size;
        node[at + 2ul] = (v9x_u32)a->type;
        node[at + 3ul] = element_bytes[k] * n;
        at += 4ul;
        if (element_bytes[k] == 0ul) {
            continue;
        }
        stride = a->stride != 0 ? (v9x_u32)a->stride : element_bytes[k];
        for (i = 0ul; i < n; ++i) {
            v9x_gl_dlist_copy((unsigned char *)&node[at] +
                                  i * element_bytes[k],
                              (const unsigned char *)a->pointer +
                                  (lo + i) * stride,
                              element_bytes[k]);
        }
        at += (element_bytes[k] * n + 3ul) >> 2;
    }
    for (i = 0ul; i < index_count; ++i) {
        node[at + i] = v9x_gl_dlist_index(indices, index_type, i) - lo;
    }
    ++v9x_gl_dlist_array_draws;
    return V9X_GL_DLIST_COMPILE_ONLY();
}

static int v9x_gl_save_glArrayElement(GLint i)
{
    if (i < 0) {
        return 0;
    }
    return v9x_gl_dlist_save_draw(V9X_GL_SLOT_ARRAY_ELEMENT, 0u, (v9x_u32)i,
                                  1ul, 0ul, 0u, 0);
}

static int v9x_gl_save_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    if (first < 0 || count < 0) {
        return 0;
    }
    return v9x_gl_dlist_save_draw(V9X_GL_SLOT_DRAW_ARRAYS, mode,
                                  (v9x_u32)first, (v9x_u32)count, 0ul, 0u,
                                  0);
}

static int v9x_gl_save_glDrawElements(GLenum mode, GLsizei count,
                                      GLenum type, const GLvoid *indices)
{
    v9x_u32 lo = 0xFFFFFFFFul;
    v9x_u32 hi = 0ul;
    v9x_u32 i;

    if (count <= 0 || indices == 0 ||
        (type != V9X_GL_UNSIGNED_BYTE && type != V9X_GL_UNSIGNED_SHORT &&
         type != V9X_GL_UNSIGNED_INT)) {
        return 0;
    }
    for (i = 0ul; i < (v9x_u32)count; ++i) {
        v9x_u32 index = v9x_gl_dlist_index(indices, type, i);

        if (index < lo) {
            lo = index;
        }
        if (index > hi) {
            hi = index;
        }
    }
    return v9x_gl_dlist_save_draw(V9X_GL_SLOT_DRAW_ELEMENTS, mode, lo,
                                  hi - lo + 1ul, (v9x_u32)count, type,
                                  indices);
}

/* An array draw's node replayed: the context's arrays pointed at the copy
 * (tight, unlocked) for the one draw, then put back as they were. */
static void v9x_gl_replay_special(v9x_u32 slot, const v9x_u32 *args,
                                  v9x_u32 words)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_ARRAYS saved;
    V9X_GL_ARRAYS *arrays;
    v9x_u32 at = V9X_GL_DLIST_DRAW_HEAD;
    unsigned int k;

    if (context == 0 || words < V9X_GL_DLIST_DRAW_HEAD) {
        return;
    }
    arrays = &context->arrays;
    saved = *arrays;
    for (k = 0u; k < V9X_GL_DLIST_ARRAYS; ++k) {
        V9X_GL_ARRAY *a = v9x_gl_dlist_array(arrays, k);
        v9x_u32 bytes;

        if (at + 4ul > words) {
            *arrays = saved;
            return;
        }
        bytes = args[at + 3ul];
        a->enabled = args[at] != 0ul;
        a->size = (GLint)args[at + 1ul];
        a->type = (GLenum)args[at + 2ul];
        a->stride = 0;
        a->pointer = &args[at + 4ul];
        at += 4ul + ((bytes + 3ul) >> 2);
    }
    if (at + args[2] > words) {
        *arrays = saved;
        return;
    }
    arrays->array[V9X_GL_ARRAY_INDEX].enabled = 0;
    arrays->array[V9X_GL_ARRAY_EDGE_FLAG].enabled = 0;
    arrays->lock_first = 0;
    arrays->lock_count = 0;
    switch (slot) {
    case V9X_GL_SLOT_ARRAY_ELEMENT:
        v9x_gl_array_element(0);
        break;
    case V9X_GL_SLOT_DRAW_ARRAYS:
        v9x_gl_draw_arrays((GLenum)args[0], 0, (GLsizei)args[1]);
        break;
    case V9X_GL_SLOT_DRAW_ELEMENTS:
        v9x_gl_draw_elements((GLenum)args[0], (GLsizei)args[2],
                             V9X_GL_UNSIGNED_INT, &args[at]);
        break;
    default:
        break;
    }
    *arrays = saved;
}

static void V9X_GL_API v9x_gl_new_list(GLuint list, GLenum mode)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context == 0) {
        return;
    }
    v9x_gl_dlists_new(&context->state, &v9x_gl_dlists, list, mode);
    if (v9x_gl_dlists.compiling_name == list && list != 0u) {
        ++v9x_gl_dlist_compiles;
    }
}

static void V9X_GL_API v9x_gl_end_list(void)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    v9x_gl_dlists_end(&context->state, &v9x_gl_dlists);
}

/* Allowed between Begin and End (5.4): what the list holds is. */
static void V9X_GL_API v9x_gl_call_list(GLuint list)
{
    ++v9x_gl_dlist_calls;
    (void)v9x_gl_dlists_call(&v9x_gl_dlists, list, v9x_gl_dlist_node, 0);
}

static void V9X_GL_API v9x_gl_call_lists(GLsizei n, GLenum type,
                                         const GLvoid *lists)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    GLuint name;
    GLsizei i;

    if (context == 0) {
        return;
    }
    if (n < 0) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_VALUE);
        return;
    }
    if (n == 0 || lists == 0) {
        return;
    }
    for (i = 0; i < n; ++i) {
        if (!v9x_gl_dlists_name_at(&v9x_gl_dlists, lists, type, (v9x_u32)i,
                                   &name)) {
            v9x_gl_state_error(&context->state, V9X_GL_INVALID_ENUM);
            return;
        }
        v9x_gl_call_list(name);
    }
}

static void V9X_GL_API v9x_gl_delete_lists(GLuint list, GLsizei range)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    v9x_gl_dlists_delete(&context->state, &v9x_gl_dlists, list, range);
}

static GLuint V9X_GL_API v9x_gl_gen_lists(GLsizei range)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context == 0) {
        return 0u;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return 0u;
    }
    return v9x_gl_dlists_gen(&context->state, &v9x_gl_dlists, range);
}

static GLboolean V9X_GL_API v9x_gl_is_list(GLuint list)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 && context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return 0;
    }
    return v9x_gl_dlists_is_list(&v9x_gl_dlists, list);
}

static void V9X_GL_API v9x_gl_list_base(GLuint base)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 && context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    v9x_gl_dlists.base = base;
}

/* GL_LIST_BASE, GL_LIST_INDEX and GL_LIST_MODE (table 6.24): the list
 * state is the ICD's, not gl_get.c's. Non-zero when pname was one. */
static int v9x_gl_get_list(V9X_GL_CONTEXT *context, GLenum pname, int kind,
                           void *out)
{
    v9x_u32 value;

    switch (pname) {
    case V9X_GL_LIST_BASE:
        value = v9x_gl_dlists.base;
        break;
    case V9X_GL_LIST_INDEX:
        value = v9x_gl_dlists.compiling_name;
        break;
    case V9X_GL_LIST_MODE:
        value = v9x_gl_dlists.compiling_mode;
        break;
    default:
        return 0;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return 1;
    }
    switch (kind) {
    case V9X_GL_GET_BOOLEAN:
        *(GLboolean *)out = value != 0ul ? 1 : 0;
        break;
    case V9X_GL_GET_INTEGER:
        *(GLint *)out = (GLint)value;
        break;
    case V9X_GL_GET_FLOAT:
        *(GLfloat *)out = (GLfloat)(GLint)value;
        break;
    default:
        *(GLdouble *)out = (GLdouble)(GLint)value;
        break;
    }
    return 1;
}

/* ---- Queries and held state (6.1, 5.6, 3.5.4, 4.2.1), gl_get.c ------- */

static void v9x_gl_get_any(GLenum pname, int kind, void *out)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 && !v9x_gl_get_list(context, pname, kind, out)) {
        v9x_gl_get(&context->state, &context->pipeline, &context->textures,
                   &context->arrays, v9x_gl_two_units() ? 2ul : 1ul, pname,
                   kind, out);
    }
}

static void V9X_GL_API v9x_gl_get_booleanv(GLenum pname, GLboolean *out)
{
    v9x_gl_get_any(pname, V9X_GL_GET_BOOLEAN, out);
}

static void V9X_GL_API v9x_gl_get_integerv(GLenum pname, GLint *out)
{
    v9x_gl_get_any(pname, V9X_GL_GET_INTEGER, out);
}

static void V9X_GL_API v9x_gl_get_floatv(GLenum pname, GLfloat *out)
{
    v9x_gl_get_any(pname, V9X_GL_GET_FLOAT, out);
}

static void V9X_GL_API v9x_gl_get_doublev(GLenum pname, GLdouble *out)
{
    v9x_gl_get_any(pname, V9X_GL_GET_DOUBLE, out);
}

/* ---- Attribute stacks (6.1.11), gl_attrib.c ------------------------- */

/*
 * Neither draws the held batch: it carries its own copy of the state it
 * was described with, and the next batch compares its state with it.
 *
 * A push makes the context's stacks first, OUT_OF_MEMORY if it cannot. A
 * pop with none made has depth 0, so it records STACK_UNDERFLOW without
 * reading them.
 */
static V9X_GL_ATTRIB_STACK *v9x_gl_attrib_stacks(V9X_GL_CONTEXT *context)
{
    if (context->attribs == 0) {
        context->attribs = (V9X_GL_ATTRIB_STACK *)v9x_gl_heap_alloc(
            sizeof(V9X_GL_ATTRIB_STACK));
        if (context->attribs == 0) {
            v9x_gl_state_error(&context->state, V9X_GL_OUT_OF_MEMORY);
        }
    }
    return context->attribs;
}

static void V9X_GL_API v9x_gl_push_attrib(GLbitfield mask)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 && v9x_gl_attrib_stacks(context) != 0) {
        v9x_gl_attrib_push(&context->state, &context->pipeline,
                           &context->textures, context->attribs, mask);
    }
}

static void V9X_GL_API v9x_gl_pop_attrib(void)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_attrib_pop(&context_->state,
                                          &context_->pipeline,
                                          &context_->textures,
                                          context_->attribs));
}

static void V9X_GL_API v9x_gl_push_client_attrib(GLbitfield mask)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context != 0 && v9x_gl_attrib_stacks(context) != 0) {
        v9x_gl_attrib_push_client(&context->state, &context->textures,
                                  &context->arrays, context->attribs, mask);
    }
}

static void V9X_GL_API v9x_gl_pop_client_attrib(void)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_attrib_pop_client(&context_->state,
                                                 &context_->textures,
                                                 &context_->arrays,
                                                 context_->attribs));
}

/* ---- Texture queries (6.1.3), gl_texture.c -------------------------- */

/* Query values as integers (6.1.2): a colour maps [-1, 1] linearly onto
 * the whole range, anything else rounds. */
static void v9x_gl_query_ints(const GLfloat *values, unsigned int count,
                              int colour, GLint *out)
{
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        GLfloat value = values[i];

        if (!colour) {
            out[i] = (GLint)v9x_gl_whole(value);
        } else if (value >= 1.0f) {
            out[i] = 2147483647;
        } else if (value <= -1.0f) {
            out[i] = -2147483647 - 1;
        } else {
            out[i] = (GLint)v9x_gl_whole(value * 2147483647.0f);
        }
    }
}

static void V9X_GL_API v9x_gl_get_tex_parameterfv(GLenum target,
                                                  GLenum pname,
                                                  GLfloat *params)
{
    GLfloat values[4];
    unsigned int count = 0u;
    unsigned int i;
    int colour;

    V9X_GL_WITH_CONTEXT(count = v9x_gl_tex_get_parameter(
                            &context_->state, &context_->textures, target,
                            pname, values, &colour));
    for (i = 0u; i < count; ++i) {
        params[i] = values[i];
    }
}

static void V9X_GL_API v9x_gl_get_tex_parameteriv(GLenum target,
                                                  GLenum pname,
                                                  GLint *params)
{
    GLfloat values[4];
    unsigned int count = 0u;
    int colour = 0;

    V9X_GL_WITH_CONTEXT(count = v9x_gl_tex_get_parameter(
                            &context_->state, &context_->textures, target,
                            pname, values, &colour));
    v9x_gl_query_ints(values, count, colour, params);
}

static void V9X_GL_API v9x_gl_get_tex_level_parameterfv(GLenum target,
                                                        GLint level,
                                                        GLenum pname,
                                                        GLfloat *params)
{
    GLfloat value;
    unsigned int count = 0u;

    V9X_GL_WITH_CONTEXT(count = v9x_gl_tex_get_level_parameter(
                            &context_->state, &context_->textures, target,
                            level, pname, &value));
    if (count != 0u) {
        params[0] = value;
    }
}

static void V9X_GL_API v9x_gl_get_tex_level_parameteriv(GLenum target,
                                                        GLint level,
                                                        GLenum pname,
                                                        GLint *params)
{
    GLfloat value;
    unsigned int count = 0u;

    V9X_GL_WITH_CONTEXT(count = v9x_gl_tex_get_level_parameter(
                            &context_->state, &context_->textures, target,
                            level, pname, &value));
    v9x_gl_query_ints(&value, count, 0, params);
}

static void V9X_GL_API v9x_gl_get_tex_envfv(GLenum target, GLenum pname,
                                            GLfloat *params)
{
    GLfloat values[4];
    unsigned int count = 0u;
    unsigned int i;
    int colour;

    V9X_GL_WITH_CONTEXT(count = v9x_gl_tex_get_env(
                            &context_->state, &context_->textures, target,
                            pname, values, &colour));
    for (i = 0u; i < count; ++i) {
        params[i] = values[i];
    }
}

static void V9X_GL_API v9x_gl_get_tex_enviv(GLenum target, GLenum pname,
                                            GLint *params)
{
    GLfloat values[4];
    unsigned int count = 0u;
    int colour = 0;

    V9X_GL_WITH_CONTEXT(count = v9x_gl_tex_get_env(
                            &context_->state, &context_->textures, target,
                            pname, values, &colour));
    v9x_gl_query_ints(values, count, colour, params);
}

/* ---- Lighting (2.13), gl_light.c ------------------------------------- */

/* The context's lighting state, made at its first use. Null when the heap
 * refuses, and the call is then dropped. */
static V9X_GL_LIGHTING *v9x_gl_lighting(V9X_GL_CONTEXT *context)
{
    if (context->lighting == 0) {
        context->lighting = (V9X_GL_LIGHTING *)v9x_gl_heap_alloc(
            sizeof(V9X_GL_LIGHTING));
        if (context->lighting == 0) {
            return 0;
        }
        v9x_gl_lighting_init(context->lighting);
        context->pipeline.lighting = context->lighting;
    }
    return context->lighting;
}

/* glLight, glLightModel and glColorMaterial are not allowed between Begin
 * and End (2.6.3); glMaterial is, and what is captured so far goes under
 * the material it was given with first. */
static void v9x_gl_light_call(GLenum light, GLenum pname,
                              const GLfloat *params, int vector)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_LIGHTING *lighting;

    if (context == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    lighting = v9x_gl_lighting(context);
    if (lighting != 0) {
        v9x_gl_light(&context->state, lighting, light, pname, params, vector,
                     v9x_gl_matrix_top(&context->state.matrices,
                                       V9X_GL_MODELVIEW)->m);
    }
}

static void V9X_GL_API v9x_gl_lightf(GLenum light, GLenum pname,
                                     GLfloat param)
{
    v9x_gl_light_call(light, pname, &param, 0);
}

static void V9X_GL_API v9x_gl_lightfv(GLenum light, GLenum pname,
                                      const GLfloat *params)
{
    v9x_gl_light_call(light, pname, params, 1);
}

static void V9X_GL_API v9x_gl_lighti(GLenum light, GLenum pname, GLint param)
{
    GLfloat value = (GLfloat)param;

    v9x_gl_light_call(light, pname, &value, 0);
}

/* Colours by table 2.6, as glColor4iv converts; the rest directly. */
static void V9X_GL_API v9x_gl_lightiv(GLenum light, GLenum pname,
                                      const GLint *params)
{
    GLfloat values[4];
    unsigned int count = 1u;
    unsigned int i;

    values[1] = 0.0f;
    values[2] = 0.0f;
    values[3] = 0.0f;
    if (pname == V9X_GL_AMBIENT || pname == V9X_GL_DIFFUSE ||
        pname == V9X_GL_SPECULAR) {
        v9x_gl_gather(params, V9X_GL_INT, 4u, 1, values);
        count = 0u;
    } else if (pname == V9X_GL_POSITION) {
        count = 4u;
    } else if (pname == V9X_GL_SPOT_DIRECTION) {
        count = 3u;
    }
    for (i = 0u; i < count; ++i) {
        values[i] = (GLfloat)params[i];
    }
    v9x_gl_light_call(light, pname, values, 1);
}

static void v9x_gl_light_model_call(GLenum pname, const GLfloat *params,
                                    int vector)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_LIGHTING *lighting;

    if (context == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    lighting = v9x_gl_lighting(context);
    if (lighting != 0) {
        v9x_gl_light_model(&context->state, lighting, pname, params, vector);
    }
}

static void V9X_GL_API v9x_gl_light_modelf(GLenum pname, GLfloat param)
{
    v9x_gl_light_model_call(pname, &param, 0);
}

static void V9X_GL_API v9x_gl_light_modelfv(GLenum pname,
                                            const GLfloat *params)
{
    v9x_gl_light_model_call(pname, params, 1);
}

static void V9X_GL_API v9x_gl_light_modeli(GLenum pname, GLint param)
{
    GLfloat value = (GLfloat)param;

    v9x_gl_light_model_call(pname, &value, 0);
}

static void V9X_GL_API v9x_gl_light_modeliv(GLenum pname,
                                            const GLint *params)
{
    GLfloat values[4];

    if (pname == V9X_GL_LIGHT_MODEL_AMBIENT) {
        v9x_gl_gather(params, V9X_GL_INT, 4u, 1, values);
    } else {
        values[0] = (GLfloat)params[0];
    }
    v9x_gl_light_model_call(pname, values, 1);
}

static void v9x_gl_material_call(GLenum face, GLenum pname,
                                 const GLfloat *params, int vector)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_LIGHTING *lighting;

    if (context == 0) {
        return;
    }
    lighting = v9x_gl_lighting(context);
    if (lighting == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_prim_flush(&context->pipeline);
    }
    v9x_gl_material(&context->state, lighting, face, pname, params, vector);
    /* The CPU path lights the vertices after this with the new material. */
    v9x_gl_pipeline_lighting_changed(&context->pipeline);
}

static void V9X_GL_API v9x_gl_materialf(GLenum face, GLenum pname,
                                        GLfloat param)
{
    v9x_gl_material_call(face, pname, &param, 0);
}

static void V9X_GL_API v9x_gl_materialfv(GLenum face, GLenum pname,
                                         const GLfloat *params)
{
    v9x_gl_material_call(face, pname, params, 1);
}

static void V9X_GL_API v9x_gl_materiali(GLenum face, GLenum pname,
                                        GLint param)
{
    GLfloat value = (GLfloat)param;

    v9x_gl_material_call(face, pname, &value, 0);
}

static void V9X_GL_API v9x_gl_materialiv(GLenum face, GLenum pname,
                                         const GLint *params)
{
    GLfloat values[4];

    if (pname == V9X_GL_SHININESS || pname == V9X_GL_COLOR_INDEXES) {
        values[0] = (GLfloat)params[0];
        values[1] = pname == V9X_GL_COLOR_INDEXES ? (GLfloat)params[1] : 0.0f;
        values[2] = pname == V9X_GL_COLOR_INDEXES ? (GLfloat)params[2] : 0.0f;
        values[3] = 0.0f;
    } else {
        v9x_gl_gather(params, V9X_GL_INT, 4u, 1, values);
    }
    v9x_gl_material_call(face, pname, values, 1);
}

static void V9X_GL_API v9x_gl_color_material_entry(GLenum face, GLenum mode)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_LIGHTING *lighting;

    if (context == 0) {
        return;
    }
    if (context->state.in_begin) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_OPERATION);
        return;
    }
    lighting = v9x_gl_lighting(context);
    if (lighting != 0) {
        v9x_gl_color_material(&context->state, lighting, face, mode);
    }
}

/* The queries read the initial state until the first lighting call. */
static unsigned int v9x_gl_get_lighting(GLenum light_or_face, GLenum pname,
                                        GLfloat *values, int material)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();
    V9X_GL_LIGHTING initial;
    const V9X_GL_LIGHTING *lighting;

    if (context == 0) {
        return 0u;
    }
    lighting = context->lighting;
    if (lighting == 0) {
        v9x_gl_lighting_init(&initial);
        lighting = &initial;
    }
    return material
        ? v9x_gl_get_material(&context->state, lighting, light_or_face,
                              pname, values)
        : v9x_gl_get_light(&context->state, lighting, light_or_face, pname,
                           values);
}

static int v9x_gl_lighting_colour(GLenum pname)
{
    return pname == V9X_GL_AMBIENT || pname == V9X_GL_DIFFUSE ||
           pname == V9X_GL_SPECULAR || pname == V9X_GL_EMISSION;
}

static void V9X_GL_API v9x_gl_get_lightfv(GLenum light, GLenum pname,
                                          GLfloat *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_lighting(light, pname, values, 0);
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        params[i] = values[i];
    }
}

static void V9X_GL_API v9x_gl_get_lightiv(GLenum light, GLenum pname,
                                          GLint *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_lighting(light, pname, values, 0);

    v9x_gl_query_ints(values, count, v9x_gl_lighting_colour(pname), params);
}

static void V9X_GL_API v9x_gl_get_materialfv(GLenum face, GLenum pname,
                                             GLfloat *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_lighting(face, pname, values, 1);
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        params[i] = values[i];
    }
}

static void V9X_GL_API v9x_gl_get_materialiv(GLenum face, GLenum pname,
                                             GLint *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_lighting(face, pname, values, 1);

    v9x_gl_query_ints(values, count, v9x_gl_lighting_colour(pname), params);
}

/* ---- Texture coordinate generation (2.10.4), gl_texgen.c ------------- */

/* The selected unit's planes: unit 0's, or unit 1's under
 * ARB_multitexture (docs\plans\opengl-doom3-arb-path.md step 1). */
static V9X_GL_TEXGEN *v9x_gl_context_texgen(V9X_GL_CONTEXT *context)
{
    return context->textures.active == 1ul ? &context->pipeline.texgen1
                                           : &context->pipeline.texgen;
}

/* Every glTexGen form as floats. The scalar forms name the mode only: a
 * plane given through one is INVALID_ENUM (2.10.4), and is not read past
 * the one value. */
static void v9x_gl_texgen_call(GLenum coord, GLenum pname,
                               const GLfloat *params, int vector)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context == 0) {
        return;
    }
    if (!vector && pname != V9X_GL_TEXTURE_GEN_MODE) {
        v9x_gl_state_error(&context->state, V9X_GL_INVALID_ENUM);
        return;
    }
    v9x_gl_texgen_set(&context->state, v9x_gl_context_texgen(context), coord,
                      pname, params,
                      v9x_gl_matrix_top(&context->state.matrices,
                                        V9X_GL_MODELVIEW));
}

/* The values a vector form passes: one for the mode, four for a plane. */
static unsigned int v9x_gl_texgen_count(GLenum pname)
{
    return pname == V9X_GL_TEXTURE_GEN_MODE ? 1u : 4u;
}

static void V9X_GL_API v9x_gl_tex_geni(GLenum coord, GLenum pname,
                                       GLint param)
{
    GLfloat value = (GLfloat)param;

    v9x_gl_texgen_call(coord, pname, &value, 0);
}

static void V9X_GL_API v9x_gl_tex_genf(GLenum coord, GLenum pname,
                                       GLfloat param)
{
    v9x_gl_texgen_call(coord, pname, &param, 0);
}

static void V9X_GL_API v9x_gl_tex_gend(GLenum coord, GLenum pname,
                                       GLdouble param)
{
    GLfloat value = (GLfloat)param;

    v9x_gl_texgen_call(coord, pname, &value, 0);
}

static void V9X_GL_API v9x_gl_tex_geniv(GLenum coord, GLenum pname,
                                        const GLint *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_texgen_count(pname);
    unsigned int i;

    for (i = 0u; i < 4u; ++i) {
        values[i] = i < count ? (GLfloat)params[i] : 0.0f;
    }
    v9x_gl_texgen_call(coord, pname, values, 1);
}

static void V9X_GL_API v9x_gl_tex_genfv(GLenum coord, GLenum pname,
                                        const GLfloat *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_texgen_count(pname);
    unsigned int i;

    for (i = 0u; i < 4u; ++i) {
        values[i] = i < count ? params[i] : 0.0f;
    }
    v9x_gl_texgen_call(coord, pname, values, 1);
}

static void V9X_GL_API v9x_gl_tex_gendv(GLenum coord, GLenum pname,
                                        const GLdouble *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_texgen_count(pname);
    unsigned int i;

    for (i = 0u; i < 4u; ++i) {
        values[i] = i < count ? (GLfloat)params[i] : 0.0f;
    }
    v9x_gl_texgen_call(coord, pname, values, 1);
}

static unsigned int v9x_gl_get_texgen(GLenum coord, GLenum pname,
                                      GLfloat *values)
{
    V9X_GL_CONTEXT *context = v9x_gl_current();

    if (context == 0) {
        return 0u;
    }
    return v9x_gl_texgen_get(&context->state, v9x_gl_context_texgen(context),
                             coord, pname, values);
}

static void V9X_GL_API v9x_gl_get_tex_genfv(GLenum coord, GLenum pname,
                                            GLfloat *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_texgen(coord, pname, values);
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        params[i] = values[i];
    }
}

static void V9X_GL_API v9x_gl_get_tex_gendv(GLenum coord, GLenum pname,
                                            GLdouble *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_texgen(coord, pname, values);
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        params[i] = (GLdouble)values[i];
    }
}

static void V9X_GL_API v9x_gl_get_tex_geniv(GLenum coord, GLenum pname,
                                            GLint *params)
{
    GLfloat values[4];
    unsigned int count = v9x_gl_get_texgen(coord, pname, values);

    v9x_gl_query_ints(values, count, 0, params);
}

static void V9X_GL_API v9x_gl_clear_stencil(GLint s)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_clear_stencil(&context_->state, s));
}

/* The stencil test (docs\plans\stencil-buffers.md, step 9). Like the
 * depth mask, state only: a batch whose state changed is drawn before
 * the next primitive joins it (v9x_gl_prim_same_draw). */
static void V9X_GL_API v9x_gl_stencil_func(GLenum func, GLint ref,
                                           GLuint mask)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_stencil_func(&context_->state, func,
                                                  ref, mask));
}

static void V9X_GL_API v9x_gl_stencil_op(GLenum fail, GLenum zfail,
                                         GLenum zpass)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_stencil_op(&context_->state, fail,
                                                zfail, zpass));
}

static void V9X_GL_API v9x_gl_stencil_mask(GLuint mask)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_stencil_mask(&context_->state, mask));
}

static void V9X_GL_API v9x_gl_hint(GLenum target, GLenum mode)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_hint(&context_->state, target, mode));
}

static void V9X_GL_API v9x_gl_polygon_mode(GLenum face, GLenum mode)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_polygon_mode(&context_->state, face,
                                                  mode));
}

static void V9X_GL_API v9x_gl_draw_buffer(GLenum buffer)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_draw_buffer(&context_->state, buffer));
}

static void V9X_GL_API v9x_gl_read_buffer(GLenum buffer)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_read_buffer(&context_->state, buffer));
}

static void V9X_GL_API v9x_gl_line_width(GLfloat width)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_line_width(&context_->state, width));
}

static void V9X_GL_API v9x_gl_point_size(GLfloat size)
{
    V9X_GL_WITH_CONTEXT(v9x_gl_state_point_size(&context_->state, size));
}

/* ---- The table ----------------------------------------------------- */

static void v9x_gl_set_slot(const char *name, V9X_GL_PROC proc)
{
    unsigned int slot;

    for (slot = 0u; slot < V9X_GL_SLOT_COUNT; ++slot) {
        if (lstrcmpA(v9x_gl_slot_names[slot], name) == 0) {
            v9x_gl_table.entries[slot] = proc;
            return;
        }
    }
    v9x_gl_log(name);
}

/* Each override is assigned to a local of its slot's generated type before
 * it is stored, so a signature that does not match the slot - the stack
 * cleanup a caller relies on - cannot compile. */
#define V9X_GL_OVERRIDE(slot_name, function) do { \
    V9X_GL_PFN_##slot_name typed_ = function; \
    v9x_gl_set_slot(#slot_name, (V9X_GL_PROC)typed_); \
} while (0)

/*
 * Every implemented slot behind its census forwarder, which counts the call
 * and calls on: the stubs count only themselves, so without this a game
 * run could not say which implemented entry points it used. A slot still
 * holding its stub is left as it is. The forwarder costs an increment and
 * an indirect call, against a vertex's ~1.9 us (2026-10-01).
 */
static void v9x_gl_install_census(void)
{
    static const V9X_GL_PROC stubs[V9X_GL_SLOT_COUNT] = V9X_GL_DISPATCH_INIT;
    static const V9X_GL_PROC census[V9X_GL_SLOT_COUNT] = V9X_GL_CENSUS_INIT;
    unsigned int slot;

    v9x_gl_census_last = V9X_GL_SLOT_COUNT;
    for (slot = 0u; slot < V9X_GL_CENSUS_RING; ++slot) {
        v9x_gl_census_ring[slot] = (unsigned short)V9X_GL_SLOT_COUNT;
    }
    v9x_gl_error_hook = v9x_gl_error_seen;
    for (slot = 0u; slot < V9X_GL_SLOT_COUNT; ++slot) {
        v9x_gl_replay_targets[slot] = v9x_gl_table.entries[slot];
        if (v9x_gl_table.entries[slot] != stubs[slot]) {
            v9x_gl_census_targets[slot] = v9x_gl_table.entries[slot];
            v9x_gl_table.entries[slot] = census[slot];
        }
    }
}

static void v9x_gl_install_overrides(void)
{
    if (v9x_gl_overrides_installed) {
        return;
    }
    v9x_gl_overrides_installed = 1;
    V9X_GL_OVERRIDE(glGetString, v9x_gl_get_string);
    V9X_GL_OVERRIDE(glGetError, v9x_gl_get_error);
    V9X_GL_OVERRIDE(glClearColor, v9x_gl_clear_color);
    V9X_GL_OVERRIDE(glClearDepth, v9x_gl_clear_depth);
    V9X_GL_OVERRIDE(glViewport, v9x_gl_viewport);
    V9X_GL_OVERRIDE(glScissor, v9x_gl_scissor);
    V9X_GL_OVERRIDE(glColorMask, v9x_gl_color_mask);
    V9X_GL_OVERRIDE(glDepthMask, v9x_gl_depth_mask);
    V9X_GL_OVERRIDE(glEnable, v9x_gl_enable);
    V9X_GL_OVERRIDE(glDisable, v9x_gl_disable);
    V9X_GL_OVERRIDE(glIsEnabled, v9x_gl_is_enabled);
    V9X_GL_OVERRIDE(glClear, v9x_gl_clear);
    V9X_GL_OVERRIDE(glFinish, v9x_gl_finish);
    V9X_GL_OVERRIDE(glFlush, v9x_gl_flush);
    V9X_GL_OVERRIDE(glReadPixels, v9x_gl_read_pixels);
    V9X_GL_OVERRIDE(glCopyTexImage2D, v9x_gl_copy_tex_image_2d);
    V9X_GL_OVERRIDE(glCopyTexSubImage2D, v9x_gl_copy_tex_sub_image_2d);
    V9X_GL_OVERRIDE(glNormal3f, v9x_gl_normal3f);
    V9X_GL_OVERRIDE(glNormal3fv, v9x_gl_normal3fv);
    V9X_GL_OVERRIDE(glEnableClientState, v9x_gl_enable_client_state);
    V9X_GL_OVERRIDE(glDisableClientState, v9x_gl_disable_client_state);
    V9X_GL_OVERRIDE(glVertexPointer, v9x_gl_vertex_pointer);
    V9X_GL_OVERRIDE(glNormalPointer, v9x_gl_normal_pointer);
    V9X_GL_OVERRIDE(glColorPointer, v9x_gl_color_pointer);
    V9X_GL_OVERRIDE(glIndexPointer, v9x_gl_index_pointer);
    V9X_GL_OVERRIDE(glTexCoordPointer, v9x_gl_texcoord_pointer);
    V9X_GL_OVERRIDE(glEdgeFlagPointer, v9x_gl_edge_flag_pointer);
    V9X_GL_OVERRIDE(glGetPointerv, v9x_gl_get_pointerv);
    V9X_GL_OVERRIDE(glArrayElement, v9x_gl_array_element);
    V9X_GL_OVERRIDE(glDrawArrays, v9x_gl_draw_arrays);
    V9X_GL_OVERRIDE(glDrawElements, v9x_gl_draw_elements);
    V9X_GL_OVERRIDE(glInterleavedArrays, v9x_gl_interleaved_arrays);
    V9X_GL_OVERRIDE(glMatrixMode, v9x_gl_matrix_mode);
    V9X_GL_OVERRIDE(glLoadIdentity, v9x_gl_load_identity);
    V9X_GL_OVERRIDE(glLoadMatrixf, v9x_gl_load_matrixf);
    V9X_GL_OVERRIDE(glLoadMatrixd, v9x_gl_load_matrixd);
    V9X_GL_OVERRIDE(glMultMatrixf, v9x_gl_mult_matrixf);
    V9X_GL_OVERRIDE(glMultMatrixd, v9x_gl_mult_matrixd);
    V9X_GL_OVERRIDE(glTranslatef, v9x_gl_translatef);
    V9X_GL_OVERRIDE(glTranslated, v9x_gl_translated);
    V9X_GL_OVERRIDE(glScalef, v9x_gl_scalef);
    V9X_GL_OVERRIDE(glScaled, v9x_gl_scaled);
    V9X_GL_OVERRIDE(glRotatef, v9x_gl_rotatef);
    V9X_GL_OVERRIDE(glRotated, v9x_gl_rotated);
    V9X_GL_OVERRIDE(glFrustum, v9x_gl_frustum);
    V9X_GL_OVERRIDE(glOrtho, v9x_gl_ortho);
    V9X_GL_OVERRIDE(glPushMatrix, v9x_gl_push_matrix);
    V9X_GL_OVERRIDE(glPopMatrix, v9x_gl_pop_matrix);
    V9X_GL_OVERRIDE(glBegin, v9x_gl_begin);
    V9X_GL_OVERRIDE(glEnd, v9x_gl_end);
    V9X_GL_OVERRIDE(glVertex2f, v9x_gl_vertex2f);
    V9X_GL_OVERRIDE(glVertex2fv, v9x_gl_vertex2fv);
    V9X_GL_OVERRIDE(glVertex2i, v9x_gl_vertex2i);
    V9X_GL_OVERRIDE(glVertex2d, v9x_gl_vertex2d);
    V9X_GL_OVERRIDE(glVertex3f, v9x_gl_vertex3f);
    V9X_GL_OVERRIDE(glVertex3fv, v9x_gl_vertex3fv);
    V9X_GL_OVERRIDE(glVertex3i, v9x_gl_vertex3i);
    V9X_GL_OVERRIDE(glVertex3d, v9x_gl_vertex3d);
    V9X_GL_OVERRIDE(glVertex4f, v9x_gl_vertex4f);
    V9X_GL_OVERRIDE(glVertex4fv, v9x_gl_vertex4fv);
    V9X_GL_OVERRIDE(glColor3f, v9x_gl_color3f);
    V9X_GL_OVERRIDE(glColor3fv, v9x_gl_color3fv);
    V9X_GL_OVERRIDE(glColor3d, v9x_gl_color3d);
    V9X_GL_OVERRIDE(glColor4f, v9x_gl_color4f);
    V9X_GL_OVERRIDE(glColor4fv, v9x_gl_color4fv);
    V9X_GL_OVERRIDE(glColor3ub, v9x_gl_color3ub);
    V9X_GL_OVERRIDE(glColor3ubv, v9x_gl_color3ubv);
    V9X_GL_OVERRIDE(glColor4ub, v9x_gl_color4ub);
    V9X_GL_OVERRIDE(glColor4ubv, v9x_gl_color4ubv);
    V9X_GL_OVERRIDE(glTexCoord2f, v9x_gl_texcoord2f);
    V9X_GL_OVERRIDE(glTexCoord2fv, v9x_gl_texcoord2fv);
    V9X_GL_OVERRIDE(glColor3b, v9x_gl_color3b);
    V9X_GL_OVERRIDE(glColor3bv, v9x_gl_color3bv);
    V9X_GL_OVERRIDE(glColor4b, v9x_gl_color4b);
    V9X_GL_OVERRIDE(glColor4bv, v9x_gl_color4bv);
    V9X_GL_OVERRIDE(glColor3s, v9x_gl_color3s);
    V9X_GL_OVERRIDE(glColor3sv, v9x_gl_color3sv);
    V9X_GL_OVERRIDE(glColor4s, v9x_gl_color4s);
    V9X_GL_OVERRIDE(glColor4sv, v9x_gl_color4sv);
    V9X_GL_OVERRIDE(glColor3i, v9x_gl_color3i);
    V9X_GL_OVERRIDE(glColor3iv, v9x_gl_color3iv);
    V9X_GL_OVERRIDE(glColor4i, v9x_gl_color4i);
    V9X_GL_OVERRIDE(glColor4iv, v9x_gl_color4iv);
    V9X_GL_OVERRIDE(glColor3us, v9x_gl_color3us);
    V9X_GL_OVERRIDE(glColor3usv, v9x_gl_color3usv);
    V9X_GL_OVERRIDE(glColor4us, v9x_gl_color4us);
    V9X_GL_OVERRIDE(glColor4usv, v9x_gl_color4usv);
    V9X_GL_OVERRIDE(glColor3ui, v9x_gl_color3ui);
    V9X_GL_OVERRIDE(glColor3uiv, v9x_gl_color3uiv);
    V9X_GL_OVERRIDE(glColor4ui, v9x_gl_color4ui);
    V9X_GL_OVERRIDE(glColor4uiv, v9x_gl_color4uiv);
    V9X_GL_OVERRIDE(glColor3dv, v9x_gl_color3dv);
    V9X_GL_OVERRIDE(glColor4d, v9x_gl_color4d);
    V9X_GL_OVERRIDE(glColor4dv, v9x_gl_color4dv);
    V9X_GL_OVERRIDE(glTexCoord1d, v9x_gl_texcoord1d);
    V9X_GL_OVERRIDE(glTexCoord1dv, v9x_gl_texcoord1dv);
    V9X_GL_OVERRIDE(glTexCoord1f, v9x_gl_texcoord1f);
    V9X_GL_OVERRIDE(glTexCoord1fv, v9x_gl_texcoord1fv);
    V9X_GL_OVERRIDE(glTexCoord1i, v9x_gl_texcoord1i);
    V9X_GL_OVERRIDE(glTexCoord1iv, v9x_gl_texcoord1iv);
    V9X_GL_OVERRIDE(glTexCoord1s, v9x_gl_texcoord1s);
    V9X_GL_OVERRIDE(glTexCoord1sv, v9x_gl_texcoord1sv);
    V9X_GL_OVERRIDE(glTexCoord2d, v9x_gl_texcoord2d);
    V9X_GL_OVERRIDE(glTexCoord2dv, v9x_gl_texcoord2dv);
    V9X_GL_OVERRIDE(glTexCoord2i, v9x_gl_texcoord2i);
    V9X_GL_OVERRIDE(glTexCoord2iv, v9x_gl_texcoord2iv);
    V9X_GL_OVERRIDE(glTexCoord2s, v9x_gl_texcoord2s);
    V9X_GL_OVERRIDE(glTexCoord2sv, v9x_gl_texcoord2sv);
    V9X_GL_OVERRIDE(glTexCoord3d, v9x_gl_texcoord3d);
    V9X_GL_OVERRIDE(glTexCoord3dv, v9x_gl_texcoord3dv);
    V9X_GL_OVERRIDE(glTexCoord3f, v9x_gl_texcoord3f);
    V9X_GL_OVERRIDE(glTexCoord3fv, v9x_gl_texcoord3fv);
    V9X_GL_OVERRIDE(glTexCoord3i, v9x_gl_texcoord3i);
    V9X_GL_OVERRIDE(glTexCoord3iv, v9x_gl_texcoord3iv);
    V9X_GL_OVERRIDE(glTexCoord3s, v9x_gl_texcoord3s);
    V9X_GL_OVERRIDE(glTexCoord3sv, v9x_gl_texcoord3sv);
    V9X_GL_OVERRIDE(glTexCoord4d, v9x_gl_texcoord4d);
    V9X_GL_OVERRIDE(glTexCoord4dv, v9x_gl_texcoord4dv);
    V9X_GL_OVERRIDE(glTexCoord4f, v9x_gl_texcoord4f);
    V9X_GL_OVERRIDE(glTexCoord4fv, v9x_gl_texcoord4fv);
    V9X_GL_OVERRIDE(glTexCoord4i, v9x_gl_texcoord4i);
    V9X_GL_OVERRIDE(glTexCoord4iv, v9x_gl_texcoord4iv);
    V9X_GL_OVERRIDE(glTexCoord4s, v9x_gl_texcoord4s);
    V9X_GL_OVERRIDE(glTexCoord4sv, v9x_gl_texcoord4sv);
    V9X_GL_OVERRIDE(glVertex2dv, v9x_gl_vertex2dv);
    V9X_GL_OVERRIDE(glVertex2iv, v9x_gl_vertex2iv);
    V9X_GL_OVERRIDE(glVertex2s, v9x_gl_vertex2s);
    V9X_GL_OVERRIDE(glVertex2sv, v9x_gl_vertex2sv);
    V9X_GL_OVERRIDE(glVertex3dv, v9x_gl_vertex3dv);
    V9X_GL_OVERRIDE(glVertex3iv, v9x_gl_vertex3iv);
    V9X_GL_OVERRIDE(glVertex3s, v9x_gl_vertex3s);
    V9X_GL_OVERRIDE(glVertex3sv, v9x_gl_vertex3sv);
    V9X_GL_OVERRIDE(glVertex4d, v9x_gl_vertex4d);
    V9X_GL_OVERRIDE(glVertex4dv, v9x_gl_vertex4dv);
    V9X_GL_OVERRIDE(glVertex4i, v9x_gl_vertex4i);
    V9X_GL_OVERRIDE(glVertex4iv, v9x_gl_vertex4iv);
    V9X_GL_OVERRIDE(glVertex4s, v9x_gl_vertex4s);
    V9X_GL_OVERRIDE(glVertex4sv, v9x_gl_vertex4sv);
    V9X_GL_OVERRIDE(glNormal3b, v9x_gl_normal3b);
    V9X_GL_OVERRIDE(glNormal3bv, v9x_gl_normal3bv);
    V9X_GL_OVERRIDE(glNormal3d, v9x_gl_normal3d);
    V9X_GL_OVERRIDE(glNormal3dv, v9x_gl_normal3dv);
    V9X_GL_OVERRIDE(glNormal3i, v9x_gl_normal3i);
    V9X_GL_OVERRIDE(glNormal3iv, v9x_gl_normal3iv);
    V9X_GL_OVERRIDE(glNormal3s, v9x_gl_normal3s);
    V9X_GL_OVERRIDE(glNormal3sv, v9x_gl_normal3sv);
    V9X_GL_OVERRIDE(glRectd, v9x_gl_rectd);
    V9X_GL_OVERRIDE(glRectdv, v9x_gl_rectdv);
    V9X_GL_OVERRIDE(glRectf, v9x_gl_rectf);
    V9X_GL_OVERRIDE(glRectfv, v9x_gl_rectfv);
    V9X_GL_OVERRIDE(glRecti, v9x_gl_recti);
    V9X_GL_OVERRIDE(glRectiv, v9x_gl_rectiv);
    V9X_GL_OVERRIDE(glRects, v9x_gl_rects);
    V9X_GL_OVERRIDE(glRectsv, v9x_gl_rectsv);
    V9X_GL_OVERRIDE(glEdgeFlag, v9x_gl_edge_flag);
    V9X_GL_OVERRIDE(glEdgeFlagv, v9x_gl_edge_flagv);
    V9X_GL_OVERRIDE(glIndexd, v9x_gl_indexd);
    V9X_GL_OVERRIDE(glIndexdv, v9x_gl_indexdv);
    V9X_GL_OVERRIDE(glIndexf, v9x_gl_indexf);
    V9X_GL_OVERRIDE(glIndexfv, v9x_gl_indexfv);
    V9X_GL_OVERRIDE(glIndexi, v9x_gl_indexi);
    V9X_GL_OVERRIDE(glIndexiv, v9x_gl_indexiv);
    V9X_GL_OVERRIDE(glIndexs, v9x_gl_indexs);
    V9X_GL_OVERRIDE(glIndexsv, v9x_gl_indexsv);
    V9X_GL_OVERRIDE(glIndexub, v9x_gl_indexub);
    V9X_GL_OVERRIDE(glIndexubv, v9x_gl_indexubv);
    V9X_GL_OVERRIDE(glIndexMask, v9x_gl_index_mask);
    V9X_GL_OVERRIDE(glClearIndex, v9x_gl_clear_index);
    V9X_GL_OVERRIDE(glFogf, v9x_gl_fogf);
    V9X_GL_OVERRIDE(glFogfv, v9x_gl_fogfv);
    V9X_GL_OVERRIDE(glFogi, v9x_gl_fogi);
    V9X_GL_OVERRIDE(glFogiv, v9x_gl_fogiv);
    V9X_GL_OVERRIDE(glLightf, v9x_gl_lightf);
    V9X_GL_OVERRIDE(glLightfv, v9x_gl_lightfv);
    V9X_GL_OVERRIDE(glLighti, v9x_gl_lighti);
    V9X_GL_OVERRIDE(glLightiv, v9x_gl_lightiv);
    V9X_GL_OVERRIDE(glLightModelf, v9x_gl_light_modelf);
    V9X_GL_OVERRIDE(glLightModelfv, v9x_gl_light_modelfv);
    V9X_GL_OVERRIDE(glLightModeli, v9x_gl_light_modeli);
    V9X_GL_OVERRIDE(glLightModeliv, v9x_gl_light_modeliv);
    V9X_GL_OVERRIDE(glMaterialf, v9x_gl_materialf);
    V9X_GL_OVERRIDE(glMaterialfv, v9x_gl_materialfv);
    V9X_GL_OVERRIDE(glMateriali, v9x_gl_materiali);
    V9X_GL_OVERRIDE(glMaterialiv, v9x_gl_materialiv);
    V9X_GL_OVERRIDE(glColorMaterial, v9x_gl_color_material_entry);
    V9X_GL_OVERRIDE(glNewList, v9x_gl_new_list);
    V9X_GL_OVERRIDE(glEndList, v9x_gl_end_list);
    V9X_GL_OVERRIDE(glCallList, v9x_gl_call_list);
    V9X_GL_OVERRIDE(glCallLists, v9x_gl_call_lists);
    V9X_GL_OVERRIDE(glDeleteLists, v9x_gl_delete_lists);
    V9X_GL_OVERRIDE(glGenLists, v9x_gl_gen_lists);
    V9X_GL_OVERRIDE(glIsList, v9x_gl_is_list);
    V9X_GL_OVERRIDE(glListBase, v9x_gl_list_base);
    V9X_GL_OVERRIDE(glTexGend, v9x_gl_tex_gend);
    V9X_GL_OVERRIDE(glTexGendv, v9x_gl_tex_gendv);
    V9X_GL_OVERRIDE(glTexGenf, v9x_gl_tex_genf);
    V9X_GL_OVERRIDE(glTexGenfv, v9x_gl_tex_genfv);
    V9X_GL_OVERRIDE(glTexGeni, v9x_gl_tex_geni);
    V9X_GL_OVERRIDE(glTexGeniv, v9x_gl_tex_geniv);
    V9X_GL_OVERRIDE(glGetTexGendv, v9x_gl_get_tex_gendv);
    V9X_GL_OVERRIDE(glGetTexGenfv, v9x_gl_get_tex_genfv);
    V9X_GL_OVERRIDE(glGetTexGeniv, v9x_gl_get_tex_geniv);
    V9X_GL_OVERRIDE(glGetLightfv, v9x_gl_get_lightfv);
    V9X_GL_OVERRIDE(glGetLightiv, v9x_gl_get_lightiv);
    V9X_GL_OVERRIDE(glGetMaterialfv, v9x_gl_get_materialfv);
    V9X_GL_OVERRIDE(glGetMaterialiv, v9x_gl_get_materialiv);
    V9X_GL_OVERRIDE(glPushAttrib, v9x_gl_push_attrib);
    V9X_GL_OVERRIDE(glPopAttrib, v9x_gl_pop_attrib);
    V9X_GL_OVERRIDE(glPushClientAttrib, v9x_gl_push_client_attrib);
    V9X_GL_OVERRIDE(glPopClientAttrib, v9x_gl_pop_client_attrib);
    V9X_GL_OVERRIDE(glGetTexParameterfv, v9x_gl_get_tex_parameterfv);
    V9X_GL_OVERRIDE(glGetTexParameteriv, v9x_gl_get_tex_parameteriv);
    V9X_GL_OVERRIDE(glGetTexLevelParameterfv,
                    v9x_gl_get_tex_level_parameterfv);
    V9X_GL_OVERRIDE(glGetTexLevelParameteriv,
                    v9x_gl_get_tex_level_parameteriv);
    V9X_GL_OVERRIDE(glGetTexEnvfv, v9x_gl_get_tex_envfv);
    V9X_GL_OVERRIDE(glGetTexEnviv, v9x_gl_get_tex_enviv);
    V9X_GL_OVERRIDE(glClearStencil, v9x_gl_clear_stencil);
    V9X_GL_OVERRIDE(glStencilFunc, v9x_gl_stencil_func);
    V9X_GL_OVERRIDE(glStencilOp, v9x_gl_stencil_op);
    V9X_GL_OVERRIDE(glStencilMask, v9x_gl_stencil_mask);
    V9X_GL_OVERRIDE(glShadeModel, v9x_gl_shade_model);
    V9X_GL_OVERRIDE(glCullFace, v9x_gl_cull_face);
    V9X_GL_OVERRIDE(glFrontFace, v9x_gl_front_face);
    V9X_GL_OVERRIDE(glDepthFunc, v9x_gl_depth_func);
    V9X_GL_OVERRIDE(glBlendFunc, v9x_gl_blend_func);
    V9X_GL_OVERRIDE(glAlphaFunc, v9x_gl_alpha_func);
    V9X_GL_OVERRIDE(glDepthRange, v9x_gl_depth_range);
    V9X_GL_OVERRIDE(glPolygonOffset, v9x_gl_polygon_offset);
    V9X_GL_OVERRIDE(glGenTextures, v9x_gl_gen_textures);
    V9X_GL_OVERRIDE(glDeleteTextures, v9x_gl_delete_textures);
    V9X_GL_OVERRIDE(glIsTexture, v9x_gl_is_texture);
    V9X_GL_OVERRIDE(glBindTexture, v9x_gl_bind_texture);
    V9X_GL_OVERRIDE(glTexParameteri, v9x_gl_tex_parameteri);
    V9X_GL_OVERRIDE(glTexParameterf, v9x_gl_tex_parameterf);
    V9X_GL_OVERRIDE(glTexParameteriv, v9x_gl_tex_parameteriv);
    V9X_GL_OVERRIDE(glTexParameterfv, v9x_gl_tex_parameterfv);
    V9X_GL_OVERRIDE(glTexEnvf, v9x_gl_tex_envf);
    V9X_GL_OVERRIDE(glTexEnvi, v9x_gl_tex_envi);
    V9X_GL_OVERRIDE(glTexEnvfv, v9x_gl_tex_envfv);
    V9X_GL_OVERRIDE(glTexEnviv, v9x_gl_tex_enviv);
    V9X_GL_OVERRIDE(glPixelStorei, v9x_gl_pixel_storei);
    V9X_GL_OVERRIDE(glPixelStoref, v9x_gl_pixel_storef);
    V9X_GL_OVERRIDE(glTexImage2D, v9x_gl_api_tex_image_2d);
    V9X_GL_OVERRIDE(glTexSubImage2D, v9x_gl_api_tex_sub_image_2d);
    V9X_GL_OVERRIDE(glGetBooleanv, v9x_gl_get_booleanv);
    V9X_GL_OVERRIDE(glGetIntegerv, v9x_gl_get_integerv);
    V9X_GL_OVERRIDE(glGetFloatv, v9x_gl_get_floatv);
    V9X_GL_OVERRIDE(glGetDoublev, v9x_gl_get_doublev);
    V9X_GL_OVERRIDE(glHint, v9x_gl_hint);
    V9X_GL_OVERRIDE(glPolygonMode, v9x_gl_polygon_mode);
    V9X_GL_OVERRIDE(glDrawBuffer, v9x_gl_draw_buffer);
    V9X_GL_OVERRIDE(glReadBuffer, v9x_gl_read_buffer);
    V9X_GL_OVERRIDE(glLineWidth, v9x_gl_line_width);
    V9X_GL_OVERRIDE(glPointSize, v9x_gl_point_size);
    v9x_gl_install_census();
}

/* ---- Pixel formats ------------------------------------------------- */

/* The formats offered: none unless the engine can write the desktop's
 * layout; then 16-bit depth as format 1, the deeper depth as format 2
 * where the engine takes a 32-bit cell, and that cell with a stencil as
 * format 3 where the engine has one (D24S8, docs\plans\
 * stencil-buffers.md step 10). Each earlier format stays what it was, so
 * an application that takes it draws as it did before the next existed.
 * Opening the device here is deliberate: DescribePixelFormat is the
 * runtime's first question, and the answer depends on the engine. */
static int v9x_gl_format_count(void)
{
    int count = 0;

    EnterCriticalSection(&v9x_gl_lock);
    if (v9x_gl_device_open() && v9x_gl_device_format() != 0ul) {
        const V9X_R3D_ABI_DESCRIBE *description =
            v9x_gl_device_description();

        count = description->depth32_bits == 0ul
                    ? 1
                    : (description->stencil_bits != 0ul ? 3 : 2);
        /* Format 4, alpha beside format 3's stencil, which is what Doom 3
         * asks for (8 alpha, 24 depth, 8 stencil; docs\plans\
         * opengl-doom3-arb-path.md step 3). */
        if (count == 3 && description->alpha_targets != 0ul) {
            count = 4;
        }
    }
    LeaveCriticalSection(&v9x_gl_lock);
    return count;
}

/* The depth cell of a format index: 32 for formats 2 to 4, 16 for 1. */
static v9x_u32 v9x_gl_format_cell(LONG index)
{
    return index >= 2 && index <= 4 ? 32ul : 16ul;
}

/* Whether a format index carries a stencil: formats 3 and 4. */
static v9x_u32 v9x_gl_format_stencil(LONG index)
{
    return index == 3 || index == 4 ? 1ul : 0ul;
}

/* Whether a format index carries alpha bits: format 4 alone. */
static v9x_u32 v9x_gl_format_alpha(LONG index)
{
    return index == 4 ? 1ul : 0ul;
}

static void v9x_gl_describe(PIXELFORMATDESCRIPTOR *pfd, LONG index)
{
    unsigned int i;
    v9x_u32 format = v9x_gl_device_format();
    int is_565 = format == V9X_R3D_ABI_FORMAT_RGB565;

    for (i = 0u; i < sizeof(*pfd); ++i) {
        ((BYTE *)pfd)[i] = 0u;
    }
    pfd->nSize = sizeof(*pfd);
    pfd->nVersion = 1;
    /* Neither PFD_GENERIC_ flag: that is what marks the format as the
     * ICD's. */
    pfd->dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER |
                   PFD_SWAP_COPY;
    pfd->iPixelType = PFD_TYPE_RGBA;
    pfd->cDepthBits = (BYTE)(v9x_gl_format_cell(index) == 32ul
                                 ? v9x_gl_device_description()->depth32_bits
                                 : 16ul);
    pfd->cStencilBits =
        (BYTE)(v9x_gl_format_stencil(index) != 0ul
                   ? v9x_gl_device_description()->stencil_bits
                   : 0ul);
    pfd->iLayerType = PFD_MAIN_PLANE;
    /* X8R8G8B8: colour bits are the desktop's 32, as the generic formats
     * on the same desktop count them; no alpha bits, since the pad byte is
     * not written as alpha - except in format 4, whose back buffer is made
     * A8R8G8B8 and keeps it (render ABI 10). */
    if (format == V9X_R3D_ABI_FORMAT_XRGB8888) {
        pfd->cColorBits = 32;
        pfd->cRedBits = 8;
        pfd->cRedShift = 16;
        pfd->cGreenBits = 8;
        pfd->cGreenShift = 8;
        pfd->cBlueBits = 8;
        pfd->cBlueShift = 0;
        if (v9x_gl_format_alpha(index) != 0ul) {
            pfd->cAlphaBits = 8;
            pfd->cAlphaShift = 24;
        }
        return;
    }
    pfd->cColorBits = 16;
    pfd->cRedBits = 5;
    pfd->cRedShift = (BYTE)(is_565 ? 11 : 10);
    pfd->cGreenBits = (BYTE)(is_565 ? 6 : 5);
    pfd->cGreenShift = 5;
    pfd->cBlueBits = 5;
    pfd->cBlueShift = 0;
}

/* ---- Contexts ------------------------------------------------------ */

static HWND v9x_gl_windows[V9X_GL_CONTEXTS_MAX];

static HWND v9x_gl_context_window(const V9X_GL_CONTEXT *context)
{
    return v9x_gl_windows[context - v9x_gl_contexts];
}

static V9X_GL_CONTEXT *v9x_gl_context_of(V9X_DHGLRC handle)
{
    if (handle == 0ul || handle > V9X_GL_CONTEXTS_MAX ||
        !v9x_gl_contexts[handle - 1ul].in_use) {
        return 0;
    }
    return &v9x_gl_contexts[handle - 1ul];
}

static V9X_DHGLRC v9x_gl_context_create(HDC hdc)
{
    unsigned int index;
    V9X_DHGLRC handle = 0ul;

    EnterCriticalSection(&v9x_gl_lock);
    if (v9x_gl_device_open() && v9x_gl_device_format() != 0ul) {
        for (index = 0u; index < V9X_GL_CONTEXTS_MAX; ++index) {
            if (!v9x_gl_contexts[index].in_use) {
                V9X_GL_CONTEXT *context = &v9x_gl_contexts[index];

                context->in_use = 1;
                context->owner = 0ul;
                context->drawable = 0;
                context->bound_once = 0;
                v9x_gl_state_init(&context->state);
                v9x_gl_pipeline_init(&context->pipeline);
                v9x_gl_arrays_init(&context->arrays);
                context->attribs = 0;
                context->tnl_hold = 0;
                context->lighting = 0;
                context->cpu_light = 0;
                context->pending.tnl = 0;
                v9x_gl_textures_init(&context->textures, v9x_gl_texture_alloc,
                                     v9x_gl_texture_release);
                context->textures.hw_release = v9x_gl_hwtex_free;
                /* The card's own largest texture, which programs ask
                 * for; it was one number for every card before. */
                if (v9x_gl_device_description() != 0) {
                    v9x_gl_textures_set_size_max(
                        &context->textures,
                        v9x_gl_device_description()->texture_size_max);
                }
                v9x_gl_pipeline_sink(&context->pipeline, v9x_gl_draw_batch,
                                     context);
                if (v9x_gl_tsc_usable()) {
                    context->pipeline.profile = v9x_gl_prim_profile;
                }
                v9x_gl_windows[index] = WindowFromDC(hdc);
                handle = (V9X_DHGLRC)(index + 1u);
                break;
            }
        }
    }
    LeaveCriticalSection(&v9x_gl_lock);
    return handle;
}

BOOL __stdcall DrvValidateVersion(ULONG version)
{
    v9x_gl_log3("DrvValidateVersion version=%lu", version, 0ul, 0ul);
    return TRUE;
}

void __stdcall DrvSetCallbackProcs(INT count, PROC *procs)
{
    v9x_gl_log3("DrvSetCallbackProcs count=%ld procs=%08lX", (DWORD)count,
                (DWORD)procs, 0ul);
}

LONG __stdcall DrvDescribePixelFormat(HDC hdc, INT index, ULONG bytes,
                                      PIXELFORMATDESCRIPTOR *pfd)
{
    int count = v9x_gl_format_count();

    v9x_gl_log3("DrvDescribePixelFormat index=%ld bytes=%lu -> count=%ld",
                (DWORD)index, bytes, (DWORD)count);
    (void)hdc;
    if (pfd != 0 && index >= 1 && index <= count && bytes >= sizeof(*pfd)) {
        v9x_gl_describe(pfd, index);
    }
    return count;
}

/*
 * The window's depth cell is recorded here, before any context is made on
 * it: its surfaces are made at the first bind. A window the drawable table
 * cannot hold still gets the format; its bind fails later, as it would
 * have before format 2 existed.
 */
BOOL __stdcall DrvSetPixelFormat(HDC hdc, LONG index)
{
    int count = v9x_gl_format_count();
    int recorded = 0;

    if (index < 1 || index > count) {
        v9x_gl_log3("DrvSetPixelFormat hdc=%08lX index=%ld refused",
                    (DWORD)hdc, (DWORD)index, 0ul);
        return FALSE;
    }
    EnterCriticalSection(&v9x_gl_lock);
    recorded = v9x_gl_drawable_set_depth(WindowFromDC(hdc),
                                         v9x_gl_format_cell(index),
                                         v9x_gl_format_stencil(index),
                                         v9x_gl_format_alpha(index));
    LeaveCriticalSection(&v9x_gl_lock);
    v9x_gl_log3("DrvSetPixelFormat hdc=%08lX index=%ld recorded=%ld",
                (DWORD)hdc, (DWORD)index, (DWORD)recorded);
    return TRUE;
}

V9X_DHGLRC __stdcall DrvCreateContext(HDC hdc)
{
    V9X_DHGLRC context = v9x_gl_context_create(hdc);

    v9x_gl_log3("DrvCreateContext hdc=%08lX -> %lu", (DWORD)hdc, context, 0ul);
    return context;
}

/*
 * 98SE's OPENGL32 creates every context through this entry with layer 0 and
 * never calls DrvCreateContext (run1, 2026-09-26). Layer 0 is the main
 * plane, so it is the same context DrvCreateContext would make; other
 * planes are not offered.
 */
V9X_DHGLRC __stdcall DrvCreateLayerContext(HDC hdc, INT layer)
{
    V9X_DHGLRC context = layer == 0 ? v9x_gl_context_create(hdc) : 0ul;

    v9x_gl_log3("DrvCreateLayerContext hdc=%08lX layer=%ld -> %lu",
                (DWORD)hdc, (DWORD)layer, context);
    return context;
}

BOOL __stdcall DrvDeleteContext(V9X_DHGLRC handle)
{
    const V9X_R3D_INTERFACE *iface = v9x_gl_device_interface();
    const V9X_R3D_ABI_DESCRIBE *description = v9x_gl_device_description();
    V9X_GL_CONTEXT *context;
    BOOL ok = FALSE;

    EnterCriticalSection(&v9x_gl_lock);
    context = v9x_gl_context_of(handle);
    /* A context current on another thread is not this thread's to delete;
     * one current here is released first. */
    if (context != 0 &&
        (context->owner == 0ul || context->owner == GetCurrentThreadId())) {
        if (context->owner == GetCurrentThreadId()) {
            v9x_gl_pending_flush(context);
        }
        /* The engine drained and stopped before the context goes, as the
         * HAL does for a Direct3D context: the Rage 128's CCE otherwise
         * stays free-running into whatever the program does next
         * (docs\issues\2026-10-25-rage128-32mib-map-corrupts.md). */
        if (iface != 0 && description != 0) {
            (void)iface->finish(description->generation);
        }
        context->pending.triangles = 0ul;
        context->pending.tnl = 0;
        if (v9x_gl_current() == context) {
            TlsSetValue(v9x_gl_tls, 0);
        }
        v9x_gl_textures_release(&context->textures);
        if (context->attribs != 0) {
            v9x_gl_heap_free(context->attribs);
            context->attribs = 0;
        }
        if (context->tnl_hold != 0) {
            v9x_gl_heap_free(context->tnl_hold);
            context->tnl_hold = 0;
        }
        if (context->lighting != 0) {
            v9x_gl_heap_free(context->lighting);
            context->lighting = 0;
            context->pipeline.lighting = 0;
        }
        if (context->cpu_light != 0) {
            v9x_gl_heap_free(context->cpu_light);
            context->cpu_light = 0;
            v9x_gl_pipeline_cpu_light(&context->pipeline, 0);
        }
        context->in_use = 0;
        context->owner = 0ul;
        context->drawable = 0;
        ok = TRUE;
    }
    LeaveCriticalSection(&v9x_gl_lock);
    v9x_gl_counters_log();
    v9x_gl_log3("DrvDeleteContext context=%lu -> %lu", handle, (DWORD)ok, 0ul);
    return ok;
}

V9X_GLCLTPROCTABLE * __stdcall DrvSetContext(HDC hdc, V9X_DHGLRC handle,
                                             V9X_PFN_SETPROCTABLE set_table)
{
    V9X_GL_CONTEXT *context;
    V9X_GL_CONTEXT *previous = v9x_gl_current();
    V9X_GLCLTPROCTABLE *table = 0;
    DWORD thread = GetCurrentThreadId();
    HWND window = WindowFromDC(hdc);

    (void)set_table;
    if (previous != 0) {
        v9x_gl_pending_flush(previous);
    }
    EnterCriticalSection(&v9x_gl_lock);
    context = v9x_gl_context_of(handle);
    if (context != 0 && (context->owner == 0ul || context->owner == thread) &&
        window != 0) {
        v9x_gl_windows[context - v9x_gl_contexts] = window;
        if (v9x_gl_bind_window(context, window) != 0) {
            if (previous != 0 && previous != context) {
                previous->owner = 0ul;
            }
            context->owner = thread;
            TlsSetValue(v9x_gl_tls, context);
            v9x_gl_install_overrides();
            /* Hardware T&L: asked again at every make-current, so a
             * program - the probe's A/B scenes - can turn it off and on
             * between frames through V9XGL_TNL (v9x_gl_tnl_wanted). */
            if (v9x_gl_tnl_wanted() && context->tnl_hold == 0) {
                context->tnl_hold = (V9X_GL_TNL_HOLD *)v9x_gl_heap_alloc(
                    sizeof(V9X_GL_TNL_HOLD));
            }
            if (context->tnl_hold != 0) {
                v9x_gl_pipeline_tnl(&context->pipeline,
                                    v9x_gl_draw_tnl_batch,
                                    v9x_gl_tnl_wanted(),
                                    context->tnl_hold->capture,
                                    context->tnl_hold->capture_indices,
                                    context->tnl_hold->elements,
                                    context->tnl_hold->capture_normals);
            } else {
                v9x_gl_pipeline_tnl(&context->pipeline, 0, 0, 0, 0, 0, 0);
            }
            /* Lighting on the CPU path, on every chip (docs\plans\
             * opengl-cpu-lighting.md): whatever T&L does not take. */
            if (context->cpu_light == 0) {
                context->cpu_light = (V9X_GL_CPU_LIGHT *)v9x_gl_heap_alloc(
                    sizeof(V9X_GL_CPU_LIGHT));
                v9x_gl_pipeline_cpu_light(&context->pipeline,
                                          context->cpu_light);
            }
            table = &v9x_gl_table;
        }
    }
    LeaveCriticalSection(&v9x_gl_lock);
    v9x_gl_log3("DrvSetContext hdc=%08lX context=%lu -> %lu", (DWORD)hdc,
                handle, (DWORD)(table != 0));
    if (table != 0) {
        v9x_gl_log3("tnl allowed=%lu batches=%lu triangles=%lu",
                    (DWORD)context->pipeline.tnl_allowed, v9x_gl_tnl_batches,
                    v9x_gl_tnl_triangles);
    }
    return table;
}

BOOL __stdcall DrvReleaseContext(V9X_DHGLRC handle)
{
    V9X_GL_CONTEXT *context;
    BOOL ok = FALSE;

    context = v9x_gl_context_of(handle);
    if (context != 0 && context->owner == GetCurrentThreadId()) {
        v9x_gl_pending_flush(context);
    }
    EnterCriticalSection(&v9x_gl_lock);
    context = v9x_gl_context_of(handle);
    if (context != 0 && context->owner == GetCurrentThreadId()) {
        context->owner = 0ul;
        TlsSetValue(v9x_gl_tls, 0);
        ok = TRUE;
    }
    LeaveCriticalSection(&v9x_gl_lock);
    v9x_gl_log3("DrvReleaseContext context=%lu -> %lu", handle, (DWORD)ok,
                0ul);
    return ok;
}

/* Not yet: state copies and shared lists arrive with the state and texture
 * objects they would copy and share (plan, Phases 4 and 6). Declined, not
 * falsely accepted. */
BOOL __stdcall DrvCopyContext(V9X_DHGLRC source, V9X_DHGLRC target, UINT mask)
{
    v9x_gl_log3("DrvCopyContext source=%lu target=%lu mask=%08lX -> 0",
                source, target, (DWORD)mask);
    return FALSE;
}

BOOL __stdcall DrvShareLists(V9X_DHGLRC first, V9X_DHGLRC second)
{
    v9x_gl_log3("DrvShareLists first=%lu second=%lu -> 0", first, second, 0ul);
    return FALSE;
}

BOOL __stdcall DrvSwapBuffers(HDC hdc)
{
    V9X_GL_DRAWABLE *drawable;
    BOOL ok = FALSE;

    if (v9x_gl_current() != 0) {
        v9x_gl_pending_flush(v9x_gl_current());
    }
    EnterCriticalSection(&v9x_gl_lock);
    drawable = v9x_gl_drawable_find(WindowFromDC(hdc));
    if (drawable != 0) {
        /* OPENGL32 has already called glFinish (Phase 0.9), so everything
         * drawn is complete before the Blt reads it. */
        DWORD present_start = v9x_gl_ticks();

        DWORD swap_started = v9x_gl_tsc_begin();

        ok = v9x_gl_drawable_present(drawable) ? TRUE : FALSE;
        v9x_gl_present_ticks += v9x_gl_ticks() - present_start;
        v9x_gl_tsc_end(V9X_GL_TSC_SWAP, swap_started);
        v9x_gl_tsc_wall();
        ++v9x_gl_swaps;
    }
    LeaveCriticalSection(&v9x_gl_lock);
    if (!ok) {
        v9x_gl_log3("DrvSwapBuffers hdc=%08lX -> 0", (DWORD)hdc, 0ul, 0ul);
    }
    return ok;
}

BOOL __stdcall DrvSwapLayerBuffers(HDC hdc, UINT planes)
{
    v9x_gl_log3("DrvSwapLayerBuffers hdc=%08lX planes=%08lX", (DWORD)hdc,
                (DWORD)planes, 0ul);
    return FALSE;
}

BOOL __stdcall DrvDescribeLayerPlane(HDC hdc, INT index, INT layer,
                                     UINT bytes, LAYERPLANEDESCRIPTOR *descriptor)
{
    (void)hdc;
    (void)index;
    (void)layer;
    (void)bytes;
    (void)descriptor;
    return FALSE;
}

INT __stdcall DrvSetLayerPaletteEntries(HDC hdc, INT layer, INT start,
                                        INT count, const COLORREF *entries)
{
    (void)hdc;
    (void)layer;
    (void)start;
    (void)count;
    (void)entries;
    return 0;
}

INT __stdcall DrvGetLayerPaletteEntries(HDC hdc, INT layer, INT start,
                                        INT count, COLORREF *entries)
{
    (void)hdc;
    (void)layer;
    (void)start;
    (void)count;
    (void)entries;
    return 0;
}

BOOL __stdcall DrvRealizeLayerPalette(HDC hdc, INT layer, BOOL realize)
{
    (void)hdc;
    (void)layer;
    (void)realize;
    return FALSE;
}

/*
 * An extension's entry point, only for an extension GL_EXTENSIONS offers:
 * GLQuake enables glColorTableEXT on any non-null answer whether or not
 * the extension is advertised, so every other name must be null.
 */
PROC __stdcall DrvGetProcAddress(LPCSTR name)
{
    char text[200];
    PROC proc = 0;
    unsigned int i;

    if (name != 0) {
        for (i = 0u; i < V9X_GL_SHARED_EXTENSION_PROC_COUNT; ++i) {
            if (lstrcmpA(name, v9x_gl_shared_extension_procs[i].name) == 0) {
                proc = v9x_gl_shared_extension_procs[i].proc;
                break;
            }
        }
    }
    if (name != 0 && proc == 0 && v9x_gl_two_units()) {
        for (i = 0u; i < V9X_GL_EXTENSION_PROC_COUNT; ++i) {
            if (lstrcmpA(name, v9x_gl_extension_procs[i].name) == 0) {
                proc = v9x_gl_extension_procs[i].proc;
                break;
            }
        }
    }
    wsprintfA(text, "DrvGetProcAddress name=%s -> %s",
              name != 0 ? name : "(null)", proc != 0 ? "entry" : "NULL");
    v9x_gl_log(text);
    return proc;
}

BOOL __stdcall V9xGlEntry(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        /* The program and the build, which every later line of this
         * process is read against: a log from a user's machine names
         * neither otherwise, and holds several programs' sessions. */
        char path[MAX_PATH];
        char text[MAX_PATH + 160];
        SYSTEMTIME now;

        CreateDirectoryA(V9X_DIAG_DIR, 0);
        InitializeCriticalSection(&v9x_gl_lock);
        v9x_gl_dlists_init(&v9x_gl_dlists, v9x_gl_heap_alloc,
                           v9x_gl_heap_free);
        v9x_gl_tls = TlsAlloc();
        if (GetModuleFileNameA(0, path, sizeof(path)) == 0ul) {
            path[0] = '\0';
        }
        path[sizeof(path) - 1u] = '\0';
        /* When, too: the clock and the uptime place the session against a
         * snapshot's DumpTime and DumpUptimeMs. A report of 2026-10-10
         * carried this log from an unrelated earlier program, and only the
         * file date in another file gave it away. */
        GetLocalTime(&now);
        wsprintfA(text, "attach instance=%08lX tls=%lu version=%s %s "
                  "time=%04u-%02u-%02u %02u:%02u:%02u uptime-ms=%lu exe=%s",
                  (DWORD)instance, v9x_gl_tls, V9X_VERSION_STRING,
                  v9x_gl_build_id, now.wYear, now.wMonth, now.wDay,
                  now.wHour, now.wMinute, now.wSecond, GetTickCount(), path);
        v9x_gl_log(text);
    } else if (reason == DLL_PROCESS_DETACH) {
        DWORD slot;
        DWORD distinct = 0ul;
        DWORD total = 0ul;

        for (slot = 0ul; slot < V9X_GL_SLOT_COUNT; ++slot) {
            if (v9x_gl_slot_calls[slot] != 0ul) {
                ++distinct;
                total += v9x_gl_slot_calls[slot];
            }
        }
        v9x_gl_log3("detach slots-called=%lu stub-calls=%lu", distinct, total,
                    0ul);
        v9x_gl_census_log();
        v9x_gl_errors_log();
        if (v9x_gl_tls != 0xfffffffful) {
            TlsFree(v9x_gl_tls);
        }
        DeleteCriticalSection(&v9x_gl_lock);
    }
    return TRUE;
}
