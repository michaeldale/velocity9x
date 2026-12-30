#ifndef VELOCITYCORE_TOPOLOGY_H
#define VELOCITYCORE_TOPOLOGY_H

#include "velocitycore/types.h"

/*
 * Reads the processor lists a BIOS leaves in memory, and works out which
 * logical processors share a core. Pure C over memory the caller has mapped:
 * no system calls, so the host tests run the same code as the driver.
 */

#define VC_MAX_CPUS 64
#define VC_NOT_FOUND 0xFFFFFFFFul

#define VC_CPU_ENABLED 1u /* the BIOS says it may be started */
#define VC_CPU_BOOT 2u    /* marked as the boot processor (MP table only) */

struct vc_cpu_list {
    vc_u32 count;    /* entries stored */
    vc_u32 dropped;  /* entries past VC_MAX_CPUS, or APIC IDs above 254 */
    vc_u32 apic_address;
    vc_u8 apic_id[VC_MAX_CPUS];
    vc_u8 flags[VC_MAX_CPUS];
};

/* CPUID results from the boot processor. Leaves it does not have are zero. */
struct vc_cpuid {
    vc_u32 max_leaf;
    vc_u32 vendor[3];      /* leaf 0: EBX, EDX, ECX */
    vc_u32 leaf1[4];       /* EAX, EBX, ECX, EDX */
    vc_u32 leaf4_eax;      /* leaf 4, subleaf 0 */
    vc_u32 leaf0b[4];      /* leaf 0Bh, subleaf 0 */
    vc_u32 amd_max_leaf;   /* leaf 80000000h: EAX */
    vc_u32 amd_leaf8_ecx;  /* leaf 80000008h: ECX */
    vc_u32 amd_leaf1e_ebx; /* leaf 8000001Eh: EBX */
};

/* Offset of "_MP_" or "RSD PTR " with a good checksum, or VC_NOT_FOUND. */
vc_u32 vc_find_mp_pointer(const vc_u8 *memory, vc_u32 bytes);
vc_u32 vc_find_rsdp(const vc_u8 *memory, vc_u32 bytes);

/* Physical addresses the two structures point to. Zero if there is none. */
vc_u32 vc_mp_table_address(const vc_u8 *mp_pointer);
vc_u32 vc_rsdt_address(const vc_u8 *rsdp);

/* Length field of a table whose first 8 bytes are mapped. Zero if the
 * signature does not match. */
vc_u32 vc_mp_table_length(const vc_u8 *table);
vc_u32 vc_acpi_table_length(const vc_u8 *table, const char *signature);

/* Fill the list from a whole table. 1 on success, 0 if the table is bad. */
int vc_read_mp_table(const vc_u8 *table, vc_u32 bytes, struct vc_cpu_list *list);
int vc_read_madt(const vc_u8 *table, vc_u32 bytes, struct vc_cpu_list *list);

/*
 * How many low bits of an APIC ID tell the hyperthreads of one core apart.
 * Two processors share a core when their IDs match above those bits.
 */
vc_u32 vc_thread_bits(const struct vc_cpuid *cpuid);

#endif
