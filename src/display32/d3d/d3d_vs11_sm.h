/*
 * A DirectX 8 vertex shader as DirectX 9's instructions: r3d_vs11.h's parsed
 * program into shader9.h's, for an engine whose translator takes those
 * (ga102_vs.h). Pure, and held to v9x_vs11_run in the host tests.
 *
 * Two things differ between them. A scalar instruction reads its source's
 * fourth swizzled component there and its first here. logp's four results
 * are written out: DirectX 9's logp is the logarithm alone.
 *
 * The declaration is not part of it (the caller has the elements), nor are
 * its constants, which the core puts among the application's.
 */
#ifndef VELOCITY9X_D3D_VS11_SM_H
#define VELOCITY9X_D3D_VS11_SM_H

#include "velocity9x/r3d_vs11.h"
#include "velocity9x/shader9.h"
#include "velocity9x/status.h"

/* Room for a 1.1 program: its 128 slots, and what the logps add. */
#define V9X_D3D_VS11_SM_INSTS 512u

/* Into out, whose inst points at room for out->room. V9X_STATUS_UNSUPPORTED
 * for a declaration alone, a program past 1.1 and a predicated write;
 * V9X_STATUS_INSUFFICIENT_MEMORY without the room. */
v9x_status v9x_d3d_vs11_sm(const V9X_VS11_PROGRAM *program,
                           V9X_SM_PROGRAM *out);

#endif
