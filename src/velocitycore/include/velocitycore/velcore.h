#ifndef VELOCITYCORE_VELCORE_H
#define VELOCITYCORE_VELCORE_H

/*
 * VelocityCore for 32-bit programs and DLLs on Windows 9x. Link velcore.lib, or with
 * MinGW libvelcore.a.
 *
 * Work runs on processor cores Windows does not use. With no driver or no
 * spare core the same calls run it on the normal processor, so a program needs
 * one code path.
 *
 * Code that runs on another core must be written for it. It may use only:
 *   - its own stack (32 KB)
 *   - memory from vcAlloc, or registered with vcRegister
 *   - code and data of the module that called vcOpen, which is registered by it
 *     (not with vcOpenEx and VC_OPEN_NO_MODULE)
 * It must not call Windows, the C runtime's input, output or memory functions,
 * or a DLL. Doing so ends the job with VC_FAULT. Compile it without stack
 * checks (Open Watcom: -s), because those use FS, which is empty on a worker. With GCC
 * use -fno-tree-loop-distribute-patterns, or it may call MSVCRT.DLL for a plain loop.
 * It starts with the caller's x87 precision and rounding, but with x87 errors
 * masked: a division by zero gives infinity. It must not unmask them. On some
 * processors Windows would blame, and end, the program on the normal processor.
 *
 * Compatibility. A program built with version 1 works with every later driver,
 * and with none: then everything runs on the normal processor. A later driver
 * adds features; ask for them with vcHas, not by the driver's version.
 * Version 1 is frozen as 0.1.0 published it: nothing in it changes or goes away.
 */

#include "velocitycore/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VC_API_VERSION 0x00010000ul /* major << 16 | minor */

/* For vcHas. */
#define VC_FEATURE_MEMORY_TYPES 1ul /* vcMemoryTypesChanged does something */
#define VC_FEATURE_WAIT_FOR 2ul      /* vcWaitFor can give the core up */

/* Results. Zero means it has not finished. */
#define VC_PENDING 0ul
#define VC_DONE 1ul
#define VC_FAULT 2ul       /* it broke a rule above; see VC_JOB.fault */
#define VC_TIMEOUT 3ul     /* it ran past its limit and was ended */
#define VC_LOST 4ul        /* the core was taken away, or went wrong */
#define VC_UNSUPPORTED 5ul /* nothing here can run it */
#define VC_CANCELLED 6ul

/* What code needs from a core. Windows 9x does not save AVX registers, so
 * VC_NEED_AVX is never met on the normal processor, and for now not on any. */
#define VC_NEED_MMX 1ul
#define VC_NEED_SSE 2ul
#define VC_NEED_SSE2 4ul
#define VC_NEED_AVX 8ul
#define VC_NEED_AVX2 16ul

typedef struct VC_CLIENT VC_CLIENT;
typedef struct VC_THREAD VC_THREAD;
typedef void(__cdecl *VC_FUNCTION)(void *arg);
typedef void(__cdecl *VC_PARALLEL_FUNCTION)(void *arg, vc_u32 index);
typedef void(__cdecl *VC_THREAD_FUNCTION)(VC_THREAD *self, void *arg);

#define VC_WORKER_CORE 0ul
#define VC_WORKER_THREAD 1ul      /* a hyperthread; shares a core with a worker */
#define VC_WORKER_BOOT_THREAD 2ul /* a hyperthread of the normal processor */

#define VC_INFO_WORKERS 16
typedef struct VC_INFO {
    vc_u32 bytes;          /* set this first */
    vc_u32 driver_version; /* major << 16 | minor << 8 | patch. 0: no driver */
    vc_u32 workers;
    vc_u32 reason;         /* why there are none; vcReason gives the text */
    vc_u32 core0_features; /* VC_NEED_* */
    vc_u32 cycles_per_us;
    vc_u32 driver_features; /* VC_FEATURE_* */
    vc_u32 reserved;
    struct {
        vc_u32 kind;       /* VC_WORKER_* */
        vc_u32 features;   /* VC_NEED_* */
        vc_u32 jobs;       /* finished, of any client */
        vc_u32 faults;
        vc_u32 busy_low;   /* cycles spent in jobs, 64 bits */
        vc_u32 busy_high;
        vc_u32 reserved[2];
    } worker[VC_INFO_WORKERS];
} VC_INFO;

