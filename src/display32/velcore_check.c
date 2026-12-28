/*
 * The VelocityCore trial's check, exported for V9XVCP.EXE
 * (tools\diag\velcore_probe_win32.c): can a worker run code of this module,
 * at its shared address, and write video memory? Compiled in only with
 * V9X_VELOCITYCORE.
 */
#include "ddhal_internal.h"

#ifdef V9X_VELOCITYCORE

#include "velocitycore/velcore.h"

typedef struct v9x_vcore_check {
    v9x_u32 *report;
    volatile v9x_u16 *surface;
    v9x_u32 pitch;
    v9x_u32 rows;
} V9X_VCORE_CHECK;

static v9x_u32 v9x_vcore_check_constant = 0x56394856ul;

static void __cdecl v9x_vcore_check_code(void *argument)
{
    V9X_VCORE_CHECK *check = (V9X_VCORE_CHECK *)argument;

    check->report[0] = v9x_vcore_check_constant;
    check->report[1] = (v9x_u32)v9x_vcore_check_code;
}

static void __cdecl v9x_vcore_check_surface(void *argument)
{
    V9X_VCORE_CHECK *check = (V9X_VCORE_CHECK *)argument;
    v9x_u32 row;
    v9x_u32 x;

    for (row = 0ul; row < check->rows; ++row) {
        volatile v9x_u16 *out = (volatile v9x_u16 *)
            ((volatile v9x_u8 *)check->surface + row * check->pitch);

        for (x = 0ul; x < check->pitch / 2ul; ++x) {
            out[x] = (v9x_u16)(row * 251ul + x * 7ul + 1ul);
        }
    }
}

/*
 * Runs two jobs on a worker from the HAL's own code and reports:
 *  0 workers, 1 reason, 2 job a's result, 3 its worker, 4 its constant seen,
 *  5 its address, 6 registration of the surface, 7 job b's result, 8 its
 *  worker, 9 to 12 job b's fault, 13 cells of the surface that are wrong.
 * `surface` is locked video memory, `pitch` bytes wide.
 */
DWORD __stdcall V9xVelocityCoreCheck(void *surface, DWORD pitch, DWORD rows,
                                     DWORD *out)
{
    static const VC_JOB empty;
    VC_CLIENT *client = vcOpen(VC_API_VERSION);
    V9X_VCORE_CHECK *check;
    v9x_u32 *report;
    VC_INFO info;
    VC_JOB job;
    DWORD row;
    DWORD x;

    if (client == 0) {
        return 0ul;
    }
    info.bytes = sizeof(info);
    (void)vcGetInfo(client, &info);
    out[0] = info.workers;
    out[1] = info.reason;
    check = (V9X_VCORE_CHECK *)vcAlloc(client, sizeof(*check) + 64ul);
    if (check == 0) {
        vcClose(client);
        return 0ul;
    }
    report = (v9x_u32 *)(check + 1);
    report[0] = 0ul;
    report[1] = 0ul;
    check->report = report;
    check->surface = (volatile v9x_u16 *)surface;
    check->pitch = pitch;
    check->rows = rows;

    job = empty;
    job.fn = v9x_vcore_check_code;
    job.arg = check;
    (void)vcSubmit(client, &job);
    out[2] = vcWait(client, &job, 5000ul);
    out[3] = job.worker;
    out[4] = report[0] == v9x_vcore_check_constant ? 1ul : 0ul;
    out[5] = report[1];

    out[6] = (DWORD)vcRegister(client, surface, pitch * rows);
    job = empty;
    job.fn = v9x_vcore_check_surface;
    job.arg = check;
    (void)vcSubmit(client, &job);
    out[7] = vcWait(client, &job, 5000ul);
    out[8] = job.worker;
    out[9] = job.fault.vector;
    out[10] = job.fault.error;
    out[11] = job.fault.eip;
    out[12] = job.fault.address;
    out[13] = 0ul;
    for (row = 0ul; row < rows; ++row) {
        const volatile v9x_u16 *in = (const volatile v9x_u16 *)
            ((const volatile v9x_u8 *)surface + row * pitch);

        for (x = 0ul; x < pitch / 2ul; ++x) {
            if (in[x] != (v9x_u16)(row * 251ul + x * 7ul + 1ul)) {
                ++out[13];
            }
        }
    }
    (void)vcUnregister(client, surface);
    (void)vcFree(client, check);
    vcClose(client);
    return 1ul;
}

#else

/* Open Watcom refuses an empty translation unit. */
typedef int v9x_velcore_check_not_built;

#endif
