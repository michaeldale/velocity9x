/*
 * Where OpenGL, Glide and 3DCIF keep the texels they hand the render interface
 * as V9X_R3D_ABI_TEXTURE_CPU: the HAL's storage_alloc when it has some, which
 * VelocityCore's workers can read, and the process heap otherwise.
 *
 * For the one file of each DLL that owns its textures, after <windows.h>.
 */
#ifndef VELOCITY9X_R3D_STORAGE_H
#define VELOCITY9X_R3D_STORAGE_H

#include "velocity9x/r3d_abi.h"

/* Whose storage was used. Kept past the device's close: textures are freed
 * after it, and the HAL stays loaded as long as the DLL does. */
static const V9X_R3D_INTERFACE *v9x_r3d_storage_owner;

/* `iface` is null while no device is open. */
static void *v9x_r3d_storage_take(const V9X_R3D_INTERFACE *iface,
                                  v9x_u32 bytes)
{
    void *memory = iface != 0 ? iface->storage_alloc(bytes) : 0;

    if (memory != 0) {
        v9x_r3d_storage_owner = iface;
        return memory;
    }
    return HeapAlloc(GetProcessHeap(), 0, bytes);
}

static void v9x_r3d_storage_give(void *memory)
{
    if (memory == 0 ||
        (v9x_r3d_storage_owner != 0 &&
         v9x_r3d_storage_owner->storage_free(memory) != 0ul)) {
        return;
    }
    HeapFree(GetProcessHeap(), 0, memory);
}

#endif /* VELOCITY9X_R3D_STORAGE_H */