/* Where a job went wrong. A Windows call shows as vector 14 with `address`
 * equal to `eip`: the code it jumped to is not there for a worker. */
typedef struct VC_FAULT_PLACE {
    vc_u32 vector; /* processor exception: 13 protection, 14 page, 6 opcode... */
    vc_u32 error;
    vc_u32 eip;
    vc_u32 address; /* for vector 14, what it tried to reach */
} VC_FAULT_PLACE;

typedef struct VC_JOB {
    VC_FUNCTION fn;
    void *arg;
    vc_u32 needs;          /* VC_NEED_*, 0 for plain code */
    VC_FUNCTION fn_plain;  /* same work without `needs`; may be 0 */
    vc_u32 limit_ms;       /* 0: 2000. It is ended after this long */
    /* filled in by the library */
    vc_u32 result;
    vc_u32 worker;         /* which ran it. 0xFFFFFFFF: the normal processor */
    vc_u32 cycles;         /* how long it ran on a worker, at most 0xFFFFFFFF */
    VC_FAULT_PLACE fault;
    vc_u32 slot;
} VC_JOB;

/* Always works, unless memory runs out; there may be 0 workers. 0: failed.
 * A client belongs to the process that opened it, and its vcAlloc memory goes
 * when it closes, or when that process ends. A DLL shared by several processes
 * opens one for each. */
VC_CLIENT *__cdecl vcOpen(vc_u32 api_version);
/* vcOpen with flags; unknown ones are refused (0). VC_OPEN_NO_MODULE leaves out
 * the module: only the library's own code is registered, and the program
 * registers with vcRegister the code and data its jobs and core threads use.
 * For a large DLL that needs a small part of itself on the workers. Register
 * whole code sections, not single functions: a compiler may end one function in
 * another's code (Open Watcom does). VirtualQuery of a function gives its
 * section from that page on; from AllocationBase it covers the section. */
#define VC_OPEN_NO_MODULE 1ul
VC_CLIENT *__cdecl vcOpenEx(vc_u32 api_version, vc_u32 flags);
void __cdecl vcClose(VC_CLIENT *client); /* ends its jobs and core threads */
int __cdecl vcGetInfo(VC_CLIENT *client, VC_INFO *info);
const char *__cdecl vcReason(vc_u32 reason);
int __cdecl vcHas(VC_CLIENT *client, vc_u32 feature);

/* Memory every core can reach, at the same address in every program. */
#define VC_ALLOC_CONTIGUOUS 1ul /* physically in one piece, for hardware */
void *__cdecl vcAlloc(VC_CLIENT *client, vc_u32 bytes);
void *__cdecl vcAllocEx(VC_CLIENT *client, vc_u32 bytes, vc_u32 flags, vc_u32 *physical);
int __cdecl vcFree(VC_CLIENT *client, void *memory);

/* Lets jobs use memory the program already has. It is locked in place, in
 * whole pages. vcUnregister waits for this client's jobs to finish and its core
 * threads to reach vcThreadWait. Unregister before freeing the memory. */
int __cdecl vcRegister(VC_CLIENT *client, void *memory, vc_u32 bytes);
int __cdecl vcUnregister(VC_CLIENT *client, void *memory);

/*
 * For display drivers. After changing the MTRRs or the PAT of the normal
 * processor, for example to make video memory write-combining, this gives the
 * other cores the same settings. Waits for running jobs to finish and core
 * threads to reach vcThreadWait. Memory registered before a page table change
 * must be registered again. Without this a worker sees write-combined memory
 * as uncached: it works, many times slower. 0: not done within 5 seconds.
 */
int __cdecl vcMemoryTypesChanged(VC_CLIENT *client);

