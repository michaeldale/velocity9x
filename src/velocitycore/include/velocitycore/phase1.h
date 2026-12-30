#ifndef VELOCITYCORE_PHASE1_H
#define VELOCITYCORE_PHASE1_H

#include "velocitycore/select.h"
#include "velocitycore/types.h"

/*
 * What the test tool asks VELCORE.VXD about starting and stopping cores. Not
 * the programming interface; that is velcore.h.
 */

#define VELCORE_DIOC_CORES_START 16 /* in: velcore_start_request */
#define VELCORE_DIOC_CORES_STOP 17
#define VELCORE_DIOC_CORES_REPORT 18 /* out: velcore_cores_report */
#define VELCORE_DIOC_CORES_PING 19   /* in: worker number. Wakes it, waits */
#define VELCORE_DIOC_CORES_BREAK 20  /* in: worker number, then one of: */
#define VELCORE_BREAK_FAULT 3ul      /* read an address that is not mapped */
#define VELCORE_BREAK_HANG 4ul       /* never come back */

/* Results of start and stop. */
#define VELCORE_OK 0ul
#define VELCORE_NO_CPUID 1ul      /* no CPUID, MSRs or time-stamp counter */
#define VELCORE_ONE_CORE 2ul      /* nothing else to start */
#define VELCORE_X2APIC 3ul        /* the BIOS left it in a mode not supported */
#define VELCORE_NO_APIC 4ul       /* it could not be switched on */
#define VELCORE_NO_MEMORY 5ul
#define VELCORE_NO_ANSWER 6ul     /* there were cores to start, none did */
#define VELCORE_NOT_PARKED 7ul    /* a core did not confirm that it stopped */
#define VELCORE_BUSY 8ul
#define VELCORE_NOT_STARTED 9ul
#define VELCORE_SWITCHED_OFF 10ul /* in the settings */
#define VELCORE_OTHER_DRIVER 11ul /* GLSMP, smp.vxd, APEMU or w9xSMP has the cores */
#define VELCORE_SUSPENDED 12ul

#define VELCORE_SLEEP_AUTO 0ul  /* MWAIT if it works, else HLT */
#define VELCORE_SLEEP_HALT 1ul
#define VELCORE_SLEEP_MWAIT 2ul /* even if its line size is not given. Test only */

struct velcore_start_request {
    vc_u32 bytes;
    vc_u32 policy;     /* VC_POLICY_* */
    vc_u32 limit;      /* most workers wanted */
    vc_u32 wait_us;    /* how long one core gets to answer. 0: the default */
    vc_u32 sleep;      /* VELCORE_SLEEP_* */
};

#define VELCORE_WORKER_NONE 0ul /* did not answer */
#define VELCORE_WORKER_STARTING 1ul
#define VELCORE_WORKER_IDLE 2ul
#define VELCORE_WORKER_STOPPED 3ul
#define VELCORE_WORKER_FAULTED 4ul
#define VELCORE_WORKER_BUSY 5ul

struct velcore_worker_report {
    vc_u32 apic_id;
    vc_u32 kind;
    vc_u32 state;
    vc_u32 stage;     /* how far the core got: 0 nothing to 3 running */
    vc_u32 start_us;  /* from the first startup IPI to running */
    vc_u32 wakes;
    vc_u32 done;
    vc_u32 different; /* MTRR and PAT values that had to be changed */
    vc_u32 remaining; /* of those, still not equal to core 0's */
    vc_u32 vector;
    vc_u32 error;
    vc_u32 eip;
    vc_u32 cr2;
};

struct velcore_cores_report {
    vc_u32 bytes;
    vc_u32 running;
    vc_u32 result;       /* of the last start or stop */
    vc_u32 source;       /* VC_SOURCE_* of the workers chosen */
    vc_u32 count;        /* entries in worker[] */
    vc_u32 left_out;     /* hyperthreads not used */
    vc_u32 mwait;        /* workers sleep with MWAIT, not HLT */
    vc_u32 boot_apic_id;
    vc_u32 apic_was_on;  /* Windows had left core 0's APIC on */
    vc_u32 apic_version;
    vc_u32 cycles_per_us;
    vc_u32 rom_halt;     /* address of the HLT loop used to park, or 0 */
    vc_u32 starts;
    vc_u32 stops;
    vc_u32 parked;       /* by the last stop */
    vc_u32 forced;       /* of those, with INIT because they did not react */
    vc_u32 slowest_start_us; /* since the driver was loaded */
    vc_u32 slowest_ping_us;
    vc_u32 blocks_kept;  /* allocations that could not be freed */
    struct velcore_worker_report worker[VC_MAX_WORKERS];
};

struct velcore_ping_result {
    vc_u32 bytes;
    vc_u32 result; /* 1: the worker answered */
    vc_u32 cycles;
};

#endif
