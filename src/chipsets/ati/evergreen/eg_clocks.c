/*
 * Evergreen and Northern Islands clock targets from the VBIOS
 * (velocity9x\eg_clocks.h).
 */
#include "velocity9x/eg_clocks.h"

/* An engine or memory clock: a low word and a high byte, 10 kHz units. */
static v9x_u32 v9x_eg_clock24(const struct v9x_atom *atom, v9x_u32 at)
{
    return v9x_atom_u16(atom, at) | (v9x_atom_u8(atom, at + 2ul) << 16);
}

static int v9x_eg_vddc_real(v9x_u32 vddc)
{
    return vddc != 0ul && vddc < V9X_EG_VDDC_LEAKAGE_MIN;
}

/* The PowerPlay table's arrays, either layout. */
struct v9x_eg_pp {
    v9x_u32 revision;
    v9x_u32 states;
    v9x_u32 state_count;
    v9x_u32 state_bytes;
    v9x_u32 clocks;
    v9x_u32 clock_count;
    v9x_u32 clock_bytes;
    v9x_u32 nonclock;
    v9x_u32 nonclock_count;
    v9x_u32 nonclock_bytes;
};

static v9x_status v9x_eg_pp_open(const struct v9x_atom *atom, v9x_u32 pp,
                                 struct v9x_eg_pp *table)
{
    v9x_u32 end = pp + v9x_atom_u16(atom, pp);

    table->revision = v9x_atom_u8(atom, pp + 2ul);
    if (end > atom->rom_bytes ||
        v9x_atom_u16(atom, pp) < V9X_EG_PP_HEADER_BYTES) {
        return V9X_STATUS_UNSUPPORTED;
    }
    table->states = pp + v9x_atom_u16(atom, pp + V9X_EG_PP_STATE_ARRAY);
    table->clocks = pp + v9x_atom_u16(atom, pp + V9X_EG_PP_CLOCK_ARRAY);
    table->nonclock = pp + v9x_atom_u16(atom, pp + V9X_EG_PP_NONCLOCK_ARRAY);

    if (table->revision >= 1ul &&
        table->revision <= V9X_EG_PP_REV_FIXED_MAX) {
        /* Fixed-size arrays: entries counted by the largest index used. */
        table->state_count = v9x_atom_u8(atom, pp + V9X_EG_PP_NUM_STATES);
        table->state_bytes = v9x_atom_u8(atom, pp + V9X_EG_PP_STATE_SIZE);
        table->clock_bytes = v9x_atom_u8(atom, pp + V9X_EG_PP_CLOCK_SIZE);
        table->nonclock_bytes = v9x_atom_u8(atom,
                                            pp + V9X_EG_PP_NONCLOCK_SIZE);
        table->clock_count = 256ul;
        table->nonclock_count = 256ul;
        if (table->state_bytes < 2ul ||
            table->states + table->state_count * table->state_bytes >
                atom->rom_bytes) {
            return V9X_STATUS_UNSUPPORTED;
        }
    } else if (table->revision == V9X_EG_PP_REV_V2) {
        table->state_count = v9x_atom_u8(atom, table->states);
        table->state_bytes = 0ul;
        table->clock_count = v9x_atom_u8(atom, table->clocks);
        table->clock_bytes = v9x_atom_u8(atom, table->clocks + 1ul);
        table->nonclock_count = v9x_atom_u8(atom, table->nonclock);
        table->nonclock_bytes = v9x_atom_u8(atom, table->nonclock + 1ul);
        table->clocks += 2ul;
        table->nonclock += 2ul;
        if (table->clocks + table->clock_count * table->clock_bytes >
                atom->rom_bytes ||
            table->nonclock + table->nonclock_count *
                table->nonclock_bytes > atom->rom_bytes) {
            return V9X_STATUS_UNSUPPORTED;
        }
    } else {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (table->clock_bytes < V9X_EG_PP_CLOCK_MIN ||
        table->nonclock_bytes < V9X_EG_PP_NONCLOCK_MIN) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return V9X_STATUS_OK;
}

/* Walks every level of every state. For each level the clock entry's
 * offset goes into the plan's counts and, for the performance state, its
 * top level. */
static v9x_status v9x_eg_pp_walk(const struct v9x_atom *atom,
                                 const struct v9x_eg_pp *table,
                                 struct v9x_eg_clock_plan *plan)
{
    v9x_u32 at;
    v9x_u32 state;
    v9x_u32 levels;
    v9x_u32 level;
    v9x_u32 nonclock_index;
    v9x_u32 entry;
    v9x_u32 classification;
    v9x_u32 sclk;
    v9x_u32 mclk;
    v9x_u32 vddc;
    int perf_found = 0;
    int is_perf;

