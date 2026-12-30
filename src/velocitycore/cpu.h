#ifndef VELOCITYCORE_CPU_H
#define VELOCITYCORE_CPU_H

/*
 * The instructions velcore.c needs that C has no words for, for Open Watcom and for
 * GCC (MinGW). Not for programs: they have vcLock, vcAdd and vcRelax.
 *
 * Open Watcom takes each of these to read and write any memory. GCC is told so with
 * "memory", or it would keep values in registers across them. GCC also moves plain
 * reads and writes past volatile ones; barrier() stops that where another core looks.
 */

#ifdef __WATCOMC__

#define barrier()

extern vc_u32 add_locked(volatile vc_u32 *at, vc_u32 value);
#pragma aux add_locked = ".486" "lock xadd [ecx], eax" parm [ecx] [eax] value [eax];
extern vc_u32 exchange_locked(volatile vc_u32 *at, vc_u32 value);
#pragma aux exchange_locked = "xchg [ecx], eax" parm [ecx] [eax] value [eax];
extern vc_u32 claim_locked(volatile vc_u32 *at, vc_u32 expected, vc_u32 value);
#pragma aux claim_locked = ".486" "lock cmpxchg [ecx], edx" parm [ecx] [eax] [edx] \
    value [eax];
extern void relax(void);
#pragma aux relax = 0xF3 0x90;
extern vc_u32 x87_control(void);
#pragma aux x87_control = "push 0" "fnstcw word ptr [esp]" "pop eax" value [eax];
extern vc_u32 sse_control(void);
#pragma aux sse_control = ".686" ".xmm" "push 0" "stmxcsr [esp]" "pop eax" value [eax];
extern vc_u32 read_tsc(void);
#pragma aux read_tsc = 0x0F 0x31 value [eax] modify [edx];
extern vc_u32 worker_wait(vc_u32 seen);
#pragma aux worker_wait = "mov eax, 1" "int 3Eh" parm [ecx] value [eax];
/* A read the compiler must not leave out. */
extern void touch(vc_u32 at);
#pragma aux touch = "mov al, [ecx]" parm [ecx] modify [eax];

#elif defined(__GNUC__) && defined(__i386__)

/* Always: a copy of its own could lie outside the code that is registered for the
 * workers (register_library in velcore.c). */
#define INLINE static __inline__ __attribute__((__always_inline__))
#define barrier() __asm__ __volatile__("" : : : "memory")

INLINE vc_u32 add_locked(volatile vc_u32 *at, vc_u32 value)
{
    __asm__ __volatile__("lock; xaddl %0, %1" : "+r"(value), "+m"(*at) : : "memory", "cc");
    return value;
}

INLINE vc_u32 exchange_locked(volatile vc_u32 *at, vc_u32 value)
{
    __asm__ __volatile__("xchgl %0, %1" : "+r"(value), "+m"(*at) : : "memory");
    return value;
}

INLINE vc_u32 claim_locked(volatile vc_u32 *at, vc_u32 expected, vc_u32 value)
{
    __asm__ __volatile__("lock; cmpxchgl %2, %1" : "+a"(expected), "+m"(*at) : "r"(value)
                         : "memory", "cc");
    return expected;
}

INLINE void relax(void)
{
    __asm__ __volatile__("rep; nop" : : : "memory");
}

INLINE vc_u32 x87_control(void)
{
    vc_u16 control;

    __asm__ __volatile__("fnstcw %0" : "=m"(control));
    return control;
}

INLINE vc_u32 sse_control(void)
{
    vc_u32 control;

    __asm__ __volatile__("stmxcsr %0" : "=m"(control));
    return control;
}

INLINE vc_u32 read_tsc(void)
{
    vc_u32 low;

    __asm__ __volatile__("rdtsc" : "=a"(low) : : "edx");
    return low;
}

INLINE vc_u32 worker_wait(vc_u32 seen)
{
    vc_u32 result = 1;

    __asm__ __volatile__("int $0x3E" : "+a"(result) : "c"(seen) : "memory", "cc");
    return result;
}

INLINE void touch(vc_u32 at)
{
    (void)*(volatile vc_u8 *)at;
}

#else
#error "velcore.c is for 32-bit x86, with Open Watcom or GCC (MinGW)"
#endif

#endif
