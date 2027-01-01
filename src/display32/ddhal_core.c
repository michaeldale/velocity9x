/*
 * V9XHAL.DLL - flat 32-bit DirectDraw HAL for Velocity9x (S3 ViRGE/DX).
 *
 * DDRAW loads this DLL by the name returned from the 16-bit driver's
 * DDGET32BITDRIVERNAME escape and calls DriverInit with the linear address
 * of the shared V9X_DD_SHARED block. This module owns all DirectDraw
 * content: caps, mode table, callback tables, heap policy, and the runtime
 * callbacks. Flip programs the S3 CRTC display-start registers directly
 * (ring-3 port I/O; the driver's VDD registration stopped VGA trapping).
 *
 * The DLL is linked at a fixed base inside the Win9x shared arena with all
 * sections marked shared, so the flat callback pointers stored in the
 * shared block are valid in every process.
 */
#include "ddhal_internal.h"
#include "velocity9x/surface_range.h"
#include "d3d/d3d_dp2_ring.h"
#include "d3d/d3d_soft_rows.h"
#include "velocity9x/drawnote.h"
#include "velocity9x/trace_fold.h"
#include "velocity9x/vsync.h"
#include "velocity9x/texfmt.h"
#include "velocity9x/blt_mask.h"
#include "velocity9x/blt_present.h"
#include "velocity9x/convert16.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif
/* After the fallback above, so build.h keeps this module's: for
 * V9X_VERSION_STRING. */
#include "velocity9x/build.h"
#include "velocity9x/diag_identity.h"
#include "velocity9x/frame_grab.h"
#include "velocity9x/startup_logo.h"

static const char v9x_hal_build_id[] = "V9XHAL build=" V9X_BUILD_ID;

/* Declared in ddhal_internal.h: every module reads the shared block. */
V9X_DD_SHARED *v9x_hal;

/* The fold encoding shares the entry's id word with the exit flag and every
 * trace id; trace_fold.h assumes both. */
typedef char v9x_trace_fold_assert_exit[
    V9X_TRACE_FOLD_EXIT_FLAG == V9X_DD_TRACE_EXIT_FLAG ? 1 : -1];
typedef char v9x_trace_fold_assert_ids[
    V9X_TRACE_DD16_OPENGL_GETINFO <= V9X_TRACE_FOLD_ID_MASK &&
    V9X_DD_TRACE_ID_COUNT <= V9X_TRACE_FOLD_ID_MASK + 1u ? 1 : -1];

/*
 * Bounded callback trace (Hellbender plan H1). Events land in the shared
 * block so the last callbacks before a fault survive the faulting process.
 * Writers are allocation-free and import-free; status polls are counted
 * but kept out of the ring so a wait loop cannot flush the history.
 *
 * A repeat is counted on the entry already there (trace_fold.h): a
 * teardown of hundreds of DestroySurface calls overwrote the whole ring in
 * the Carmageddon II reports of 2026-10-10, and with it whatever came
 * before. trace->seq still advances per event, so a folded run shows as a
 * gap in the sequence numbers.
 */
void v9x_trace_push(WORD id, DWORD detail)
{
    V9X_DD_TRACE *trace;
    DWORD slot;
    DWORD newest;
    DWORD previous;
    DWORD third;
    v9x_u32 action;

    if (v9x_hal == 0) {
        return;
    }
    trace = &v9x_hal->trace;
    slot = trace->head < V9X_DD_TRACE_RING_COUNT ? trace->head : 0ul;
    newest = slot != 0ul ? slot - 1ul : V9X_DD_TRACE_RING_COUNT - 1ul;
    previous = newest != 0ul ? newest - 1ul : V9X_DD_TRACE_RING_COUNT - 1ul;
    third = previous != 0ul ? previous - 1ul : V9X_DD_TRACE_RING_COUNT - 1ul;
    action = v9x_trace_fold_decide(trace->ring[third].id,
                                   trace->ring[previous].id,
                                   trace->ring[newest].id,
                                   trace->ring[previous].detail, id, detail);
    if (action == V9X_TRACE_FOLD_NEWEST) {
        trace->ring[newest].id = v9x_trace_fold_bump(trace->ring[newest].id);
        trace->ring[newest].detail = detail;
        ++trace->seq;
        return;
    }
    if (action == V9X_TRACE_FOLD_CLOSE) {
        /* The pair before absorbs the call just entered; the slot its
         * tentative enter took becomes the next one written. Zeroed, so
         * a reader treats it as empty until it is. */
        trace->ring[third].id = v9x_trace_fold_bump(trace->ring[third].id);
        trace->ring[third].detail = trace->ring[newest].detail;
        trace->ring[previous].id =
            v9x_trace_fold_bump(trace->ring[previous].id);
        trace->ring[newest].id = 0u;
        trace->ring[newest].seq = 0u;
        trace->ring[newest].detail = 0ul;
        trace->head = newest;
        ++trace->seq;
        return;
    }
    trace->ring[slot].id = id;
    trace->ring[slot].seq = (WORD)trace->seq;
    trace->ring[slot].detail = detail;
    trace->head = slot + 1ul < V9X_DD_TRACE_RING_COUNT ? slot + 1ul : 0ul;
    ++trace->seq;
}

void v9x_trace_count(WORD id, DWORD detail)
{
    if (v9x_hal == 0) {
        return;
    }
    v9x_hal->trace.last_enter_id = id;
    v9x_hal->trace.last_enter_detail = detail;
    if (id < V9X_DD_TRACE_ID_COUNT) {
        ++v9x_hal->trace.counters[id];
    }
}

void v9x_trace_enter(WORD id, DWORD detail)
{
    v9x_trace_count(id, detail);
    v9x_trace_push(id, detail);
}

void v9x_trace_exit(WORD id, DWORD result)
{
    if (v9x_hal == 0) {
        return;
    }
    v9x_hal->trace.last_exit_id = id;
    v9x_hal->trace.last_exit_result = result;
    v9x_trace_push((WORD)(id | V9X_DD_TRACE_EXIT_FLAG), result);
}

#include "velocity9x/diagpaths.h"
#include "velocity9x/stream_read.h"

#define V9X_TRACE_PATH V9X_DIAG_TRACE_INI

static int v9x_fault_flush_active;

static const char *v9x_trace_name(WORD id)
{
    switch (v9x_trace_fold_base(id)) {
    case V9X_TRACE_DRIVERINIT:           return "DriverInit";
    case V9X_TRACE_DD16_CREATEOBJECT:    return "Dd16CreateObject";
    case V9X_TRACE_DD16_DESTROYDRIVER:   return "Dd16DestroyDriver";
    case V9X_TRACE_DD16_NEWCALLBACKFNS:  return "Dd16NewCallbackFns";
    case V9X_TRACE_DD16_GET32BITNAME:    return "Dd16Get32BitName";
    case V9X_TRACE_FLIP:                 return "Flip";
    case V9X_TRACE_GETFLIPSTATUS:        return "GetFlipStatus";
    case V9X_TRACE_LOCK:                 return "Lock";
    case V9X_TRACE_UNLOCK:               return "Unlock";
    case V9X_TRACE_BLT:                  return "Blt";
    case V9X_TRACE_GETBLTSTATUS:         return "GetBltStatus";
    case V9X_TRACE_WAITFORVBLANK:        return "WaitForVerticalBlank";
    case V9X_TRACE_SETEXCLUSIVE:         return "SetExclusiveMode";
    case V9X_TRACE_FLIPTOGDI:            return "FlipToGDISurface";
    case V9X_TRACE_GETDRIVERINFO:        return "GetDriverInfo";
    case V9X_TRACE_CANCREATESURFACE:     return "CanCreateSurface";
    case V9X_TRACE_CREATESURFACE:        return "CreateSurface";
    case V9X_TRACE_DESTROYSURFACE:       return "DestroySurface";
    case V9X_TRACE_ADDATTACHEDSURFACE:   return "AddAttachedSurface";
    case V9X_TRACE_BLT_ENGINE:           return "BltEngine";
    case V9X_TRACE_D3D_CTXCREATE:        return "D3dContextCreate";
    case V9X_TRACE_D3D_CTXDESTROY:       return "D3dContextDestroy";
    case V9X_TRACE_D3D_CTXDESTROYALL:    return "D3dContextDestroyAll";
    case V9X_TRACE_D3D_RENDERSTATE:      return "D3dRenderState";
    case V9X_TRACE_D3D_RENDERPRIM:       return "D3dRenderPrimitive";
    case V9X_TRACE_D3D_SETRENDERTARGET:  return "D3dSetRenderTarget";
    case V9X_TRACE_D3D_DRAWONEPRIM:      return "D3dDrawOnePrimitive";
    case V9X_TRACE_D3D_DRAWPRIMS:        return "D3dDrawPrimitives";
    case V9X_TRACE_D3D_DRAWONEINDEXED:   return "D3dDrawOneIndexed";
    case V9X_TRACE_D3D_TARGET_LAYOUT:    return "D3dTargetLayout";
    case V9X_TRACE_D3D_EXECUTE:          return "D3dExecute";
    case V9X_TRACE_EXEBUF_CANCREATE:     return "ExeBufCanCreate";
    case V9X_TRACE_EXEBUF_CREATE:        return "ExeBufCreate";
    case V9X_TRACE_EXEBUF_DESTROY:       return "ExeBufDestroy";
    case V9X_TRACE_EXEBUF_LOCK:          return "ExeBufLock";
    case V9X_TRACE_EXEBUF_UNLOCK:        return "ExeBufUnlock";
    case V9X_TRACE_D3D_TEXTURECREATE:    return "D3dTextureCreate";
    case V9X_TRACE_D3D_TEXTUREDESTROY:   return "D3dTextureDestroy";
    case V9X_TRACE_D3D_TEXTURESWAP:      return "D3dTextureSwap";
    case V9X_TRACE_D3D_TEXTUREGETSURF:   return "D3dTextureGetSurf";
    case V9X_TRACE_D3D_PRIMREJECT:       return "D3dPrimitiveReject";
    case V9X_TRACE_D3D_RENDERLOOP:       return "D3dRenderLoop";
    default:                             return "Unknown";
    }
}

static char *v9x_text_append(char *at, const char *text)
{
    while (*text != '\0') {
        *at++ = *text++;
    }
    return at;
}

static char *v9x_hex_append(char *at, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    int shift;

    *at++ = '0';
    *at++ = 'x';
    for (shift = 28; shift >= 0; shift -= 4) {
        *at++ = digits[(value >> shift) & 0xful];
    }
    return at;
}

static void v9x_file_text(HANDLE file, const char *text)
{
    DWORD length = 0ul;
    DWORD written;

    while (text[length] != '\0') {
        ++length;
    }
    WriteFile(file, text, length, &written, 0);
}

/* This deliberately uses only fixed storage and KERNEL32 file I/O. It is
 * callable after an engine timeout and from the process exception filter,
 * where profile APIs, heap allocation, and GDI re-entry are unsafe. */
void v9x_trace_flush_fault(DWORD code, DWORD address)
{
    HANDLE file;
    char line[112];
    char *at;
    DWORD index;

    if (v9x_hal == 0 || v9x_fault_flush_active) {
        return;
    }
    v9x_fault_flush_active = 1;
    /* The diag directory normally exists by now (the 16-bit driver creates it
     * at its first boot write), but a fault dump must not depend on that. */
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = v9x_debug_file(V9X_TRACE_PATH, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_fault_flush_active = 0;
        return;
    }
    v9x_file_text(file, "[Velocity9xTrace]\r\nFaultFlush=1\r\nBuild=");
    v9x_file_text(file, v9x_hal_build_id);
    v9x_file_text(file, "\r\n");

#define V9X_WRITE_HEX_KEY(key, value) \
    do { \
        at = v9x_text_append(line, key "="); \
        at = v9x_hex_append(at, (DWORD)(value)); \
        at = v9x_text_append(at, "\r\n"); \
        *at = '\0'; \
        v9x_file_text(file, line); \
    } while (0)

    V9X_WRITE_HEX_KEY("FaultCode", code);
    V9X_WRITE_HEX_KEY("FaultAddress", address);
    V9X_WRITE_HEX_KEY("ModeWidth", v9x_hal->fb.width);
    V9X_WRITE_HEX_KEY("ModeHeight", v9x_hal->fb.height);
    V9X_WRITE_HEX_KEY("ModeBpp", v9x_hal->fb.bits_per_pixel);
    V9X_WRITE_HEX_KEY("ModePitch", v9x_hal->fb.pitch);
    V9X_WRITE_HEX_KEY("DisplayPitch", v9x_hal->info.vmiData.lDisplayPitch);
    V9X_WRITE_HEX_KEY("DisplayFormatFlags",
                      v9x_hal->info.vmiData.ddpfDisplay.dwFlags);
    V9X_WRITE_HEX_KEY("DisplayRMask",
                      v9x_hal->info.vmiData.ddpfDisplay.dwRBitMask);
    V9X_WRITE_HEX_KEY("DisplayGMask",
                      v9x_hal->info.vmiData.ddpfDisplay.dwGBitMask);
    V9X_WRITE_HEX_KEY("DisplayBMask",
                      v9x_hal->info.vmiData.ddpfDisplay.dwBBitMask);
    V9X_WRITE_HEX_KEY("TraceEvents", v9x_hal->trace.seq);
    V9X_WRITE_HEX_KEY("LastEnterId", v9x_hal->trace.last_enter_id);
    V9X_WRITE_HEX_KEY("LastEnterDetail",
                      v9x_hal->trace.last_enter_detail);
    V9X_WRITE_HEX_KEY("LastExitId", v9x_hal->trace.last_exit_id);
    V9X_WRITE_HEX_KEY("LastExitResult",
                      v9x_hal->trace.last_exit_result);
    V9X_WRITE_HEX_KEY("EngineFifoTimeouts",
                      v9x_hal->engine.fifo_timeouts);
    V9X_WRITE_HEX_KEY("EngineIdleTimeouts",
                      v9x_hal->engine.idle_timeouts);
    V9X_WRITE_HEX_KEY("EngineResets", v9x_hal->engine.reset_count);
    /*
     * The Gen3 draw accounting, in the file a FAULT produces.
     *
     * These counters already reach V9XSNAP.INI, but that file is written by
     * V9XTRACE.EXE and needs a machine the operator can still drive. intel53
     * is the case: Final Reality rendered black, the machine was powered off,
     * and the only artefact was this one - which carried the fault address
     * and nothing about why the engine had stopped submitting. The ring's
     * tail had not moved across five mode-switch events, so draws were being
     * refused, and I9xxRefuseLast is the field that would have named which
     * check. It is here now for the same reason the fault address is.
     */
    V9X_WRITE_HEX_KEY("I9xxDrawsSubmitted",
                      v9x_hal->d3d_diagnostics.i9xx_draws_submitted);
    V9X_WRITE_HEX_KEY("I9xxDrawsRefused",
                      v9x_hal->d3d_diagnostics.i9xx_draws_refused);
    V9X_WRITE_HEX_KEY("I9xxRefuseLast",
                      v9x_hal->d3d_diagnostics.i9xx_refuse_last);
    V9X_WRITE_HEX_KEY("I9xxTextureDraws",
                      v9x_hal->d3d_diagnostics.i9xx_texture_draws);
    V9X_WRITE_HEX_KEY("I9xxDepthDraws",
                      v9x_hal->d3d_diagnostics.i9xx_depth_draws);
    V9X_WRITE_HEX_KEY("I9xxDepthSkipped",
                      v9x_hal->d3d_diagnostics.i9xx_depth_skipped);
    /* The Mach64 engine's draw and refusal accounting, for the same reason:
     * the Gateway's hard locks leave only a power-cycled machine. */
    V9X_WRITE_HEX_KEY("M64Draws", v9x_hal->d3d_diagnostics.m64_draws);
    V9X_WRITE_HEX_KEY("M64Triangles",
                      v9x_hal->d3d_diagnostics.m64_triangles);
    V9X_WRITE_HEX_KEY("M64Refused", v9x_hal->d3d_diagnostics.m64_refused);
    V9X_WRITE_HEX_KEY("M64RefuseLast",
                      v9x_hal->d3d_diagnostics.m64_refuse_last);
    V9X_WRITE_HEX_KEY("M64PolicyLast",
                      v9x_hal->d3d_diagnostics.m64_policy_last);
    V9X_WRITE_HEX_KEY("TextureRefusedFormat",
                      v9x_hal->d3d_diagnostics.texture_refused_format);
    V9X_WRITE_HEX_KEY("TextureRefusedShape",
                      v9x_hal->d3d_diagnostics.texture_refused_shape);
    V9X_WRITE_HEX_KEY("TextureRefusedBounds",
                      v9x_hal->d3d_diagnostics.texture_refused_bounds);
    V9X_WRITE_HEX_KEY("TextureRefusedSysmem",
                      v9x_hal->d3d_diagnostics.texture_refused_sysmem);
    V9X_WRITE_HEX_KEY("TextureRefusedLast",
                      v9x_hal->d3d_diagnostics.texture_refused_last);
    V9X_WRITE_HEX_KEY("TextureLastOffset",
                      v9x_hal->d3d_diagnostics.texture_last_offset);
    /* The surface pointers the guard refused, and the last of them. A fault
     * that no longer happens is only an improvement if something says what it
     * would have been. */
    V9X_WRITE_HEX_KEY("SurfaceIntRejected",
                      v9x_hal->d3d_diagnostics.surface_int_rejected);
    V9X_WRITE_HEX_KEY("SurfaceIntLast",
                      v9x_hal->d3d_diagnostics.surface_int_last);
    V9X_WRITE_HEX_KEY("SurfaceIntSite",
                      v9x_hal->d3d_diagnostics.surface_int_site);
    V9X_WRITE_HEX_KEY("SurfaceIntSites",
                      v9x_hal->d3d_diagnostics.surface_int_sites);

    for (index = 0ul; index < V9X_DD_TRACE_RING_COUNT; ++index) {
        DWORD slot = v9x_hal->trace.head + index;
        const V9X_DD_TRACE_ENTRY *entry;

        if (slot >= V9X_DD_TRACE_RING_COUNT) {
            slot -= V9X_DD_TRACE_RING_COUNT;
        }
        entry = &v9x_hal->trace.ring[slot];
        if (entry->id == 0u && entry->seq == 0u && entry->detail == 0ul) {
            continue;
        }
        at = v9x_text_append(line, "Ring=");
        at = v9x_hex_append(at, entry->seq);
        *at++ = ' ';
        at = v9x_text_append(at, v9x_trace_name(entry->id));
        at = v9x_text_append(at,
            (entry->id & V9X_DD_TRACE_EXIT_FLAG) != 0u ? " exit "
                                                       : " enter ");
        at = v9x_hex_append(at, entry->detail);
        /* A folded entry: how many times it happened in all. */
        if (v9x_trace_fold_count(entry->id) != 0u) {
            at = v9x_text_append(at, " times=");
            at = v9x_hex_append(at,
                                (DWORD)v9x_trace_fold_count(entry->id) + 1ul);
        }
        at = v9x_text_append(at, "\r\n");
        *at = '\0';
        v9x_file_text(file, line);
    }
#undef V9X_WRITE_HEX_KEY
    FlushFileBuffers(file);
    CloseHandle(file);
    v9x_fault_flush_active = 0;
}

/*
 * The faulting thread's registers, the top of its stack and its EBP chain,
 * appended to the dump v9x_trace_flush_fault has just written. The address
 * alone does not say who called: a program that died in DDRAW.DLL after a
 * program before it had died holding surfaces (V9XD32 T14, 2026-10-25)
 * faulted where the image holds no code, after every HAL call had
 * returned. Return addresses among the words are read against module
 * bases offline. Fixed storage and KERNEL32 only, as above; every stack
 * read is checked first.
 */
#define V9X_FAULT_STACK_DWORDS 96ul
#define V9X_FAULT_FRAMES 24ul

static void v9x_fault_key(HANDLE file, const char *key, DWORD index,
                          int indexed, DWORD value)
{
    char line[64];
    char *at;

    at = v9x_text_append(line, key);
    if (indexed) {
        at = v9x_hex_append(at, index);
    }
    at = v9x_text_append(at, "=");
    at = v9x_hex_append(at, value);
    at = v9x_text_append(at, "\r\n");
    *at = '\0';
    v9x_file_text(file, line);
}

/*
 * The debug output switch (velocity9x\debug_switch.h), read once and kept:
 * DriverInit asks first, so a fault record never has to. Every debug file
 * the HAL writes opens through v9x_debug_file, which fails with the switch
 * off as CreateFileA does on a disk it cannot write; each writer already
 * takes that for nothing to do.
 */
#define V9X_DEBUG_OFF 1ul
#define V9X_DEBUG_ON  2ul

static DWORD v9x_debug_state;

int v9x_debug_on(void)
{
    if (v9x_debug_state == 0ul) {
        v9x_debug_state = V9X_DEBUG_OUTPUT_READ() ? V9X_DEBUG_ON
                                                  : V9X_DEBUG_OFF;
    }
    return v9x_debug_state == V9X_DEBUG_ON;
}

