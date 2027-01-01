/*
 * Where a texture record goes in the HAL's table, so that the records naming
 * a surface are found without reading the table.
 *
 * Every DestroySurface looks for them. AquaMark 3 destroys 414,132 surfaces
 * a run, and reading all 16,384 records for each took 12 % of its terrain
 * chapter on the HD 4600
 * (docs\issues\2027-01-01-aquamark3-terrain-destroy-scans.md).
 *
 * A record's slot is the first free one from a home its surface's address
 * gives, and `reach` keeps, for each home, the farthest from it a record was
 * ever put. Looking that far finds them all.
 *
 * Not a list through the records: the table is every process's, and nothing
 * here stops one process being interrupted by another half way through
 * joining a list. A reach is one word, raised before its record is filled,
 * and only ever grows, so an interrupted change leaves a longer look and
 * never a missed record.
 */
#ifndef VELOCITY9X_D3D_TEXSLOT_H
#define VELOCITY9X_D3D_TEXSLOT_H

#include "velocity9x/types.h"

/* V9X_D3D_TEXTURE_COUNT, a power of two (asserted in d3d_core.c). */
#define V9X_D3D_TEXSLOTS 16384u

/* The slot a surface's records are looked for from. */
unsigned int v9x_d3d_texslot_home(const void *surface);

/* The slot `distance` past home, round the table's end. */
unsigned int v9x_d3d_texslot_at(unsigned int home, unsigned int distance);

/* `slot` is to name `surface`: to be called before it does. */
void v9x_d3d_texslot_note(v9x_u16 *reach, const void *surface,
                          unsigned int slot);

#endif /* VELOCITY9X_D3D_TEXSLOT_H */
