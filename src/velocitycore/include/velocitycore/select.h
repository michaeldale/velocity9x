#ifndef VELOCITYCORE_SELECT_H
#define VELOCITYCORE_SELECT_H

#include "velocitycore/topology.h"

/*
 * Finds the processors a machine has and chooses which become workers. Plain C:
 * the caller supplies the function that reads physical memory, so the host
 * tests run the same code as the driver.
 */

#define VC_MAX_WORKERS 16

/* Copies `bytes` (never more than 4096) from a physical address. 1 = done. */
typedef int (*vc_read_fn)(vc_u32 address, void *out, vc_u32 bytes);

#define VC_SOURCE_NONE 0u
#define VC_SOURCE_ACPI 1u
#define VC_SOURCE_MP 2u
#define VC_SOURCE_PROBE 3u /* no table lists them; CPUID says there are more */

/* Fills the list from the ACPI table, or else the MP table. A table that lists
 * fewer enabled processors than the other loses. Returns the source used. */
vc_u32 vc_find_processors(vc_read_fn read, struct vc_cpu_list *list);

#define VC_POLICY_CORES 0u       /* one worker for each real core */
#define VC_POLICY_ALL_THREADS 1u /* hyperthreads as well, real cores first */

#define VC_KIND_CORE 0u
#define VC_KIND_THREAD 1u       /* shares a core with another worker */
#define VC_KIND_BOOT_THREAD 2u  /* shares core 0 */

struct vc_choice {
    vc_u32 source;
    vc_u32 count;
    vc_u32 left_out; /* hyperthreads the policy does not use */
    vc_u8 apic_id[VC_MAX_WORKERS];
    vc_u8 kind[VC_MAX_WORKERS];
};

/* Whether the list has this processor, enabled. */
int vc_lists_processor(const struct vc_cpu_list *list, vc_u32 apic_id);

/*
 * The APIC ID of the processor that runs this. CPUID gives the one it had at reset,
 * and the BIOS may have changed it since: an AMD GX-420GI says 0 there and is 16 in
 * its APIC and in both tables. Interrupts go by the APIC's, so that one counts,
 * unless only CPUID's is in the list.
 */
vc_u32 vc_own_apic_id(const struct vc_cpu_list *list, vc_u32 from_apic, vc_u32 from_cpuid);

/*
 * Chooses workers, best first. If the list holds only one enabled processor
 * but CPUID says the package has more, the other IDs up to that number are
 * offered with source VC_SOURCE_PROBE; some of those may not answer.
 */
void vc_choose_workers(const struct vc_cpu_list *list, vc_u32 source,
                       const struct vc_cpuid *cpuid, vc_u32 boot_apic_id,
                       vc_u32 policy, vc_u32 limit, struct vc_choice *choice);

#endif