    at = table->revision == V9X_EG_PP_REV_V2 ? table->states + 1ul :
                                               table->states;
    for (state = 0ul; state < table->state_count; ++state) {
        if (table->revision == V9X_EG_PP_REV_V2) {
            levels = v9x_atom_u8(atom, at);
            nonclock_index = v9x_atom_u8(atom, at + 1ul);
            at += 2ul;
        } else {
            levels = table->state_bytes - 1ul;
            nonclock_index = v9x_atom_u8(atom, at);
            at += 1ul;
        }
        if (at + levels > atom->rom_bytes ||
            nonclock_index >= table->nonclock_count ||
            table->nonclock + (nonclock_index + 1ul) *
                table->nonclock_bytes > atom->rom_bytes) {
            return V9X_STATUS_UNSUPPORTED;
        }
        classification = v9x_atom_u16(atom, table->nonclock +
                                      nonclock_index *
                                      table->nonclock_bytes);
        /* The first performance state is the one the radeon "high"
         * profile uses; later ones (none on Turks) are not. */
        is_perf = !perf_found &&
                  (classification & V9X_EG_PP_CLASS_UI_MASK) ==
                      V9X_EG_PP_CLASS_UI_PERF &&
                  (classification & V9X_EG_PP_CLASS_EXCLUDE) == 0ul;
        for (level = 0ul; level < levels; ++level) {
            entry = v9x_atom_u8(atom, at + level);
            if (entry >= table->clock_count ||
                table->clocks + (entry + 1ul) * table->clock_bytes >
                    atom->rom_bytes) {
                return V9X_STATUS_UNSUPPORTED;
            }
            entry = table->clocks + entry * table->clock_bytes;
            sclk = v9x_eg_clock24(atom, entry);
            mclk = v9x_eg_clock24(atom, entry + 3ul);
            vddc = v9x_atom_u16(atom, entry + 6ul);
            ++plan->levels;
            if (is_perf && v9x_eg_vddc_real(vddc) &&
                (sclk > plan->perf_sclk ||
                 (sclk == plan->perf_sclk && mclk > plan->perf_mclk))) {
                plan->perf_sclk = sclk;
                plan->perf_mclk = mclk;
                plan->perf_vddc = vddc;
            }
            if (!v9x_eg_vddc_real(vddc) || vddc > plan->boot_vddc) {
                continue;
            }
            ++plan->levels_allowed;
            if (sclk > plan->sclk) {
                plan->sclk = sclk;
            }
            if (mclk > plan->mclk) {
                plan->mclk = mclk;
            }
        }
        if (is_perf) {
            perf_found = 1;
        }
        at += levels;
    }
    return V9X_STATUS_OK;
}

/* Whether the VBIOS's SetVoltage can set `vddc`: a v1.2 SetVoltage, and a
 * GPIO-switched VDDC object whose voltage table lists it. */
static int v9x_eg_vddc_settable(const struct v9x_atom *atom, v9x_u32 vddc)
{
    v9x_u32 table;
    v9x_u32 end;
    v9x_u32 at;
    v9x_u32 size;
    v9x_u32 entries;
    v9x_u32 entry;
    v9x_u32 command;

    command = v9x_atom_u16(atom, atom->command_list + 4ul +
                                 V9X_ATOM_CMD_SET_VOLTAGE * 2ul);
    if (command == 0ul ||
        v9x_atom_u8(atom, command + 3ul) != V9X_EG_SET_VOLTAGE_CREV) {
        return 0;
    }
    table = v9x_atom_data_table(atom, V9X_ATOM_DATA_VOLTAGE_OBJECT);
    if (table == 0ul || v9x_atom_u8(atom, table + 3ul) != V9X_EG_VO_REV) {
        return 0;
    }
    end = table + v9x_atom_u16(atom, table);
    if (end > atom->rom_bytes) {
        return 0;
    }
    for (at = table + V9X_EG_VO_HEADER; at + 2ul <= end; at += size) {
        size = v9x_atom_u8(atom, at + 1ul);
        if (size == 0ul || at + size > end) {
            return 0;
        }
        if (v9x_atom_u8(atom, at) != V9X_EG_VO_TYPE_VDDC) {
            continue;
        }
        if (size < V9X_EG_VO_ENTRIES ||
            v9x_atom_u8(atom, at + V9X_EG_VO_CONTROL_ID) !=
                V9X_EG_VO_CONTROL_GPIO) {
            return 0;
        }
        entries = v9x_atom_u8(atom, at + V9X_EG_VO_FORMULA);
        if (V9X_EG_VO_ENTRIES + entries * V9X_EG_VO_ENTRY_BYTES > size) {
            return 0;
        }
        for (entry = 0ul; entry < entries; ++entry) {
            if (v9x_atom_u16(atom, at + V9X_EG_VO_ENTRIES +
                                   entry * V9X_EG_VO_ENTRY_BYTES +
                                   V9X_EG_VO_VALUE) == vddc) {
                return 1;
            }
        }
        return 0;
    }
    return 0;
}

v9x_status v9x_eg_clocks_plan(const struct v9x_atom *atom,
                              struct v9x_eg_clock_plan *plan)
{
    struct v9x_eg_pp table;
    v9x_u32 fw;
    v9x_u32 pp;
    v9x_status status;

