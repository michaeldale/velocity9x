/*
 * velcore.lib, and libvelcore.a for MinGW: the programming interface in velcore.h.
 * Needs only KERNEL32.
 *
 * Functions from `job_code` on to the end of the file also run on workers, so
 * they call nothing of Windows there.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocitycore/driver.h"
#include "velocitycore/phase1.h"
#include "cpu.h"

#define NO_SLOT 0xFFFFFFFFul
#define SPIN_WAIT 2000ul  /* looks at a result this often before giving way */
/* How long vcThreadWait looks for a signal before the core sleeps. A wake costs
 * about 2,000 cycles more than a signal seen while looking (Atom N280,
 * docs/decisions/2026-12-18-glidulator-performance-review.md). On a hyperthread
 * looking slows the other thread of the core, so it is short there. */
#define THREAD_SPIN_CORE_US 200ul
#define THREAD_SPIN_THREAD_US 5ul
#define THREAD_SPIN_MOST_US 1000000ul
#define UNREGISTER_MS 5000ul
#define MAX_PARTS 64
#define WAIT_FOR_SPIN 64ul /* vcWaitFor looks this often before it gives way */

struct VC_THREAD {
    struct vc_slot *slot; /* 0: it is a Windows thread */
    VC_THREAD_FUNCTION fn;
    void *arg;
    volatile vc_u32 seen;
    VC_CLIENT *client;
    vc_u32 number; /* slot number */
    volatile vc_u32 spin; /* cycles vcThreadWait looks before sleeping */
    /* as a Windows thread */
    HANDLE event;
    HANDLE thread;
    volatile LONG stop;
    volatile LONG finished;
};

/* One vcParallelFor. In memory the workers reach. Every core writes `next` and
 * reads the others for each piece, so `next` has a cache line to itself. */
struct parallel {
    volatile vc_u32 next;
    vc_u32 pad1[15];
    volatile vc_u32 used;
    vc_u32 count;
    vc_u32 run; /* indexes a core takes at once; see plan_runs */
    void *arg;
    VC_PARALLEL_FUNCTION fn;
    vc_u32 pad2[11];
};
#define RUN_MOST 16ul
#define RUN_SHARE 64ul

struct shared { /* after the slots, in the same page */
    struct parallel parallel[4];
    struct VC_THREAD thread[VC_INFO_WORKERS];
};

struct VC_CLIENT {
    HANDLE driver;
    struct vc_slot *slots;
    vc_u32 slot_count;
    vc_u32 slot_bytes;
    vc_u32 driver_features;
    struct shared *shared;
    vc_u32 mwait;
    vc_u32 features; /* of the normal processor */
    vc_u32 cpu_features;
    vc_u32 workers;
    vc_u32 reason;
    vc_u32 looked; /* when it last tried although there were no workers */
    vc_u32 sibling; /* a worker is the other hyperthread of the normal processor */
    vc_u32 hyperthreads; /* a worker shares its core with another processor */
    vc_u32 cycles_per_us;
};

static void __cdecl job_code(void *arg);
static void __cdecl thread_code(void *arg);
static void plan_runs(struct parallel *p, vc_u32 count, vc_u32 drawers);
static void take_runs(struct parallel *p, VC_PARALLEL_FUNCTION fn);

static void clear(void *to, vc_u32 bytes)
{
    vc_u8 *t = (vc_u8 *)to;

    while (bytes--) {
        *t++ = 0;
    }
}

/* The driver says how far apart they are. */
static struct vc_slot *slot_at(VC_CLIENT *client, vc_u32 index)
{
    return (struct vc_slot *)((vc_u8 *)client->slots + index * client->slot_bytes);
}

static DWORD ask(VC_CLIENT *client, DWORD code, void *in, DWORD in_bytes, void *out,
                 DWORD out_bytes)
{
    DWORD got = 0;

    return DeviceIoControl(client->driver, code, in, in_bytes, out, out_bytes, &got, NULL)
               ? 0 : GetLastError();
}

/* ---- memory ---- */

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int ends_with(const char *path, const char *name)
{
    int p = lstrlenA(path);
    int n = lstrlenA(name);
    int i;

    if (p < n) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (lower(path[p - n + i]) != name[i]) {
            return 0;
        }
    }
    return 1;
}

