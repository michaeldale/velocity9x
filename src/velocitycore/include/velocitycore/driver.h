#ifndef VELOCITYCORE_DRIVER_H
#define VELOCITYCORE_DRIVER_H

#include "velocitycore/velcore.h"

/*
 * How velcore.lib and other VxDs talk to VELCORE.VXD. Programs use velcore.h.
 *
 * velcore.lib is inside programs that will not be rebuilt. Version 1 is frozen as
 * 0.1.0 published it: nothing here may move, change its meaning or go away. To add:
 *   - a new field goes at the end of its structure. Each starts with its size.
 *     The driver takes shorter ones and treats what is missing as zero. Longer
 *     ones are taken if what it does not know is zero, and refused if not.
 *   - the driver fills only as much of an answer as the caller has room for,
 *     and sets its size to that.
 *   - a new request, flag or feature gets a new number and a VC_FEATURE_ bit.
 *     Unknown ones are refused, and the library then works without.
 * tests\host\test_interface.c holds the numbers of version 1.
 */

#define VC_DIOC_OPEN 32       /* in: api version. out: vc_open_reply */
#define VC_DIOC_INFO 33       /* out: VC_INFO */
#define VC_DIOC_ALLOC 34      /* in: bytes, flags. out: address, physical */
#define VC_DIOC_FREE 35       /* in: address */
#define VC_DIOC_REGISTER 36   /* in: address, bytes */
#define VC_DIOC_UNREGISTER 37 /* in: address. ERROR_BUSY: ask again */
#define VC_DIOC_SUBMIT 38     /* in: vc_submit. out: result. VC_PENDING: started */
#define VC_DIOC_WAKE 39       /* in: slot of a core thread */
#define VC_DIOC_MEMORY_TYPES 41 /* in: 1 begin, 0 look, 2 give up.
                                * ERROR_BUSY: look again */
#define VC_DIOC_CANCEL 40     /* in: slot, and 1: only if not begun */
#define VC_DIOC_WAIT_FOR 42   /* in: address, value, most us. Core 0 sleeps in MWAIT
                               * until the word holds the value. ERROR_TIMEOUT: not
                               * yet. ERROR_NOT_SUPPORTED: no MWAIT, ask no more */
/* A client is one open handle. Closing it, or the program ending, closes it. */

/*
 * One for each job a client can have, in memory the program, the driver and
 * the workers share. A program can write to its own, so the driver and workers
 * never act on what they read here, beyond waking a thread or stopping it.
 */
#define VC_SLOT_FREE 0ul
#define VC_SLOT_CLAIMED 1ul /* by the program, before it asks the driver */
#define VC_SLOT_WAITING 2ul
#define VC_SLOT_RUNNING 3ul
#define VC_SLOT_FINISHED 4ul
struct vc_slot {
    volatile vc_u32 state;
    volatile vc_u32 result;
    VC_FAULT_PLACE fault;
    volatile vc_u32 worker;
    volatile vc_u32 cycles;
    /* for a core thread. Offsets are used in src\worker\worker32.asm */
    volatile vc_u32 signal;   /* 20h: raised when there is work */
    volatile vc_u32 stop;     /* 24h */
    volatile vc_u32 sleeping; /* 28h: the worker needs VC_DIOC_WAKE, or MWAIT */
    volatile vc_u32 pause;    /* 2Ch: the driver wants it at a safe point */
    vc_u32 pad[4];
};

struct vc_open_reply {
    vc_u32 bytes;
    vc_u32 api_version;    /* the driver's own */
    struct vc_slot *slots;
    vc_u32 slot_count;
    vc_u32 slot_bytes;     /* from one to the next. May grow */
    void *scratch;         /* for the library, where the workers can reach it */
    vc_u32 scratch_bytes;
    vc_u32 mwait;          /* a write to vc_slot.signal wakes a thread by itself */
    vc_u32 features;       /* VC_FEATURE_* */
    vc_u32 stack_bytes;    /* of a ring 3 job */
    vc_u32 reserved[6];
};
#define VC_OPEN_REPLY_V1 64 /* the sizes of version 1 */
#define VC_SUBMIT_V1 44
#define VC_INFO_V1 544
#define VC_DRIVER_TABLE_V1 52

#define VC_SUBMIT_THREAD 1ul   /* no time limit, and it may wait */
#define VC_ANY_SLOT 0xFFFFFFFFul /* for VxDs */

typedef void(__cdecl *VC_CALLBACK)(void *reference, const struct vc_slot *slot);

struct vc_submit {
    vc_u32 bytes;
    vc_u32 slot;
    vc_u32 flags;
    VC_FUNCTION fn;
    void *arg;
    vc_u32 needs;
    vc_u32 limit_ms;
    vc_u32 x87_control;
    vc_u32 mxcsr;
    /* VxDs only. Called on core 0 as a global event, up to 20 ms after the job
     * ended; the slot is free after it returns. A driver that cannot wait that
     * long looks at the slot itself, for example at its next interrupt. Without
     * a callback the VxD frees the slot: state = VC_SLOT_FREE. */
    VC_CALLBACK callback;
    void *reference;
};

/* Executed on a worker with EAX set to one of these. */
#define VC_WORKER_INTERRUPT 0x3E
#define VC_CALL_FINISHED 0ul
#define VC_CALL_WAIT 1ul /* ECX: the last signal count seen. EAX = 1: stop */
/* Any other number returns EAX = 0xFFFFFFFF. */

/*
 * For other VxDs: Get_DDB by the name "VELCORE ", then DDB_Reference_Data
 * points to this. Their jobs run in ring 0, under the same rules. All but
 * submit, wake and cancel may block, so call them as a thread.
 * Errors are Win32 codes; 0 is success.
 */
struct vc_driver_table {
    vc_u32 bytes;
    vc_u32 api_version;
    /* Set reply->bytes, and info->bytes, before the call. */
    vc_u32(__cdecl *open)(vc_u32 api_version, vc_u32 *client,
                          struct vc_open_reply *reply);
    vc_u32(__cdecl *close)(vc_u32 client);
    vc_u32(__cdecl *info)(VC_INFO *info);
    vc_u32(__cdecl *alloc)(vc_u32 client, vc_u32 bytes, vc_u32 flags,
                           void **address, vc_u32 *physical);
    vc_u32(__cdecl *free)(vc_u32 client, void *address);
    /* 21, ERROR_NOT_READY: a page is not in memory. Touch it and ask again. */
    vc_u32(__cdecl *register_memory)(vc_u32 client, void *address, vc_u32 bytes);
    vc_u32(__cdecl *unregister_memory)(vc_u32 client, void *address);
    /* The result, as vcSubmit. Sets submit->slot if it was VC_ANY_SLOT. */
    vc_u32(__cdecl *submit)(vc_u32 client, struct vc_submit *submit);
    vc_u32(__cdecl *wake)(vc_u32 client, vc_u32 slot);
    vc_u32(__cdecl *cancel)(vc_u32 client, vc_u32 slot);
    /* As VC_DIOC_MEMORY_TYPES. */
    vc_u32(__cdecl *memory_types)(vc_u32 client, vc_u32 begin);
};

#endif