    if (atom == 0 || plan == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    plan->default_sclk = 0ul;
    plan->default_mclk = 0ul;
    plan->boot_vddc = 0ul;
    plan->perf_sclk = 0ul;
    plan->perf_mclk = 0ul;
    plan->perf_vddc = 0ul;
    plan->vddc_settable = 0ul;
    plan->levels = 0ul;
    plan->levels_allowed = 0ul;
    plan->sclk = 0ul;
    plan->mclk = 0ul;
    plan->vddc = 0ul;
    plan->voltage_time_us = 0ul;

    fw = v9x_atom_data_table(atom, V9X_ATOM_DATA_FIRMWARE_INFO);
    if (fw == 0ul || v9x_atom_u8(atom, fw + 2ul) != 2ul ||
        v9x_atom_u16(atom, fw) < V9X_EG_FW_MIN_BYTES ||
        fw + V9X_EG_FW_MIN_BYTES > atom->rom_bytes) {
        return V9X_STATUS_UNSUPPORTED;
    }
    plan->default_sclk = v9x_eg_clock24(atom, fw + V9X_EG_FW_DEFAULT_SCLK);
    plan->default_mclk = v9x_eg_clock24(atom, fw + V9X_EG_FW_DEFAULT_MCLK);
    plan->boot_vddc = v9x_atom_u16(atom, fw + V9X_EG_FW_BOOT_VDDC);
    plan->sclk = plan->default_sclk;
    plan->mclk = plan->default_mclk;
    plan->vddc = plan->boot_vddc;
    if (plan->default_sclk == 0ul || plan->default_mclk == 0ul ||
        !v9x_eg_vddc_real(plan->boot_vddc)) {
        return V9X_STATUS_UNSUPPORTED;
    }

    pp = v9x_atom_data_table(atom, V9X_ATOM_DATA_POWERPLAY_INFO);
    if (pp == 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    status = v9x_eg_pp_open(atom, pp, &table);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    plan->voltage_time_us = v9x_atom_u16(atom, pp + V9X_EG_PP_VOLTAGE_TIME);
    status = v9x_eg_pp_walk(atom, &table, plan);
    if (status != V9X_STATUS_OK) {
        plan->sclk = plan->default_sclk;
        plan->mclk = plan->default_mclk;
        return status;
    }

    /* The plan holds the boot-VDDC rule's clocks (never below the
     * defaults). The performance level raises them further when it is
     * higher and its VDDC is the boot VDDC or one SetVoltage can set. */
    if (plan->perf_sclk <= plan->sclk && plan->perf_mclk <= plan->mclk) {
        return V9X_STATUS_OK;
    }
    if (plan->perf_vddc > plan->boot_vddc) {
        if (!v9x_eg_vddc_settable(atom, plan->perf_vddc)) {
            return V9X_STATUS_OK;
        }
        plan->vddc_settable = 1ul;
        plan->vddc = plan->perf_vddc;
    }
    if (plan->perf_sclk > plan->sclk) {
        plan->sclk = plan->perf_sclk;
    }
    if (plan->perf_mclk > plan->mclk) {
        plan->mclk = plan->perf_mclk;
    }
    return V9X_STATUS_OK;
}

v9x_u32 v9x_eg_clocks_set_vddc_param(v9x_u32 vddc)
{
    return V9X_EG_SET_VOLTAGE_VDDC | (vddc << V9X_EG_SET_VOLTAGE_SHIFT);
}