static int has_word(const char *path, const char *word)
{
    int i;

    for (i = lstrlenA(path); i >= lstrlenA(word); i--) {
        char cut = path[i];
        int found;

        ((char *)path)[i] = 0;
        found = ends_with(path, word);
        ((char *)path)[i] = cut;
        if (found) {
            return 1;
        }
    }
    return 0;
}

/* Windows itself, which a worker must never run. This catches mistakes; it is
 * not protection. KernelEx puts its own DLLs between a program and Windows. */
static int is_windows(void *base)
{
    static const char *const names[] = {
        "\\kernel32.dll", "\\user32.dll", "\\gdi32.dll", "\\advapi32.dll",
        "\\shell32.dll", "\\ole32.dll", "\\comctl32.dll", "\\winmm.dll",
        "\\msvcrt.dll", "\\ddraw.dll", "\\ntdll.dll", "\\wsock32.dll", "\\ws2_32.dll"
    };
    char path[MAX_PATH + 1];
    int i;

    if (!GetModuleFileNameA((HMODULE)base, path, MAX_PATH)) {
        return 0;
    }
    path[MAX_PATH] = 0;
    for (i = 0; i < (int)(sizeof names / sizeof names[0]); i++) {
        if (ends_with(path, names[i])) {
            return 1;
        }
    }
    return has_word(path, "\\kernelex\\");
}

/* Has Windows fetch the pages that are not in memory. The driver must not: see
 * lock_present in jobs.c. */
static void fetch(vc_u32 address, vc_u32 bytes)
{
    MEMORY_BASIC_INFORMATION m;
    vc_u32 last = address + (bytes - 1);
    vc_u32 at = address & ~4095ul;

    while (at <= last && at < 0xC0000000ul && VirtualQuery((void *)at, &m, sizeof m) &&
           m.RegionSize) {
        vc_u32 end = (vc_u32)m.BaseAddress + (m.RegionSize - 1);

        if (m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
            for (; at <= end && at <= last; at += 4096) {
                touch(at);
            }
        }
        at = end + 1;
    }
}

static int register_range(VC_CLIENT *client, vc_u32 address, vc_u32 bytes)
{
    vc_u32 in[2];
    DWORD error;
    int tries = 0;

    in[0] = address;
    in[1] = bytes;
    do { /* Windows can take a page away again in between */
        fetch(address, bytes);
        error = ask(client, VC_DIOC_REGISTER, in, sizeof in, NULL, 0);
    } while (error == ERROR_NOT_READY && ++tries < 10);
    return error == 0;
}

/* Registers the module this code is linked into: its code, data and constants. */
static int register_module(VC_CLIENT *client)
{
    MEMORY_BASIC_INFORMATION m;
    vc_u32 base;
    vc_u32 at;
    vc_u32 from = 0;

    if (!VirtualQuery((void *)job_code, &m, sizeof m)) {
        return 0;
    }
    base = (vc_u32)m.AllocationBase;
    for (at = base; VirtualQuery((void *)at, &m, sizeof m) &&
                    (vc_u32)m.AllocationBase == base && m.RegionSize;
         at += m.RegionSize) {
        int usable = m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD));

        if (usable && !from) {
            from = at;
        }
        if (!usable && from) {
            if (!register_range(client, from, at - from)) {
                return 0;
            }
            from = 0;
        }
    }
    return !from || register_range(client, from, at - from);
}

int __cdecl vcRegister(VC_CLIENT *client, void *memory, vc_u32 bytes)
{
    MEMORY_BASIC_INFORMATION m;
    vc_u32 at = (vc_u32)memory;
    vc_u32 last = at + bytes - 1;

    if (!client || !bytes || last < at) {
        return 0;
    }
    if (client->driver == INVALID_HANDLE_VALUE) {
        return 1;
    }
    while (VirtualQuery((void *)at, &m, sizeof m) && m.RegionSize) {
        vc_u32 end = (vc_u32)m.BaseAddress + m.RegionSize - 1;

        if (m.AllocationBase && is_windows(m.AllocationBase)) {
            SetLastError(ERROR_ACCESS_DENIED);
            return 0;
        }
        if (end >= last || end + 1 == 0) {
            break;
        }
        at = end + 1;
    }
    return register_range(client, (vc_u32)memory, bytes);
}

