/*
 * DirectX 9's vertex shader functions; see d3d_vs9_funcs.h.
 */
#include "d3d_vs9_funcs.h"

/*
 * The slot handle is in, or V9X_VS9_FUNC_SLOTS. The runtime counts handles
 * up from 1, so looking from handle's own place finds most at once.
 */
static v9x_u32 v9x_vs9_funcs_slot(const V9X_VS9_FUNCS *funcs, v9x_u32 handle)
{
    v9x_u32 n;
    v9x_u32 at = handle % V9X_VS9_FUNC_SLOTS;

    for (n = 0ul; handle != 0ul && n < V9X_VS9_FUNC_SLOTS; ++n) {
        if (funcs->func[at].handle == handle) {
            return at;
        }
        at = (at + 1ul) % V9X_VS9_FUNC_SLOTS;
    }
    return V9X_VS9_FUNC_SLOTS;
}

/*
 * A free slot for dwords, from handle's own place on: one whose run is
 * long enough, else one that has none, else any, whose run is then lost
 * until its block starts over.
 */
static v9x_u32 v9x_vs9_funcs_free(const V9X_VS9_FUNCS *funcs, v9x_u32 handle,
                                  v9x_u32 dwords)
{
    v9x_u32 unused = V9X_VS9_FUNC_SLOTS;
    v9x_u32 any = V9X_VS9_FUNC_SLOTS;
    v9x_u32 n;
    v9x_u32 at = handle % V9X_VS9_FUNC_SLOTS;

    for (n = 0ul; n < V9X_VS9_FUNC_SLOTS; ++n) {
        const V9X_VS9_FUNC *func = &funcs->func[at];

        if (func->handle == 0ul) {
            if (func->room >= dwords) {
                return at;
            }
            if (func->room == 0ul && unused == V9X_VS9_FUNC_SLOTS) {
                unused = at;
            }
            any = at;
        }
        at = (at + 1ul) % V9X_VS9_FUNC_SLOTS;
    }
    return unused != V9X_VS9_FUNC_SLOTS ? unused : any;
}

v9x_u32 v9x_vs9_funcs_keep(V9X_VS9_FUNCS *funcs, v9x_u32 handle,
                           const v9x_u32 *code, v9x_u32 dwords)
{
    V9X_VS9_FUNC *func;
    v9x_u32 *to;
    v9x_u32 slot;
    v9x_u32 b;
    v9x_u32 n;

    if (handle == 0ul || dwords == 0ul || dwords > V9X_VS9_FUNC_MAX) {
        return V9X_VS9_FULL;
    }
    slot = v9x_vs9_funcs_free(funcs, handle, dwords);
    if (slot == V9X_VS9_FUNC_SLOTS) {
        return V9X_VS9_FULL;
    }
    func = &funcs->func[slot];
    if (func->room < dwords) {
        for (b = 0ul; b < funcs->blocks; ++b) {
            if (V9X_VS9_BLOCK_DWORDS - funcs->block[b].used >= dwords) {
                break;
            }
        }
        if (b == funcs->blocks) {
            return funcs->blocks < V9X_VS9_FUNC_BLOCKS ? V9X_VS9_WANT_BLOCK
                                                       : V9X_VS9_FULL;
        }
        func->block = b;
        func->at = funcs->block[b].used;
        func->room = dwords;
        funcs->block[b].used += dwords;
    }
    func->handle = handle;
    func->dwords = dwords;
    ++funcs->block[func->block].live;
    ++funcs->count;
    to = funcs->block[func->block].words + func->at;
    for (n = 0ul; n < dwords; ++n) {
        to[n] = code[n];
    }
    return V9X_VS9_KEPT;
}

int v9x_vs9_funcs_give(V9X_VS9_FUNCS *funcs, v9x_u32 *words)
{
    if (words == 0 || funcs->blocks == V9X_VS9_FUNC_BLOCKS) {
        return 0;
    }
    funcs->block[funcs->blocks].words = words;
    funcs->block[funcs->blocks].used = 0ul;
    funcs->block[funcs->blocks].live = 0ul;
    ++funcs->blocks;
    return 1;
}

const v9x_u32 *v9x_vs9_funcs_find(const V9X_VS9_FUNCS *funcs, v9x_u32 handle,
                                  v9x_u32 *dwords)
{
    v9x_u32 slot = v9x_vs9_funcs_slot(funcs, handle);

    if (slot == V9X_VS9_FUNC_SLOTS) {
        return 0;
    }
    *dwords = funcs->func[slot].dwords;
    return funcs->block[funcs->func[slot].block].words +
           funcs->func[slot].at;
}

int v9x_vs9_funcs_forget(V9X_VS9_FUNCS *funcs, v9x_u32 handle)
{
    v9x_u32 slot = v9x_vs9_funcs_slot(funcs, handle);
    v9x_u32 b;
    v9x_u32 n;

    if (slot == V9X_VS9_FUNC_SLOTS) {
        return 0;
    }
    b = funcs->func[slot].block;
    funcs->func[slot].handle = 0ul;
    --funcs->count;
    if (--funcs->block[b].live == 0ul) {
        for (n = 0ul; n < V9X_VS9_FUNC_SLOTS; ++n) {
            if (funcs->func[n].block == b) {
                funcs->func[n].room = 0ul;
            }
        }
        funcs->block[b].used = 0ul;
    }
    return 1;
}