HANDLE v9x_debug_file(const char *path, DWORD share, DWORD disposition,
                      DWORD attributes)
{
    if (!v9x_debug_on()) {
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileA(path, GENERIC_WRITE, share, 0, disposition, attributes,
                       0);
}

void v9x_trace_flush_keys(const char *section, const V9X_TRACE_KEY *keys,
                          DWORD count)
{
    HANDLE file;
    char line[72];
    char *at;
    DWORD index;

    if (keys == 0 && section == 0) {
        return;
    }
    file = v9x_debug_file(V9X_TRACE_PATH, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    SetFilePointer(file, 0l, 0, FILE_END);
    /* A null section continues the last one: a caller that may not live
     * through its next read writes one key a call. */
    if (section != 0) {
        at = v9x_text_append(line, "[");
        at = v9x_text_append(at, section);
        at = v9x_text_append(at, "]\r\n");
        *at = '\0';
        v9x_file_text(file, line);
    }
    if (keys == 0) {
        count = 0ul;
    }
    for (index = 0ul; index < count; ++index) {
        v9x_fault_key(file, keys[index].name, keys[index].index,
                      keys[index].indexed, keys[index].value);
    }
    FlushFileBuffers(file);
    CloseHandle(file);
}

void v9x_trace_flush_later(DWORD code, DWORD address)
{
    HANDLE file = v9x_debug_file(V9X_TRACE_PATH,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 OPEN_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL |
                                     FILE_FLAG_WRITE_THROUGH);

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    SetFilePointer(file, 0l, 0, FILE_END);
    v9x_file_text(file, "[Velocity9xLaterFault]\r\n");
    v9x_fault_key(file, "FaultCode", 0ul, 0, code);
    v9x_fault_key(file, "FaultAddress", 0ul, 0, address);
    CloseHandle(file);
}

void v9x_trace_flush_context(const CONTEXT *context)
{
    HANDLE file;
    const DWORD *stack;
    const DWORD *frame;
    DWORD index;

    if (context == 0) {
        return;
    }
    file = v9x_debug_file(V9X_TRACE_PATH, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    SetFilePointer(file, 0l, 0, FILE_END);
    v9x_file_text(file, "[Velocity9xFaultContext]\r\n");
    v9x_fault_key(file, "Eip", 0ul, 0, context->Eip);
    v9x_fault_key(file, "Esp", 0ul, 0, context->Esp);
    v9x_fault_key(file, "Ebp", 0ul, 0, context->Ebp);
    v9x_fault_key(file, "Eax", 0ul, 0, context->Eax);
    v9x_fault_key(file, "Ebx", 0ul, 0, context->Ebx);
    v9x_fault_key(file, "Ecx", 0ul, 0, context->Ecx);
    v9x_fault_key(file, "Edx", 0ul, 0, context->Edx);
    v9x_fault_key(file, "Esi", 0ul, 0, context->Esi);
    v9x_fault_key(file, "Edi", 0ul, 0, context->Edi);

    stack = (const DWORD *)context->Esp;
    for (index = 0ul; index < V9X_FAULT_STACK_DWORDS; ++index) {
        if (IsBadReadPtr(stack + index, sizeof(DWORD))) {
            break;
        }
        v9x_fault_key(file, "Stack", index * 4ul, 1, stack[index]);
    }
    /* Frame n is the return address saved at [EBP + 4] n links up. */
    frame = (const DWORD *)context->Ebp;
    for (index = 0ul; index < V9X_FAULT_FRAMES; ++index) {
        if (frame == 0 || IsBadReadPtr(frame, 2ul * sizeof(DWORD))) {
            break;
        }
        v9x_fault_key(file, "Frame", index, 1, frame[1]);
        frame = (const DWORD *)frame[0];
    }
    FlushFileBuffers(file);
    CloseHandle(file);
}

/*
 * Consume one armed fault injection, if any.
 *
 * Callers gate this on the wait actually being a blocking one, so a
 * non-blocking probe that legitimately reports "not ready" never spends an
 * injection and never counts a timeout it did not take.
 */
int v9x_fault_injected(void)
{
    if (v9x_hal == 0 || v9x_hal->engine.fault_inject == 0ul) {
        return 0;
    }
    --v9x_hal->engine.fault_inject;
    return 1;
}

DWORD v9x_surface_offset(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD address;

    if (surface == 0 || surface->lpGbl == 0 || v9x_hal == 0 ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul) {
        return 0xfffffffful;
    }
    address = surface->lpGbl->fpVidMem;
    if (address < v9x_hal->fb.linear_base ||
        address >= v9x_hal->fb.linear_base + v9x_hal->fb.vram_bytes) {
        return 0xfffffffful;
    }
    return address - v9x_hal->fb.linear_base;
}

/*
 * A sampled surface's offset, which may lie in the texture pool as well as
 * in stolen memory (docs\plans\intel-gen3-system-memory-textures.md). Each
 * caller still bounds the surface's whole footprint against the end of the
 * range it is in.
 */
DWORD v9x_surface_sample_offset(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD offset = v9x_surface_offset(surface);
    DWORD address;

    if (offset != 0xfffffffful || surface == 0 || surface->lpGbl == 0 ||
        v9x_hal == 0 || v9x_hal->engine.pool_bytes == 0ul ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul) {
        return offset;
    }
    /* Unsigned, so a pool below the frame buffer is at a wrapped offset
     * (VMware's, vm_hw16.c), and an address in neither fails the bounds. */
    address = surface->lpGbl->fpVidMem;
    offset = address - v9x_hal->fb.linear_base;
    if (offset < v9x_hal->engine.pool_offset ||
        offset - v9x_hal->engine.pool_offset >= v9x_hal->engine.pool_bytes) {
        return 0xfffffffful;
    }
    return offset;
}

/*
 * Can this family program the display start?
 *
 * v9x_set_display_start writes S3 extension register CR69 to carry address
 * bits 19:16, so it is only correct on a chip that actually has S3-style
 * scanout. V9X_DD_ENGINE_CAP_FLIP says precisely that, and until now nothing
 * read it: the two S3 chips declare it, and the vbe and ati
 * families declare no capabilities at all.
 *
 * Without this gate every family programs CR69 regardless of what silicon it
 * is talking to. That is a live defect in the shipping tier-0 package, which
 * writes an S3 extension register on QEMU std-vga, and it would have been an
 * unaudited register write on an ATI Rage Mobility whose only display is an
 * internal panel with no recovery path.
 *
 * The sibling v9x_in_vblank is deliberately NOT gated. It reads the standard
 * VGA input-status port 0x3DA, which is valid on every chip this driver will
 * meet, so gating it would change Matrox behaviour for no safety gain. Only
 * the CR69 write is chip-specific.
 *
 * The eventual home for both is the engine vtable, as
 * docs\plans\multi-chip-restructure.md anticipates. This is the smaller change
 * that removes the defect without moving the files.
 */
static int v9x_can_set_display_start(void)
{
    if (v9x_hal == 0 ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul) {
        return 0;
    }
    /* In a converted or a copied mode the pages are in system memory,
     * where no scanout reaches: the flip is a copy to the screen, also
     * on a card that could move its start (the RTX 3080). */
    if (v9x_hal->convert_screen != 0ul) {
        return 0;
    }
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul;
}

/*
 * A flip is not done when its registers are written.
 *
 * The CRTC latches a new start address at the beginning of the next frame -
 * 86Box models it the way the silicon behaves, a memaddr_latch copied into the
 * live address at frame start - so between the write and the next vertical
 * retrace the OLD page is still what the monitor shows. Until 2026-09-03
 * GetFlipStatus answered "done" the instant Flip returned, and every double-
 * buffered application then drew its next frame into the page still being
 * scanned out. Final Reality on the emulated ViRGE flickered for exactly that
 * reason: 77 flips, 821 status polls, and every poll told it to go ahead.
 *
 * So a flip is pending until a retrace has begun since it was issued, and the
 * status call is what says so. Three states, because the flip may itself land
 * during a retrace: then the latch the application needs is the one after
 * next, so the machine waits to see the blank end before it waits to see one
 * begin. DDRAW polls the status call before it lets an application touch a
 * flip-chain surface or flip again, so this single answer is what throttles
 * the application to the refresh rate - which is what a flip is for.
 *
 * Deliberately not a wait inside Flip itself: the HAL must not spin for a
 * frame with the Win16 lock held, and an application that asked for
 * DDFLIP_NOVSYNC gets the old behaviour on request.
 */
/* Defined beside v9x_blt_drain; Lock samples it too, and Lock comes
 * first in this file. */
static void v9x_note_blt_flip_pending(void);
static void v9x_note_lock_flip_pending(void);
static int v9x_lock_flip_guard(const V9X_DD_SURFACE_LCL *surface, int wait);

#define V9X_FLIP_IDLE          0ul
#define V9X_FLIP_WAIT_BLANK    1ul   /* issued mid-frame: done at next blank */
#define V9X_FLIP_WAIT_UNBLANK  2ul   /* issued in a blank: see it end first  */
/* Written INSIDE the blank on hardware that applies the base at once: the
 * new buffer scans from this frame, and the old one is free the moment the
 * blank ends. Done at unblank, with no second blank to wait for. */
#define V9X_FLIP_WAIT_UNBLANK_DONE 3ul
/* Queued in the hardware (MI_DISPLAY_FLIP): done when the plane's
 * flip-pending bit clears. No line register is consulted at all. */
#define V9X_FLIP_WAIT_HW       4ul

static DWORD v9x_flip_state = V9X_FLIP_IDLE;

/*
 * A pending flip that cannot complete is a hung application: DirectDraw
 * retries Flip and GetFlipStatus until the answer changes, and intel63 shows
 * 54,688 Flips returning WASSTILLDRAWING after a mode change left the state
 * machine waiting on a scanout that no longer existed.
 *
 * The two ways that happens are handled by name. A mode change resets the
 * state in DriverInit. A scanout the vblank source cannot see is asked
 * about before a flip is armed and while it is pending, through
 * v9x_scanout_vblank_available, and a flip is not tracked rather than never
 * finished. What remains is a retrace source that answers but is wrong, and
 * for that there is a last-resort bound. It is LARGE on purpose: a poll is
 * however fast the caller loops, so a count is no promise of elapsed time,
 * and a small bound would release the visible buffer before the retrace and
 * put the flicker back. A million polls is seconds at any rate an
 * application loops at. Reaching it is recovery from a broken vblank
 * source, counted as flip_forced_idle so the capture says so, and not a
 * presentation.
 */
#define V9X_FLIP_PENDING_POLLS_MAX  1000000ul
static DWORD v9x_flip_pending_polls = 0ul;
/*
 * Set when a pending flip had to be abandoned: the retrace source went away
 * or stopped answering. From then until the next mode change the driver
 * DECLINES every Flip, so DirectDraw presents by its own copy and nothing
 * tells the application a flip completed against a retrace nobody saw.
 * Recovery is not presentation, and this is what makes that true at the
 * interface rather than only in a counter.
 */
static DWORD v9x_flip_untracked = 0ul;

/*
 * Accepted flips so far. The sequence number every present-trace record
 * carries, so a draw can be placed between the flip it follows and the
 * completion it precedes.
 */
static DWORD v9x_present_seq = 0ul;
/* The offset of the flip currently pending, so its completion record names
 * the buffer it presented. */
static DWORD v9x_present_offset = 0ul;
/* The outgoing surface named by the last accepted flip, not a register
 * read that might already report the pending address. */
static DWORD v9x_present_retiring = 0xfffffffful;

static void v9x_flip_cursor_settled(void);

/*
 * Set when a flip is accepted, cleared by the first draw recorded after it.
 * The ring is short and a frame is hundreds of batches, so recording every
 * draw fills it inside one frame and can never span a flip - the first
 * attempt did exactly that and came back with 32 teardown draws out of
 * 355,422 records. The first draw after a flip is the one the question is
 * about; the rest of the frame is counted, not traced.
 */
static struct v9x_draw_note v9x_present_draw_note;
/*
 * Commands actually launched at the hardware, counted where they launch.
 * The wrapper reads it either side of a backend call: a change means the
 * batch submitted, which is the only thing that makes a DRAW record true.
 * Neither the backend's return value nor its ordering can say this - see
 * includeelocity9x\drawnote.h for the three readings that proved it.
 */
static DWORD v9x_present_submit_count = 0ul;

/* Submissions between looks at a queued flip: each look is a read of
 * video memory while one is outstanding, and a batch is tens of
 * microseconds of drawing, so every eighth costs little and writes the
 * flip well inside a frame of its finish. */
#define V9X_PRESENT_FLIP_ADVANCE_EVERY 8ul

void v9x_present_note_submission(void)
{
    ++v9x_present_submit_count;
    /* A flip queued behind an earlier frame is written once that frame is
     * done, by whichever poll gets there first; the application drawing
     * the next frame is the one that comes most often. */
    if ((v9x_present_submit_count % V9X_PRESENT_FLIP_ADVANCE_EVERY) == 0ul) {
        v9x_scanout_flip_advance();
    }
}

DWORD v9x_present_sequence(void)
{
    return v9x_present_seq;
}

DWORD v9x_present_submissions(void)
{
    return v9x_present_submit_count;
}

DWORD v9x_present_flip_offset(void)
{
    return v9x_present_offset;
}

/* The surface the last accepted flip took off the screen, which stays on
 * it until that flip completes: an engine that queues flips makes its own
 * draws into it wait in the command stream. */
DWORD v9x_present_retiring_offset(void)
{
    return v9x_present_retiring;
}

/*
 * Whether GDI may be drawing on the screen while this process draws.
 *
 * GDI - the DIB engine and the software cursor in the 16-bit driver -
 * writes the visible framebuffer with no hook this DLL sees, so a backend
 * that leaves rendering running must not do so while GDI owns the screen.
 * It does not own it from the moment this process takes exclusive mode
 * until it leaves it, except while the application has flipped back to the
 * GDI surface (FlipToGDISurface, for a dialog) and has not flipped again.
 *
 * One instance for every process, as all of this DLL's data is: its
 * sections are marked shared (scripts\build-ddraw-hal-dll.ps1). That fits
 * what is tracked - one process holds exclusive mode at a time, and while it
 * does no other process's GDI reaches the screen either. A process that dies
 * holding exclusive mode leaves the flag set until the next SetExclusiveMode
 * from anyone.
 *
 * Before 2026-10-20 the Haswell path used "the target is offset 0 or the
 * last flip's buffer" instead. Because v9x_present_offset is shared too,
 * Half-Life's render target matched the buffer V9XDDP had last flipped to
 * in an earlier process, and every Half-Life draw went synchronous
 * (docs\decisions\2026-10-20-haswell-pipelined-gdi-rule.md).
 */
static int v9x_present_exclusive = 0;
static int v9x_present_gdi_flipped = 0;
/* The page on screen as the 16-bit side is told it: the last accepted
 * flip's, and 0 from a FlipToGDISurface or an exclusive-mode change until
 * the next flip. Not v9x_present_offset, which outlives the process that
 * flipped it (it is shared, see above). */
static DWORD v9x_present_front = 0ul;

int v9x_present_gdi_may_draw(void)
{
    return !v9x_present_exclusive || v9x_present_gdi_flipped;
}

/*
 * Tell the 16-bit screen shadow whether GDI is off the screen
 * (V9X_DD_SHARED.shadow_hold). While it is, the shadow is not kept in
 * step with the primary (v9x_shadow_for below), so its cursor copies would
 * carry the stale desktop onto the application's picture; shadow16.c reads
 * the cursor's rectangle back from the frame buffer instead. Called after
 * every change to the two flags above.
 */
static void v9x_present_publish_hold(void)
{
    if (v9x_hal == 0) {
        return;
    }
    v9x_hal->shadow_hold = v9x_present_gdi_may_draw() ? 0ul : 1ul;
    /* And which page is on screen, for GDI drawing on under a program that
     * has stopped flipping (velocity9x\shadow.h). The serial last: the
     * 16-bit side reads it to see that something changed. */
    v9x_hal->present_front_offset =
        v9x_present_gdi_may_draw() ? 0ul : v9x_present_front;
    v9x_hal->present_flip_serial = v9x_present_seq;
}

/*
 * The vbe screen shadow, the HAL's half (option B of
 * docs\plans\vbe-shadow-framebuffer.md).
 *
 * On the vbe family the 16-bit driver has GDI draw into a copy of the
 * desktop in system memory and copies each change to the frame buffer
 * (src\display16\shadow16.c). Whatever else writes the visible primary has
 * to write that copy too, or GDI's next read of the area - a window moved,
 * a menu closed over it - brings back what was there before. Three writers
 * pass through here: this DLL's CPU blits, which draw into the shadow and
 * copy the rectangle out; an application holding a Lock, whose rectangle
 * is marked stale at Unlock; and engine blits, which
 * v9x_blt_settle_on_screen repeats in the shadow or marks stale. A stale
 * rectangle (V9X_DD_SHARED.shadow_stale) is read back by the 16-bit side
 * when GDI touches it, not here. The ati family's Evergreen, VI and CIK
 * chips have the shadow too: their GDI has no engine.
 *
 * Not while exclusive mode keeps GDI off the screen: the desktop is
 * repainted when it ends, through GDI and so through the shadow. What is
 * written to GDI's own page then is only marked stale
 * (v9x_shadow_mark_if_held). The base, or null when the shadow does not
 * apply to an offset into the aperture.
 */
static BYTE *v9x_shadow_for(DWORD aperture_offset)
{
    if (v9x_hal == 0 || v9x_hal->shadow_linear == 0ul ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        aperture_offset >= v9x_hal->fb.visible_bytes ||
        !v9x_present_gdi_may_draw()) {
        return 0;
    }
    return (BYTE *)v9x_hal->shadow_linear;
}

/*
 * A converted 16 bpp mode (velocity9x\convert16.h): the card shows a 32 bpp
 * mode, and fb is a 5:6:5 frame buffer in system memory that GDI and
 * DirectDraw share. This DLL converts to the screen what it changes on the
 * page being shown: a whole page at a flip, a rectangle at a Blt or an
 * Unlock. GDI's own drawing is converted by the 16-bit driver (shadow16.c).
 * A program that keeps writing through a pointer from a Lock it never
 * unlocks is not seen until something else is converted over it.
 *
 * A copied mode is the same with one depth on both sides, for a card with no
 * flips or slow reads of its memory: shown here, a flipped frame is on the screen whole, where one
 * DirectDraw flips by itself is seen every other time.
 */
static int v9x_convert_active(void)
{
    return v9x_hal != 0 && v9x_hal->convert_screen != 0ul &&
           (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul;
}

/* Convert the part of a surface rectangle that is on the page being shown.
 * Nothing when it is not, which is the usual case: a back buffer. */
static void v9x_convert_show(DWORD surface_offset, const LONG *rect)
{
    struct v9x_convert_page page;
    struct v9x_convert_span span;

    if (!v9x_convert_active() || surface_offset == 0xfffffffful) {
        return;
    }
    page.front = v9x_present_gdi_may_draw() ? 0ul : v9x_present_front;
    page.pitch = v9x_hal->fb.pitch;
    page.screen_pitch = v9x_hal->convert_pitch;
    page.width = v9x_hal->fb.width;
    page.height = v9x_hal->fb.height;
    page.bytes = v9x_hal->fb.bits_per_pixel >> 3;
    page.screen_bytes = v9x_hal->convert_bits >> 3;
    if (page.front + v9x_hal->fb.visible_bytes > v9x_hal->fb.vram_bytes ||
        v9x_convert_rect_span(&page, surface_offset, rect[0], rect[1],
                              rect[2], rect[3], &span) == V9X_FALSE) {
        return;
    }
    v9x_convert_copy((const v9x_u8 *)v9x_hal->fb.linear_base,
                     (v9x_u8 *)v9x_hal->convert_screen, &page, &span);
    v9x_wc_drain();
}

/* The whole page being shown. */
static void v9x_convert_show_page(void)
{
    LONG rect[4];

    if (!v9x_convert_active()) {
        return;
    }
    rect[0] = 0l;
    rect[1] = 0l;
    rect[2] = (LONG)v9x_hal->fb.width;
    rect[3] = (LONG)v9x_hal->fb.height;
    v9x_convert_show(v9x_present_gdi_may_draw() ? 0ul : v9x_present_front,
                     rect);
}

/* Copy one rectangle of a surface at surface_offset between the frame
 * buffer and the shadow, clipped to the visible primary. */
static void v9x_shadow_sync_rect(BYTE *shadow, int to_frame_buffer,
                                 DWORD surface_offset, const LONG *rect,
                                 DWORD pitch, DWORD bytes_per_pixel)
{
    BYTE *frame_buffer = (BYTE *)v9x_hal->fb.linear_base;
    DWORD offset;
    DWORD row_bytes;
    DWORD rows;
    DWORD visible = v9x_hal->fb.visible_bytes;

    if (rect[0] < 0l || rect[1] < 0l || rect[2] <= rect[0] ||
        rect[3] <= rect[1] || pitch == 0ul) {
        return;
    }
    offset = surface_offset + (DWORD)rect[1] * pitch +
             (DWORD)rect[0] * bytes_per_pixel;
    row_bytes = (DWORD)(rect[2] - rect[0]) * bytes_per_pixel;
    rows = (DWORD)(rect[3] - rect[1]);
    if (offset >= visible) {
        return;
    }
    if ((visible - offset) / pitch < rows) {
        rows = (visible - offset) / pitch;
    }
    if (to_frame_buffer) {
        v9x_cpu_rect_copy(frame_buffer, shadow, offset, row_bytes, rows,
                          pitch);
    } else {
        v9x_cpu_rect_copy(shadow, frame_buffer, offset, row_bytes, rows,
                          pitch);
    }
}

/* The screen rectangle a surface rectangle at surface_offset covers: the
 * shadow is laid out as the visible primary, at the frame buffer's pitch. */
static void v9x_shadow_screen_rect(DWORD surface_offset, const LONG *rect,
                                   DWORD bytes_per_pixel,
                                   struct v9x_shadow_rect *screen)
{
    DWORD pitch = v9x_hal->fb.pitch;
    DWORD start = surface_offset + (DWORD)rect[1] * pitch +
                  (DWORD)rect[0] * bytes_per_pixel;

    screen->left = (v9x_s16)((start % pitch) / bytes_per_pixel);
    screen->top = (v9x_s16)(start / pitch);
    screen->right = (v9x_s16)(screen->left + (rect[2] - rect[0]));
    screen->bottom = (v9x_s16)(screen->top + (rect[3] - rect[1]));
}

/* Non-zero when part of a visible rectangle is stale in the shadow: the
 * frame buffer, not the shadow, holds its pixels. */
static int v9x_shadow_rect_is_stale(DWORD surface_offset, const LONG *rect,
                                    DWORD bytes_per_pixel)
{
    const struct v9x_shadow_dirty *stale = &v9x_hal->shadow_stale;
    struct v9x_shadow_rect screen;

    if (stale->pending == V9X_FALSE) {
        return 0;
    }
    v9x_shadow_screen_rect(surface_offset, rect, bytes_per_pixel, &screen);
    return screen.left < stale->rect.right &&
           stale->rect.left < screen.right &&
           screen.top < stale->rect.bottom &&
           stale->rect.top < screen.bottom;
}

/* An engine wrote this visible rectangle and the shadow was not given its
 * pixels: the 16-bit side reads back what GDI touches of it, when it does
 * (v9x_shadow_stale_take). */
static void v9x_shadow_mark_stale(DWORD surface_offset, const LONG *rect,
                                  DWORD bytes_per_pixel)
{
    struct v9x_shadow_rect screen;
    struct v9x_shadow_event *event;

    v9x_shadow_screen_rect(surface_offset, rect, bytes_per_pixel, &screen);
    v9x_shadow_dirty_add_rect(&v9x_hal->shadow_stale, &screen,
                              (v9x_u16)v9x_hal->fb.width,
                              (v9x_u16)v9x_hal->fb.height);

    /* In the shadow's event log, beside the 16-bit side's entries. */
    event = &v9x_hal->shadow_log[v9x_hal->shadow_log_count++ &
                                 (V9X_SHADOW_LOG_EVENTS - 1u)];
    event->kind = V9X_SHADOW_EVENT_STALE;
    event->detail = 0u;
    event->rect = screen;
}

/* Whether a program holding exclusive mode writes GDI's page, the one on
 * screen, at this offset. */
static int v9x_shadow_held_page(DWORD surface_offset)
{
    return v9x_hal != 0 && v9x_hal->shadow_linear != 0ul &&
           (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
           surface_offset < v9x_hal->fb.visible_bytes &&
           !v9x_present_gdi_may_draw() && v9x_present_front == 0ul;
}

/*
 * Such a write goes to the frame buffer alone, and Windows may still draw
 * there: a menu, or the outline of a window being dragged. Marked stale, it
 * is read back where GDI touches it (shadow16.c, v9x_shadow_take_held);
 * unmarked, FS98's dragged view tore the picture into stripes of an old one
 * (docs\issues\2026-12-09-fs98-flip-cursor-trail.md). An engine blit is
 * finished by then only when a cursor is shown (v9x_shadow_blit_settles):
 * without one GDI can read back the frame before.
 *
 * Nothing to do for a rectangle already inside what is stale: the 16-bit
 * side leaves that marked while the screen is held. DirectDraw cuts a blit
 * along a clip region into one call a row, over a hundred a frame in FS98,
 * and each used to take a line of the event log.
 */
static void v9x_shadow_mark_if_held(DWORD surface_offset, const LONG *rect,
                                    DWORD bytes_per_pixel)
{
    const struct v9x_shadow_dirty *stale;
    struct v9x_shadow_rect screen;

    if (!v9x_shadow_held_page(surface_offset)) {
        return;
    }
    stale = &v9x_hal->shadow_stale;
    v9x_shadow_screen_rect(surface_offset, rect, bytes_per_pixel, &screen);
    if (stale->pending != V9X_FALSE && screen.left >= stale->rect.left &&
        screen.top >= stale->rect.top &&
        screen.right <= stale->rect.right &&
        screen.bottom <= stale->rect.bottom) {
        return;
    }
    v9x_shadow_mark_stale(surface_offset, rect, bytes_per_pixel);
}

/* The primary rectangle a Lock handed out, for its Unlock. One at a time:
 * DirectDraw holds the Win16 lock across a lock of the primary, so GDI does
 * not draw in between, and a second lock before the first's Unlock widens
 * the copy to the whole surface rather than losing either. Shared by every
 * process, as all of this DLL's statics are. */
static const V9X_DD_SURFACE_LCL *v9x_shadow_lock_surface;
static DWORD v9x_shadow_lock_offset;
static LONG v9x_shadow_lock_rect[4];

static void v9x_shadow_note_lock(const V9X_DDHAL_LOCKDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface = data->lpDDSurface;
    DWORD offset = v9x_surface_offset(surface);
    int whole = !data->bHasRect;

    if (offset == 0xfffffffful ||
        (v9x_shadow_for(offset) == 0 && !v9x_shadow_held_page(offset) &&
         (!v9x_convert_active() ||
          offset != (v9x_present_gdi_may_draw() ? 0ul : v9x_present_front)))) {
        return;
    }
    if (v9x_shadow_lock_surface != 0) {
        whole = 1;
    }
    v9x_shadow_lock_surface = surface;
    v9x_shadow_lock_offset = offset;
    if (whole) {
        v9x_shadow_lock_rect[0] = 0l;
        v9x_shadow_lock_rect[1] = 0l;
        v9x_shadow_lock_rect[2] = (LONG)surface->lpGbl->wWidth;
        v9x_shadow_lock_rect[3] = (LONG)surface->lpGbl->wHeight;
        return;
    }
    v9x_shadow_lock_rect[0] = data->rArea[0];
    v9x_shadow_lock_rect[1] = data->rArea[1];
    v9x_shadow_lock_rect[2] = data->rArea[2];
    v9x_shadow_lock_rect[3] = data->rArea[3];
}

/* The application has written the frame buffer: its rectangle is stale in
 * the shadow, and the 16-bit side reads back what GDI touches of it, when
 * it does. Reading it back here, a whole screen for a Lock without a
 * rectangle, cost every frame of a windowed program the bus read. */
static void v9x_shadow_note_unlock(const V9X_DD_SURFACE_LCL *surface)
{
    if (v9x_shadow_lock_surface == 0 || surface != v9x_shadow_lock_surface) {
        return;
    }
    v9x_shadow_lock_surface = 0;
    v9x_convert_show(v9x_shadow_lock_offset, v9x_shadow_lock_rect);
    if (surface->lpGbl == 0 || surface->lpGbl->lPitch <= 0l) {
        return;
    }
    v9x_shadow_mark_if_held(v9x_shadow_lock_offset, v9x_shadow_lock_rect,
                            v9x_hal->fb.bits_per_pixel >> 3);
    if (v9x_shadow_for(v9x_shadow_lock_offset) == 0) {
        return;
    }
    v9x_shadow_mark_stale(v9x_shadow_lock_offset, v9x_shadow_lock_rect,
                          v9x_hal->fb.bits_per_pixel >> 3);
}

int v9x_present_draw_record(int submitted)
{
    return v9x_draw_note_should_record(&v9x_present_draw_note, submitted);
}

void v9x_present_trace(DWORD kind, DWORD context, DWORD offset)
{
    DWORD slot;

    if (v9x_hal == 0) {
        return;
    }
    slot = v9x_hal->d3d_diagnostics.present_trace_count %
           (DWORD)V9X_D3D_PRESENT_TRACE;
    v9x_hal->d3d_diagnostics.present_trace_kind[slot] = kind;
    v9x_hal->d3d_diagnostics.present_trace_context[slot] = context;
    v9x_hal->d3d_diagnostics.present_trace_offset[slot] = offset;
    v9x_hal->d3d_diagnostics.present_trace_seq[slot] = v9x_present_seq;
    ++v9x_hal->d3d_diagnostics.present_trace_count;
}

/*
 * The pages the last accepted flips of one process put on screen, newest
 * first, for v9x_present_next_page. Started over for another process and
 * for every new primary chain.
 */
#define V9X_FLIP_HISTORY 8u

static DWORD v9x_flip_history[V9X_FLIP_HISTORY];
static DWORD v9x_flip_history_count;
static DWORD v9x_flip_history_pid;

void v9x_present_history_reset(void)
{
    v9x_flip_history_count = 0ul;
}

static void v9x_flip_history_note(DWORD offset)
{
    DWORD pid = GetCurrentProcessId();
    unsigned int index;

    if (pid != v9x_flip_history_pid) {
        v9x_flip_history_pid = pid;
        v9x_flip_history_count = 0ul;
    }
    for (index = V9X_FLIP_HISTORY - 1u; index > 0u; --index) {
        v9x_flip_history[index] = v9x_flip_history[index - 1u];
    }
    v9x_flip_history[0] = offset;
    if (v9x_flip_history_count < V9X_FLIP_HISTORY) {
        ++v9x_flip_history_count;
    }
}

/*
 * The page the next flip of this process's chain will put on screen, from
 * the order the last flips went round it: a chain of n pages shows them in
 * a fixed cycle, so the next is the one shown n - 1 flips ago. Found only
 * once two whole cycles of distinct pages repeat; 0 before that, or when
 * the flips follow no cycle of 2 to 4 pages.
 */
int v9x_present_next_page(DWORD *offset)
{
    unsigned int period;

    if (offset == 0 || v9x_flip_history_pid != GetCurrentProcessId()) {
        return 0;
    }
    for (period = 2u; period <= 4u; ++period) {
        unsigned int i;
        unsigned int j;
        int cycle = 1;

        if (v9x_flip_history_count < (DWORD)(2u * period)) {
            break;
        }
        for (i = 0u; i < period && cycle; ++i) {
            if (v9x_flip_history[i] != v9x_flip_history[i + period]) {
                cycle = 0;
            }
            for (j = i + 1u; j < period && cycle; ++j) {
                if (v9x_flip_history[i] == v9x_flip_history[j]) {
                    cycle = 0;
                }
            }
        }
        if (cycle) {
            *offset = v9x_flip_history[period - 1u];
            return 1;
        }
    }
    return 0;
}

/* Add a cycle delta to a low/high dword pair in the diagnostics. */
static void v9x_time_add(DWORD *pair, DWORD delta)
{
    pair[0] += delta;
    if (pair[0] < delta) {
        ++pair[1];
    }
}

/*
 * The frame period, as the TSC interval between accepted flips. Anything
 * over this is a pause - a menu, a test changing over, another
 * application - and not a frame; about 1.3 s on the netbook's 1.66 GHz
 * TSC, and inside the low dword's range by construction.
 */
#define V9X_FLIP_INTERVAL_MAX_CYCLES 0x7ffffffful
static DWORD v9x_flip_last_tsc = 0ul;
static DWORD v9x_flip_last_tsc_valid = 0ul;

static void v9x_flip_note_interval(void)
{
    DWORD now;
    DWORD interval;

    if (!V9X_TIME_ENABLED()) {
        return;
    }
    now = v9x_rdtsc_low();
    interval = now - v9x_flip_last_tsc;
    if (v9x_flip_last_tsc_valid && interval <= V9X_FLIP_INTERVAL_MAX_CYCLES) {
        v9x_time_add(v9x_hal->d3d_diagnostics.flip_interval_cycles, interval);
        ++v9x_hal->d3d_diagnostics.flip_interval_count;
        if (interval > v9x_hal->d3d_diagnostics.flip_interval_max) {
            v9x_hal->d3d_diagnostics.flip_interval_max = interval;
        }
    }
    v9x_flip_last_tsc = now;
    v9x_flip_last_tsc_valid = 1ul;
}

static void v9x_flip_note_done(void)
{
    /* Taken on the first poll after arming: the flip waited for nothing.
     * v9x_flip_pending_polls is reset by v9x_flip_arm and incremented once
     * per v9x_flip_done, so 1 is the first poll. */
    if (v9x_hal != 0 && v9x_flip_pending_polls <= 1ul) {
        ++v9x_hal->d3d_diagnostics.flip_done_first_poll;
    }
    v9x_flip_state = V9X_FLIP_IDLE;
    v9x_flip_cursor_settled();
    v9x_scanout_note_flip_done();
    v9x_present_trace(V9X_PRESENT_TRACE_FLIP_DONE, 0xfffffffful,
                      v9x_present_offset);
}

static void v9x_flip_abandon(void)
{
    v9x_flip_state = V9X_FLIP_IDLE;
    v9x_flip_cursor_settled();
    v9x_flip_untracked = 1ul;
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.flip_forced_idle;
    }
}

/* nothing_pending is v9x_vsync_flip_stays_pending's answer inverted: an
 * unsynced flip on a scanout that applies the write at once. */
static void v9x_flip_arm(int nothing_pending)
{
    v9x_flip_pending_polls = 0ul;
    if (nothing_pending) {
        v9x_flip_state = V9X_FLIP_IDLE;
        v9x_flip_cursor_settled();
        return;
    }
    /* No retrace to wait for. The base was written, so this frame is
     * presented as far as the hardware is concerned, but nothing can say
     * when; from here on flips are declined rather than claimed. */
    if (!v9x_scanout_vblank_available()) {
        v9x_flip_abandon();
        return;
    }
    if (v9x_scanout_hw_flip()) {
        v9x_flip_state = V9X_FLIP_WAIT_HW;
        return;
    }
    if (v9x_scanout_writes_in_blank()) {
        /* The write was made in the blank (v9x_flip_body waited for it),
         * so the flip is taken when this blank ends. */
        v9x_flip_state = V9X_FLIP_WAIT_UNBLANK_DONE;
        return;
    }
    if (v9x_in_vblank()) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.flip_armed_in_blank;
        }
        v9x_flip_state = V9X_FLIP_WAIT_UNBLANK;
        return;
    }
    v9x_flip_state = V9X_FLIP_WAIT_BLANK;
}

/* Advance the state from what the CRTC says now; non-zero when the flip has
 * been taken by the scanout. */
static int v9x_flip_done(void)
{
    int blank;

    if (v9x_flip_state == V9X_FLIP_IDLE) {
        return 1;
    }
    /* The scanout went away under a pending flip, or the retrace source is
     * not answering. The wait cannot end, so the flip is abandoned: this
     * answer is "nothing pending", which is now true, and every later Flip
     * is declined so no completion is ever claimed on this source again. */
    if (!v9x_scanout_vblank_available() ||
        ++v9x_flip_pending_polls > V9X_FLIP_PENDING_POLLS_MAX) {
        v9x_flip_abandon();
        return 1;
    }
    if (v9x_flip_state == V9X_FLIP_WAIT_HW) {
        if (v9x_scanout_hw_flip_pending()) {
            return 0;
        }
        v9x_flip_note_done();
        return 1;
    }
    blank = v9x_in_vblank();
    if (v9x_flip_state == V9X_FLIP_WAIT_UNBLANK_DONE) {
        if (blank) {
            return 0;
        }
        v9x_flip_note_done();
        return 1;
    }
    if (v9x_flip_state == V9X_FLIP_WAIT_UNBLANK) {
        if (!blank) {
            v9x_flip_state = V9X_FLIP_WAIT_BLANK;
        }
        return 0;
    }
    if (blank) {
        /*
         * The blank has STARTED, which is where the VGA start address is
         * latched - not where it is safe to draw into the buffer this flip
         * released. The standard page-flip discipline is to change the
         * start address and then wait until the end of the vertical
         * retrace before touching the hidden page, because until then the
         * panel is still fetching it.
         *
         * Completing here is what this path did until 2026-09-19, and it
         * is why VirgeDrawsFlipPending read zero: "pending" cleared at the
         * first blank, which is almost always true by the time the
         * application submits its next batch, so the window that matters
         * was never observed. Hand over to WAIT_UNBLANK_DONE, which
         * completes when this blank ends.
         */
        v9x_flip_state = V9X_FLIP_WAIT_UNBLANK_DONE;
        return 0;
    }
    return 0;
}

/*
 * Polls of v9x_flip_done a draw will spend on a pending flip. A flip
 * completes at the frame tick after its latch, at most one frame (16.7 ms
 * at this timing) after the write; each poll is a few MMIO reads, around
 * a microsecond. 200,000 is over ten frames: enough that a live scanout
 * always answers inside it, small enough that a dead one fails a draw
 * rather than hanging the machine (the intel57 lesson).
 */
#define V9X_FLIP_DRAW_WAIT_POLLS 200000ul

int v9x_flip_pending(void)
{
    return v9x_flip_done() ? 0 : 1;
}

int v9x_flip_wait_done(void)
{
    DWORD polls;
    DWORD started;
    int result = V9X_FLIP_WAIT_TIMEOUT;

    if (v9x_flip_state == V9X_FLIP_IDLE) {
        return V9X_FLIP_WAIT_NONE;
    }
    /* Timed only when a flip is pending: the question is what a draw pays
     * for presentation, and the idle answer costs nothing. */
    started = V9X_TIME_BEGIN();
    for (polls = 0ul; polls < V9X_FLIP_DRAW_WAIT_POLLS; ++polls) {
        if (v9x_flip_done()) {
            result = V9X_FLIP_WAIT_DONE;
            break;
        }
    }
    /* The caller goes ahead and draws all the same. */
    if (result == V9X_FLIP_WAIT_TIMEOUT) {
        v9x_flip_cursor_settled();
    }
    if (V9X_TIME_ENABLED()) {
        v9x_time_add(v9x_hal->d3d_diagnostics.flip_wait_cycles,
                     v9x_rdtsc_low() - started);
        ++v9x_hal->d3d_diagnostics.flip_wait_calls;
    }
    return result;
}

/*
 * Whether this flip skips the blank: the application's DDFLIP_NOVSYNC, as
 * the [Velocity9x] VSync setting overrides it. The 16-bit driver stamps the
 * setting as two bits; both set is a word nobody wrote, and is read as
 * neither so the application keeps the choice.
 */
static v9x_u16 v9x_flip_vsync_state(void)
{
    DWORD caps = v9x_hal->engine.engine_caps;
    int on = (caps & V9X_DD_ENGINE_CAP_VSYNC_ON) != 0ul;
    int off = (caps & V9X_DD_ENGINE_CAP_VSYNC_OFF) != 0ul;

    if (off && !on) {
        return V9X_VSYNC_STATE_OFF;
    }
    if (on && !off) {
        return V9X_VSYNC_STATE_ON;
    }
    return V9X_VSYNC_STATE_APPLICATION;
}

/* The pure half's file count and the shared block's must agree. */
typedef char v9x_frame_grab_files_match[
    V9X_FRAME_GRAB_FILES == V9X_D3D_FRAME_GRAB_FILES ? 1 : -1];

/* One grab to V9XGRAB<index>.BMP: V9X_D3D_IMAGE_* as the frame cover
 * records it. Rows are written bottom-up, as a positive-height BMP is. The
 * row buffer is allocated per grab: a static one put 6 KB into V9XHAL.DLL's
 * file and the SiS floppy's first disk over its 1.44 MB. */
static DWORD v9x_frame_grab_write(const struct v9x_frame_grab_plan *plan,
                                  DWORD index)
{
    char path[] = V9X_DIAG_GRAB_BMP;
    BYTE header[V9X_FRAME_GRAB_BMP_HEADER_BYTES];
    const BYTE *base = (const BYTE *)(v9x_hal->fb.linear_base + plan->offset);
    BYTE *line;
    HANDLE file;
    DWORD written = 0ul;
    DWORD status = V9X_D3D_IMAGE_WRITTEN;
    DWORD y;

    line = (BYTE *)LocalAlloc(LMEM_FIXED, plan->row_bytes);
    if (line == 0) {
        return V9X_D3D_IMAGE_OPEN_FAILED;
    }
    path[sizeof(path) - 6u] = (char)('0' + index);
    file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE || file == 0) {
        LocalFree(line);
        return V9X_D3D_IMAGE_OPEN_FAILED;
    }
    v9x_frame_grab_bmp_header(plan, header);
    if (!WriteFile(file, header, sizeof(header), &written, 0) ||
        written != sizeof(header)) {
        status = V9X_D3D_IMAGE_WRITE_FAILED;
    }
    for (y = plan->height; y != 0ul && status == V9X_D3D_IMAGE_WRITTEN;
         --y) {
        v9x_frame_grab_row(plan, base + (y - 1ul) * plan->pitch, line);
        if (!WriteFile(file, line, plan->row_bytes, &written, 0) ||
            written != plan->row_bytes) {
            status = V9X_D3D_IMAGE_WRITE_FAILED;
        }
    }
    if (!CloseHandle(file)) {
        status = V9X_D3D_IMAGE_WRITE_FAILED;
    }
    LocalFree(line);
    return status;
}

/*
 * GDI's cursor into the page this flip puts on screen
 * (velocity9x\flip_cursor.h, docs\plans\pointer-over-flipped-games.md).
 * Without a hardware cursor the DIB Engine draws the cursor into GDI's
 * buffer only, so a full-screen program that flips its own pages and keeps
 * the Windows cursor never shows it: Age of Mythology on the 9500 GT, in
 * none of six grabbed frames (docs\issues\2026-12-01-g96-aom-pointer-
 * missing.md). Only while a process holds exclusive mode and has not
 * flipped back to GDI's surface, and only once the page is drawn: the
 * caller has drained the engine.
 *
 * The pixels under it are kept (flip_cursor_under) and put back when the
 * page has left the screen: once the next flip is done, before the page is
 * drawn into, and at FlipToGDISurface. Until 2026-12-09 nothing was put back, on
 * the reasoning that a program that flips redraws its whole page. FS98
 * does not redraw its cockpit under the pointer, and on M-P2BQPT's HD 7570
 * every arrow drawn into it stayed, a trail wherever the pointer went
 * (docs\issues\2026-12-09-fs98-flip-cursor-trail.md). The restore is a CPU
 * write into the page that has left the screen, made where the flip is found
 * done, which every draw into that page waits for; engines
 * that queue theirs get it later (v9x_flip_cursor_before_show).
 *
 * Drawn from the shared block itself, not a copy: the structure is 4,372
 * bytes, over this DLL's stack-frame limit, and a static copy would be as
 * big in every process. Skipped while the 16-bit side is writing it (an odd
 * serial). A mouse move that lands during the draw can leave this one
 * frame's cursor part at the old position; the next flip draws it whole.
 */
/*
 * What the cursors drawn into flipped pages cover is held while those pages
 * are on screen, in the shared block (V9X_DD_SHARED.flip_cursor_under): the
 * 16-bit side puts it back first when GDI's pointer moves in such a page
 * meanwhile. Two pages, as the monitor is sent the page before until a flip
 * is done; flip_cursor_newest is the one last drawn. Only the process
 * holding exclusive mode flips.
 */

/* A queued flip's page has its cursor owed until the card has drawn it
 * (v9x_flip_cursor_before_show). */
static int v9x_flip_cursor_owed = 0;
static DWORD v9x_flip_cursor_owed_offset = 0ul;

static int v9x_flip_cursor_is_kept(void)
{
    const volatile struct v9x_flip_cursor_under *kept;

    if (v9x_hal == 0) {
        return 0;
    }
    kept = v9x_hal->flip_cursor_under;
    return kept[0].saved != 0ul || kept[1].saved != 0ul;
}

/* Forget them without writing: the pages are gone or no longer the
 * program's. */
static void v9x_flip_cursor_drop(void)
{
    v9x_flip_cursor_owed = 0;
    if (v9x_hal != 0) {
        v9x_hal->flip_cursor_draws = 0ul;
        v9x_hal->flip_cursor_under[0].saved = 0ul;
        v9x_hal->flip_cursor_under[1].saved = 0ul;
    }
}

/*
 * The page the last flip took off the screen has left it, or is about to be
 * read or written regardless: take its cursor out. Everything that draws
 * into that page waits for the flip first (v9x_blt_flip_guard,
 * v9x_lock_flip_guard, v9x_d3d_flip_guard and the engines that wait for
 * themselves), and the wait ends in here, so this write always comes before
 * the program's. A mode change since leaves the geometry different, and
 * nothing is written.
 */
static void v9x_flip_cursor_settled(void)
{
    if (!v9x_flip_cursor_is_kept()) {
        return;
    }
    if (v9x_hal->fb.linear_base == 0ul) {
        v9x_flip_cursor_drop();
        return;
    }
    if (v9x_flip_cursor_settle(
            v9x_hal->flip_cursor_under, v9x_hal->flip_cursor_newest,
            (v9x_u8 *)v9x_hal->fb.linear_base, v9x_hal->fb.pitch,
            v9x_hal->fb.bits_per_pixel / 8ul, v9x_hal->fb.width,
            v9x_hal->fb.height) != 0ul) {
        /* In memory before an engine is told to draw over it. */
        v9x_wc_drain();
    }
}

/* Both pages' cursors out: no page of the program's stays on screen. */
static void v9x_flip_cursor_put_back(void)
{
    v9x_flip_cursor_owed = 0;
    if (v9x_hal == 0) {
        return;
    }
    v9x_hal->flip_cursor_draws = 0ul;
    v9x_flip_cursor_settled();
    v9x_hal->flip_cursor_newest ^= 1ul;
    v9x_flip_cursor_settled();
}

static void v9x_flip_cursor_into(DWORD offset)
{
    const struct v9x_flip_cursor *cursor;

    /* The page going off screen keeps its cursor until the flip is done,
     * whether or not this one gets one: where the scanout takes the address
     * at the next blank, the monitor is sent that page until then. Put back
     * here, as it was, Settlers IV's pointer was gone for the rest of every
     * such refresh (M-VEYK4N, 2026-12-30). */
    if (v9x_hal != 0 && v9x_hal->fb.linear_base != 0ul) {
        v9x_flip_cursor_retire(
            v9x_hal->flip_cursor_under, &v9x_hal->flip_cursor_newest,
            (v9x_u8 *)v9x_hal->fb.linear_base, offset, v9x_hal->fb.pitch,
            v9x_hal->fb.bits_per_pixel / 8ul, v9x_hal->fb.width,
            v9x_hal->fb.height);
    }
    if (v9x_hal == 0 || !v9x_present_exclusive || v9x_present_gdi_flipped ||
        v9x_hal->fb.linear_base == 0ul) {
        return;
    }
    cursor = &v9x_hal->flip_cursor;
    if ((*(const volatile v9x_u32 *)&cursor->serial & 1ul) != 0ul ||
        cursor->shown == 0u) {
        return;
    }
    /*
     * GDI's page, at offset 0, has the DIB Engine's own cursor too, which it
     * puts back on every move. Behind the screen shadow the 16-bit side
     * takes this one out first (v9x_shadow_lift_hal, shadow16.c), or it
     * would take it for the program's picture. Without a shadow the DIB
     * Engine works in the page itself and knows nothing of this one, so
     * there nothing is kept: a restore of ours put back pixels from under
     * its save, and V9XCURSQ's still flip case found three arrows in that
     * page (M-P2BQPT, 2026-12-09).
     */
    if (offset == 0ul &&
        (v9x_hal->shadow_linear == 0ul || v9x_convert_active())) {
        (void)v9x_flip_cursor_draw(cursor,
                                   (v9x_u8 *)v9x_hal->fb.linear_base,
                                   v9x_hal->fb.pitch,
                                   v9x_hal->fb.bits_per_pixel / 8ul,
                                   v9x_hal->fb.width, v9x_hal->fb.height);
        return;
    }
    v9x_hal->flip_cursor_under[v9x_hal->flip_cursor_newest].offset = offset;
    (void)v9x_flip_cursor_draw_saving(
        cursor, &v9x_hal->flip_cursor_under[v9x_hal->flip_cursor_newest],
        (v9x_u8 *)(v9x_hal->fb.linear_base + offset), v9x_hal->fb.pitch,
        v9x_hal->fb.bits_per_pixel / 8ul, v9x_hal->fb.width,
        v9x_hal->fb.height);
}

/*
 * A queued flip's page is drawn, and its address is about to be given to the
 * display (eg_scanout.c): the one moment its cursor can go in, after the
 * card's last pixel and before the monitor's first. At the Flip call itself
 * the card may still be drawing, which is why the queued cards had no pointer
 * there at all (docs\issues\2026-12-30-pointer-over-flipped-pages-square-and-
 * missing.md). The pixels under it are read from the page, so the caller has
 * made the card's writes visible to the CPU.
 */
void v9x_flip_cursor_before_show(void)
{
    if (!v9x_flip_cursor_owed) {
        return;
    }
    v9x_flip_cursor_owed = 0;
    v9x_flip_cursor_into(v9x_flip_cursor_owed_offset);
    v9x_wc_drain();
}

/*
 * The frame grab (frame_grab.h), at an accepted flip: when this is the
 * interval-th flip since the last, the buffer just made the front is
 * written whole. The engine is drained first, so an engine that queues its
 * flip behind the drawing has finished the frame before it is read. The
 * grab stalls this one flip for the length of the read; that is the price
 * of seeing the frame, and only an armed grab pays it.
 */
static void v9x_frame_grab_flip(DWORD offset)
{
    V9X_D3D_DIAGNOSTICS *d = &v9x_hal->d3d_diagnostics;
    struct v9x_frame_grab_plan plan;
    const V9X_DDPIXELFORMAT *pf = &v9x_hal->info.vmiData.ddpfDisplay;
    DWORD index = d->frame_grab_written;
    DWORD status;

    if (d->frame_grab_remaining == 0ul ||
        index >= (DWORD)V9X_D3D_FRAME_GRAB_FILES) {
        return;
    }
    if (v9x_frame_grab_due(&d->frame_grab_countdown, d->frame_grab_interval,
                           d->frame_grab_remaining) != V9X_TRUE) {
        return;
    }
    --d->frame_grab_remaining;
    ++d->frame_grab_written;
    d->frame_grab_sequence[index] = v9x_present_seq;
    d->frame_grab_offset[index] = offset;
    /* Haswell's vsync-off present: the copy target is what the display
     * was given. */
    offset = v9x_hsw_scanout_grab_offset(offset);
    if (v9x_frame_grab_plan(offset, v9x_hal->fb.width, v9x_hal->fb.height,
                            v9x_hal->fb.pitch, v9x_hal->fb.bits_per_pixel,
                            v9x_hal->fb.vram_bytes, pf->dwRBitMask,
                            pf->dwGBitMask, pf->dwBBitMask, &plan) !=
        V9X_TRUE) {
        d->frame_grab_status = V9X_D3D_IMAGE_FORMAT;
        return;
    }
    if (v9x_render_drain(1) != V9X_RENDER_DRAIN_DONE) {
        d->frame_grab_status = V9X_D3D_IMAGE_WRITE_FAILED;
        return;
    }
    /* A Haswell page presented from its tiled shadow: its rows brought up,
     * so the grab is the frame the display was given. */
    v9x_d3d_hsw_shadow_present(offset);
    status = v9x_frame_grab_write(&plan, index);
    d->frame_grab_status = status;
    v9x_d3d_frame_grab_depth(index);
}

/* DirectDraw owns the Win16 mutex here. Draw at most one pose per
 * application flip, never a playback loop. Two temporary scanout pages
 * keep both the game's pixels and the page being scanned out untouched.
 * The DD heap belongs to the current mode and DirectDraw object. */
static struct {
    DWORD pid;
    DWORD dd;
    DWORD block;
    DWORD page[2];
    DWORD start;
    unsigned int next;
    int ready;
    int finished;
    int scanning;
} v9x_logo;

static void v9x_logo_forget(void)
{
    v9x_logo.dd = 0ul;
    v9x_logo.block = 0ul;
    v9x_logo.scanning = 0;
    v9x_logo.ready = 0;
    v9x_logo.next = 0u;
    v9x_logo.finished = 1;
}

/* Only after a subsequent game flip has latched or GDI has reclaimed
 * the display. Never return another process's heap block. */
static void v9x_logo_release(DWORD dd)
{
    if (v9x_logo.block != 0ul && v9x_logo.dd == dd &&
        v9x_logo.pid == GetCurrentProcessId() &&
        v9x_render_drain(1) == V9X_RENDER_DRAIN_DONE) {
        v9x_d3d_place_raw_free(dd, v9x_logo.block);
        v9x_logo_forget();
    }
}

/* A base write back to GDI may latch only at the next retrace. The old
 * page cannot be returned to the heap until the display has let go. */
static void v9x_logo_return_to_gdi(DWORD dd)
{
    if (v9x_logo.block == 0ul) {
        return;
    }
    v9x_logo.finished = 1;
    v9x_flip_arm(0);
    if (v9x_flip_wait_done() != V9X_FLIP_WAIT_TIMEOUT && !v9x_flip_untracked) {
        v9x_logo.scanning = 0;
        v9x_logo_release(dd);
    }
}

/* The second page is aligned separately for display-start registers.
 * Keep the heap request rectangular even for pitches that do not divide
 * 4096. Validate all arithmetic before asking DirectDraw for space. */
#define V9X_LOGO_ALIGN 4096ul
static int v9x_logo_allocate(DWORD dd)
{
    DWORD pitch = v9x_hal->fb.pitch;
    DWORD height = v9x_hal->fb.height;
    DWORD stride, rows;

    if (pitch == 0ul || pitch > 0xfffful || height == 0ul ||
        height > 0xfffful || height > (0x7ffffffful - 0x40000ul) / pitch) {
        return 0;
    }
    stride = (height * pitch + V9X_LOGO_ALIGN - 1ul) & ~(V9X_LOGO_ALIGN - 1ul);
    rows = height + (stride + pitch - 1ul) / pitch;
    if (rows > v9x_hal->fb.vram_bytes / pitch ||
        !v9x_d3d_place_raw(dd, pitch, rows, V9X_LOGO_ALIGN,
                           &v9x_logo.block, &v9x_logo.page[0])) {
        return 0;
    }
    v9x_logo.page[1] = v9x_logo.page[0] + stride;
    v9x_logo.dd = dd;
    v9x_logo.start = GetTickCount();
    return 1;
}

/* Called after the previous flip has completed and before testing for a
 * narrow blanking window. On WASSTILLDRAWING, reuse the prepared page. */
static int v9x_logo_prepare(V9X_DDHAL_FLIPDATA *data, DWORD *offset)
{
    DWORD format, pid, elapsed;

    if (v9x_flip_untracked) {
        return 0;
    }
    if (v9x_logo.finished && v9x_logo.block != 0ul && !v9x_logo.scanning) {
        v9x_logo_release(data->lpDD);
    }
    if (!v9x_present_exclusive || v9x_present_gdi_flipped ||
        (data->dwFlags & V9X_DDFLIP_DONOTWAIT) != 0ul) {
        return 0;
    }
    format = v9x_d3d_logo_format(data->lpSurfTarg);
    if (format == 0ul) {
        return 0;
    }
    pid = GetCurrentProcessId();
    if (v9x_logo.block == 0ul) {
        if (pid == v9x_logo.pid || !v9x_scanout_vblank_available()) {
            return 0;
        }
        v9x_logo.pid = pid;
        if (!v9x_logo_allocate(data->lpDD)) {
            return 0;
        }
        v9x_logo.finished = 0;
    }
    if (v9x_logo.finished || v9x_logo.dd != data->lpDD || v9x_logo.pid != pid) {
        return 0;
    }
    elapsed = GetTickCount() - v9x_logo.start;
    if (elapsed >= V9X_STARTUP_LOGO_MS) {
        v9x_logo.finished = 1;
        return 0;
    }
    if (!v9x_logo.ready) {
        if (!v9x_d3d_logo_draw(v9x_logo.page[v9x_logo.next], format, elapsed) ||
            v9x_render_drain(1) != V9X_RENDER_DRAIN_DONE) {
            v9x_logo.finished = 1;
            return 0;
        }
        v9x_logo.ready = 1;
    }
    *offset = v9x_logo.page[v9x_logo.next];
    return 1;
}

/*
 * Whether the RTX 3080's engine can show the page at offset itself, behind
 * its drawing. Not when the CPU has something to do to the pixels first: a
 * cursor to draw or to take out, a page to write to a file, or GDI's page
 * being the one shown.
 */
static int v9x_engine_shows(DWORD offset)
{
    return v9x_convert_active() && !v9x_can_set_display_start() &&
           v9x_present_exclusive && !v9x_present_gdi_flipped &&
           !v9x_flip_cursor_is_kept() &&
           v9x_hal->flip_cursor.shown == 0u &&
           v9x_hal->d3d_diagnostics.frame_grab_remaining == 0ul &&
           v9x_d3d_ga102_can_show(offset);
}

static DWORD v9x_flip_body(V9X_DDHAL_FLIPDATA *data)
{
    DWORD offset = v9x_surface_offset(data->lpSurfTarg);
    DWORD game_offset = offset;
    int logo;
    v9x_u16 application_novsync =
        (data->dwFlags & V9X_DDFLIP_NOVSYNC) != 0ul ? V9X_TRUE : V9X_FALSE;
    v9x_u16 novsync;
    v9x_u16 held;
    /* An engine that queues the flip in its command stream, behind the
     * frame's drawing, needs no wait for that drawing here: the CPU goes
     * on to the next frame while the GPU finishes this one
     * (docs\plans\d3d-core-throughput.md). Every other engine drains as
     * before. */
    int queued = v9x_scanout_flip_queued();
    int engine_shows = v9x_engine_shows(offset);

    queued = queued || engine_shows;
    if (offset == 0xfffffffful) {
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* The retrace source failed under an earlier flip. Decline, so
     * DirectDraw presents by its own copy: slower and untimed, but not a
     * claim of a completed flip nobody can verify. Cleared by a mode
     * change, which brings a new scanout to resolve. */
    if (v9x_flip_untracked != 0ul) {
        data->ddRVal = V9X_DD_OK;
        ++v9x_hal->d3d_diagnostics.flip_declined;
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (!queued && v9x_engine_status_validated() &&
        !v9x_wait_idle((data->dwFlags & V9X_DDFLIP_DONOTWAIT) == 0ul)) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /*
     * A strict settle used to run here - 8,192 confirmation reads at every
     * flip, against the ordinary settle's 32 - to find out whether the
     * ViRGE's idle bit lies at the moment that decides what the panel is
     * shown. It does not: VirgeFlipIdleFalse read 0 across 256 flips while
     * VirgeIdleFalseSettle read 45 in the same pass, so the lies are real
     * and all of them happen at mid-frame settles. The check answered its
     * question and is gone; two million register reads a pass for something
     * that never fires is not a default worth carrying.
     * docs\decisions6-09-19-five-mechanisms-narrowed.md
     */
    /* And the frame about to be shown has to be DRAWN: rendering the GPU
     * has not finished is the one thing the flip must not present. */
    if (!queued &&
        v9x_render_drain(
            (data->dwFlags & V9X_DDFLIP_DONOTWAIT) == 0ul) !=
        V9X_RENDER_DRAIN_DONE) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* The previous flip has to have been taken by the scanout before this
     * one is issued, or two start addresses race for one latch and the
     * application's frame ordering is lost. DDRAW retries on this answer
     * unless the application said DONOTWAIT, in which case it is the
     * application's answer too. */
    if (!v9x_flip_done()) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        ++v9x_hal->d3d_diagnostics.flip_still_drawing;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (data->lpSurfCurr != 0 &&
        (data->lpSurfCurr->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        /* Decline rather than report a flip that did not happen. A family
         * with no display-start control cannot move the scanout, and claiming
         * success would leave the caller believing a frame was presented. */
        if (!v9x_can_set_display_start()) {
            data->ddRVal = V9X_DD_OK;
            /* A converted mode shows the frame by converting it, at once
             * and unsynchronised: nothing is pending afterwards. */
            if (v9x_convert_active()) {
                v9x_flip_cursor_into(offset);
                v9x_flip_cursor_settled();
                ++v9x_present_seq;
                v9x_flip_note_interval();
                v9x_frame_grab_flip(offset);
                v9x_present_offset = offset;
                v9x_present_front = offset;
                v9x_present_gdi_flipped = 0;
                v9x_present_publish_hold();
                v9x_draw_note_flip(&v9x_present_draw_note);
                if (!engine_shows || !v9x_d3d_ga102_show(offset, offset)) {
                    if (engine_shows) {
                        (void)v9x_wait_idle(1);
                    }
                    v9x_convert_show_page();
                }
                ++v9x_hal->d3d_diagnostics.flip_handled;
                return V9X_DDHAL_DRIVER_HANDLED;
            }
            /* VMware's SVGA3D shows the frame by copying it to the page the
             * host displays: declined, DirectDraw exchanges the buffers'
             * addresses and copies nothing, so every other frame was never
             * seen (docs\issues\2026-12-15-declined-flips-show-every-other-
             * frame.md). */
            v9x_d3d_cpu_access(
                (const V9X_DD_SURFACE_LCL *)data->lpSurfTarg);
            if (v9x_svga_present(offset)) {
                ++v9x_hal->d3d_diagnostics.flip_handled;
                return V9X_DDHAL_DRIVER_HANDLED;
            }
            ++v9x_hal->d3d_diagnostics.flip_declined;
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        logo = v9x_logo_prepare(data, &offset);
        /*
         * Hardware that applies the base at once must be written in the
         * blank, or the beam finishes this frame from the new buffer - the
         * lower-half tearing intel65 shows. Not in the blank yet: still
         * drawing, and DirectDraw asks again.
         *
         * Two exits before the wait. NOVSYNC is the application, or the
         * VSync setting, declining synchronisation, and honouring it means
         * writing now and tearing, not waiting on its behalf. And a scanout
         * the vblank source cannot
         * see would make this wait the intel63 hang in a new place - no flip
         * is armed here, so the pending path's recovery never runs - so it is
         * asked first, and an unresolvable scanout declines to DirectDraw's
         * copy exactly as set_display_start would have.
         */
        novsync = v9x_vsync_flip_novsync(v9x_flip_vsync_state(),
                                         application_novsync);
        if (v9x_scanout_writes_in_blank() && novsync == V9X_FALSE) {
            if (!v9x_scanout_vblank_available()) {
                data->ddRVal = V9X_DD_OK;
                ++v9x_hal->d3d_diagnostics.flip_declined;
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            if (!v9x_scanout_flip_window_open()) {
                data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
                ++v9x_hal->d3d_diagnostics.flip_window_closed;
                return V9X_DDHAL_DRIVER_HANDLED;
            }
        }
        /* Same reasoning one step further in: an offset the display-start
         * registers cannot express is declined rather than rounded, which at
         * 24 bpp would shift every pixel of the frame. */
        /* Unsynced, the base is written now on every scanout: a flip the
         * hardware queues to the retrace (Intel's MI_DISPLAY_FLIP) would
         * hold the next Flip for a frame, and the netbook measured exactly
         * that, 324 ms for 20 flips under Always off
         * (docs\decisions\2026-10-04-vsync-setting.md). The new front
         * buffer's CPU writes out of the write-combining buffers first: a
         * plane-base flip is an MMIO write with no ring TAIL behind it.
         * GDI's cursor goes into it first, while it is still off screen;
         * an engine that queues its flips may still be drawing it, so not
         * there. */
        if (logo) {
            v9x_flip_cursor_put_back();
        } else if (!queued) {
            v9x_flip_cursor_into(offset);
        } else if (v9x_eg_flip_queues()) {
            /* These hand the page over themselves, once it is drawn. */
            v9x_flip_cursor_owed_offset = offset;
            v9x_flip_cursor_owed = 1;
        }
        v9x_hal->flip_cursor_draws =
            !logo && (!queued || v9x_eg_flip_queues()) ? 1ul : 0ul;
        v9x_wc_drain();
        /* The DirectDraw object a scanout may take a block from for an
         * unsynced flip (Haswell's copy target, hsw_scanout.c). */
        v9x_scanout_note_dd(data->lpDD);
        if (logo && !(novsync != V9X_FALSE ? v9x_set_display_start_now(offset)
                                           : v9x_set_display_start(offset))) {
            /* A card can address the game's low pages but refuse the
             * temporary one. Fall through to the game's normal flip. */
            v9x_logo.finished = 1;
            logo = 0;
            offset = game_offset;
        }
        if (!logo && !(novsync != V9X_FALSE ? v9x_set_display_start_now(offset)
                                            : v9x_set_display_start(offset))) {
            v9x_flip_cursor_owed = 0;
            v9x_hal->flip_cursor_draws = 0ul;
            v9x_flip_cursor_settled();
            data->ddRVal = V9X_DD_OK;
            ++v9x_hal->d3d_diagnostics.flip_declined;
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if (logo) {
            v9x_logo.next ^= 1u;
            v9x_logo.ready = 0;
        } else if (v9x_logo.block != 0ul) {
            v9x_logo.finished = 1;
        }
        /* Accepted: the sequence advances here, so every draw recorded
         * after this carries the number of the flip it follows. */
        ++v9x_present_seq;
        v9x_flip_note_interval();
        /* The coverage sample taken inside v9x_set_display_start belongs to
         * THIS flip, which only now exists. */
        v9x_scanout_note_flip_sequence(v9x_present_seq);
        v9x_frame_grab_flip(offset);
        v9x_present_retiring = v9x_logo.scanning ? v9x_present_offset :
                               v9x_surface_offset(data->lpSurfCurr);
        v9x_logo.scanning = logo;
        v9x_present_offset = offset;
        v9x_present_front = offset;
        /* The application's own buffer is on screen again, not GDI's. */
        v9x_present_gdi_flipped = 0;
        v9x_present_publish_hold();
        v9x_draw_note_flip(&v9x_present_draw_note);
        v9x_present_trace(V9X_PRESENT_TRACE_FLIP_ACCEPTED, 0xfffffffful,
                          offset);
        if (!logo) {
            v9x_flip_history_note(offset);
        }
        /* Counted at acceptance, not per attempt: a flip refused for its
         * window is retried, and would be counted once per retry. */
        if (novsync != application_novsync) {
            ++v9x_hal->d3d_diagnostics.flip_vsync_overridden;
        }
        /* Unsynced on a scanout that takes the base only at the blank, the
         * old buffer is still on the panel until then: the flip is pending
         * as a synced one is, so no clear lands in it while it is scanned
         * (docs\issues\2026-11-01-gma950-3dmark2001se-flicker-refused-
         * vertices.md). Elsewhere an unsynced flip leaves nothing pending. */
        held = v9x_vsync_flip_stays_pending(
            novsync,
            v9x_scanout_unsynced_base_latches() ? V9X_TRUE : V9X_FALSE);
        if (novsync != V9X_FALSE && held != V9X_FALSE) {
            ++v9x_hal->d3d_diagnostics.flip_unsynced_held;
        }
        v9x_flip_arm(held == V9X_FALSE);
    }
    data->ddRVal = V9X_DD_OK;
    ++v9x_hal->d3d_diagnostics.flip_handled;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* DDERR_INVALIDPIXELFORMAT, MAKE_DDHRESULT(145) (ddraw.h). */
#define V9X_DDERR_INVALIDPIXELFORMAT 0x88760091ul

static void v9x_texfmt_of(const V9X_DDPIXELFORMAT *format,
                          struct v9x_texfmt *out)
{
    out->flags = format->dwFlags;
    out->bits = format->dwRGBBitCount;
    out->red = format->dwRBitMask;
    out->green = format->dwGBitMask;
    out->blue = format->dwBBitMask;
    out->alpha = format->dwRGBAlphaBitMask;
}

/*
 * A video-memory texture in a 32-bit RGB layout the 3D engine did not
 * publish (texfmt.h). Such a texture was created, given a handle and
 * drawn black on five engines (V9XD32 T22); refused here, the creation
 * fails as it would for any format the driver did not list.
 */
static int v9x_texture_layout_unpublished(const V9X_DDSURFACEDESC *desc)
{
    struct v9x_texfmt want;
    struct v9x_texfmt published[5];
    DWORD count;
    DWORD index;

    if (v9x_hal == 0 || desc == 0 ||
        (desc->ddsCaps.dwCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (desc->ddsCaps.dwCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        (desc->dwFlags & V9X_DDSD_PIXELFORMAT) == 0ul) {
        return 0;
    }
    count = v9x_hal->d3d_global.dwNumTextureFormats;
    if (count > sizeof(published) / sizeof(published[0])) {
        count = sizeof(published) / sizeof(published[0]);
    }
    for (index = 0ul; index < count; ++index) {
        v9x_texfmt_of(&v9x_hal->texture_formats[index].ddpfPixelFormat,
                      &published[index]);
    }
    v9x_texfmt_of(&desc->ddpfPixelFormat, &want);
    return v9x_texfmt_unpublished_32(&want, published, count) != 0ul;
}

/*
 * A video-memory depth surface with a stencil the engine has no stencil
 * for. Under a forced DDI 6 DirectDraw let V9XD32's T24 make a D24S8
 * surface on the HD 4000, and the context then refused it, so Direct3D's
 * CreateDevice failed with E_FAIL (M-P2BQPT, 2026-11-30,
 * docs\decisions\2026-11-30-hd4000-m-p2bqpt-first-run.md). Refused here,
 * the creation fails, as the default and DDI 5 paths already make it.
 * Only stencil formats are judged: a plain depth format keeps the
 * acceptance it had.
 */
static int v9x_depth_stencil_refused(const V9X_DDSURFACEDESC *desc)
{
    if (desc == 0 ||
        (desc->ddsCaps.dwCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        (desc->ddsCaps.dwCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        (desc->dwFlags & V9X_DDSD_PIXELFORMAT) == 0ul ||
        (desc->ddpfPixelFormat.dwFlags & V9X_DDPF_STENCILBUFFER) == 0ul) {
        return 0;
    }
    return v9x_d3d_depth_format_bytes(&desc->ddpfPixelFormat) == 0ul;
}

DWORD __stdcall V9xHalCanCreateSurface(
    V9X_DDHAL_CANCREATESURFACEDATA *data)
{
    const V9X_DDSURFACEDESC *desc = data != 0
        ? (const V9X_DDSURFACEDESC *)data->lpDDSurfaceDesc : 0;
    DWORD caps = desc != 0 ? desc->ddsCaps.dwCaps : 0ul;
    DWORD result = V9X_DD_OK;

    v9x_trace_enter(V9X_TRACE_CANCREATESURFACE, caps);
    if (v9x_texture_layout_unpublished(desc) ||
        v9x_depth_stencil_refused(desc)) {
        result = V9X_DDERR_INVALIDPIXELFORMAT;
    }
    if (result == V9X_DD_OK && data != 0) {
        result = v9x_overlay_can_create(caps, data->bIsDifferentPixelFormat);
    }
    if (data != 0) {
        data->ddRVal = result;
    }
    v9x_trace_exit(V9X_TRACE_CANCREATESURFACE, result);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Flip-chain back buffers at the display's pitch, in blocks that hold it.
 *
 * A back buffer must share the primary's pitch - it is scanned out after a
 * flip - and DirectDraw gives it lDisplayPitch, but sizes its heap block from
 * the packed row. That is the same thing for every mode but one: at
 * 1024x576x16 on Gen3 the display pitch is 2112 (v9x_mode_pitch_unaliased)
 * and the packed row 2048, and the netbook's flip chain came back at
 * 0x000000, 0x129000 and 0x249000 - the second buffer's last 17 rows were the
 * third buffer's first, and 3DMark99 showed bars at the top and bottom of
 * every frame (2026-09-25). The Windows 98 DDK's S3 driver asks for the block
 * itself with DDHAL_PLEASEALLOC_BLOCKSIZE (S3_DD32.C:3211-3222); this does
 * the same, for a back buffer only, and only when the pitches differ, so a
 * packed-pitch mode allocates exactly as before. DirectDraw still owns and
 * frees the block.
 *
 * On Sandy Bridge to Haswell the block is also whole 4 KiB pages, and the
 * heap starts on one (dd16.c), so that every buffer of a chain does. At
 * 800x600x16 the second one started 600h into a page: Ivy Bridge then shows
 * it through PRI_LINOFF, changed at each flip, and the render engine draws
 * it in its own rows while the first is drawn in a tiled copy
 * (v9x_d3d_hsw_shadow_target). Two HD 4000s strobe there with vsync on, and
 * not at 640x480, whose buffers are whole pages; which of the two does it
 * is not known (docs\issues\2026-12-31-github-102-x230-hd4000-dx9.md).
 */
static void v9x_request_back_buffer_blocks(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    V9X_DDSURFACEDESC *desc = (V9X_DDSURFACEDESC *)data->lpDDSurfaceDesc;
    DWORD pitch;
    DWORD align;
    DWORD index;

    if (v9x_hal == 0 || list == 0 || v9x_hal->info.vmiData.lDisplayPitch <= 0l) {
        return;
    }
    pitch = (DWORD)v9x_hal->info.vmiData.lDisplayPitch;
    /*
     * DirectDraw rounds the packed row up to dwOffscreenAlign, so that, not
     * the packed row, is the pitch it would give. On NV50 the alignment is
     * 256 (eng_nv50.c), and a 640x480x8 chain's back buffer came back at
     * 768 against the primary's 640: SpongeBob's frames, five striped
     * copies across the screen (V9XDDP /pal8, M-KCC008, 2026-12-02;
     * docs\issues\2026-12-01-g96-spongebob-768-pitch.md). A power of two,
     * 8 unless an engine asked for more (DriverInit).
     */
    align = v9x_hal->info.vmiData.dwOffscreenAlign;
    if (align < 8ul || (align & (align - 1ul)) != 0ul) {
        align = 8ul;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD packed;
        DWORD rows;

        /*
         * Every buffer of the chain but the primary, not only the one marked
         * BACKBUFFER: in a triple-buffered chain only the first back buffer
         * carries that bit and the third carries FLIP alone. Testing
         * BACKBUFFER left the third sized by the packed row, and the Z buffer
         * DirectDraw allocated next landed on its last rows - 64 of them at
         * a 2304 pitch (0x3A8000 inside 0x288000-0x3CC000), the band of depth
         * data 3DMark99 showed at the bottom of the frame (2026-09-25).
         */
        if (surface == 0 || surface->lpGbl == 0 ||
            (surface->ddsCaps &
             (V9X_DDSCAPS_BACKBUFFER | V9X_DDSCAPS_FLIP)) == 0ul ||
            (surface->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                                 V9X_DDSCAPS_SYSTEMMEMORY)) != 0ul ||
            (DWORD)surface->lpGbl->wWidth != v9x_hal->fb.width ||
            (DWORD)surface->lpGbl->wHeight != v9x_hal->fb.height ||
            (v9x_hal->fb.bits_per_pixel / 8ul) == 0ul) {
            continue;
        }
        packed = ((DWORD)surface->lpGbl->wWidth *
                  (v9x_hal->fb.bits_per_pixel / 8ul) + align - 1ul) &
                 ~(align - 1ul);
        rows = (DWORD)surface->lpGbl->wHeight;
        if (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
            rows = v9x_surface_page_rows(pitch, rows);
        }
        if (packed == pitch && rows == (DWORD)surface->lpGbl->wHeight) {
            continue;
        }
        surface->lpGbl->lPitch = (LONG)pitch;
        surface->lpGbl->fpVidMem = V9X_DDHAL_PLEASEALLOC_BLOCKSIZE;
        surface->lpGbl->dwBlockSizeX = pitch;
        surface->lpGbl->dwBlockSizeY = rows;
        if (desc != 0) {
            desc->lPitch = (LONG)pitch;
            desc->dwFlags |= V9X_DDSD_PITCH;
        }
    }
}

DWORD __stdcall V9xHalCreateSurface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    DWORD handled;
    DWORD started = V9X_TIME_BEGIN();

    /* Every DirectDraw program creates a surface: the first one starts
     * the process watch in it (ddhal_watch.c). */
    v9x_watch_note();
    ++v9x_surface_generation;
    v9x_trace_enter(V9X_TRACE_CREATESURFACE,
                    data != 0 ? data->dwSCnt : 0ul);
    v9x_win16_sample(V9X_WIN16_SITE_CREATESURFACE);
    V9X_DP2_RING_EVENT(V9X_DP2R_CREATE_SURFACE, 0ul, data != 0 ? data->dwSCnt : 0ul);
    if (data != 0) {
        data->ddRVal = V9X_DD_OK;
    }
    /* The engine places the surfaces itself only where DirectDraw's heap
     * cannot place them usably - a Gen3 mip chain. Otherwise the heap does,
     * exactly as before. */
    handled = v9x_d3d_create_surface(data);
    if (data != 0 && handled == V9X_DDHAL_DRIVER_NOTHANDLED) {
        v9x_request_back_buffer_blocks(data);
        v9x_overlay_request_blocks(data);
    }
    v9x_trace_exit(V9X_TRACE_CREATESURFACE, V9X_DD_OK);
    V9X_TIME_END(V9X_TIME_CREATESURFACE, started);
    return handled;
}

/* (ddhal_internal.h) */
DWORD v9x_surface_generation;

DWORD __stdcall V9xHalDestroySurface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    v9x_trace_enter(V9X_TRACE_DESTROYSURFACE,
                    data != 0 ? data->lpDDSurface : 0ul);
    ++v9x_surface_generation;
    v9x_win16_sample(V9X_WIN16_SITE_DESTROYSURFACE);
    V9X_DP2_RING_EVENT(V9X_DP2R_DESTROY_SURFACE, data != 0 ? data->lpDDSurface : 0ul, 0ul);
    /* Before the surface goes: a pending DrawPrimitives2 triangle may draw
     * into it or sample it. */
    v9x_d3d_dp2_flush_pending();
    v9x_d3d_dp2_forget_probes();
    if (data != 0) {
        /* The page holding the cursor goes: a later surface there is not
         * the one whose pixels are kept. */
        if (v9x_flip_cursor_is_kept()) {
            DWORD gone = v9x_surface_offset(
                (const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
            DWORD page;

            for (page = 0ul; page < V9X_FLIP_CURSOR_PAGES; ++page) {
                if (v9x_hal->flip_cursor_under[page].offset == gone) {
                    v9x_hal->flip_cursor_under[page].saved = 0ul;
                }
            }
        }
        v9x_d3d_color_key_forget(
            (const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
        v9x_d3d_alpha_mask_forget(
            (const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
        v9x_d3d_textures_forget_surface(
            (const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
        v9x_d3d_contexts_forget_surface(
            (const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
        v9x_overlay_forget((const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
        /* A placed Gen3 block may still be named by a submitted batch. Keep
         * it allocated unless completion was observed: leaking after a lost
         * completion channel is safer than handing live storage to a new
         * surface. Other engines' destroy hooks are null.
         *
         * BUSY is not a lost channel. One Gen3 call gives up after 20,000
         * polls, well short of its 4,000,000-poll abandon bound, and a
         * fill-heavy batch outlasts that; taking BUSY as "keep" leaked a
         * block per slow destroy. DestroySurface cannot answer
         * WASSTILLDRAWING, so it waits here until DONE or ABANDONED - the
         * abandon bound, which accumulates across calls while the chip
         * stands still, ends the loop. */
        {
            int drained = v9x_render_drain(1);

            while (drained == V9X_RENDER_DRAIN_BUSY) {
                drained = v9x_render_drain(1);
            }
            if (drained == V9X_RENDER_DRAIN_DONE) {
                v9x_d3d_destroy_surface(data);
            }
        }
        data->ddRVal = V9X_DD_OK;
    }
    v9x_trace_exit(V9X_TRACE_DESTROYSURFACE, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

/*
 * The application set a colour key on a surface.
 *
 * Recorded, not acted on: the ViRGE has no chroma key in its texture unit, so
 * a source key on a texture is honoured at draw time by rewriting the texels'
 * alpha bits and drawing with texture alpha (d3d_virge.c). The first six
 * DWORDs of the block are copied raw so the layout assumed in the ABI header
 * can be checked against a key the probe set on purpose.
 */
DWORD __stdcall V9xHalSetColorKey(V9X_DDHAL_SETCOLORKEYDATA *data)
{
    if (data == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (v9x_hal != 0) {
        const DWORD *raw = (const DWORD *)data;
        DWORD index;

        ++v9x_hal->d3d_diagnostics.color_key_sets;
        for (index = 0ul; index < 6ul; ++index) {
            v9x_hal->d3d_diagnostics.color_key_raw[index] = raw[index];
        }
    }
    v9x_d3d_color_key_set(data->lpDDSurface, data->dwFlags,
                          data->ckLow, data->ckHigh);
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xHalAddAttachedSurface(
    V9X_DDHAL_ADDATTACHEDSURFACEDATA *data)
{
    v9x_trace_enter(V9X_TRACE_ADDATTACHEDSURFACE,
                    data != 0 ? data->lpSurfAttached : 0ul);
    ++v9x_surface_generation;
    if (data != 0) {
        data->ddRVal = V9X_DD_OK;
    }
    v9x_trace_exit(V9X_TRACE_ADDATTACHEDSURFACE, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

DWORD __stdcall V9xHalFlip(V9X_DDHAL_FLIPDATA *data)
{
    V9X_FPU_AREA fpu;
    DWORD result;
    DWORD started = V9X_TIME_BEGIN();

    v9x_win16_sample(V9X_WIN16_SITE_FLIP);
    V9X_DP2_RING_EVENT(V9X_DP2R_FLIP, 0ul, 0ul);
    /* An overlay's chain flips pipe 1, not the screen (ddhal_overlay.c). */
    if (data != 0 && data->lpSurfCurr != 0 &&
        (data->lpSurfCurr->ddsCaps & V9X_DDSCAPS_OVERLAY) != 0ul) {
        data->ddRVal = v9x_overlay_flip(data->lpSurfCurr, data->lpSurfTarg);
        V9X_TIME_END(V9X_TIME_FLIP, started);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* The frame's last DrawPrimitives2 triangles, before it is shown. */
    v9x_d3d_dp2_flush_pending();
    /* The first flip of the session, for the slow-start bracket. */
    if (v9x_hal != 0 && v9x_hal->d3d_diagnostics.uptime_first_flip == 0ul) {
        v9x_hal->d3d_diagnostics.uptime_first_flip = GetTickCount();
    }
    /* The timing buckets' clock calibration: TSC and tick count at the
     * first flip and the latest. */
    if (V9X_TIME_ENABLED()) {
        if (v9x_hal->d3d_diagnostics.time_tick_first == 0ul) {
            v9x_rdtsc_pair(v9x_hal->d3d_diagnostics.time_tsc_first);
            v9x_hal->d3d_diagnostics.time_tick_first = GetTickCount();
        }
        v9x_rdtsc_pair(v9x_hal->d3d_diagnostics.time_tsc_last);
        v9x_hal->d3d_diagnostics.time_tick_last = GetTickCount();
    }

    v9x_trace_enter(V9X_TRACE_FLIP, data->dwFlags);
    v9x_fpu_save(&fpu);
    result = v9x_flip_body(data);
    v9x_fpu_restore(&fpu);
    v9x_trace_exit(V9X_TRACE_FLIP, data->ddRVal);
    V9X_TIME_END(V9X_TIME_FLIP, started);
    return result;
}

DWORD __stdcall V9xHalGetFlipStatus(V9X_DDHAL_GETFLIPSTATUSDATA *data)
{
    v9x_trace_count(V9X_TRACE_GETFLIPSTATUS, data->dwFlags);
    V9X_DP2_RING_EVENT(V9X_DP2R_WAIT_FLIP, data->dwFlags, 1ul);
    /* Both questions - "can I flip" and "is the last flip done" - have the
     * same answer here: not until the scanout has taken the last start
     * address. See v9x_flip_arm. */
    data->ddRVal = v9x_flip_done() ? V9X_DD_OK : V9X_DDERR_WASSTILLDRAWING;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* DDRAW leaves exclusive mode: the visible page must return to the GDI
 * surface at the start of VRAM. Layout: {lpDD, dwToGDI, ddRVal, fn}. */
typedef struct v9x_ddhal_fliptogdidata {
    DWORD lpDD;
    DWORD dwToGDI;
    DWORD dwReserved;
    DWORD ddRVal;
    DWORD FlipToGDISurface;
} V9X_DDHAL_FLIPTOGDIDATA;

DWORD __stdcall V9xHalFlipToGDISurface(V9X_DDHAL_FLIPTOGDIDATA *data)
{
    v9x_trace_enter(V9X_TRACE_FLIPTOGDI, data->dwToGDI);
    v9x_d3d_dp2_flush_pending();
    if (data->dwToGDI != 0ul) {
        /* GDI's again: every page as its own pixels, no copies kept. */
        v9x_d3d_surface_access(0, 1);
        if (v9x_engine_status_validated() && !v9x_wait_idle(1)) {
            data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
            v9x_trace_exit(V9X_TRACE_FLIPTOGDI, data->ddRVal);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* Returning to GDI means scanning out from offset 0, which is where a
         * family that cannot program the display start is already sitting.
         * Skipping the write is correct rather than merely safe. */
        if (v9x_can_set_display_start() && v9x_set_display_start(0ul)) {
            v9x_logo_return_to_gdi(data->lpDD);
        }
        /* The page leaving the screen loses the cursor drawn into it: a
         * program that shows GDI's menu over its own pages (FS98's Alt)
         * flips back to that page afterwards. */
        v9x_flip_cursor_put_back();
        /* GDI may draw now, until the next accepted flip. */
        v9x_present_gdi_flipped = 1;
        v9x_present_front = 0ul;
        v9x_present_publish_hold();
        v9x_convert_show_page();
    }
    data->ddRVal = V9X_DD_OK;
    v9x_trace_exit(V9X_TRACE_FLIPTOGDI, data->ddRVal);
    return V9X_DDHAL_DRIVER_HANDLED;
}

typedef struct v9x_ddhal_setexclusivemodedata {
    DWORD lpDD;
    DWORD dwEnterExcl;
    DWORD dwReserved;
    DWORD ddRVal;
    DWORD SetExclusiveMode;
} V9X_DDHAL_SETEXCLUSIVEMODEDATA;

int v9x_present_is_exclusive(void)
{
    return v9x_present_exclusive;
}

DWORD __stdcall V9xHalSetExclusiveMode(
    V9X_DDHAL_SETEXCLUSIVEMODEDATA *data)
{
    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    v9x_trace_enter(V9X_TRACE_SETEXCLUSIVE, data->dwEnterExcl);
    v9x_d3d_dp2_flush_pending();
    if (data->dwEnterExcl == 0ul) {
        v9x_d3d_surface_access(0, 1);
        if (v9x_engine_status_validated() && !v9x_wait_idle(1)) {
            data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
            v9x_trace_exit(V9X_TRACE_SETEXCLUSIVE, data->ddRVal);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* Leaving exclusive mode restores the GDI scanout at offset 0; same
         * reasoning as V9xHalFlipToGDISurface above. */
        if (v9x_can_set_display_start() && v9x_set_display_start(0ul)) {
            v9x_logo_return_to_gdi(data->lpDD);
        }
    }
    /* Entering, GDI gives up the screen; leaving, it has it back. Only
     * after the drain above, so a refused leave keeps the old state. */
    v9x_present_exclusive = data->dwEnterExcl != 0ul ? 1 : 0;
    v9x_present_gdi_flipped = 0;
    v9x_present_front = 0ul;
    v9x_present_publish_hold();
    v9x_convert_show_page();
    /* Either way the pages are about to be another owner's: GDI's, or a
     * program's that will draw them whole. */
    v9x_flip_cursor_drop();
    data->ddRVal = V9X_DD_OK;
    v9x_trace_exit(V9X_TRACE_SETEXCLUSIVE, data->ddRVal);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* When the latest successful Lock returned, for V9X_TIME_LOCK_HELD; zero
 * when no lock is being timed. */
static DWORD v9x_lock_held_started;

static DWORD v9x_lock_body(V9X_DDHAL_LOCKDATA *data);

DWORD __stdcall V9xHalLock(V9X_DDHAL_LOCKDATA *data)
{
    DWORD started = V9X_TIME_BEGIN();
    DWORD result;

    v9x_win16_sample(V9X_WIN16_SITE_LOCK);
    V9X_DP2_RING_EVENT(V9X_DP2R_LOCK, data != 0 ? data->dwFlags : 0ul, 0ul);
    /* The CPU is about to read or write a surface the engine may owe. */
    v9x_d3d_dp2_flush_pending();
    result = v9x_lock_body(data);

    V9X_TIME_END(V9X_TIME_LOCK, started);
    if (V9X_TIME_ENABLED() && data->ddRVal == V9X_DD_OK) {
        v9x_lock_held_started = v9x_rdtsc_low();
        if (v9x_lock_held_started == 0ul) {
            v9x_lock_held_started = 1ul;
        }
    }
    return result;
}

/* Which V9X_D3D_LOCK_KIND_* a locked surface is, for the counters. */
static DWORD v9x_lock_kind(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD caps = surface != 0 ? surface->ddsCaps : 0ul;

    if ((caps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return V9X_D3D_LOCK_KIND_SYSTEM;
    }
    if ((caps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        return V9X_D3D_LOCK_KIND_PRIMARY;
    }
    if ((caps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        return V9X_D3D_LOCK_KIND_DEPTH;
    }
    if ((caps & V9X_DDSCAPS_TEXTURE) != 0ul) {
        return V9X_D3D_LOCK_KIND_TEXTURE;
    }
    if ((caps & (V9X_DDSCAPS_BACKBUFFER | V9X_DDSCAPS_FLIP)) != 0ul) {
        return V9X_D3D_LOCK_KIND_BACK;
    }
    return V9X_D3D_LOCK_KIND_VIDEO;
}

/*
 * The visible page, copied for a Direct3D 8 or 9 program that locks it.
 *
 * GetFrontBuffer locks the whole page and converts it one pixel at a time,
 * and each of those reads is a trip over the bus: 2,420 ms at 1920x1080 on
 * an RTX 3080, a freeze each time Max Payne took the picture for its next
 * screen (docs\issues\2027-01-01-max-payne-front-buffer-freeze.md). The
 * streaming load brings 64 bytes a trip, so the page goes to ordinary
 * memory that way and the runtime reads the copy.
 *
 * Only the runtime's own lock: it asks for the whole surface with
 * NOSYSLOCK (0841h measured), a DirectDraw program's without (0441h). One
 * of those that draws on the screen under its lock would pay the read each
 * frame. Should one ask the same way, what it wrote still gets there: a
 * row whose sum has changed goes back at Unlock.
 *
 * The memory is the locking process's, made at the lock and freed at the
 * unlock. These statics are every process's: a copy whose owner ended
 * without unlocking went with it, and is forgotten.
 */
static const V9X_DD_SURFACE_LCL *v9x_front_copy_surface;
static DWORD v9x_front_copy_pid;
static BYTE *v9x_front_copy_memory;
static DWORD v9x_front_copy_offset;
static DWORD v9x_front_copy_pitch;
static DWORD v9x_front_copy_rows;
static DWORD v9x_front_copy_row_bytes;

/* A row's sum, each DWORD turned into its place. */
static DWORD v9x_front_copy_sum(const BYTE *row, DWORD bytes)
{
    const DWORD *word = (const DWORD *)row;
    DWORD count = bytes >> 2;
    DWORD sum = 0ul;

    while (count-- != 0ul) {
        sum = ((sum << 5) | (sum >> 27)) ^ *word++;
    }
    return sum;
}

/* The copy's address, or 0 where the lock is not one to serve so. */
static DWORD v9x_front_copy_lock(const V9X_DDHAL_LOCKDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface = data->lpDDSurface;
    DWORD offset;
    DWORD pitch;
    DWORD rows;
    DWORD row_bytes;
    DWORD *sums;
    BYTE *memory;
    DWORD row;

    if (!v9x_hal_stream_read || data->bHasRect != 0ul ||
        (data->dwFlags & V9X_DDLOCK_NOSYSLOCK) == 0ul || surface == 0 ||
        surface->lpGbl == 0 || surface->lpGbl->lPitch <= 0l ||
        v9x_lock_kind(surface) != V9X_D3D_LOCK_KIND_PRIMARY) {
        return 0ul;
    }
    if (GetModuleHandleA("D3D8.DLL") == 0 &&
        GetModuleHandleA("D3D9.DLL") == 0) {
        return 0ul;
    }
    if (v9x_front_copy_surface != 0 &&
        v9x_front_copy_pid == GetCurrentProcessId()) {
        return 0ul;
    }
    offset = v9x_surface_offset(surface);
    pitch = (DWORD)surface->lpGbl->lPitch;
    rows = (DWORD)surface->lpGbl->wHeight;
    row_bytes = (DWORD)surface->lpGbl->wWidth *
                (v9x_hal->fb.bits_per_pixel >> 3);
    /* Whole DWORDs, for the sum. */
    row_bytes = (row_bytes + 3ul) & ~3ul;
    if (offset == 0xfffffffful || rows == 0ul || row_bytes > pitch) {
        return 0ul;
    }
    /* The rows as the surface has them, then a sum for each. */
    memory = (BYTE *)VirtualAlloc(0, rows * pitch + rows * sizeof(DWORD),
                                  MEM_COMMIT, PAGE_READWRITE);
    if (memory == 0) {
        return 0ul;
    }
    v9x_cpu_rect_copy(memory,
                      (const BYTE *)v9x_hal->fb.linear_base + offset, 0ul,
                      row_bytes, rows, pitch);
    sums = (DWORD *)(memory + rows * pitch);
    for (row = 0ul; row < rows; ++row) {
        sums[row] = v9x_front_copy_sum(memory + row * pitch, row_bytes);
    }
    v9x_front_copy_surface = surface;
    v9x_front_copy_pid = GetCurrentProcessId();
    v9x_front_copy_memory = memory;
    v9x_front_copy_offset = offset;
    v9x_front_copy_pitch = pitch;
    v9x_front_copy_rows = rows;
    v9x_front_copy_row_bytes = row_bytes;
    return (DWORD)memory;
}

static void v9x_front_copy_unlock(const V9X_DD_SURFACE_LCL *surface)
{
    BYTE *memory = v9x_front_copy_memory;
    BYTE *page;
    const DWORD *sums;
    DWORD row;

    if (v9x_front_copy_surface == 0 || surface != v9x_front_copy_surface ||
        v9x_front_copy_pid != GetCurrentProcessId()) {
        return;
    }
    page = (BYTE *)v9x_hal->fb.linear_base + v9x_front_copy_offset;
    sums = (const DWORD *)(memory +
                           v9x_front_copy_rows * v9x_front_copy_pitch);
    for (row = 0ul; row < v9x_front_copy_rows; ++row) {
        if (v9x_front_copy_sum(memory + row * v9x_front_copy_pitch,
                               v9x_front_copy_row_bytes) != sums[row]) {
            v9x_cpu_rect_copy(page, memory, row * v9x_front_copy_pitch,
                              v9x_front_copy_row_bytes, 1ul,
                              v9x_front_copy_pitch);
        }
    }
    v9x_front_copy_surface = 0;
    v9x_front_copy_memory = 0;
    (void)VirtualFree(memory, 0ul, MEM_RELEASE);
}

/*
 * The address of a page at the frame buffer's start, for a lock DirectDraw
 * would serve from its alias of video memory; 0 for any other lock.
 *
 * With DDLOCK_NOSYSLOCK DirectDraw hands out a second mapping of video memory
 * for what is not on screen, and nothing lies in front of that one. After a
 * flip the back buffer can be the page at offset 0, and a program that reads
 * just above its picture then faults: Need for Speed Porsche looks at 4 x 4
 * pixels for the sun's glare, from row -2 on M-VEYK4N. MEASURED with LOCKGD
 * on the HD 5450 and the t630 (2027-01-01): row -2 faults in the alias and
 * reads in the driver's own mapping, which has memory before it
 * (docs\issues\2027-01-01-nfs-porsche-reads-above-the-back-buffer.md).
 *
 * The first V9X_LOCK_MARGIN bytes are where such a read can leave the alias.
 * The surface on screen is left alone: DirectDraw gives it without an alias.
 */
#define V9X_LOCK_MARGIN 0x10000ul

static DWORD v9x_lock_first_page(const V9X_DDHAL_LOCKDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    const LONG *rect;
    DWORD offset;
    DWORD bits;

    if ((data->dwFlags & V9X_DDLOCK_NOSYSLOCK) == 0ul || v9x_hal == 0 ||
        surface == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->lPitch <= 0l ||
        (surface->ddsCaps & (V9X_DDSCAPS_BACKBUFFER | V9X_DDSCAPS_FLIP)) ==
            0ul ||
        (surface->ddsCaps & (V9X_DDSCAPS_SYSTEMMEMORY |
                             V9X_DDSCAPS_PRIMARYSURFACE)) != 0ul) {
        return 0ul;
    }
    offset = v9x_surface_offset(surface);
    if (offset >= V9X_LOCK_MARGIN) {
        return 0ul;
    }
    offset += v9x_hal->fb.linear_base;
    if (data->bHasRect != 0ul) {
        bits = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
                   ? surface->lpGbl->ddpfSurface.dwRGBBitCount
                   : v9x_hal->fb.bits_per_pixel;
        rect = (const LONG *)data->rArea;
        offset += (DWORD)rect[1] * (DWORD)surface->lpGbl->lPitch +
                  (DWORD)rect[0] * ((bits + 7ul) >> 3);
    }
    return offset;
}

static DWORD v9x_lock_body(V9X_DDHAL_LOCKDATA *data)
{
    DWORD address;

    v9x_trace_enter(V9X_TRACE_LOCK, data->dwFlags);
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.lock_kind[
            v9x_lock_kind((const V9X_DD_SURFACE_LCL *)data->lpDDSurface)];
    }
    /*
     * Sampled HERE as well as in v9x_blt_drain, because this path does not
     * go through it: Lock calls the engine and render waits directly. The
     * 2026-09-19 reading of blt_flip_pending as zero therefore covered the
     * Blts and not one of the 308 Locks, and was reported as though it
     * covered both (review of 3340476).
     */
    v9x_note_lock_flip_pending();
    if (!v9x_lock_flip_guard(
            (const V9X_DD_SURFACE_LCL *)data->lpDDSurface,
            (data->dwFlags & V9X_DDLOCK_DONOTWAIT) == 0ul)) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        v9x_trace_exit(V9X_TRACE_LOCK, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* Serialize CPU access after asynchronous engine work. DDRAW still
     * computes and returns the actual surface pointer. */
    if ((v9x_engine_status_validated() &&
         !v9x_wait_idle((data->dwFlags & V9X_DDLOCK_DONOTWAIT) == 0ul)) ||
        v9x_render_drain((data->dwFlags & V9X_DDLOCK_DONOTWAIT) == 0ul) !=
            V9X_RENDER_DRAIN_DONE) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        v9x_trace_exit(V9X_TRACE_LOCK, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* Drained: an engine that keeps the surface in its own layout makes
     * it linear for the CPU now (d3d_internal.h, lock_surface), and one
     * that draws elsewhere writes it back (cpu_access). */
    v9x_d3d_lock_surface((const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
    v9x_d3d_cpu_access((const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
    v9x_shadow_note_lock(data);
    data->ddRVal = V9X_DD_OK;
    v9x_trace_exit(V9X_TRACE_LOCK, data->ddRVal);
    /* A format DirectDraw cannot place a rectangle in: it handed out an
     * address outside the surface, and Portal's lightmaps were written there
     * (docs\issues\2026-12-30-float-texture-lock-address.md). */
    address = v9x_d3d_lock_address(
        (const V9X_DD_SURFACE_LCL *)data->lpDDSurface,
        data->bHasRect != 0ul ? data->rArea : 0);
    if (address == 0ul) {
        address = v9x_front_copy_lock(data);
    }
    if (address == 0ul) {
        address = v9x_lock_first_page(data);
    }
    if (address != 0ul) {
        data->lpSurfData = address;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

DWORD __stdcall V9xHalUnlock(V9X_DDHAL_UNLOCKDATA *data)
{
    v9x_trace_enter(V9X_TRACE_UNLOCK, 0ul);
    /* The engine's own layout back, then the CPU's writes to the surface
     * out of the write-combining buffers before the engine can be told to
     * read it. */
    v9x_front_copy_unlock((const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
    v9x_d3d_unlock_surface((const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
    v9x_wc_drain();
    /* After the drain, so the read-back sees the application's writes. */
    v9x_shadow_note_unlock((const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
    V9X_DP2_RING_EVENT(V9X_DP2R_UNLOCK, data != 0 ? data->lpDDSurface : 0ul, 0ul);
    if (v9x_lock_held_started != 0ul) {
        V9X_TIME_END(V9X_TIME_LOCK_HELD, v9x_lock_held_started);
        v9x_lock_held_started = 0ul;
    }
    /* The CPU may have written texels: a keyed or alpha-masked texture
     * must be rewritten before its next draw. Cheap - table walks - and
     * only flags. */
    v9x_d3d_color_key_touch(data->lpDDSurface);
    v9x_d3d_alpha_mask_touch(data->lpDDSurface);
    v9x_d3d_surface_written(
        (const V9X_DD_SURFACE_LCL *)data->lpDDSurface);
    data->ddRVal = V9X_DD_OK;
    v9x_trace_exit(V9X_TRACE_UNLOCK, data->ddRVal);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

void v9x_d3d_exebuf_note(const char *tag, const V9X_DD_SURFACE_LCL *lcl,
                         DWORD a, DWORD b);
void v9x_d3d_exebuf_event(DWORD event, const V9X_DD_SURFACE_LCL *lcl,
                          DWORD lpDD, DWORD flags);
int v9x_d3d_exebuf_claimed(void);
/*
 * Execute buffers in the driver's own system memory (2026-12-18). Declined,
 * DirectDraw made them in video memory - the write-combined aperture -
 * once the driver advertised vertex buffers (HWVERTEXBUFFER), and every CPU
 * read of a vertex or a command crawled: 3DMark 2001 SE fell from 18966 to
 * 1732. Moving them by their caps made the runtime refuse the buffer. So
 * the driver allocates each one itself, from a heap in the shared arena
 * (HEAP_SHARED, Windows 9x's 0x04000000, as DirectDraw's own system-memory
 * surfaces are), marks it in dwReserved1, and frees it at destruction;
 * lpVidMemHeap stays null, so DirectDraw never frees it. The engine keeps
 * GPU copies of the static vertex buffers (ops->vertex_buffer).
 */
#define V9X_EXEBUF_HEAP_SHARED 0x04000000ul
#define V9X_EXEBUF_MAGIC       0x56394542ul

static HANDLE v9x_exebuf_heap;

static int v9x_exebuf_ours(const V9X_DD_SURFACE_LCL *lcl)
{
    return lcl != 0 && lcl->lpGbl != 0 && lcl->lpGbl->fpVidMem != 0ul &&
           lcl->lpGbl->dwReserved1 ==
               (lcl->lpGbl->fpVidMem ^ V9X_EXEBUF_MAGIC);
}

static void v9x_exebuf_free(V9X_DD_SURFACE_LCL *lcl)
{
    if (!v9x_exebuf_ours(lcl)) {
        return;
    }
    (void)HeapFree(v9x_exebuf_heap, 0ul, (LPVOID)lcl->lpGbl->fpVidMem);
    lcl->lpGbl->fpVidMem = 0ul;
    lcl->lpGbl->dwReserved1 = 0ul;
}

/* Every buffer of the list in the heap, or none of them. */
static int v9x_exebuf_alloc(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD index;

    if (list == 0 || data->dwSCnt == 0ul) {
        return 0;
    }
    if (v9x_exebuf_heap == 0) {
        v9x_exebuf_heap = HeapCreate(V9X_EXEBUF_HEAP_SHARED, 0x10000ul, 0ul);
        if (v9x_exebuf_heap == 0) {
            return 0;
        }
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_LCL *lcl = list[index];
        LPVOID memory;

        if (lcl == 0 || lcl->lpGbl == 0 || lcl->lpGbl->lPitch <= 0l ||
            (memory = HeapAlloc(v9x_exebuf_heap, 0ul,
                                (DWORD)lcl->lpGbl->lPitch)) == 0) {
            while (index-- != 0ul) {
                v9x_exebuf_free(list[index]);
            }
            return 0;
        }
        lcl->lpGbl->fpVidMem = (DWORD)memory;
        lcl->lpGbl->dwReserved1 = (DWORD)memory ^ V9X_EXEBUF_MAGIC;
    }
    return 1;
}

DWORD __stdcall V9xExeBufCanCreate(V9X_DDHAL_CANCREATESURFACEDATA *data)
{
    v9x_trace_enter(V9X_TRACE_EXEBUF_CANCREATE,
                    data != 0 ? data->bIsDifferentPixelFormat : 0ul);
    if (data != 0) {
        data->ddRVal = V9X_DD_OK;
    }
    v9x_trace_exit(V9X_TRACE_EXEBUF_CANCREATE, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

/* Video-memory vertex and index buffers, for an engine that reads them in
 * place (d3d_vbres.c); every other request is DirectDraw's. */
DWORD __stdcall V9xExeBufCreate(V9X_DDHAL_CREATESURFACEDATA *data)
{
    DWORD handled = V9X_DDHAL_DRIVER_NOTHANDLED;

    v9x_trace_enter(V9X_TRACE_EXEBUF_CREATE,
                    data != 0 ? data->dwSCnt : 0ul);
    /* An engine with resident buffers places them itself (d3d_vbres.c);
     * one that keeps GPU copies of static buffers has them in the shared
     * heap below. */
    if (data != 0 && !v9x_d3d_vbres_claimed() && v9x_d3d_exebuf_claimed() &&
        v9x_exebuf_alloc(data)) {
        v9x_d3d_exebuf_note("exc+",
                            ((V9X_DD_SURFACE_LCL **)data->lplpSList)[0],
                            data->dwSCnt,
                            ((V9X_DD_SURFACE_LCL **)data->lplpSList)[0]
                                ->lpGbl->fpVidMem);
        data->ddRVal = V9X_DD_OK;
        v9x_trace_exit(V9X_TRACE_EXEBUF_CREATE, V9X_DD_OK);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (data != 0 && data->lplpSList != 0 && data->dwSCnt != 0ul) {
        v9x_d3d_exebuf_note("exc",
                            ((V9X_DD_SURFACE_LCL **)data->lplpSList)[0],
                            data->dwSCnt,
                            ((V9X_DD_SURFACE_LCL **)data->lplpSList)[0]
                                    ->lpGbl != 0
                                ? ((V9X_DD_SURFACE_LCL **)data->lplpSList)[0]
                                      ->lpGbl->fpVidMem
                                : 0ul);
    }
    if (data != 0) {
        handled = v9x_d3d_vbres_create(data);
    }
    v9x_trace_exit(V9X_TRACE_EXEBUF_CREATE,
                   data != 0 ? data->ddRVal : V9X_DD_OK);
    return handled;
}

DWORD __stdcall V9xExeBufDestroy(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    v9x_trace_enter(V9X_TRACE_EXEBUF_DESTROY, 0ul);
    if (data != 0) {
        v9x_d3d_exebuf_note("exd",
                            (const V9X_DD_SURFACE_LCL *)data->lpDDSurface,
                            0ul, 0ul);
        v9x_d3d_exebuf_event(2ul /* V9X_D3D_VB_DESTROY */,
                             (const V9X_DD_SURFACE_LCL *)data->lpDDSurface,
                             data->lpDD, 0ul);
    }
    v9x_d3d_dp2_flush_pending();
    v9x_d3d_dp2_forget_probes();
    if (data != 0 &&
        v9x_exebuf_ours((const V9X_DD_SURFACE_LCL *)data->lpDDSurface)) {
        v9x_exebuf_free((V9X_DD_SURFACE_LCL *)data->lpDDSurface);
        data->ddRVal = V9X_DD_OK;
        v9x_trace_exit(V9X_TRACE_EXEBUF_DESTROY, V9X_DD_OK);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (data != 0) {
        v9x_d3d_vbres_destroy(data);
        data->ddRVal = V9X_DD_OK;
    }
    v9x_trace_exit(V9X_TRACE_EXEBUF_DESTROY, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

DWORD __stdcall V9xExeBufLock(V9X_DDHAL_LOCKDATA *data)
{
    DWORD handled = V9X_DDHAL_DRIVER_NOTHANDLED;

    v9x_trace_enter(V9X_TRACE_EXEBUF_LOCK,
                    data != 0 ? data->dwFlags : 0ul);
    if (data != 0) {
        v9x_d3d_exebuf_note("exl", data->lpDDSurface, data->dwFlags,
                            data->bHasRect != 0ul
                                ? ((DWORD)data->rArea[0] & 0xfffful) |
                                      ((DWORD)data->rArea[2] << 16)
                                : 0xfffffffful);
        v9x_d3d_exebuf_event(1ul /* V9X_D3D_VB_LOCK */, data->lpDDSurface,
                             data->lpDD, data->dwFlags);
    }
    if (data != 0) {
        data->ddRVal = V9X_DD_OK;
        handled = v9x_d3d_vbres_lock(data);
    }
    v9x_trace_exit(V9X_TRACE_EXEBUF_LOCK,
                   data != 0 ? data->ddRVal : V9X_DD_OK);
    return handled;
}

DWORD __stdcall V9xExeBufUnlock(V9X_DDHAL_UNLOCKDATA *data)
{
    v9x_trace_enter(V9X_TRACE_EXEBUF_UNLOCK, 0ul);
    if (data != 0) {
        data->ddRVal = V9X_DD_OK;
    }
    v9x_trace_exit(V9X_TRACE_EXEBUF_UNLOCK, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

/*
 * Depths the blit callbacks will take on at all.
 *
 * Widening this past 8 and 16 is not optional once 24/32-bpp modes exist:
 * DDCAPS_BLT is advertised, so DDHAL_DRIVER_NOTHANDLED reaches the application
 * as DDERR_UNSUPPORTED rather than falling back to the HEL. A depth that is
 * offered as a display mode has to have a working blit path, and the CPU
 * fallbacks in blt_cpu.c are it.
 *
 * The engines are a separate question and answer it themselves: both S3
 * engines decline above 16 bpp, so admitting the depth here routes those blits
 * to the CPU rather than to a blitter that would corrupt them.
 */
static int v9x_depth_is_blittable(DWORD bits_per_pixel)
{
    return bits_per_pixel == 8ul || bits_per_pixel == 16ul ||
           bits_per_pixel == 24ul || bits_per_pixel == 32ul;
}

/*
 * The largest fill rectangle handed to an engine: 2048 in each direction,
 * the ViRGE's limit since the first fill (2026-08-11). The engines were
 * written behind this cap, and not every fill path checks its own fields,
 * so it stays on the engine call. It used to sit in v9x_fill_rect_valid
 * as well, which refused a wider colour fill outright: DDCAPS_BLT turns
 * that into DDERR_UNSUPPORTED, and a WIDESURFACES surface wider than 2048
 * could never be filled (the X1300's 2880 at 1920x1080,
 * docs\issues\2026-12-11-x1300-wide-fill-at-1920x1080.md). The CPU fill
 * has no such limit.
 */
#define V9X_FILL_ENGINE_EXTENT_MAX 2048l

static int v9x_fill_engine_fits(const V9X_DDHAL_BLTDATA *data)
{
    return data->rDest[2] <= V9X_FILL_ENGINE_EXTENT_MAX &&
           data->rDest[3] <= V9X_FILL_ENGINE_EXTENT_MAX;
}

static int v9x_fill_rect_valid(const V9X_DDHAL_BLTDATA *data,
                               DWORD bytes_per_pixel,
                               DWORD *offset_out)
{
    const V9X_DD_SURFACE_GBL *surface;
    DWORD offset;
    DWORD end;
    DWORD right_bytes;
    DWORD last_row;

    if (data == 0 || data->lpDDDestSurface == 0 ||
        data->lpDDDestSurface->lpGbl == 0 || bytes_per_pixel == 0ul ||
        data->rDest[0] < 0l || data->rDest[1] < 0l ||
        data->rDest[2] <= data->rDest[0] ||
        data->rDest[3] <= data->rDest[1]) {
        return 0;
    }
    surface = data->lpDDDestSurface->lpGbl;
    if (data->rDest[2] > (LONG)surface->wWidth ||
        data->rDest[3] > (LONG)surface->wHeight ||
        surface->lPitch <= 0l || ((DWORD)surface->lPitch & 7ul) != 0ul) {
        return 0;
    }
    /*
     * In stolen memory; or, for a Z buffer alone, in the texture pool where
     * Gen3 put one stolen memory had no room for (d3d_i9xx.c,
     * v9x_d3d_i9xx_create_depth). That was refused here, so a D24S8 clear,
     * which has no CPU fallback, failed whole and left the pool Z
     * uncleared: every depth-tested draw then failed its test (V9XD9 PoolZ9
     * stage 4 on the netbook, docs\issues\2026-12-07-gen3-depth-in-pool-
     * hang.md). Bounded by the end of the range the surface is in.
     */
    if ((data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        offset = v9x_surface_sample_offset(data->lpDDDestSurface);
    } else {
        offset = v9x_surface_offset(data->lpDDDestSurface);
    }
    if (offset == 0xfffffffful || (offset & 7ul) != 0ul) {
        return 0;
    }
    end = offset < v9x_hal->fb.vram_bytes
              ? v9x_hal->fb.vram_bytes
              : v9x_hal->engine.pool_offset + v9x_hal->engine.pool_bytes;
    right_bytes = (DWORD)data->rDest[2] * bytes_per_pixel;
    last_row = (DWORD)(data->rDest[3] - 1l) * (DWORD)surface->lPitch;
    if (right_bytes > end || last_row > end - right_bytes ||
        offset > end - right_bytes - last_row) {
        return 0;
    }
    *offset_out = offset;
    return 1;
}

/*
 * Bounded video-memory source copy.
 *
 * A driver that sets DDCAPS_BLT owns every blit DirectDraw can express with
 * the ROPs it advertises, and the Win9x runtime will not accept DDCAPS_BLT
 * without ROP3 SRCCOPY (measured; see dd16.c). Declining a source copy after
 * claiming it does not fall back to the HEL - the runtime returns
 * DDERR_UNSUPPORTED to the application - so the claim has to be honoured.
 *
 * This is a CPU copy through the mapped linear aperture, which is what the
 * HEL would have done, so it costs nothing relative to the previous
 * behaviour while keeping the engine-accelerated colour fill reachable.
 * Replacing it with the Trio64 screen-to-screen BitBLT is the next bounded
 * 2D primitive; the surface validation here already matches that engine's
 * display-pitch constraint.
 */
static int v9x_copy_rect_valid(const V9X_DD_SURFACE_LCL *surface,
                               const LONG *rect, DWORD bytes_per_pixel,
                               DWORD *offset_out)
{
    const V9X_DD_SURFACE_GBL *global;
    DWORD offset;
    DWORD right_bytes;
    DWORD last_row;

    if (surface == 0 || surface->lpGbl == 0 ||
        rect[0] < 0l || rect[1] < 0l ||
        rect[2] <= rect[0] || rect[3] <= rect[1]) {
        return 0;
    }
    global = surface->lpGbl;
    if (rect[2] > (LONG)global->wWidth || rect[3] > (LONG)global->wHeight ||
        global->lPitch <= 0l) {
        return 0;
    }
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful) {
        return 0;
    }
    right_bytes = (DWORD)rect[2] * bytes_per_pixel;
    /* The row must fit the surface's own pitch. This also rejects a surface
     * whose pixel format differs from the display, whose pitch would be too
     * small for the display's bytes-per-pixel - the copy assumes both
     * surfaces carry the display format. */
    if (right_bytes > (DWORD)global->lPitch) {
        return 0;
    }
    last_row = (DWORD)(rect[3] - 1l) * (DWORD)global->lPitch;
    if (right_bytes > v9x_hal->fb.vram_bytes ||
        last_row > v9x_hal->fb.vram_bytes - right_bytes ||
        offset > v9x_hal->fb.vram_bytes - right_bytes - last_row) {
        return 0;
    }
    *offset_out = offset;
    return 1;
}

/* Drain whichever engine owns this chipset before touching the same memory
 * from the CPU. With no engine enabled there is nothing in flight. */
/*
 * Until 2026-09-25 Intel had no V9X_ENGINE32_OPS - v9x_engine32 selected
 * the S3 engines and v9x_engine_status_validated is the ViRGE's - so until
 * this existed no Flip, Lock or CPU fill on Intel waited for GPU rendering
 * at all (review R1). This is that wait, on the breadcrumb the batches
 * leave. Flip and Lock reach it directly and not through the ops table.
 */
int v9x_render_drain(int wait)
{
    const V9X_ENGINE32_OPS *ops;

    if (v9x_hal != 0 &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        return v9x_d3d_i9xx_render_drain(wait);
    }
    ops = v9x_engine32();
    if (ops == 0) {
        return V9X_RENDER_DRAIN_DONE;
    }
    /* Validation is active, unlike the old passive status_validated test.
     * The ViRGE latch starts clear before the first 2D command in a mode; a
     * passive test therefore skipped the very wait this helper exists for. */
    if (!ops->validate_status() || !ops->status_validated()) {
        return V9X_RENDER_DRAIN_ABANDONED;
    }
    if (ops->wait_idle(wait)) {
        return V9X_RENDER_DRAIN_DONE;
    }
    return wait ? V9X_RENDER_DRAIN_ABANDONED : V9X_RENDER_DRAIN_BUSY;
}

/*
 * Blt and Lock while a flip is still pending.
 *
 * The D3D draw guard never fires on either backend: the runtime asks
 * GetFlipStatus around 150 times per flip and holds the application behind
 * it, so by the time a batch arrives the flip has long completed
 * (measured on the Trio3D, 2026-09-19, DrawsFlipWaited=0 with completion
 * corrected to the end of the retrace). But the application also issues
 * about two Blts and one Lock per frame - its clear among them - and those
 * paths test the ENGINE for idleness and never ask about a pending flip at
 * all. A cleared buffer on the panel is what the recording shows, and a
 * clear is a Blt. This counts the exposure on that path without changing
 * it; nothing here waits.
 */
static void v9x_note_blt_flip_pending(void)
{
    if (v9x_hal != 0 && v9x_flip_pending()) {
        ++v9x_hal->d3d_diagnostics.blt_flip_pending;
    }
}

/*
 * The same, counted apart. intel90 read blt_flip_pending as 1,104 once Lock
 * was sampled - against 1,124 Blts and 62,138 Locks - and one counter
 * cannot say which of the two it was, which is the whole question.
 */
static void v9x_note_lock_flip_pending(void)
{
    if (v9x_hal != 0 && v9x_flip_pending()) {
        ++v9x_hal->d3d_diagnostics.lock_flip_pending;
    }
}

/*
 * The same again, on the path the other two cannot see.
 *
 * v9x_blt_drain is where blt_flip_pending is sampled, and a successful
 * engine fill, depth fill or copy RETURNS BEFORE REACHING IT (review of
 * 05d47b5). So every accelerated clear went uncounted, and the ViRGE's zero
 * covered CPU blits alone - which is the opposite of reassuring, because
 * the accelerated path is the one a game's clear actually takes.
 *
 * Called before the engine is dispatched, so it samples the state the
 * operation is about to run against rather than the state it left behind.
 * The destination is recorded with it: a pending flip during a clear only
 * matters if the clear lands where the scanout is reading, and the count
 * alone cannot say. Nothing here waits.
 */
static int v9x_note_engine_blt_flip_pending(V9X_D3D_BLT_FLIP_RECORD *record,
                                            DWORD operation,
                                            DWORD destination_offset,
                                            DWORD source_offset)
{
    if (v9x_hal != 0 && v9x_flip_pending()) {
        ++v9x_hal->d3d_diagnostics.blt_engine_flip_pending;
        v9x_hal->d3d_diagnostics.blt_engine_flip_last_dest =
            destination_offset;
        record->sequence = v9x_present_seq;
        record->operation = operation;
        record->destination = destination_offset;
        record->source = source_offset;
        record->retiring = v9x_present_retiring;
        record->pending = v9x_present_offset;
        return 1;
    }
    return 0;
}

/*
 * An engine fill or copy into the buffer the last flip released, while that
 * flip is pending, writes into what the panel is still scanning. The
 * counters above only recorded it; on the HD 4600 the boot 54 log showed
 * 3DMark 2001 SE's clears landing there (destination = retiring), and an
 * OBS capture showed half-built frames. So it waits for the flip, as a
 * Direct3D draw does (v9x_flip_wait_done), when the caller lets it wait;
 * otherwise it answers still drawing, which DDBLT_WAIT callers never see.
 * The CPU's own copy and fill ask it as well (2026-12-29).
 * A wait that runs out goes ahead, as the draw rule does. 1 to go ahead,
 * 0 for DDERR_WASSTILLDRAWING. Every other destination is untouched.
 */
static int v9x_blt_flip_guard(DWORD destination_offset, int wait)
{
    int waited;

    if (v9x_hal == 0 || destination_offset != v9x_present_retiring ||
        !v9x_flip_pending()) {
        return 1;
    }
    if (!wait) {
        return 0;
    }
    waited = v9x_flip_wait_done();
    if (waited != V9X_FLIP_WAIT_NONE) {
        ++v9x_hal->d3d_diagnostics.blt_flip_waited;
        if (waited == V9X_FLIP_WAIT_TIMEOUT) {
            ++v9x_hal->d3d_diagnostics.blt_flip_wait_timeouts;
        }
    }
    return 1;
}

/*
 * The Blt rule above, for a Lock. A Lock of the buffer the last flip
 * released, while that flip is pending, hands the CPU the page still on
 * screen: dispbench's FlipSafety measured writes landing within 0-11 % of a
 * refresh after the blank on the HD 4600 (2026-11-21), where draws and
 * engine clears waited. DirectDraw expects such a Lock to answer
 * DDERR_WASSTILLDRAWING, which DDLOCK_WAIT callers never see because
 * DirectDraw retries. So it waits when the caller lets it, and otherwise
 * answers still drawing; a wait that runs out goes ahead, as the Blt and
 * draw rules do. 1 to go ahead, 0 for DDERR_WASSTILLDRAWING. Every other
 * surface is untouched.
 */
static int v9x_lock_flip_guard(const V9X_DD_SURFACE_LCL *surface, int wait)
{
    int waited;

    if (v9x_hal == 0 || surface == 0 || !v9x_flip_pending() ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        v9x_surface_offset(surface) != v9x_present_retiring) {
        return 1;
    }
    if (!wait) {
        return 0;
    }
    waited = v9x_flip_wait_done();
    if (waited != V9X_FLIP_WAIT_NONE) {
        ++v9x_hal->d3d_diagnostics.lock_flip_waited;
        if (waited == V9X_FLIP_WAIT_TIMEOUT) {
            ++v9x_hal->d3d_diagnostics.lock_flip_wait_timeouts;
        }
    }
    return 1;
}

static void v9x_note_engine_blt_result(V9X_D3D_BLT_FLIP_RECORD *record,
                                       int sampled, int outcome)
{
    DWORD slot;

    if (!sampled || v9x_hal == 0) {
        return;
    }
    record->outcome = (DWORD)outcome;
    slot = v9x_hal->d3d_diagnostics.blt_flip_log_count %
           (DWORD)V9X_D3D_BLT_FLIP_LOG;
    v9x_hal->d3d_diagnostics.blt_flip_log[slot] = *record;
    ++v9x_hal->d3d_diagnostics.blt_flip_log_count;
}

static int v9x_blt_drain(int wait)
{
    v9x_note_blt_flip_pending();
    return v9x_render_drain(wait) == V9X_RENDER_DRAIN_DONE;
}

/*
 * An engine blit into the displayed buffer finishes before Blt returns
 * while GDI may draw there: the rule plan decision 3 of
 * docs\plans\intel-haswell-pipelined-submission.md gives a draw, for the
 * same reason. The 16-bit driver's GDI reads and writes that buffer from
 * the CPU through the DIB engine, and its BeginAccess drains only its own
 * GDI engine work, never a blit this DLL left queued. On the HD 4600 at
 * 32 bpp, GetPixel straight after an OpenGL SwapBuffers read the right
 * half of the window from the frame before, and the same read 200 ms
 * later read the new frame
 * (docs\issues\2026-10-21-haswell-gl-present-at-32-bpp-half-width.md).
 * A destination that starts past the visible bytes is off-screen memory,
 * which GDI does not touch. In exclusive mode blits stay queued, except
 * into GDI's own page while it is shown with a cursor over it, which GDI's
 * software cursor reads back (v9x_shadow_blit_settles, velocity9x\shadow.h).
 * A wait that runs out leaves the engine to the timeout handling every
 * drain has; the blit was submitted.
 *
 * With the screen shadow on (a chip whose GDI has no engine), the engine
 * wrote the frame buffer and not the shadow, and GDI's next copy out of
 * the shadow would put the old pixels back. A fill is repeated in the
 * shadow, and so is a copy whose source is on the screen and current in
 * the shadow, both in memory. Anything else - a windowed present, whose
 * source is only in video memory - is marked stale, not read back: reading
 * each present back cost 340 ms a frame on Carrizo (windowed Quake 3 18.7
 * to 2.5 fps), and the 16-bit side reads back only what GDI later touches.
 * source_offset is V9X_SHADOW_NO_SOURCE for a fill.
 */
#define V9X_SHADOW_NO_SOURCE 0xfffffffful

static void v9x_blt_settle_on_screen(V9X_DDHAL_BLTDATA *data,
                                     DWORD destination_offset,
                                     DWORD source_offset,
                                     DWORD bytes_per_pixel)
{
    BYTE *shadow;

    v9x_shadow_mark_if_held(destination_offset, data->rDest,
                            bytes_per_pixel);
    if (v9x_hal == 0 ||
        v9x_shadow_blit_settles(v9x_present_gdi_may_draw() ? 0ul : 1ul,
                                v9x_present_front, destination_offset,
                                v9x_hal->fb.visible_bytes,
                                v9x_hal->flip_cursor.shown) == V9X_FALSE) {
        return;
    }
    (void)v9x_render_drain(1);

    /* None in exclusive mode: marked stale above. */
    shadow = v9x_shadow_for(destination_offset);
    if (shadow == 0) {
        return;
    }
    if (source_offset == V9X_SHADOW_NO_SOURCE) {
        v9x_cpu_fill_in(data, shadow, destination_offset, bytes_per_pixel);
        return;
    }
    if (v9x_shadow_for(source_offset) != 0 &&
        !v9x_shadow_rect_is_stale(source_offset, data->rSrc,
                                  bytes_per_pixel)) {
        v9x_cpu_copy_in(data, shadow, source_offset, shadow,
                        destination_offset, bytes_per_pixel);
        return;
    }
    v9x_shadow_mark_stale(destination_offset, data->rDest, bytes_per_pixel);
}

/*
 * Resolve the engine ops lazily.
 *
 * DriverInit runs before the 16-bit side has filled the engine descriptor, so
 * there is nothing to select from at load time. Selection is on
 * engine.engine_type rather than on the V9X_DD_ENGINE_S3_* identity bits,
 * which is what lets a new chip arrive as a new table and a new enum value
 * instead of another bit and another branch.
 *
 * The result is not cached. The descriptor is refreshed on every DirectDraw
 * session setup, and a switch over two values costs far less than the risk of
 * holding a pointer that was selected from a block since invalidated. Each
 * table's own ready/validate_status still re-checks the descriptor, so a
 * resolved pointer never means the engine is usable.
 */
const V9X_ENGINE32_OPS *v9x_engine32(void)
{
    if (v9x_hal == 0 ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul) {
        return 0;
    }
    switch (v9x_hal->engine.engine_type) {
    case V9X_DD_ENGINE_TYPE_S3_VIRGE_DX:
        return &v9x_engine32_virge;
    case V9X_DD_ENGINE_TYPE_S3_TRIO64:
        return &v9x_engine32_trio;
    case V9X_DD_ENGINE_TYPE_INTEL_GEN3:
        return &v9x_engine32_i9xx;
    case V9X_DD_ENGINE_TYPE_ATI_MACH64:
    case V9X_DD_ENGINE_TYPE_ATI_RAGE2:
        return &v9x_engine32_mach64;
    case V9X_DD_ENGINE_TYPE_SIS_6326:
        return &v9x_engine32_sis6326;
    case V9X_DD_ENGINE_TYPE_MGA:
        return &v9x_engine32_mga;
    case V9X_DD_ENGINE_TYPE_TDFX:
        return &v9x_engine32_tdfx;
    case V9X_DD_ENGINE_TYPE_INTEL_GEN75:
        return &v9x_engine32_hsw;
    case V9X_DD_ENGINE_TYPE_ATI_RAGE128:
        return &v9x_engine32_r128;
    case V9X_DD_ENGINE_TYPE_ATI_EVERGREEN:
        return &v9x_engine32_eg;
    case V9X_DD_ENGINE_TYPE_ATI_VI:
        return &v9x_engine32_vi;
    case V9X_DD_ENGINE_TYPE_ATI_SOC15:
        return &v9x_engine32_soc15;
    case V9X_DD_ENGINE_TYPE_NV3:
        return &v9x_engine32_nv3;
    case V9X_DD_ENGINE_TYPE_ATI_RS690:
    case V9X_DD_ENGINE_TYPE_ATI_RV515:
    case V9X_DD_ENGINE_TYPE_ATI_RV380:
        /* The X1300 and X600 run the X1200's engine; eng_rs690.c builds
         * the X1300's 3D init through rv515_3d.c, and gives the X600 the
         * X1200's with one pipe (engine_abi.h). */
        return &v9x_engine32_rs690;
    case V9X_DD_ENGINE_TYPE_ATI_R600:
        return &v9x_engine32_r6;
    case V9X_DD_ENGINE_TYPE_NV50:
        return &v9x_engine32_nv50;
    case V9X_DD_ENGINE_TYPE_GA102:
        return &v9x_engine32_ga102;
    case V9X_DD_ENGINE_TYPE_GF100:
        return v9x_gf108_offered() ? &v9x_engine32_gf108 : 0;
    case V9X_DD_ENGINE_TYPE_ATI_RV280:
        return &v9x_engine32_rv280;
    case V9X_DD_ENGINE_TYPE_NV34:
        return &v9x_engine32_nv34;
    case V9X_DD_ENGINE_TYPE_VM_SVGA3D:
        return &v9x_engine32_svga;
    default:
        break;
    }
    return 0;
}

/* *engine_used of a copy the engine also put on a converted mode's screen. */
#define V9X_BLT_ENGINE_SHOWN 2

/* A frame shown by copying a whole page to the one on the screen, as
 * Half-Life does instead of flipping. */
static int v9x_blt_engine_shows(const V9X_DDHAL_BLTDATA *data,
                                DWORD source_offset,
                                DWORD destination_offset)
{
    const LONG *from = data->rSrc;

    /* The two rectangles are one size by now, and inside their pages. */
    return destination_offset == v9x_present_front &&
           source_offset != destination_offset &&
           from[0] == 0l && from[1] == 0l &&
           data->rDest[0] == 0l && data->rDest[1] == 0l &&
           from[2] == (LONG)v9x_hal->fb.width &&
           from[3] == (LONG)v9x_hal->fb.height &&
           v9x_engine_shows(source_offset) &&
           v9x_d3d_ga102_show(source_offset, destination_offset);
}

/* blt_present.h's flags are the DirectDraw ones. */
typedef char v9x_blt_assert_copy_flags[
    V9X_BLT_COPY_FLAGS ==
    (V9X_DDBLT_ASYNC | V9X_DDBLT_KEYSRC | V9X_DDBLT_KEYSRCOVERRIDE |
     V9X_DDBLT_ROP | V9X_DDBLT_WAIT | V9X_DDBLT_DONOTWAIT |
     V9X_DDBLT_PRESENTATION | V9X_DDBLT_LAST_PRESENTATION) ? 1 : -1];

static DWORD v9x_srccopy_body(V9X_DDHAL_BLTDATA *data, int *engine_used)
{
    DWORD bytes_per_pixel;
    DWORD source_offset;
    DWORD destination_offset;
    int wait;
    int keyed;
    DWORD key = 0ul;
    const V9X_ENGINE32_OPS *ops;
    BYTE *shadow;
    const BYTE *source_base;

    data->ddRVal = V9X_DD_OK;
    if (!v9x_blt_copy_accepted(data->dwFlags, data->IsClipped,
                               data->dwRectCnt) ||
        ((data->dwFlags & V9X_DDBLT_ROP) != 0ul &&
         data->bltFX.dwROP != V9X_DDROP_SRCCOPY) ||
        v9x_hal == 0 || (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        !v9x_depth_is_blittable(v9x_hal->fb.bits_per_pixel)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* No stretching, mirroring or format conversion. DDCAPS_BLTSTRETCH is
     * not claimed, so DirectDraw emulates a stretched blit, keyed or not,
     * and never sends one here. */
    if (data->rSrc[2] - data->rSrc[0] != data->rDest[2] - data->rDest[0] ||
        data->rSrc[3] - data->rSrc[1] != data->rDest[3] - data->rDest[1]) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /*
     * A source colour key (DDCKEYCAPS_SRCBLT is claimed; blt_key.h says
     * why). The override key travels in bltFX; DDBLT_KEYSRC means the
     * source surface's own, at the LCL offset measured in 2026-09-03 (the
     * V9X_DD_SURFACE_LCL comment). No engine is asked to key: the CPU path
     * below does it on every family.
     */
    keyed = (data->dwFlags &
             (V9X_DDBLT_KEYSRC | V9X_DDBLT_KEYSRCOVERRIDE)) != 0ul;
    if ((data->dwFlags & V9X_DDBLT_KEYSRCOVERRIDE) != 0ul) {
        key = data->bltFX.ddckSrcColorkey.dwColorSpaceLowValue;
    } else if (keyed) {
        key = data->lpDDSrcSurface->ddckCKSrcBltLow;
    }
    bytes_per_pixel = v9x_hal->fb.bits_per_pixel >> 3;
    if (!v9x_copy_rect_valid(data->lpDDSrcSurface, data->rSrc,
                             bytes_per_pixel, &source_offset) ||
        !v9x_copy_rect_valid(data->lpDDDestSurface, data->rDest,
                             bytes_per_pixel, &destination_offset)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    wait = (data->dwFlags &
            (V9X_DDBLT_ASYNC | V9X_DDBLT_DONOTWAIT)) == 0ul;
    /* Read from the page leaving the screen, whose cursor is not part of
     * the program's picture. Not waited for: a copy that only reads it never
     * was, so the pointer is gone early here, not copied. */
    if (source_offset == v9x_present_retiring) {
        v9x_flip_cursor_settled();
    }
    if (!keyed &&
        v9x_blt_engine_shows(data, source_offset, destination_offset)) {
        *engine_used = V9X_BLT_ENGINE_SHOWN;
        v9x_shadow_mark_if_held(destination_offset, data->rDest,
                                bytes_per_pixel);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    ops = keyed ? 0 : v9x_engine32();
    if (ops != 0 && ops->validate_status()) {
        int outcome;
        int sampled;
        V9X_D3D_BLT_FLIP_RECORD record;

        /* No frame waits behind another in the card (blt_present.h). */
        if (v9x_blt_copy_ends_frame(data->dwFlags) && !v9x_blt_drain(wait)) {
            data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        sampled = v9x_note_engine_blt_flip_pending(&record, V9X_D3D_BLT_COPY,
                                                   destination_offset,
                                                   source_offset);
        if (!v9x_blt_flip_guard(destination_offset, wait)) {
            data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        outcome = ops->copy(data, source_offset, destination_offset,
                            bytes_per_pixel, wait);
        v9x_note_engine_blt_result(&record, sampled, outcome);

        if (outcome == V9X_BLT_BUSY) {
            data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        if (outcome == V9X_BLT_DONE) {
            *engine_used = 1;
            v9x_blt_settle_on_screen(data, destination_offset,
                                     source_offset, bytes_per_pixel);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    }

    /*
     * The guard the engine's copy has, for the same reason: this copy writes
     * the released buffer too, and it is on screen until the flip is done.
     * A keyed blit always comes this way. Slow reads hid it - 4% of
     * Moorfrosch's blits met a pending flip, and 27% once they were fast,
     * when its trucks began to flicker
     * (docs\issues\2026-12-29-keyed-blits-read-video-memory-by-the-byte.md).
     */
    if (!v9x_blt_flip_guard(destination_offset, wait) ||
        !v9x_blt_drain(wait)) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    v9x_d3d_cpu_access((const V9X_DD_SURFACE_LCL *)data->lpDDSrcSurface);
    v9x_d3d_cpu_access((const V9X_DD_SURFACE_LCL *)data->lpDDDestSurface);

    shadow = v9x_shadow_for(destination_offset);
    if (shadow == 0) {
        if (keyed) {
            v9x_cpu_copy_keyed_in(data,
                                  (const BYTE *)v9x_hal->fb.linear_base,
                                  source_offset,
                                  (BYTE *)v9x_hal->fb.linear_base,
                                  destination_offset, bytes_per_pixel, key);
        } else {
            v9x_cpu_copy(data, source_offset, destination_offset,
                         bytes_per_pixel);
        }
        v9x_shadow_mark_if_held(destination_offset, data->rDest,
                                bytes_per_pixel);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* Into the shadow, reading a visible source from the shadow as well
     * rather than across the bus - unless an engine left that source stale
     * there - then the rectangle out to the screen. */
    source_base = v9x_shadow_for(source_offset) != 0 &&
                  !v9x_shadow_rect_is_stale(source_offset, data->rSrc,
                                            bytes_per_pixel) ?
                      shadow : (const BYTE *)v9x_hal->fb.linear_base;
    if (keyed) {
        v9x_cpu_copy_keyed_in(data, source_base, source_offset, shadow,
                              destination_offset, bytes_per_pixel, key);
    } else {
        v9x_cpu_copy_in(data, source_base, source_offset, shadow,
                        destination_offset, bytes_per_pixel);
    }
    v9x_shadow_sync_rect(shadow, 1, destination_offset, data->rDest,
                         (DWORD)data->lpDDDestSurface->lpGbl->lPitch,
                         bytes_per_pixel);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Colour fill.
 *
 * Advertising DDCAPS_BLT makes the driver responsible for completing every
 * blit it admits: DDHAL_DRIVER_NOTHANDLED is reported to the application as
 * DDERR_UNSUPPORTED instead of being emulated. The engine paths below can
 * each decline a shape they cannot express, so a CPU fill through the mapped
 * aperture backstops them and the callback always succeeds.
 */
static DWORD v9x_colorfill_body(V9X_DDHAL_BLTDATA *data, int *engine_used)
{
    const DWORD allowed = V9X_DDBLT_COLORFILL | V9X_DDBLT_WAIT |
                          V9X_DDBLT_DONOTWAIT | V9X_DDBLT_ASYNC;
    DWORD bytes_per_pixel;
    DWORD offset;
    int wait;
    int outcome = V9X_BLT_DECLINED;
    const V9X_ENGINE32_OPS *ops;
    BYTE *shadow;

    if ((data->dwFlags & V9X_DDBLT_COLORFILL) == 0ul ||
        (data->dwFlags & ~allowed) != 0ul ||
        v9x_hal == 0 || (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        !v9x_depth_is_blittable(v9x_hal->fb.bits_per_pixel)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    bytes_per_pixel = v9x_hal->fb.bits_per_pixel >> 3;
    if (!v9x_fill_rect_valid(data, bytes_per_pixel, &offset) ||
        (DWORD)data->rDest[2] * bytes_per_pixel >
            (DWORD)data->lpDDDestSurface->lpGbl->lPitch) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    wait = (data->dwFlags &
            (V9X_DDBLT_ASYNC | V9X_DDBLT_DONOTWAIT)) == 0ul;

    /* Wider or taller than the engines take: the CPU fill below. */
    ops = v9x_fill_engine_fits(data) ? v9x_engine32() : 0;
    if (ops != 0 && ops->validate_status()) {
        V9X_D3D_BLT_FLIP_RECORD record;
        int sampled = v9x_note_engine_blt_flip_pending(
            &record, V9X_D3D_BLT_COLOR, offset, 0xfffffffful);

        if (!v9x_blt_flip_guard(offset, wait)) {
            data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        outcome = ops->fill(data, offset, bytes_per_pixel, wait);
        v9x_note_engine_blt_result(&record, sampled, outcome);
    }
    if (outcome == V9X_BLT_BUSY) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (outcome == V9X_BLT_DONE) {
        *engine_used = 1;
        v9x_blt_settle_on_screen(data, offset, V9X_SHADOW_NO_SOURCE,
                                 bytes_per_pixel);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* As the engine's fill: not into the buffer still on screen. */
    if (!v9x_blt_flip_guard(offset, wait) || !v9x_blt_drain(wait)) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    v9x_d3d_cpu_access((const V9X_DD_SURFACE_LCL *)data->lpDDDestSurface);
    v9x_cpu_fill(data, offset, bytes_per_pixel);
    /* A fill is all writes, so the shadow's copy is a second fill rather
     * than a copy out (see v9x_shadow_for). */
    shadow = v9x_shadow_for(offset);
    if (shadow != 0) {
        v9x_cpu_fill_in(data, shadow, offset, bytes_per_pixel);
    }
    v9x_shadow_mark_if_held(offset, data->rDest, bytes_per_pixel);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Depth fill.
 *
 * A depth clear is a solid fill of a 16-bit surface, so this is the colour
 * fill with three differences and no new engine code: the destination is the
 * Z buffer rather than the render target, the width of a pixel comes from the
 * engine's depth format rather than from the screen mode, and the value is
 * bltFX.dwFillDepth - the same DWORD as dwFillColor, which is why the engine
 * and the CPU fallback both serve it unchanged.
 *
 * Without DDCAPS_BLTDEPTHFILL the runtime clears a Z buffer by locking it and
 * writing every word from the CPU, once per frame, through the uncached
 * aperture. That cost is part of the 28.54 to 23.62 Kpolys/s that Final
 * Reality's 25-pixel figure lost when depth testing started actually
 * happening (docs\decisions\2026-08-30-virge-depth-fifo-reservation.md).
 *
 * The screen depth is deliberately NOT consulted. A depth surface is 16-bit
 * whatever the desktop is, and gating this on v9x_depth_is_blittable as the
 * colour fill does would refuse a legitimate depth clear on an 8- or 32-bpp
 * desktop for a reason that has nothing to do with the surface being filled.
 */
/*
 * The body, with which parts of a D24S8 cell to write (V9X_HAL_FILL_*) and
 * the stencil byte for the second. A surface without a stencil is filled
 * whole whatever `write` says, as it always was. On a stencil surface a
 * DDBLT_DEPTHFILL writes the depth alone (plan decision 2): the cell's
 * top byte is the stencil, and a depth clear that zeroed it would erase
 * every shadow volume's count between passes.
 */
static DWORD v9x_depthfill_cells(V9X_DDHAL_BLTDATA *data, int *engine_used,
                                 DWORD stencil, DWORD write);

static DWORD v9x_depthfill_body(V9X_DDHAL_BLTDATA *data, int *engine_used)
{
    return v9x_depthfill_cells(data, engine_used, 0ul, V9X_HAL_FILL_DEPTH);
}

static DWORD v9x_depthfill_cells(V9X_DDHAL_BLTDATA *data, int *engine_used,
                                 DWORD stencil, DWORD write)
{
    const DWORD allowed = V9X_DDBLT_DEPTHFILL | V9X_DDBLT_WAIT |
                          V9X_DDBLT_DONOTWAIT | V9X_DDBLT_ASYNC;
    DWORD bytes_per_pixel;
    DWORD offset;
    DWORD mask = 0ul;
    int wait;
    int outcome = V9X_BLT_DECLINED;
    const V9X_ENGINE32_OPS *ops;

    if ((data->dwFlags & ~allowed) != 0ul ||
        v9x_hal == 0 || (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        data->lpDDDestSurface == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* The destination has to actually be a depth surface. A caller that asks
     * for a depth fill of the primary is asking for the screen to be filled
     * with a Z value, and the answer to that is no rather than a rectangle of
     * garbage. */
    if ((data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    bytes_per_pixel = v9x_d3d_depth_bytes_per_pixel(data->lpDDDestSurface);
    if (bytes_per_pixel == 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* Refused above the engine's extent, as before the colour fill lost
     * the cap: a tiled depth buffer has no CPU fill to fall back on. */
    if (!v9x_fill_engine_fits(data) ||
        !v9x_fill_rect_valid(data, bytes_per_pixel, &offset) ||
        (DWORD)data->rDest[2] * bytes_per_pixel >
            (DWORD)data->lpDDDestSurface->lpGbl->lPitch) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    wait = (data->dwFlags &
            (V9X_DDBLT_ASYNC | V9X_DDBLT_DONOTWAIT)) == 0ul;
    /* The value on the full scale of the format, as the engine's depth
     * buffer holds it; both the engine fill and the CPU fill read it here. */
    data->bltFX.dwFillColor =
        v9x_d3d_depth_fill_value(data->bltFX.dwFillColor, bytes_per_pixel);

    /* A D24S8 cell: the parts asked for, depth and stencil where the
     * engine keeps them (v9x_d3d_zs_layout: stencil the top byte on
     * Gen3, the low byte on the FX 5200). Both is the plain fill of the
     * composed value; neither is nothing to do. */
    if (v9x_d3d_depth_has_stencil(data->lpDDDestSurface)) {
        DWORD depth_bits;
        DWORD stencil_bits;
        DWORD stencil_at;

        v9x_d3d_zs_layout(&depth_bits, &stencil_bits, &stencil_at);
        if ((write & V9X_HAL_FILL_DEPTH) != 0ul) {
            mask |= depth_bits;
        }
        if ((write & V9X_HAL_FILL_STENCIL) != 0ul) {
            mask |= stencil_bits;
        }
        if (mask == 0ul) {
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        data->bltFX.dwFillColor =
            (data->bltFX.dwFillColor & depth_bits) |
            ((stencil << stencil_at) & stencil_bits);
        if (mask == (depth_bits | stencil_bits)) {
            mask = 0ul;
        }
    }

    ops = v9x_engine32();
    if (ops != 0 && ops->validate_status() &&
        (mask == 0ul || ops->fill_masked != 0)) {
        V9X_D3D_BLT_FLIP_RECORD record;
        int sampled = v9x_note_engine_blt_flip_pending(
            &record, V9X_D3D_BLT_DEPTH, offset, 0xfffffffful);

        outcome = mask == 0ul
                      ? ops->fill(data, offset, bytes_per_pixel, wait)
                      : ops->fill_masked(data, offset, mask, wait);
        v9x_note_engine_blt_result(&record, sampled, outcome);
    }
    if (outcome == V9X_BLT_BUSY) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (outcome == V9X_BLT_DONE) {
        *engine_used = 1;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* A tiled depth buffer is not a linear array of words: the CPU fill
     * would scatter the value across the wrong pixels, so a fill the engine
     * declined - or a quarantined engine - fails instead. */
    if (v9x_d3d_depth_tiled()) {
        data->ddRVal = V9X_DDERR_GENERIC;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (!v9x_blt_drain(wait)) {
        data->ddRVal = V9X_DDERR_WASSTILLDRAWING;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (mask != 0ul) {
        v9x_cpu_fill_masked(data, offset, mask);
    } else {
        v9x_cpu_fill(data, offset, bytes_per_pixel);
    }
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * v9x_hal_depth_fill's D24S8 form, for Clear2: the depth, the stencil or
 * both of one rectangle, the other part of each cell kept. 1 when filled.
 */
int v9x_hal_depth_stencil_fill(V9X_DD_SURFACE_LCL *surface, LONG left,
                               LONG top, LONG right, LONG bottom,
                               DWORD value, DWORD stencil, DWORD write)
{
    V9X_DDHAL_BLTDATA data;
    BYTE *bytes = (BYTE *)&data;
    DWORD i;
    int engine_used = 0;

    for (i = 0ul; i < sizeof(data); ++i) {
        bytes[i] = 0u;
    }
    data.lpDDDestSurface = surface;
    data.rDest[0] = left;
    data.rDest[1] = top;
    data.rDest[2] = right;
    data.rDest[3] = bottom;
    data.dwFlags = V9X_DDBLT_DEPTHFILL | V9X_DDBLT_WAIT;
    data.bltFX.dwFillColor = value;
    if (surface == 0 ||
        v9x_depthfill_cells(&data, &engine_used, stencil, write) !=
            V9X_DDHAL_DRIVER_HANDLED) {
        return 0;
    }
    return data.ddRVal == V9X_DD_OK;
}

/*
 * One rectangle of a depth surface filled through the DDBLT_DEPTHFILL path
 * above: the engine where it can, the CPU fill where it declines. For
 * Clear2, the DX6 clear: on A8U4I5 (Rage XL, 2026-10-06) Half-Life's
 * per-frame Z clear arrived there instead of as this Blt, and done on the
 * CPU across PCI it took ~25 ms of an 81 ms frame, which was the whole of
 * the DDI 6 regression against DDI 5 on that card
 * (docs\probe\a8u4i5-rage-xl-pci-2026-10-06\README.md). value is on the
 * 16-bit full scale, as dwFillDepth is. 1 when the rectangle is filled.
 */
int v9x_hal_depth_fill(V9X_DD_SURFACE_LCL *surface, LONG left, LONG top,
                       LONG right, LONG bottom, DWORD value)
{
    V9X_DDHAL_BLTDATA data;
    BYTE *bytes = (BYTE *)&data;
    DWORD i;
    int engine_used = 0;

    for (i = 0ul; i < sizeof(data); ++i) {
        bytes[i] = 0u;
    }
    data.lpDDDestSurface = surface;
    data.rDest[0] = left;
    data.rDest[1] = top;
    data.rDest[2] = right;
    data.rDest[3] = bottom;
    data.dwFlags = V9X_DDBLT_DEPTHFILL | V9X_DDBLT_WAIT;
    data.bltFX.dwFillColor = value;
    if (surface == 0 ||
        v9x_depthfill_body(&data, &engine_used) !=
            V9X_DDHAL_DRIVER_HANDLED) {
        return 0;
    }
    return data.ddRVal == V9X_DD_OK;
}

/*
 * The colour twin of v9x_hal_depth_fill: one rectangle of a render target
 * through the DDBLT_COLORFILL path, the engine where it can, the CPU fill
 * where it declines. value is already in the surface's pixel format. For
 * Clear2's colour part (2026-10-07), on the same evidence as the depth part.
 */
int v9x_hal_color_fill(V9X_DD_SURFACE_LCL *surface, LONG left, LONG top,
                       LONG right, LONG bottom, DWORD value)
{
    V9X_DDHAL_BLTDATA data;
    BYTE *bytes = (BYTE *)&data;
    DWORD i;
    int engine_used = 0;

    for (i = 0ul; i < sizeof(data); ++i) {
        bytes[i] = 0u;
    }
    data.lpDDDestSurface = surface;
    data.rDest[0] = left;
    data.rDest[1] = top;
    data.rDest[2] = right;
    data.rDest[3] = bottom;
    data.dwFlags = V9X_DDBLT_COLORFILL | V9X_DDBLT_WAIT;
    data.bltFX.dwFillColor = value;
    if (surface == 0 ||
        v9x_colorfill_body(&data, &engine_used) !=
            V9X_DDHAL_DRIVER_HANDLED) {
        return 0;
    }
    return data.ddRVal == V9X_DD_OK;
}

static DWORD v9x_blt_body(V9X_DDHAL_BLTDATA *data, int *engine_used)
{
    if (data == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    data->ddRVal = V9X_DD_OK;
    /* Tested before the source-surface split: DDBLT_DEPTHFILL carries no
     * source, so it would otherwise fall into the colour fill, which refuses
     * it as an unknown flag - correct, but as NOTHANDLED rather than as the
     * fill it is. */
    if ((data->dwFlags & V9X_DDBLT_DEPTHFILL) != 0ul) {
        return v9x_depthfill_body(data, engine_used);
    }
    if (data->lpDDSrcSurface != 0) {
        return v9x_srccopy_body(data, engine_used);
    }
    return v9x_colorfill_body(data, engine_used);
}

/*
 * A program that presents by a copy to the whole screen never flips, so an
 * armed grab takes that copy as its flip: Half-Life in Direct3D, on the RTX
 * 3080 and the HD 4600. The sequence advances as a flip's does, for the
 * frame's draw list, and only while a grab is armed.
 */
static void v9x_frame_grab_blt(const V9X_DDHAL_BLTDATA *data)
{
    if (v9x_hal == 0 ||
        v9x_hal->d3d_diagnostics.frame_grab_remaining == 0ul ||
        data->lpDDSrcSurface == 0 || data->lpDDDestSurface == 0 ||
        v9x_surface_offset(data->lpDDDestSurface) != 0ul ||
        data->rDest[0] != 0l || data->rDest[1] != 0l ||
        data->rDest[2] != (LONG)v9x_hal->fb.width ||
        data->rDest[3] != (LONG)v9x_hal->fb.height) {
        return;
    }
    ++v9x_present_seq;
    v9x_frame_grab_flip(0ul);
}

DWORD __stdcall V9xHalBlt(V9X_DDHAL_BLTDATA *data)
{
    DWORD result;
    DWORD started = V9X_TIME_BEGIN();

    int engine_used = 0;

    v9x_trace_enter(V9X_TRACE_BLT, data != 0 ? data->dwFlags : 0ul);
    v9x_win16_sample(V9X_WIN16_SITE_BLT);
    V9X_DP2_RING_EVENT(V9X_DP2R_BLT, data != 0 ? data->dwFlags : 0ul, 0ul);
    /* A windowed present, a clear or a copy out of the target. */
    v9x_d3d_dp2_flush_pending();
    if (data != 0) {
        v9x_d3d_color_key_touch(data->lpDDDestSurface);
        v9x_d3d_alpha_mask_touch(data->lpDDDestSurface);
        /* A target an engine draws into a copy of its own layout: its
         * pixels back before the blit reads or writes them. */
        v9x_d3d_surface_access(
            (const V9X_DD_SURFACE_LCL *)data->lpDDSrcSurface, 0);
        v9x_d3d_surface_access(
            (const V9X_DD_SURFACE_LCL *)data->lpDDDestSurface, 1);
        v9x_d3d_surface_written(
            (const V9X_DD_SURFACE_LCL *)data->lpDDDestSurface);
        /* The clipped-blit tail is read and counted, never acted on: the
         * blit below still uses rDest alone, which is the behaviour this
         * measurement exists to judge (OpenGL plan Phase 0.3). */
        if (data->IsClipped != 0ul && v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.blt_clipped;
            v9x_hal->d3d_diagnostics.blt_clipped_rects_last = data->dwRectCnt;
            if (data->dwRectCnt >
                v9x_hal->d3d_diagnostics.blt_clipped_rects_max) {
                v9x_hal->d3d_diagnostics.blt_clipped_rects_max =
                    data->dwRectCnt;
            }
            v9x_hal->d3d_diagnostics.blt_clipped_last_dest =
                v9x_surface_offset(data->lpDDDestSurface);
        }
    }
    result = v9x_blt_body(data, &engine_used);
    if (v9x_convert_active() && data != 0 && data->lpDDDestSurface != 0 &&
        engine_used != V9X_BLT_ENGINE_SHOWN &&
        result == V9X_DDHAL_DRIVER_HANDLED && data->ddRVal == V9X_DD_OK) {
        v9x_convert_show(v9x_surface_offset(data->lpDDDestSurface),
                         data->rDest);
    }
    if (data != 0 && result == V9X_DDHAL_DRIVER_HANDLED &&
        data->ddRVal == V9X_DD_OK) {
        v9x_frame_grab_blt(data);
    }
    /* Three outcomes have to stay distinguishable, and ddRVal is DD_OK for
     * all of them: the engine executed the blit (BltEngine), the HAL
     * completed it on the CPU (Blt handled, no BltEngine), or the driver
     * declined it (Blt exit NOTHANDLED). The exit detail therefore records
     * the driver return, and the engine count is a separate counter because
     * GetBltStatus polling floods the trace ring after every blit. */
    if (engine_used) {
        v9x_trace_count(V9X_TRACE_BLT_ENGINE,
                        data != 0 ? data->bltFX.dwFillColor : 0ul);
    }
    v9x_trace_exit(V9X_TRACE_BLT, result);
    if (data != 0 && data->lpDDSrcSurface != 0) {
        V9X_TIME_END(V9X_TIME_BLT_COPY, started);
    } else {
        V9X_TIME_END(V9X_TIME_BLT_FILL, started);
    }
    return result;
}

DWORD __stdcall V9xHalGetBltStatus(V9X_DDHAL_GETBLTSTATUSDATA *data)
{
    int ready;
    const V9X_ENGINE32_OPS *ops = v9x_engine32();

    v9x_trace_count(V9X_TRACE_GETBLTSTATUS, data->dwFlags);
    V9X_DP2_RING_EVENT(V9X_DP2R_WAIT_FLIP, data->dwFlags, 2ul);
    if (ops == 0 || !ops->ready()) {
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (data->dwFlags == V9X_DDGBS_CANBLT) {
        ready = ops->can_blt();
    } else if (data->dwFlags == V9X_DDGBS_ISBLTDONE) {
        /* An engine that has never been validated has issued nothing, so
         * "is the blit done" is not this driver's question to answer. On the
         * Trio64 this test is its plain readiness check and is already true.
         * The idle poll is non-blocking, which on the ViRGE is the same
         * status-register read this branch always did. */
        if (!ops->status_validated()) {
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        ready = ops->wait_idle(0);
    } else {
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    data->ddRVal = ready ? V9X_DD_OK : V9X_DDERR_WASSTILLDRAWING;
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xHalWaitForVerticalBlank(
    V9X_DDHAL_WAITFORVERTICALBLANKDATA *data)
{
    DWORD spins;

    v9x_trace_count(V9X_TRACE_WAITFORVBLANK, data->dwFlags);
    V9X_DP2_RING_EVENT(V9X_DP2R_SCAN_LINE, data->dwFlags, 0ul);
    switch (data->dwFlags) {
    case V9X_DDWAITVB_I_TESTVB:
        data->bIsInVB = v9x_in_vblank() ? 1ul : 0ul;
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    case V9X_DDWAITVB_BLOCKBEGIN:
        spins = V9X_VBLANK_SPIN_LIMIT;
        while (v9x_in_vblank() && spins-- != 0ul) {
        }
        spins = V9X_VBLANK_SPIN_LIMIT;
        while (!v9x_in_vblank() && spins-- != 0ul) {
        }
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    case V9X_DDWAITVB_BLOCKEND:
        spins = V9X_VBLANK_SPIN_LIMIT;
        while (!v9x_in_vblank() && spins-- != 0ul) {
        }
        spins = V9X_VBLANK_SPIN_LIMIT;
        while (v9x_in_vblank() && spins-- != 0ul) {
        }
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    default:
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
}

/*
 * How many of shared->modes[] to publish, or 0 to refuse the whole block.
 *
 * The mode table used to be a third hardcoded copy of the same seven rows that
 * the family C table and the INF already stated, compiled into a HAL that
 * cannot see which family it is running under - so the Matrox build, whose
 * family offers one mode, published seven. The 16-bit side owns the list now,
 * because it is the side that knows the family, and this end only checks that
 * what it was handed fits.
 */
static DWORD v9x_published_mode_count(const V9X_DD_SHARED *shared)
{
    if (shared->mode_count == 0ul ||
        shared->mode_count > (DWORD)V9X_DD_MODE_COUNT) {
        return 0ul;
    }
    return shared->mode_count;
}

/* Nonzero when the CPU has a TSC (ddhal_internal.h). */
int v9x_hal_tsc = 0;

#define V9X_EFLAGS_ID   0x00200000ul
#define V9X_CPUID1_TSC  0x00000010ul

static int v9x_detect_cpuid1(void)
{
    DWORD original = v9x_read_eflags();
    DWORD toggled;

    v9x_write_eflags(original ^ V9X_EFLAGS_ID);
    toggled = v9x_read_eflags();
    v9x_write_eflags(original);
    if (((toggled ^ original) & V9X_EFLAGS_ID) == 0ul) {
        return 0;
    }
    return v9x_cpuid0_eax() >= 1ul;
}

static int v9x_detect_tsc(void)
{
    return v9x_detect_cpuid1() &&
           (v9x_cpuid1_edx() & V9X_CPUID1_TSC) != 0ul;
}

int v9x_hal_stream_read = 0;

/* The CPU has the instruction and Windows has SSE on. An older mini-VDD or
 * 16-bit driver never sets the flag, and the DWORD reads stay. */
static int v9x_detect_stream_read(void)
{
    return v9x_hal != 0 && (v9x_hal->fb.flags & V9X_DD_FB_OS_SSE) != 0ul &&
           v9x_detect_cpuid1() &&
           (v9x_cpuid1_ecx() & V9X_CPUID1_ECX_SSE41) != 0ul;
}

/*
 * What the chip's engine says it cannot do on this machine goes out of its
 * capabilities before anything is published from them. The 16-bit side
 * leaves the same out when it refreshes the record (dd16.c), but not when
 * it stamps it before DriverInit, so a later session may have it back. One
 * that arrives here without the capability keeps what was withheld: were it
 * dropped, that refresh would claim an engine nothing here describes.
 */
static void v9x_withhold_caps(V9X_DD_SHARED *shared)
{
    const V9X_ENGINE32_OPS *ops = v9x_engine32();
    DWORD withheld = ops != 0 && ops->caps_withheld != 0 ?
                     ops->caps_withheld() : 0ul;

    /* The GT 630's engine, given up, leaves no table to ask. Nor is there
     * one before the 16-bit side has mapped it, which takes nothing away. */
    if (ops == 0 && v9x_gf108_failed()) {
        withheld = V9X_DD_ENGINE_CAP_D3D;
    }
    if ((shared->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D_SOFTWARE) !=
        0ul) {
        shared->caps_withheld = 0ul;
        return;
    }
    shared->caps_withheld = withheld | (shared->caps_withheld &
                                        ~shared->engine.engine_caps);
    shared->engine.engine_caps &= ~shared->caps_withheld;
}

DWORD __stdcall DriverInit(DWORD context)
{
    V9X_DD_SHARED *shared = (V9X_DD_SHARED *)context;
    V9X_DD_SHARED *previous = v9x_hal;
    DWORD mode_count;
    int drained;

    if (shared == 0 || shared->dwSize != sizeof(V9X_DD_SHARED) ||
        shared->abi != V9X_DD_SHARED_ABI) {
        return 0ul;
    }
    /* Refuse alongside the dwSize/abi check rather than publishing an empty or
     * overlong mode list: a DDHALINFO whose dwNumModes does not describe
     * lpModeInfo is worse than no driver object, and the 16-bit side already
     * treats a failed DriverInit as driverinit-pending. */
    mode_count = v9x_published_mode_count(shared);
    if (mode_count == 0ul) {
        return 0ul;
    }
    /* Do not erase an asynchronous completion just because a mode change
     * delivered a new shared block. The old mapping is still the active
     * v9x_hal here; drain it before publishing the replacement and resetting
     * this process's completion state. */
    if (previous != 0 &&
        previous->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        drained = v9x_d3d_i9xx_render_drain(1);
        while (drained == V9X_RENDER_DRAIN_BUSY) {
            drained = v9x_d3d_i9xx_render_drain(1);
        }
    }
    v9x_hal = shared;
    (void)v9x_debug_on();
    /* A game's own mode change arrives here inside exclusive mode, with a
     * block the 16-bit side has just filled: the hold goes into it too. */
    v9x_present_publish_hold();
    v9x_hal_tsc = v9x_detect_tsc();
    v9x_hal_stream_read = v9x_detect_stream_read();
    /* The fault filter, kept beneath the program's own (ddhal_watch.c), and
     * this process's watch record if it attached before any v9x_hal. */
    v9x_watch_install_filter();
    v9x_watch_publish();
    /* The Win16 mutex instrument: resolved from this process's KERNEL32
     * mapping, which is the same in every process. */
    v9x_win16_resolve();
    v9x_win16_publish();
    /* A new mode is a new scanout: a flip left pending across the switch
     * would wait for a retrace of a timing that no longer exists. intel63
     * answered 54,688 Flips with WASSTILLDRAWING after a mode change. */
    v9x_flip_state = V9X_FLIP_IDLE;
    v9x_flip_pending_polls = 0ul;
    v9x_flip_untracked = 0ul;
    /* And the completion channel: a new session brings the status page up
     * again and proves it again (review R3). */
    v9x_d3d_i9xx_reset();
    /* And the render interface's generation: every surface description an
     * ICD built before this point may name memory the new mode reuses. */
    v9x_d3d_render_new_session();
    ++v9x_surface_generation;
    /* And the flip buffers the engine placed: the mode change rebuilt the
     * heap their blocks came from (d3d_place.c). */
    v9x_d3d_place_flip_forget();
    v9x_logo_forget();
    /* And the scanout readings, whose PIPESTAT boundary is per session: a
     * baseline taken once per DLL lifetime would let the next run's mode
     * change contaminate the underrun measurement. */
    v9x_scanout_reset();
    v9x_trace_enter(V9X_TRACE_DRIVERINIT, (DWORD)shared);

    /*
     * When this happened, so the slow start can be bracketed.
     *
     * 3DMark99 is reported slow to open and nothing has ever measured a
     * duration: intel96 could say it created 405 textures and destroyed
     * 4,336 surfaces against 806 creations, and not how long any of it took.
     * Three stamps against the dump's own DumpUptimeMs bound the intervals
     * without timing anything directly - driver ready, first Direct3D
     * context, first flip.
     */
    /*
     * The FIRST init, not the last. This wrote unconditionally until
     * intel96's successor read 415,339 here against 39,723 for the first
     * Direct3D context - later than the event it is meant to precede,
     * because a mode change runs DriverInit again and overwrote it. A
     * bracket whose left edge moves is not a bracket.
     */
    if (shared->d3d_diagnostics.uptime_driver_init == 0ul) {
        shared->d3d_diagnostics.uptime_driver_init = GetTickCount();
    }
    /* Every init, not the first: a HAL replaced without a reboot is the
     * one a report needs named, and the 16-bit side's stamp beside it
     * still says what the boot started with. */
    v9x_diag_copy_text(shared->identity.hal_build,
                       V9X_VERSION_STRING " " V9X_BUILD_ID,
                       (v9x_u32)V9X_DIAG_BUILD_BYTES);

    shared->info.dwSize = sizeof(V9X_DDHALINFO);
    shared->info.dwNumModes = mode_count;
    /*
     * GETDRIVERINFOSET, which this driver has never set.
     *
     * DirectDraw calls GetDriverInfo only when the flag is present, so the
     * entry point published two lines below has never once been called:
     * intel96 read DriverInfoCalls as zero in all three captures, and the
     * GUID_D3DCallbacks2 answer behind V9X_C3_SERVE_D3D_CALLBACKS2 has
     * therefore never executed.
     *
     * It matters beyond that path. GUID_D3DExtendedCaps is where a DirectX
     * 6 application's texture limits and texture-operation caps come from,
     * and with the driver never asked the runtime supplies its own defaults.
     * What 3DMark99 was told about this device was not this driver's answer.
     *
     * Declining an unknown GUID with dwActualSize zero is the documented
     * answer for "not supported", which is what V9xHalGetDriverInfo already
     * does, so turning the channel on does not commit to serving anything.
     * DriverInfoCalls and DriverInfoLast will now say what the runtime asks
     * for, which is what decides whether answering any of it is worth doing.
     */
    shared->info.dwFlags = V9X_DDHALINFO_ISPRIMARYDISPLAY |
                           V9X_DDHALINFO_GETDRIVERINFOSET;
    shared->info.dwMonitorFrequency = 60ul;
    /* The 16-bit side stamps the owning selector immediately before
     * DDHAL_SetInfo; a flat DLL base is not a valid DDRAW16 instance. */
    shared->info.hInstance = 0ul;
    shared->info.GetDriverInfo = (V9X_DD_CODE_PTR)V9xHalGetDriverInfo;
    shared->info.lpD3DGlobalDriverData = (DWORD)&shared->d3d_global;
    shared->info.lpD3DHALCallbacks = (DWORD)&shared->d3d_callbacks;
    shared->info.lpDDExeBufCallbacks = 0;

    shared->info.vmiData.dwFlags = 0ul;
    shared->info.vmiData.dwOffscreenAlign = 8ul;
    shared->info.vmiData.dwOverlayAlign = 8ul;
    shared->info.vmiData.dwTextureAlign = 8ul;
    shared->info.vmiData.dwZBufferAlign = 8ul;
    shared->info.vmiData.dwAlphaAlign = 8ul;
    /* An engine that addresses surfaces from a coarser boundary asks for
     * it, so the surfaces DirectDraw places are ones it can fill and copy
     * (V9X_ENGINE32_OPS.surface_align). */
    {
        const V9X_ENGINE32_OPS *engine = v9x_engine32();

        if (engine != 0 && engine->surface_align > 8ul) {
            shared->info.vmiData.dwOffscreenAlign = engine->surface_align;
            shared->info.vmiData.dwOverlayAlign = engine->surface_align;
            shared->info.vmiData.dwAlphaAlign = engine->surface_align;
        }
    }
    shared->info.vmiData.dwNumHeaps = 1ul;

    shared->info.ddCaps.dwSize = sizeof(V9X_DDCORECAPS);
    shared->info.ddCaps.dwCaps = V9X_DDCAPS_3D | V9X_DDCAPS_GDI |
                                 V9X_DDCAPS_BLT | V9X_DDCAPS_BLTCOLORFILL |
                                 V9X_DDCAPS_BLTDEPTHFILL |
                                 V9X_DDCAPS_COLORKEY;
    /*
     * Source colour keys on blits, served on the CPU by v9x_srccopy_body
     * for every family. Without the cap DirectDraw refused any keyed
     * video-memory surface, and the runtime's copy of a keyed DirectX 6
     * managed texture with it: Croc drew untextured on every family
     * (docs\issues\2026-11-29-colour-keyed-managed-textures-never-upload.md).
     * Destination keys and key ranges are not claimed, so DirectDraw keeps
     * emulating those.
     */
    shared->info.ddCaps.dwCKeyCaps = V9X_DDCKEYCAPS_SRCBLT;
    /*
     * DDCAPS_BLTCOLORFILL on its own is inert: without DDCAPS_BLT the runtime
     * never dispatches the Blt callback at all, which is why the bounded
     * colour fill added in 2026-08-11-virge-engine-foundation.md had never
     * executed. Claiming DDCAPS_BLT additionally requires ROP3 SRCCOPY
     * (0xcc) in dwRops or the runtime discards the whole HAL - see
     * docs/issues/2026-08-14-directdraw-hal-nohardware.md. dwRops[6] bit 12
     * is SRCCOPY (0xcc = 6 * 32 + 12); dwRops[7] bit 16 is PATCOPY (0xf0),
     * the ROP the colour fill implements.
     *
     * DDCAPS_BLTDEPTHFILL is claimed here for the whole binary, like every
     * other cap in this word, and hidden for a chip that cannot serve it by
     * the same two gates the D3D tables use: dd16.c narrows dwCaps for a
     * family whose engine_caps lack D3D, and v9x_depthfill_body declines at
     * call time when the fitted chip has no depth format. Publishing it
     * unconditionally is safe for the same reason publishing the D3D tables
     * is - see v9x_d3d_publish - and it cannot be chip-selected here anyway,
     * because DriverInit runs before the 16-bit side has described anything.
     */
    /*
     * Surfaces wider than the primary. Without this bit DirectDraw refuses a
     * video-memory surface wider than the display (DDRAW.H:1840), and the
     * Direct3D 8 runtime reports that as D3DERR_DRIVERINTERNALERROR: 3DMark
     * 2001 SE's Advanced Pixel Shader asks for a 1024x512 render-target
     * texture and failed so at 640x480 on the GMA 950 and the HD 4600 alike,
     * with 27 MiB free on the latter (2026-11-12-gen3-aps-call-log.md). The
     * heap is linear (dd16.c), so width costs nothing a taller surface of the
     * same bytes does not.
     */
    shared->info.ddCaps.dwCaps2 = V9X_DDCAPS2_WIDESURFACES;
    shared->info.ddCaps.dwRops[6] = 0x00001000ul;
    shared->info.ddCaps.dwRops[7] = 0x00010000ul;
    shared->info.ddCaps.ddsCaps = V9X_DDSCAPS_3DDEVICE |
                                  V9X_DDSCAPS_OFFSCREENPLAIN |
                                  V9X_DDSCAPS_FLIP |
                                  V9X_DDSCAPS_PRIMARYSURFACE |
                                  V9X_DDSCAPS_TEXTURE |
                                  V9X_DDSCAPS_COMPLEX |
                                  V9X_DDSCAPS_MIPMAP |
                                  V9X_DDSCAPS_ZBUFFER;
    /*
     * Which depths a Z buffer may be created at. DDSCAPS_ZBUFFER above says
     * the driver understands depth surfaces at all; this says what to make
     * one out of, and DirectDraw consults it before allocating one in video
     * memory. It was never assigned, so it read as zero - no acceptable
     * depth - which is why an attached Z surface could not reach the driver
     * however completely the rest of the Z path was written. The Windows 98
     * DDK's ViRGE driver sets the same value at DDDRV.C:706.
     *
     * DDBD_16 and nothing else: the S3D unit's depth path is 16-bit
     * throughout, which is also what dwDeviceZBufferBitDepth advertises on
     * the Direct3D side.
     */
    shared->info.ddCaps.dwZBufferBitDepths = V9X_DDBD_16;
    shared->info.ddCaps.dwVidMemTotal =
        shared->fb.vram_bytes - shared->fb.visible_bytes;
    shared->info.ddCaps.dwVidMemFree = shared->info.ddCaps.dwVidMemTotal;

    shared->dd_callbacks.dwSize = sizeof(V9X_DDHAL_DDCALLBACKS);
    shared->dd_callbacks.dwFlags = V9X_DDHAL_CB32_CREATESURFACE |
                                   V9X_DDHAL_CB32_CANCREATESURFACE |
                                   V9X_DDHAL_CB32_WAITFORVERTICALBLANK |
                                   V9X_DDHAL_CB32_SETEXCLUSIVEMODE |
                                   V9X_DDHAL_CB32_FLIPTOGDISURFACE;
    shared->dd_callbacks.CreateSurface =
        (V9X_DD_CODE_PTR)V9xHalCreateSurface;
    shared->dd_callbacks.CanCreateSurface =
        (V9X_DD_CODE_PTR)V9xHalCanCreateSurface;
    shared->dd_callbacks.WaitForVerticalBlank =
        (V9X_DD_CODE_PTR)V9xHalWaitForVerticalBlank;
    shared->dd_callbacks.SetExclusiveMode =
        (V9X_DD_CODE_PTR)V9xHalSetExclusiveMode;
    shared->dd_callbacks.FlipToGDISurface =
        (V9X_DD_CODE_PTR)V9xHalFlipToGDISurface;

    shared->surface_callbacks.dwSize = sizeof(V9X_DDHAL_DDSURFACECALLBACKS);
    shared->surface_callbacks.dwFlags =
        V9X_DDHAL_SURFCB32_DESTROYSURFACE |
        V9X_DDHAL_SURFCB32_FLIP | V9X_DDHAL_SURFCB32_GETFLIPSTATUS |
        V9X_DDHAL_SURFCB32_LOCK | V9X_DDHAL_SURFCB32_UNLOCK |
        V9X_DDHAL_SURFCB32_BLT | V9X_DDHAL_SURFCB32_ADDATTACHEDSURFACE |
        V9X_DDHAL_SURFCB32_GETBLTSTATUS | V9X_DDHAL_SURFCB32_SETCOLORKEY |
        V9X_DDHAL_SURFCB32_UPDATEOVERLAY |
        V9X_DDHAL_SURFCB32_SETOVERLAYPOSITION;
    /* Published for every engine, as the others are: DirectDraw calls them
     * only for a driver that claims DDCAPS_OVERLAY, which dd16.c does for
     * the Cezanne alone, and each declines anywhere else. */
    shared->surface_callbacks.UpdateOverlay =
        (V9X_DD_CODE_PTR)V9xHalUpdateOverlay;
    shared->surface_callbacks.SetOverlayPosition =
        (V9X_DD_CODE_PTR)V9xHalSetOverlayPosition;
    shared->surface_callbacks.DestroySurface =
        (V9X_DD_CODE_PTR)V9xHalDestroySurface;
    shared->surface_callbacks.SetColorKey =
        (V9X_DD_CODE_PTR)V9xHalSetColorKey;
    shared->surface_callbacks.Flip = (V9X_DD_CODE_PTR)V9xHalFlip;
    shared->surface_callbacks.GetFlipStatus =
        (V9X_DD_CODE_PTR)V9xHalGetFlipStatus;
    shared->surface_callbacks.Lock = (V9X_DD_CODE_PTR)V9xHalLock;
    shared->surface_callbacks.Unlock = (V9X_DD_CODE_PTR)V9xHalUnlock;
    shared->surface_callbacks.Blt = (V9X_DD_CODE_PTR)V9xHalBlt;
    shared->surface_callbacks.AddAttachedSurface =
        (V9X_DD_CODE_PTR)V9xHalAddAttachedSurface;
    shared->surface_callbacks.GetBltStatus =
        (V9X_DD_CODE_PTR)V9xHalGetBltStatus;

    shared->palette_callbacks.dwSize =
        sizeof(V9X_DDHAL_DDPALETTECALLBACKS);
    shared->palette_callbacks.dwFlags = 0ul;

    shared->execute_buffer_callbacks.dwSize =
        sizeof(V9X_DDHAL_DDEXEBUFCALLBACKS);
    shared->execute_buffer_callbacks.dwFlags =
        V9X_DDHAL_EXEBUFCB32_CANCREATE |
        V9X_DDHAL_EXEBUFCB32_CREATE |
        V9X_DDHAL_EXEBUFCB32_DESTROY |
        V9X_DDHAL_EXEBUFCB32_LOCK |
        V9X_DDHAL_EXEBUFCB32_UNLOCK;
    shared->execute_buffer_callbacks.CanCreateExecuteBuffer =
        (V9X_DD_CODE_PTR)V9xExeBufCanCreate;
    shared->execute_buffer_callbacks.CreateExecuteBuffer =
        (V9X_DD_CODE_PTR)V9xExeBufCreate;
    shared->execute_buffer_callbacks.DestroyExecuteBuffer =
        (V9X_DD_CODE_PTR)V9xExeBufDestroy;
    shared->execute_buffer_callbacks.LockExecuteBuffer =
        (V9X_DD_CODE_PTR)V9xExeBufLock;
    shared->execute_buffer_callbacks.UnlockExecuteBuffer =
        (V9X_DD_CODE_PTR)V9xExeBufUnlock;
    /*
     * Video-memory vertex and index buffers, only for an engine that reads
     * them in place (d3d_vbres.c; docs\decisions\
     * 2026-12-22-gcn-resident-vb-route-a-works.md). Without EXECUTEBUFFER
     * DirectDraw refuses such a buffer before any driver call, and the
     * runtime keeps them in system memory; every other engine stays so,
     * since one it read by the CPU from video memory cost 3DMark03 a
     * factor of ten. dd16.c hands DDRAW16 the table; with no flags it
     * names no callback.
     */
    if (v9x_d3d_vbres_claimed() || v9x_d3d_exebuf_claimed()) {
        shared->info.ddCaps.ddsCaps |= V9X_DDSCAPS_EXECUTEBUFFER;
    } else {
        shared->execute_buffer_callbacks.dwFlags = 0ul;
    }

    v9x_withhold_caps(shared);
    v9x_d3d_publish(shared);

    shared->cb32.Flip = (DWORD)V9xHalFlip;
    shared->cb32.GetFlipStatus = (DWORD)V9xHalGetFlipStatus;
    shared->cb32.Lock = (DWORD)V9xHalLock;
    shared->cb32.Unlock = (DWORD)V9xHalUnlock;
    shared->cb32.WaitForVerticalBlank =
        (DWORD)V9xHalWaitForVerticalBlank;
    shared->cb32.flags = 0ul;

    /* Trio64 shares the S3 scanout/vblank controls but not the ViRGE new-MMIO
     * or S3D engines. The chipset is not known here: DriverInit runs from
     * DDRAW's DDGET32BITDRIVERNAME escape, before the 16-bit side has
     * refreshed the engine descriptor. The 16-bit driver therefore owns the
     * per-chipset clamp and applies it immediately before DDHAL_SetInfo. */

    shared->hInstance = V9X_HAL_BASE;
    shared->driver_init_done = 1ul;
    v9x_trace_exit(V9X_TRACE_DRIVERINIT, 1ul);
    return 1ul;
}

BOOL __stdcall V9xHalEntry(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    /* How each program using the HAL ends (ddhal_watch.c). A non-null
     * reserved at detach means the process is exiting, not FreeLibrary. */
    if (reason == DLL_PROCESS_ATTACH) {
        v9x_watch_attach(instance);
        v9x_soft_rows_loading();
    } else if (reason == DLL_PROCESS_DETACH) {
        v9x_watch_detach(reserved != 0);
        v9x_soft_rows_unloading(reserved != 0);
    }
    /* Keep the linker-visible reference to the build marker. */
    return v9x_hal_build_id[0] != '\0';
}