static int take_back(VC_CLIENT *client, DWORD code, void *memory)
{
    DWORD began = GetTickCount();
    DWORD error;
    vc_u32 in = (vc_u32)memory;

    while ((error = ask(client, code, &in, sizeof in, NULL, 0)) == ERROR_BUSY) {
        if (GetTickCount() - began > UNREGISTER_MS) {
            in = 0; /* lets the core threads go on */
            ask(client, VC_DIOC_UNREGISTER, &in, sizeof in, NULL, 0);
            SetLastError(ERROR_BUSY);
            return 0;
        }
        Sleep(1);
    }
    return error == 0;
}

int __cdecl vcUnregister(VC_CLIENT *client, void *memory)
{
    if (!client || !memory) {
        return 0;
    }
    return client->driver == INVALID_HANDLE_VALUE ||
           take_back(client, VC_DIOC_UNREGISTER, memory);
}

void *__cdecl vcAllocEx(VC_CLIENT *client, vc_u32 bytes, vc_u32 flags, vc_u32 *physical)
{
    vc_u32 in[2];
    vc_u32 out[2];

    if (physical) {
        *physical = 0;
    }
    if (!client || !bytes) {
        return NULL;
    }
    if (client->driver == INVALID_HANDLE_VALUE) {
        return flags ? NULL : VirtualAlloc(NULL, bytes, MEM_RESERVE | MEM_COMMIT,
                                           PAGE_EXECUTE_READWRITE);
    }
    in[0] = bytes;
    in[1] = flags;
    if (ask(client, VC_DIOC_ALLOC, in, sizeof in, out, sizeof out)) {
        return NULL;
    }
    if (physical) {
        *physical = out[1];
    }
    return (void *)out[0];
}

void *__cdecl vcAlloc(VC_CLIENT *client, vc_u32 bytes)
{
    return vcAllocEx(client, bytes, 0, NULL);
}

int __cdecl vcFree(VC_CLIENT *client, void *memory)
{
    if (!client || !memory) {
        return 0;
    }
    return client->driver == INVALID_HANDLE_VALUE
               ? VirtualFree(memory, 0, MEM_RELEASE)
               : take_back(client, VC_DIOC_FREE, memory);
}

/* ---- clients ---- */

/*
 * The library's code, all of it: from `clear`, the first function in this file,
 * to `vcRelax`, the last. Not only job_code onwards: Open Watcom ends a function
 * in another one's epilogue when they match (job_code and vcLock return through
 * code before job_code; seen with wdis, 18 Dec 2026). If the order is not as
 * expected, the whole module is registered instead. GCC keeps the order with
 * -fno-toplevel-reorder; scripts\build-mingw.ps1 checks that it did.
 */
static int register_library(VC_CLIENT *client)
{
    vc_u32 first = (vc_u32)clear;
    vc_u32 last = (vc_u32)vcRelax + 16; /* PAUSE and RET */

    if (first > (vc_u32)job_code || (vc_u32)job_code > last || last - first > 65536ul) {
        return register_module(client);
    }
    return register_range(client, first, last - first);
}

VC_CLIENT *__cdecl vcOpen(vc_u32 api_version)
{
    return vcOpenEx(api_version, 0);
}