/* Starts a job. The VC_JOB must stay until it has finished. With no worker it
 * runs here, before this returns. Gives job->result: VC_PENDING if started. */
vc_u32 __cdecl vcSubmit(VC_CLIENT *client, VC_JOB *job);
/* Waits up to timeout_ms. VC_PENDING: it is still going. 0 only looks. */
vc_u32 __cdecl vcWait(VC_CLIENT *client, VC_JOB *job, vc_u32 timeout_ms);
vc_u32 __cdecl vcCancel(VC_CLIENT *client, VC_JOB *job);

/* Calls fn(arg, 0) to fn(arg, count - 1), shared between the workers and this
 * processor. Returns when all are done, with the worst result. `needs` and
 * `fn_plain` as for a job. */
vc_u32 __cdecl vcParallelFor(VC_CLIENT *client, VC_PARALLEL_FUNCTION fn, void *arg,
                     vc_u32 count, vc_u32 needs, VC_PARALLEL_FUNCTION fn_plain);

/*
 * A core thread keeps a core until it returns. With no worker it is a normal
 * Windows thread. Its loop:
 *     while (vcThreadWait(self)) { do all the work there is in your queue }
 * Work may have been added before the wait, so it must look at its queue each
 * time. vcThreadStart gives 0 if no core is free and `needs` cannot be met here.
 */
VC_THREAD *__cdecl vcThreadStart(VC_CLIENT *client, VC_THREAD_FUNCTION fn, void *arg,
                         vc_u32 needs);
void __cdecl vcThreadSignal(VC_THREAD *thread); /* there is work */
/*
 * How long vcThreadWait looks for a signal, in microseconds, before its core
 * sleeps. A signal seen while looking costs about a hundred cycles; waking a
 * sleeping core costs a few thousand more. Make it longer than the gap between
 * pieces of work to keep the thread awake; 0 sleeps at once. Looking keeps a
 * real core busy, which costs nothing else, but on a hyperthread it slows the
 * other thread of that core. VC_SPIN_DEFAULT: 200 us, or 5 us if any worker is
 * a hyperthread. At most 1 second. Any time, from any thread.
 */
#define VC_SPIN_DEFAULT 0xFFFFFFFFul
void __cdecl vcThreadSpin(VC_THREAD *thread, vc_u32 us);
/* 0: still going. Otherwise its result, and `thread` is gone. Asks it to stop,
 * and ends it after timeout_ms. */
vc_u32 __cdecl vcThreadStop(VC_THREAD *thread, vc_u32 timeout_ms);
vc_u32 __cdecl vcThreadResult(VC_THREAD *thread); /* VC_PENDING while it runs */
int __cdecl vcThreadOnWorker(const VC_THREAD *thread);

/* Only for the thread itself. Sleeps until signalled. 0: it must return. */
int __cdecl vcThreadWait(VC_THREAD *self);

/* These work between cores. A lock never sleeps: hold it for a few
 * instructions only. */
void __cdecl vcLock(volatile vc_u32 *lock); /* 0 is free */
void __cdecl vcUnlock(volatile vc_u32 *lock);
vc_u32 __cdecl vcAdd(volatile vc_u32 *value, vc_u32 add); /* gives the old value */
void __cdecl vcRelax(void); /* call it in a loop that waits for another core */

/*
 * Waits until *address == value, for at most timeout_ms. 1: it does, 0: not
 * yet. For the normal processor, waiting for a worker that is its own
 * hyperthread (VC_WORKER_BOOT_THREAD): a loop of vcRelax there slows the
 * worker. With VC_FEATURE_WAIT_FOR the driver sleeps in MWAIT until the word is
 * written, at most 1 ms at a time. Otherwise, and where the workers are other
 * cores, it loops with vcRelax. `address` must be readable by the program and
 * 4-byte aligned. Write the word last, after the results it stands for.
 */
int __cdecl vcWaitFor(VC_CLIENT *client, const volatile vc_u32 *address, vc_u32 value,
                      vc_u32 timeout_ms);

#ifdef __cplusplus
}
#endif

#endif
