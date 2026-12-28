/*
 * ATI Radeon X1200 IGP (RS690) heap size. See
 * include\velocity9x\rs690_memory.h. In LEAFCODE in the 16-bit driver, so
 * no 32-bit multiply or divide (leaf16.h).
 */
#include "velocity9x/rs690_memory.h"

v9x_u32 V9X_LEAF_FAR v9x_rs690_map_bytes(v9x_u32 physical_base,
                                         v9x_u32 aperture_base,
                                         v9x_u32 aperture_bytes,
                                         v9x_u32 memory_bytes)
{
    v9x_u32 bytes = V9X_RS690_MAP_MAX;

    if (physical_base == 0ul || physical_base != aperture_base) {
        return V9X_RS690_MAP_FLOOR;
    }
    while (bytes > V9X_RS690_MAP_FLOOR &&
           (bytes > memory_bytes || bytes > aperture_bytes ||
            (physical_base & (bytes - 1ul)) != 0ul)) {
        bytes >>= 1;
    }
    return bytes;
}