VC_CLIENT *__cdecl vcOpenEx(vc_u32 api_version, vc_u32 flags)
{
    VC_CLIENT *client;
    struct vc_open_reply reply;
    VC_INFO info;

    if (api_version >> 16 != VC_API_VERSION >> 16 || (flags & ~VC_OPEN_NO_MODULE)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    client = (VC_CLIENT *)VirtualAlloc(NULL, sizeof *client, MEM_RESERVE | MEM_COMMIT,
                                       PAGE_READWRITE);
    if (!client) {
        return NULL;
    }
    client->driver = CreateFileA("\\\\.\\VELCORE", 0, 0, NULL, 0, 0, NULL);
    client->reason = VELCORE_NOT_STARTED;
    if (client->driver != INVALID_HANDLE_VALUE) {
        DWORD error;

        clear(&reply, sizeof reply); /* an older driver fills in less */
        clear(&info, sizeof info);
        error = ask(client, VC_DIOC_OPEN, &api_version, sizeof api_version, &reply,
                    sizeof reply);
        if (!error) {
            client->slots = reply.slots;
            client->slot_count = reply.slot_count;
            client->mwait = reply.mwait;
            client->slot_bytes = reply.slot_bytes;
            client->driver_features = reply.features;
            client->shared = (struct shared *)reply.scratch;
            if (sizeof(struct shared) > reply.scratch_bytes) {
                error = ERROR_INSUFFICIENT_BUFFER;
            } else if ((error = ask(client, VC_DIOC_INFO, NULL, 0, &info, sizeof info)) == 0 &&
                       !(flags & VC_OPEN_NO_MODULE ? register_library(client)
                                                   : register_module(client))) {
                error = GetLastError() ? GetLastError() : 1;
            } else if (!error) {
                vc_u32 i;

                client->workers = info.workers;
                client->features = info.core0_features;
                client->reason = info.reason;
                client->cycles_per_us = info.cycles_per_us ? info.cycles_per_us : 1000ul;
                for (i = 0; i < info.workers && i < VC_INFO_WORKERS; i++) {
                    if (info.worker[i].kind == VC_WORKER_BOOT_THREAD) {
                        client->sibling = 1;
                    }
                    if (info.worker[i].kind != VC_WORKER_CORE) {
                        client->hyperthreads = 1;
                    }
                }
            }
        }
        if (error) { /* an older or newer driver: as if there were none */
            CloseHandle(client->driver);
            client->driver = INVALID_HANDLE_VALUE;
        }
        SetLastError(error);
    }
    if (client->driver == INVALID_HANDLE_VALUE) {
        client->workers = 0;
        client->slots = NULL;
        client->shared = (struct shared *)VirtualAlloc(
            NULL, sizeof(struct shared), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!client->shared) {
            VirtualFree(client, 0, MEM_RELEASE);
            return NULL;
        }
    }
    return client;
}

void __cdecl vcClose(VC_CLIENT *client)
{
    int i;

    if (!client) {
        return;
    }
    for (i = 0; i < VC_INFO_WORKERS; i++) {
        if (client->shared->thread[i].client) {
            vcThreadStop(&client->shared->thread[i], 2000);
        }
    }
    if (client->driver != INVALID_HANDLE_VALUE) {
        CloseHandle(client->driver);
    } else {
        VirtualFree(client->shared, 0, MEM_RELEASE);
    }
    VirtualFree(client, 0, MEM_RELEASE);
}

int __cdecl vcGetInfo(VC_CLIENT *client, VC_INFO *info)
{
    if (!client || !info || info->bytes != sizeof *info) {
        return 0;
    }
    clear(info, sizeof *info);
    info->bytes = sizeof *info;
    info->reason = VELCORE_NOT_STARTED;
    if (client->driver != INVALID_HANDLE_VALUE) {
        DWORD error = ask(client, VC_DIOC_INFO, NULL, 0, info, sizeof *info);

        info->bytes = sizeof *info; /* an older driver sets its own, shorter size */
        if (error) {
            return 0;
        }
        client->workers = info->workers;
        client->reason = info->reason;
    }
    return 1;
}

const char *__cdecl vcReason(vc_u32 reason)
{
    static const char *const text[] = {
        "ready", "the processor is too old", "there is only one processor core",
        "the BIOS uses x2APIC mode, which is not supported",
        "the local APIC could not be switched on", "out of memory",
        "the other cores did not answer", "a core could not be parked", "busy",
        "the driver is not installed or not running", "switched off in VCPANEL",
        "another multi-core driver is loaded", "the computer is going to sleep"
    };

    return reason < sizeof text / sizeof text[0] ? text[reason] : "unknown";
}

/* ---- jobs ---- */

int __cdecl vcHas(VC_CLIENT *client, vc_u32 feature)
{
    return client && client->driver != INVALID_HANDLE_VALUE &&
           (client->driver_features & feature) == feature;
}

/*
 * Only a worker that shares the normal processor's core is slowed by a spin, so
 * only then does this ask the driver: the call to ring 0 and back costs a few
 * thousand cycles of its own. With no workers the work runs in a Windows
 * thread, which a spin here would keep from running, so this gives way.
 */
int __cdecl vcWaitFor(VC_CLIENT *client, const volatile vc_u32 *address, vc_u32 value,
                      vc_u32 timeout_ms)
{
    DWORD began;
    vc_u32 in[3];
    vc_u32 spin;
    DWORD error;

    for (spin = 0; spin < WAIT_FOR_SPIN; spin++) {
        if (*address == value) {
            return 1;
        }
        relax();
    }
    began = GetTickCount();
    for (;;) {
        if (*address == value) {
            return 1;
        }
        if (GetTickCount() - began >= timeout_ms) {
            return 0;
        }
        if (!client || !client->workers) {
            Sleep(0);
        } else if (client->sibling && vcHas(client, VC_FEATURE_WAIT_FOR)) {
            in[0] = (vc_u32)address;
            in[1] = value;
            in[2] = 1000ul; /* us: the driver's most; the loop counts the time */
            error = ask(client, VC_DIOC_WAIT_FOR, in, sizeof in, NULL, 0);
            if (error && error != ERROR_TIMEOUT) {
                client->sibling = 0; /* the driver cannot; spin from now on */
            }
        } else {
            for (spin = 0; spin < SPIN_WAIT; spin++) {
                if (*address == value) {
                    return 1;
                }
                relax();
            }
        }
    }
}

int __cdecl vcMemoryTypesChanged(VC_CLIENT *client)
{
    DWORD began = GetTickCount();
    vc_u32 in = 1;
    DWORD error;

    if (!vcHas(client, VC_FEATURE_MEMORY_TYPES)) {
        return client && client->driver == INVALID_HANDLE_VALUE;
    }
    while ((error = ask(client, VC_DIOC_MEMORY_TYPES, &in, sizeof in, NULL, 0)) == ERROR_BUSY) {
        if (GetTickCount() - began > UNREGISTER_MS) {
            in = 2;
            ask(client, VC_DIOC_MEMORY_TYPES, &in, sizeof in, NULL, 0);
            SetLastError(error);
            return 0;
        }
        in = 0;
        Sleep(1);
    }
    return error == 0;
}

static vc_u32 claim_slot(VC_CLIENT *client)
{
    vc_u32 i;

    for (i = 0; i < client->slot_count; i++) {
        if (slot_at(client, i)->state == VC_SLOT_FREE &&
            claim_locked(&slot_at(client, i)->state, VC_SLOT_FREE, VC_SLOT_CLAIMED) ==
                VC_SLOT_FREE) {
            return i;
        }
    }
    return NO_SLOT;
}

/* NO_SLOT: no worker can take it now. */
static vc_u32 start_on_worker(VC_CLIENT *client, VC_FUNCTION fn, void *arg, vc_u32 needs,
                              vc_u32 limit_ms, VC_THREAD *thread)
{
    struct vc_submit submit;
    vc_u32 result = VC_UNSUPPORTED;

    if (!client->slots) {
        return NO_SLOT;
    }
    if (!client->workers) { /* the cores may have come back since */
        vc_u32 now = GetTickCount();

        if (now - client->looked < 1000) {
            return NO_SLOT;
        }
        client->looked = now;
    }
    clear(&submit, sizeof submit);
    submit.bytes = sizeof submit;
    submit.slot = claim_slot(client);
    if (submit.slot == NO_SLOT) {
        return NO_SLOT;
    }
    if (thread) { /* it uses these as soon as it runs */
        submit.flags = VC_SUBMIT_THREAD;
        thread->number = submit.slot;
        thread->slot = slot_at(client, submit.slot);
    }
    submit.fn = fn;
    submit.arg = arg;
    submit.needs = needs;
    submit.limit_ms = limit_ms;
    submit.x87_control = x87_control();
    submit.mxcsr = client->features & VC_NEED_SSE ? sse_control() : 0x1F80ul;
    if (ask(client, VC_DIOC_SUBMIT, &submit, sizeof submit, &result, sizeof result) ||
        result != VC_PENDING) {
        slot_at(client, submit.slot)->state = VC_SLOT_FREE;
        return NO_SLOT;
    }
    if (!client->workers) {
        client->workers = 1; /* at least. vcGetInfo tells how many */
    }
    return submit.slot;
}

/* The version of a job the normal processor can run, or 0. */
static VC_FUNCTION local_version(VC_CLIENT *client, VC_FUNCTION fn, VC_FUNCTION plain,
                                 vc_u32 needs)
{
    return needs & ~client->features ? plain : fn;
}

vc_u32 __cdecl vcSubmit(VC_CLIENT *client, VC_JOB *job)
{
    VC_FUNCTION fn;

    job->result = VC_PENDING;
    job->worker = NO_SLOT;
    job->cycles = 0;
    clear(&job->fault, sizeof job->fault);
    job->slot = start_on_worker(client, job->fn, job->arg, job->needs, job->limit_ms, 0);
    if (job->slot == NO_SLOT && job->needs && job->fn_plain) {
        job->slot = start_on_worker(client, job->fn_plain, job->arg, 0, job->limit_ms, 0);
    }
    if (job->slot == NO_SLOT) {
        fn = local_version(client, job->fn, job->fn_plain, job->needs);
        job->result = fn ? VC_DONE : VC_UNSUPPORTED;
        if (fn) {
            fn(job->arg);
        }
    }
    return job->result;
}

static int collect(VC_CLIENT *client, VC_JOB *job)
{
    struct vc_slot *slot;

    if (job->result != VC_PENDING) {
        return 1;
    }
    slot = slot_at(client, job->slot);
    if (slot->state != VC_SLOT_FINISHED) {
        return 0;
    }
    barrier();
    job->worker = slot->worker;
    job->cycles = slot->cycles;
    job->fault = slot->fault;
    job->result = slot->result;
    barrier();
    slot->state = VC_SLOT_FREE;
    return 1;
}

vc_u32 __cdecl vcWait(VC_CLIENT *client, VC_JOB *job, vc_u32 timeout_ms)
{
    DWORD began;
    vc_u32 spin;

    if (collect(client, job) || timeout_ms == 0) {
        return job->result;
    }
    for (spin = 0; spin < SPIN_WAIT; spin++) {
        relax();
        if (collect(client, job)) {
            return job->result;
        }
    }
    began = GetTickCount();
    for (spin = 0; !collect(client, job) && GetTickCount() - began < timeout_ms; spin++) {
        Sleep(spin < 50 ? 0 : 1);
    }
    return job->result;
}

vc_u32 __cdecl vcCancel(VC_CLIENT *client, VC_JOB *job)
{
    if (!collect(client, job)) {
        vc_u32 slot = job->slot;

        ask(client, VC_DIOC_CANCEL, &slot, sizeof slot, NULL, 0);
        collect(client, job);
    }
    return job->result;
}

/* ---- sharing a loop ---- */

vc_u32 __cdecl vcParallelFor(VC_CLIENT *client, VC_PARALLEL_FUNCTION fn, void *arg, vc_u32 count,
                     vc_u32 needs, VC_PARALLEL_FUNCTION fn_plain)
{
    VC_PARALLEL_FUNCTION here = needs & ~client->features ? fn_plain : fn;
    struct parallel *p = NULL;
    VC_JOB job[VC_INFO_WORKERS];
    vc_u32 jobs = 0;
    vc_u32 worst = VC_DONE;
    vc_u32 i;

    if (!count) {
        return VC_DONE;
    }
    for (i = 0; client->workers && i < 4; i++) {
        if (claim_locked(&client->shared->parallel[i].used, 0, 1) == 0) {
            p = &client->shared->parallel[i];
            break;
        }
    }
    if (p) {
        plan_runs(p, count, client->workers + 1);
        p->arg = arg;
        p->fn = fn;
        while (jobs < client->workers && jobs < VC_INFO_WORKERS && jobs + 1 < count) {
            clear(&job[jobs], sizeof job[jobs]);
            job[jobs].slot = start_on_worker(client, job_code, p, needs, 60000, 0);
            if (job[jobs].slot == NO_SLOT) {
                break;
            }
            jobs++;
        }
    }
    if (!jobs) {
        for (i = 0; here && i < count; i++) {
            here(arg, i);
        }
        if (p) {
            p->used = 0;
        }
        return here ? VC_DONE : VC_UNSUPPORTED;
    }
    if (here) {
        take_runs(p, here);
    }
    for (i = 0; i < jobs; i++) {
        vc_u32 ask_to[2];
        vc_u32 result;

        /* Nothing is left to do, so one that has not begun is not needed. */
        ask_to[0] = job[i].slot;
        ask_to[1] = 1;
        if (p->next >= count) {
            ask(client, VC_DIOC_CANCEL, ask_to, sizeof ask_to, NULL, 0);
        }
        if (vcWait(client, &job[i], 0) == VC_CANCELLED) {
            continue;
        }
        result = vcWait(client, &job[i], 61000);
        if (result == VC_PENDING) {
            result = vcCancel(client, &job[i]);
        }
        if (result != VC_DONE) {
            worst = result;
        }
    }
    p->used = 0;
    return worst;
}

/* ---- core threads, from outside ---- */

static DWORD WINAPI windows_thread(LPVOID arg)
{
    VC_THREAD *thread = (VC_THREAD *)arg;

    thread->fn(thread, thread->arg);
    thread->finished = 1;
    return 0;
}

VC_THREAD *__cdecl vcThreadStart(VC_CLIENT *client, VC_THREAD_FUNCTION fn, void *arg, vc_u32 needs)
{
    VC_THREAD *thread = NULL;
    DWORD id;
    vc_u32 i;

    for (i = 0; i < VC_INFO_WORKERS; i++) {
        if (claim_locked((volatile vc_u32 *)&client->shared->thread[i].client, 0,
                         (vc_u32)client) == 0) {
            thread = &client->shared->thread[i];
            break;
        }
    }
    if (!thread) {
        return NULL;
    }
    thread->fn = fn;
    thread->arg = arg;
    thread->seen = 0;
    thread->spin = 0;
    vcThreadSpin(thread, VC_SPIN_DEFAULT);
    thread->stop = 0;
    thread->finished = 0;
    thread->event = NULL;
    thread->thread = NULL;
    if (start_on_worker(client, thread_code, thread, needs, 0, thread) != NO_SLOT) {
        return thread;
    }
    thread->slot = NULL;
    if (client->workers) { /* are there still any? If not, use a Windows thread */
        VC_INFO info;

        clear(&info, sizeof info);
        info.bytes = sizeof info;
        vcGetInfo(client, &info);
    }
    if (!client->workers && !(needs & ~client->features)) {
        thread->event = CreateEventA(NULL, FALSE, FALSE, NULL);
        thread->thread = CreateThread(NULL, 0, windows_thread, thread, 0, &id);
        if (thread->thread) {
            return thread;
        }
        if (thread->event) {
            CloseHandle(thread->event);
        }
    }
    thread->client = NULL;
    return NULL;
}

int __cdecl vcThreadOnWorker(const VC_THREAD *thread)
{
    return thread->slot != NULL;
}

void __cdecl vcThreadSignal(VC_THREAD *thread)
{
    if (!thread->slot) {
        SetEvent(thread->event);
        return;
    }
    add_locked(&thread->slot->signal, 1); /* this alone ends an MWAIT */
    if (thread->slot->sleeping && !thread->client->mwait &&
        exchange_locked(&thread->slot->sleeping, 0)) {
        ask(thread->client, VC_DIOC_WAKE, &thread->number, sizeof thread->number, NULL, 0);
    }
}

/* Which processor a thread will get is not known here, so the default is the
 * short one wherever this client has workers on hyperthreads. */
void __cdecl vcThreadSpin(VC_THREAD *thread, vc_u32 us)
{
    VC_CLIENT *client = thread->client;

    if (us == VC_SPIN_DEFAULT) {
        us = client->hyperthreads ? THREAD_SPIN_THREAD_US : THREAD_SPIN_CORE_US;
    }
    if (us > THREAD_SPIN_MOST_US) {
        us = THREAD_SPIN_MOST_US;
    }
    thread->spin = us * (client->cycles_per_us ? client->cycles_per_us : 1000ul);
}

vc_u32 __cdecl vcThreadResult(VC_THREAD *thread)
{
    if (!thread->slot) {
        return thread->finished ? VC_DONE : VC_PENDING;
    }
    return thread->slot->state == VC_SLOT_FINISHED ? thread->slot->result : VC_PENDING;
}

vc_u32 __cdecl vcThreadStop(VC_THREAD *thread, vc_u32 timeout_ms)
{
    DWORD began = GetTickCount();
    vc_u32 result;

    if (!thread->slot) {
        thread->stop = 1;
        SetEvent(thread->event);
        if (WaitForSingleObject(thread->thread, timeout_ms) != WAIT_OBJECT_0) {
            TerminateThread(thread->thread, 1);
            result = VC_TIMEOUT;
        } else {
            result = VC_DONE;
        }
        CloseHandle(thread->thread);
        CloseHandle(thread->event);
        thread->client = NULL;
        return result;
    }
    thread->slot->stop = 1;
    vcThreadSignal(thread);
    while ((result = vcThreadResult(thread)) == VC_PENDING &&
           GetTickCount() - began < timeout_ms) {
        Sleep(1);
    }
    if (result == VC_PENDING) {
        ask(thread->client, VC_DIOC_CANCEL, &thread->number, sizeof thread->number, NULL, 0);
        result = VC_TIMEOUT;
    }
    thread->slot->state = VC_SLOT_FREE;
    thread->client = NULL;
    return result;
}

/* ---- code that runs on workers as well ---- */

/*
 * Each time a core takes work it costs a locked add on a line that all cores
 * write, which shows when the pieces are small. So a long loop is shared out in
 * runs of indexes. How long the pieces take is not known. A run is therefore at
 * most a 64th of one core's fair share, so that no core is left with a long tail,
 * and at most 16, so that a few slow pieces beside each other do not all land on
 * one core. A tail costs more than its own time: vcWait soon sleeps, and Windows 98
 * wakes it about 5 ms later. With an 8th for a share, 240 uneven rows took nine
 * times as long (i5-4570, docs/decisions/2026-12-18-glidulator-performance-review.md).
 * A loop of few pieces goes one at a time. `drawers`: the cores that may share it,
 * this one too.
 */
static void plan_runs(struct parallel *p, vc_u32 count, vc_u32 drawers)
{
    vc_u32 run = count / (RUN_SHARE * drawers);

    p->next = 0;
    p->count = count;
    p->run = run > RUN_MOST ? RUN_MOST : run ? run : 1;
}

/* Runs pieces until none are left. The last run is cut at the end. */
static void take_runs(struct parallel *p, VC_PARALLEL_FUNCTION fn)
{
    vc_u32 count = p->count;
    vc_u32 run = p->run;
    vc_u32 at;

    while ((at = add_locked(&p->next, run)) < count) {
        vc_u32 left = count - at < run ? count - at : run;

        for (; left; left--) {
            fn(p->arg, at++);
        }
    }
}

static void __cdecl job_code(void *arg)
{
    struct parallel *p = (struct parallel *)arg;

    take_runs(p, p->fn);
}

static void __cdecl thread_code(void *arg)
{
    VC_THREAD *thread = (VC_THREAD *)arg;

    thread->fn(thread, thread->arg);
}

int __cdecl vcThreadWait(VC_THREAD *self)
{
    struct vc_slot *slot = self->slot;
    vc_u32 began;
    vc_u32 seen;

    if (!slot) {
        WaitForSingleObject(self->event, INFINITE);
        return !self->stop;
    }
    began = read_tsc();
    for (;;) {
        if (slot->pause) {
            break; /* the driver wants the thread to stay in its call below */
        }
        if (slot->stop) {
            return 0;
        }
        seen = slot->signal;
        if (seen != self->seen) {
            self->seen = seen;
            return 1;
        }
        if (read_tsc() - began >= self->spin) {
            break;
        }
        relax();
    }
    if (worker_wait(self->seen)) {
        return 0;
    }
    self->seen = slot->signal;
    return 1;
}

void __cdecl vcLock(volatile vc_u32 *lock)
{
    while (exchange_locked(lock, 1)) {
        while (*lock) {
            relax();
        }
    }
}

void __cdecl vcUnlock(volatile vc_u32 *lock)
{
    exchange_locked(lock, 0);
}

vc_u32 __cdecl vcAdd(volatile vc_u32 *value, vc_u32 add)
{
    return add_locked(value, add);
}

void __cdecl vcRelax(void)
{
    relax();
}
