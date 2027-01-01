/*
 * The family mode tables against the manifests.
 *
 * test_family_matrix.c already holds the backends to the manifests, but the
 * table GDI and the INF actually run on is a different one: the
 * V9X_HW16_MODE array inside each family's *_hw16.c, hand-written, and until
 * now checked by nothing. The same seven rows were stated in the C table, the
 * manifest, the INF and (until the mode list became variable) the DirectDraw
 * HAL, and any one of them could have been edited alone.
 *
 * These tables cannot simply be linked in: every family exports the same
 * v9x_hw16 symbol, so the four of them cannot coexist in one binary. Each is
 * therefore included as source under its own name, which also means the file
 * under test is the one that ships rather than a copy of its contents.
 */
#include <stdio.h>
#include <string.h>

/* The vm family's set_mode slot (hw16.h). Defined for every table here:
 * a family that does not name the hook leaves it zero. */
#define V9X_HW16_SET_MODE
#include "velocity9x/hw16.h"
#include "velocity9x/s3_regs16.h"

#include "v9x_family_matrix.h"

static unsigned int hw16_failures = 0u;

#define HCHECK(family, expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s: %s\n", __FILE__, (unsigned int)__LINE__, \
               (family), #expression); \
        ++hw16_failures; \
    } \
} while (0)

/*
 * Everything the mode tables' translation units reference and this test does
 * not exercise. They exist to satisfy the linker: a chip descriptor is
 * pointed at by the device list, and the S3 register readers are named by the
 * family ops. Nothing here is called.
 */
/*
 * Stand-ins for the ati rows' engine descriptors, by class as the driver
 * has them: the Mobility-M and its Rage Pro aliases share one, the Rage
 * IIC and its Rage II aliases another, each later engine its own, and the
 * VT2, VT3 and VT4 none. The gamma test tells the rows apart by them.
 */
static void v9x_stub_engine(unsigned long framebuffer_linear_base,
                            unsigned long *control_linear_base,
                            unsigned long *mapped_aperture_bytes,
                            unsigned long *engine_type,
                            unsigned long *engine_caps,
                            unsigned long *gtt_linear_base,
                            unsigned long *ring_linear_base,
                            unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = 0ul;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;
}

static void v9x_stub_mobility_engine(unsigned long framebuffer_linear_base,
                                     unsigned long *control_linear_base,
                                     unsigned long *mapped_aperture_bytes,
                                     unsigned long *engine_type,
                                     unsigned long *engine_caps,
                                     unsigned long *gtt_linear_base,
                                     unsigned long *ring_linear_base,
                                     unsigned long *ring_bytes)
{
    v9x_stub_engine(framebuffer_linear_base, control_linear_base,
                    mapped_aperture_bytes, engine_type, engine_caps,
                    gtt_linear_base, ring_linear_base, ring_bytes);
    *engine_type = 1ul;
}

static void v9x_stub_rage_iic_engine(unsigned long framebuffer_linear_base,
                                     unsigned long *control_linear_base,
                                     unsigned long *mapped_aperture_bytes,
                                     unsigned long *engine_type,
                                     unsigned long *engine_caps,
                                     unsigned long *gtt_linear_base,
                                     unsigned long *ring_linear_base,
                                     unsigned long *ring_bytes)
{
    v9x_stub_engine(framebuffer_linear_base, control_linear_base,
                    mapped_aperture_bytes, engine_type, engine_caps,
                    gtt_linear_base, ring_linear_base, ring_bytes);
    *engine_type = 2ul;
}

static void v9x_stub_other_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    v9x_stub_engine(framebuffer_linear_base, control_linear_base,
                    mapped_aperture_bytes, engine_type, engine_caps,
                    gtt_linear_base, ring_linear_base, ring_bytes);
    *engine_type = 3ul;
}

/* The hooks of the rows with a DCE 4 to 11 display engine, one here for the
 * several they have: ati_gamma16.c knows those rows by them. */
static void v9x_stub_dce_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    v9x_stub_engine(framebuffer_linear_base, control_linear_base,
                    mapped_aperture_bytes, engine_type, engine_caps,
                    gtt_linear_base, ring_linear_base, ring_bytes);
    *engine_type = 4ul;
}

/* The GCN 1 rows' hook. ati_hw16.c tells those rows apart by their engine
 * hook (v9x_ati_si_row), so their stubs share one of their own, as the
 * real rows share oland_hw16.c's; with the common stub every chip looked
 * like a GCN 1 row to the heap test. */
static void v9x_stub_si_engine(unsigned long framebuffer_linear_base,
                               unsigned long *control_linear_base,
                               unsigned long *mapped_aperture_bytes,
                               unsigned long *engine_type,
                               unsigned long *engine_caps,
                               unsigned long *gtt_linear_base,
                               unsigned long *ring_linear_base,
                               unsigned long *ring_bytes)
{
    v9x_stub_other_engine(framebuffer_linear_base, control_linear_base,
                          mapped_aperture_bytes, engine_type, engine_caps,
                          gtt_linear_base, ring_linear_base, ring_bytes);
}

const V9X_HW16_DEVICE v9x_virge_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
/* The ViRGE's alias. It is declared in the ViRGE's module rather than the
 * Trio64's, because the Trio3D/2X is an S3D part and takes the ViRGE's hooks -
 * a stub here all the same, on the same terms as the rest. */
const V9X_HW16_DEVICE v9x_trio3d2x_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_trio3d_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_trio_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
/* The Trio64's aliases. Stubs like the rest: what this file checks about them
 * is that the family's device list has one entry per manifest id, which is a
 * count, not an identity. */
const V9X_HW16_DEVICE v9x_trio32_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_aurora64_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_trio32_64_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_trio64uv_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_trio64v2_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mach64_vt2_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_rage_mobility_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_rage_iic_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_rage_iic_engine
};
/* The ATI aliases: the VT2's, the Rage IIC's and the Mobility-M's.
 * Stubs on the same terms as the Trio64's. */
const V9X_HW16_DEVICE v9x_mach64_vt3_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mach64_vt4_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_ati_4754_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_rage_iic_engine
};
const V9X_HW16_DEVICE v9x_ati_4755_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_rage_iic_engine
};
const V9X_HW16_DEVICE v9x_ati_4756_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_rage_iic_engine
};
const V9X_HW16_DEVICE v9x_ati_4759_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_rage_iic_engine
};
const V9X_HW16_DEVICE v9x_ati_475a_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_rage_iic_engine
};
const V9X_HW16_DEVICE v9x_ati_4c54_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c47_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4742_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4744_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4747_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4749_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4750_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4751_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_474c_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_474d_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_474e_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_474f_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4752_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4753_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c42_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c44_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c49_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c50_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c51_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c4e_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c52_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_ati_4c53_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_mobility_engine
};
const V9X_HW16_DEVICE v9x_rage128_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_evergreen_cedar_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_caicos_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_cedar_68fa_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_caicos_6779_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_juniper_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_redwood_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_turks_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_palm_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_evergreen_trinity_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_vi_carrizo_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_cik_mullins_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_cik_mullins_9850_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_dce_engine
};
const V9X_HW16_DEVICE v9x_si_oland_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_si_engine
};
const V9X_HW16_DEVICE v9x_rs690_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_r600_rv630_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_r600_rv610_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_r600_rs880_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_r700_rv730_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_r700_m92_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv280_9250_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv280_9200se_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv280_9200_5961_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv280_9200_5962_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv515_x1300_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv515_m52_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_soc15_cezanne_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
const V9X_HW16_DEVICE v9x_rv380_x600_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_other_engine
};
void v9x_cezanne_publish_diagnostics(v9x_hw16_write_fn write)
{
    (void)write;
}
const V9X_HW16_DEVICE v9x_si_oland_6611_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_si_engine
};
const V9X_HW16_DEVICE v9x_si_verde_w4100_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_si_engine
};
const V9X_HW16_DEVICE v9x_si_pitcairn_w7000_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_si_engine
};
const V9X_HW16_DEVICE v9x_si_tahiti_w9000_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, v9x_stub_si_engine
};
void v9x_carrizo_publish_diagnostics(v9x_hw16_write_fn write)
{
    (void)write;
}
void v9x_mullins_publish_diagnostics(v9x_hw16_write_fn write)
{
    (void)write;
}
void v9x_oland_publish_diagnostics(v9x_hw16_write_fn write)
{
    (void)write;
}
void v9x_cedar_publish_diagnostics(v9x_hw16_write_fn write)
{
    (void)write;
}
unsigned long v9x_cedar_measure_video_memory(unsigned long mapped_bytes,
                                             unsigned long reported_bytes)
{
    (void)reported_bytes;
    return mapped_bytes;
}
/* The active chip, as enable16.c's PCI scan names it; none unless a test
 * sets it. */
static const V9X_HW16_DEVICE *v9x_test_active_device;
const V9X_HW16_DEVICE *v9x_hw16_active_device(void)
{
    return v9x_test_active_device;
}
const V9X_HW16_DEVICE v9x_sis6326_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mga2064w_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mga2164w_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mystique_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mga2164w_agp_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_mystique_agp_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_vsa100_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_riva128_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_g210_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_0a62_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_0a63_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_0a66_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_0a67_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_0a7b_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_10c3_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gt218_10c5_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_g96_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_g92_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_g92_0601_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_g92_0614_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_g92_0414_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_g92_0615_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_gf108_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_nv34_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
const V9X_HW16_DEVICE v9x_ga102_device = {
    0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
/* ga102_hw16.c's heap cut; its arithmetic is ga102_fb.c's, tested in
 * test_ga102_chan.c. */
unsigned long v9x_ga102_reserve_video_memory(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    (void)visible_bytes;
    return usable_bytes - 0x00200000ul;
}
unsigned long v9x_gt218_measure_video_memory(unsigned long mapped_bytes,
                                             unsigned long reported_bytes)
{
    (void)reported_bytes;
    return mapped_bytes;
}
/* gf108_hw16.c's heap cut; its arithmetic is gf108_fb.c's, tested in
 * test_gf108_chan.c. */
unsigned long v9x_gf108_reserve_video_memory(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    (void)visible_bytes;
    return usable_bytes - 0x00200000ul;
}
/* gf108_hw16.c's BAR0 window, which needs the mini-VDD. */
unsigned long v9x_gf108_control_window(void)
{
    return 0ul;
}
/* gt218_hw16.c's heap cut is not linked here; its arithmetic is
 * gt218_reserve.c's, tested in test_nv50_init.c. */
unsigned long v9x_gt218_reserve_video_memory(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    (void)visible_bytes;
    return usable_bytes;
}

void v9x_s3_publish_diagnostics(const V9X_HW16_DEVICE *device,
                                v9x_hw16_write_fn write)
{
    (void)device;
    (void)write;
}

unsigned long v9x_s3_read_aperture(void) { return 0ul; }
unsigned long v9x_s3_read_video_memory(void) { return 0ul; }
/* Port I/O, so it cannot run here; the family table only needs the symbol. The
 * behaviour this stands in for is asserted in test_family_matrix.c against the
 * manifest instead. */
unsigned short v9x_s3_identify_without_pci(void) { return 0xffffu; }

/* runtime.asm's framebuffer primitives for the matrox memory walk; the
 * walk's decisions are tested in test_vram_probe.c. */
unsigned long __far __pascal V9xMgaScreenExchange(unsigned long offset,
                                                  unsigned long value)
{
    (void)offset;
    (void)value;
    return 0ul;
}

unsigned long __far __pascal V9xMgaScreenRead(unsigned long offset)
{
    (void)offset;
    return 0ul;
}

/* runtime.asm's BAR2 read for the 3dfx memory hook; the decode it feeds is
 * tested in test_vsa100_decode.c. */
unsigned short __far __pascal V9xTdfxReadMemoryRegs(unsigned long __far *regs)
{
    (void)regs;
    return 0u;
}

/* And its register read and write for the desktop placement, whose values
 * are tested in test_vsa100_decode.c. */
unsigned short __far __pascal V9xTdfxIoRead(unsigned short offset,
                                            unsigned long __far *value)
{
    (void)offset;
    (void)value;
    return 0u;
}

unsigned short __far __pascal V9xTdfxIoWrite(unsigned short offset,
                                             unsigned long value)
{
    (void)offset;
    (void)value;
    return 0u;
}

/* runtime.asm's BAR0 access for the nvidia DAC switch; one register, no
 * decision to test here. */
unsigned short __far __pascal V9xNv3Selector(unsigned long linear)
{
    (void)linear;
    return 0u;
}

unsigned long __far __pascal V9xNv3Read(unsigned long offset)
{
    (void)offset;
    return 0ul;
}

void __far __pascal V9xNv3Write(unsigned long offset, unsigned long value)
{
    (void)offset;
    (void)value;
}

/* runtime.asm's vm family verbs: no adapter answers here, so the probe
 * finds no I/O BAR and the DISPI read sees whatever the host port gives. */
unsigned short __far __pascal V9xPciReadVmIoBar(unsigned short __far *port)
{
    (void)port;
    return 0u;
}
unsigned long __far __pascal V9xVmSvgaRead(unsigned short port,
                                           unsigned long index)
{
    (void)port;
    (void)index;
    return 0ul;
}
void __far __pascal V9xVmSvgaWrite(unsigned short port, unsigned long index,
                                   unsigned long value)
{
    (void)port;
    (void)index;
    (void)value;
}
unsigned short __far __pascal V9xPciReadBar(unsigned long __far *base,
                                            unsigned short bar_index)
{
    (void)base;
    (void)bar_index;
    return 0u;
}
/* The vm cursor's DIB Engine calls and the screen PDEVICE: nothing here
 * calls SetCursor or MoveCursor. */
void __far __pascal V9xDibSetCursorCall(void __far *shape,
                                        void __far *device)
{
    (void)shape;
    (void)device;
}
void __far __pascal V9xDibMoveCursorCall(short x, short y,
                                         void __far *device)
{
    (void)x;
    (void)y;
    (void)device;
}
void __far *v9x_driver_pdevice;
/* The FIFO map and its selector: refused, so no mode set here brings a
 * FIFO up (none sets a mode anyway). */
unsigned short __far __pascal V9xMiniVmPool(
    unsigned long bytes, unsigned long __far *linear,
    unsigned long __far *physical, unsigned long __far *size)
{
    (void)bytes;
    *linear = 0ul;
    *physical = 0ul;
    *size = 0ul;
    return 0u;
}
unsigned long __far __pascal V9xVmFifoMap(unsigned long physical,
                                          unsigned long bytes)
{
    (void)physical;
    (void)bytes;
    return 0ul;
}
unsigned short __far __pascal V9xEngineSelector(unsigned long linear_base,
                                                unsigned short limit)
{
    (void)linear_base;
    (void)limit;
    return 0u;
}

/* runtime.asm's PAT verbs for the vbe write-combining fallback; the
 * decision is test_pat.c's, and no fallback runs here. */
unsigned short __far __pascal V9xMiniPatInfo(unsigned long __far *low,
                                             unsigned long __far *high,
                                             unsigned short __far *flags)
{
    (void)low;
    (void)high;
    (void)flags;
    return 0u;
}

unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why)
{
    (void)linear;
    (void)bytes;
    (void)old_high;
    (void)new_high;
    (void)pages;
    (void)back;
    (void)why;
    return 0u;
}

/* ddi.c's selected mode and modes16.c's layout, which that switch reads;
 * no mode is selected here. */
unsigned short v9x_selected_mode_geometry(unsigned short *width,
                                          unsigned short *height,
                                          unsigned short *bpp,
                                          unsigned short *pitch)
{
    (void)width;
    (void)height;
    (void)bpp;
    (void)pitch;
    return 0u;
}

unsigned short v9x_modes16_highcolor(void)
{
    return 0u;
}

unsigned long v9x_vbe_vram_reported = 0ul;
unsigned short v9x_pci_match = 0u;
unsigned long v9x_pci_display_ids = 0ul;
unsigned short v9x_vbe_scan_bytes = 0u;
unsigned short v9x_vbe_scan_pixels = 0u;
unsigned short v9x_vbe_scan_lines = 0u;
unsigned short v9x_vbe_pitch_before = 0u;
unsigned short v9x_active_pitch = 0u;
unsigned short v9x_active_small = 0u;
unsigned short v9x_palettized = 0u;
unsigned short v9x_active_width = 0u;

#define v9x_hw16 v9x_hw16_s3
#include "../../src/chipsets/s3/s3_hw16.c"
#undef v9x_hw16

#define v9x_hw16 v9x_hw16_vbe
#include "../../src/chipsets/generic/vbe/vbe_hw16.c"
#undef v9x_hw16

/* runtime.asm's 32-bit register entries, which ati_gamma16.c's AVIVO
 * writer calls: every write recorded, and LUT_SEL read back as a value
 * with bit 0 and a neighbour set, so the test sees what is kept. */
#define V9X_TEST_ENGINE_WRITES 300u
#define V9X_TEST_LUT_SEL_READ  0x00000101ul
static unsigned short v9x_test_engine_offsets[V9X_TEST_ENGINE_WRITES];
static unsigned long v9x_test_engine_values[V9X_TEST_ENGINE_WRITES];
static unsigned int v9x_test_engine_count = 0u;
/* CRTC_CONTROL and GRPH_ENABLE of the DCE rows' first controller. */
static unsigned long v9x_test_dce_live = 0x10410311ul;
/* GRPH_CONTROL there: the t630 at 16 bpp. */
static unsigned long v9x_test_dce_plane = 0x0a108109ul;

unsigned long V9xEngineRead(unsigned short offset)
{
    if (offset == 0x6800u || offset == 0x6e70u) {
        return v9x_test_dce_live;
    }
    if (offset == 0x6804u) {
        return v9x_test_dce_plane;
    }
    return offset == 0x6108u ? V9X_TEST_LUT_SEL_READ : 0ul;
}

void V9xEngineWrite(unsigned short offset, unsigned long value)
{
    if (v9x_test_engine_count < V9X_TEST_ENGINE_WRITES) {
        v9x_test_engine_offsets[v9x_test_engine_count] = offset;
        v9x_test_engine_values[v9x_test_engine_count] = value;
    }
    ++v9x_test_engine_count;
}

/* rv515_engine16.c's register window for the AVIVO palette. */
static unsigned char v9x_test_avivo_registers[0x10000];
static unsigned int v9x_test_avivo_refused = 0u;
volatile unsigned char *v9x_avivo_register_window(void)
{
    return v9x_test_avivo_refused ? 0 : v9x_test_avivo_registers;
}

/* ddi.c's: the mode being shown. */
unsigned long v9x_active_visible_bytes = 307200ul;

/* dce_window16.c's window, for the 256-colour rows a BIOS does not have. */
static unsigned int v9x_test_dce_refused = 0u;
unsigned short v9x_dce_register_window(const V9X_HW16_DEVICE *device)
{
    return v9x_test_dce_refused == 0u && device != 0 ? 1u : 0u;
}

/* cezanne_audio16.c's dispatch, which ati_hw16.c's table names, and the
 * Cezanne hook's outcome; the register lists are tested in
 * test_display_audio.c and test_dcn21_audio.c, and nothing here sets a
 * mode. */
void v9x_ati_audio_after_mode_set(const V9X_HW16_DEVICE *device)
{
    (void)device;
}
const char *v9x_dcn21_audio_state(void)
{
    return "not-run";
}

/* rs690_memory16.c's ring reserve; the arithmetic is test_rs690_2d.c's. */
unsigned long v9x_rs690_ring_linear(unsigned long framebuffer_linear_base)
{
    (void)framebuffer_linear_base;
    return 0ul;
}
unsigned long v9x_rs690_reserve_video_memory(const V9X_HW16_DEVICE *device,
                                             unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    (void)device;
    (void)visible_bytes;
    return usable_bytes;
}

/* rs690_memory16.c's register values, which read the chip; the size they
 * give is tested in test_rs690_2d.c. */
const char *v9x_rs690_memory_diagnostic(unsigned short index,
                                        const char **key)
{
    (void)index;
    (void)key;
    return 0;
}

/* ati_timing16.c's plan, which ati_hw16.c's diagnostics hook calls on the
 * X1300; it reads the ROM and writes INI files, and the plan itself is
 * test_atom_vesa.c's. */
void v9x_rv515_plan_timing(void)
{
}
void v9x_ati_plan_wide(const V9X_HW16_DEVICE *device)
{
    (void)device;
}

/* nvidia_vbios16.c's plan, which nvidia_hw16.c's hook calls on the GT 630:
 * the same, and test_gf108_clk.c's. */
void v9x_nvidia_plan_mode(void)
{
}

#define v9x_hw16 v9x_hw16_ati
#include "../../src/chipsets/ati/ati_hw16.c"
#undef v9x_hw16
#include "../../src/chipsets/ati/ati_gamma16.c"
/* ati_hw16.c's write-combining stub calls it; the PAT verbs are the stubs
 * above, and the decision is test_pat.c's. */
#include "../../src/chipsets/ati/ati_wc16.c"

#define v9x_hw16 v9x_hw16_sis
#include "../../src/chipsets/sis/sis_hw16.c"
#undef v9x_hw16

#define v9x_hw16 v9x_hw16_matrox
#include "../../src/chipsets/matrox/mga_hw16.c"
#undef v9x_hw16

#define v9x_hw16 v9x_hw16_tdfx
#include "../../src/chipsets/tdfx/tdfx_hw16.c"
#undef v9x_hw16

#define v9x_hw16 v9x_hw16_nvidia
#include "../../src/chipsets/nvidia/nvidia_hw16.c"
#undef v9x_hw16

#define v9x_hw16 v9x_hw16_vm
#ifdef __LINUX__
/* One flat segment, so there is no DS to load, and Watcom's Linux library
 * routine for it does not link into a flat program. */
#define __loadds
#endif
#include "../../src/chipsets/vm/vm_hw16.c"
#undef v9x_hw16

static const struct {
    const char *family_id;
    const V9X_HW16_OPS *ops;
} v9x_hw16_tables[] = {
    { "s3",  &v9x_hw16_s3  },
    { "vbe", &v9x_hw16_vbe },
    { "ati", &v9x_hw16_ati },
    { "sis", &v9x_hw16_sis },
    { "matrox", &v9x_hw16_matrox },
    { "3dfx", &v9x_hw16_tdfx },
    { "nvidia", &v9x_hw16_nvidia },
    { "vm", &v9x_hw16_vm }
};

#define V9X_HW16_TABLE_COUNT \
    (sizeof(v9x_hw16_tables) / sizeof(v9x_hw16_tables[0]))

static const V9X_HW16_OPS *ops_for_family(const char *family_id)
{
    unsigned int index;

    for (index = 0u; index < V9X_HW16_TABLE_COUNT; ++index) {
        if (strcmp(v9x_hw16_tables[index].family_id, family_id) == 0) {
            return v9x_hw16_tables[index].ops;
        }
    }
    return 0;
}

/*
 * Every chip's manifest mode list must be the family's C table, row for row
 * and in the same order.
 *
 * Order is part of the contract, not an incidental: GDI enumerates the MODES
 * registry key in the order the INF writes it, which Get-V9xInfModeLines
 * sorts by depth then width then height, and the driver's own list has to
 * agree with that enumeration. The 640x400 Doom95 row sitting after the other
 * 8-bpp rows is the visible consequence.
 */
static void test_mode_tables_match_manifests(void)
{
    unsigned int chip_index;
    unsigned int checked = 0u;

    for (chip_index = 0u; chip_index < V9X_FAMILY_MATRIX_COUNT; ++chip_index) {
        const struct v9x_family_matrix_chip *chip =
            &v9x_family_matrix[chip_index];
        const V9X_HW16_OPS *ops = ops_for_family(chip->family_id);
        unsigned int mode_index;

        if (ops == 0) {
            continue; /* A family whose table this file does not include. */
        }
        ++checked;
        HCHECK(chip->family_id, strcmp(ops->family_id, chip->family_id) == 0);
        HCHECK(chip->family_id, ops->mode_count == chip->mode_count);
        if (ops->mode_count != chip->mode_count) {
            continue;
        }
        for (mode_index = 0u; mode_index < chip->mode_count; ++mode_index) {
            const struct v9x_family_matrix_mode *want =
                &chip->modes[mode_index];
            const V9X_HW16_MODE *got = &ops->modes[mode_index];

            HCHECK(chip->family_id, got->width == want->width);
            HCHECK(chip->family_id, got->height == want->height);
            HCHECK(chip->family_id,
                   got->bits_per_pixel == want->bits_per_pixel);
            HCHECK(chip->family_id, got->vbe_mode == want->vbe_mode);
        }
    }

    /* If the family ids ever stop matching, every loop above goes vacuous and
     * this file would pass while checking nothing. */
    HCHECK("matrix", checked != 0u);
}

/*
 * The family's device list must have one entry per PCI id the manifest names -
 * chips and their aliases alike.
 *
 * The scan copies this array into the fixed table runtime.asm walks, one slot
 * per entry, so an alias the manifest declares and the device list omits binds
 * in the INF and is then never scanned for: Windows installs the driver and
 * Enable reports no matching device. Nothing else catches that. It is a count
 * rather than an id comparison because the descriptors are stubbed above;
 * test_family_matrix.c is where the ids themselves are held to the manifest.
 */
static void test_device_lists_cover_every_manifest_id(void)
{
    unsigned int table_index;

    for (table_index = 0u; table_index < V9X_HW16_TABLE_COUNT; ++table_index) {
        const char *family_id = v9x_hw16_tables[table_index].family_id;
        const V9X_HW16_OPS *ops = v9x_hw16_tables[table_index].ops;
        unsigned int declared = 0u;
        unsigned int index;

        for (index = 0u; index < V9X_FAMILY_MATRIX_COUNT; ++index) {
            if (strcmp(v9x_family_matrix[index].family_id, family_id) == 0) {
                ++declared;
            }
        }
        for (index = 0u; index < V9X_FAMILY_MATRIX_ALIAS_COUNT; ++index) {
            if (strcmp(v9x_family_matrix_aliases[index].family_id,
                       family_id) == 0) {
                ++declared;
            }
        }

        if (ops->device_count != declared) {
            printf("FAIL %s:%u: %s has %u device entries for %u manifest "
                   "id(s)\n",
                   __FILE__, (unsigned int)__LINE__, family_id,
                   (unsigned int)ops->device_count, declared);
            ++hw16_failures;
        }
    }
}

/*
 * The pitch is the one field the manifest does not carry, so it is checked
 * against the geometry instead: these are packed linear modes, so a scan line
 * is exactly width * bytes-per-pixel. A pitch that disagrees would put every
 * scan line in the wrong place, and it is a plain hand-typed number in the
 * table.
 */
static void test_mode_pitches_are_packed(void)
{
    unsigned int table_index;

    for (table_index = 0u; table_index < V9X_HW16_TABLE_COUNT; ++table_index) {
        const V9X_HW16_OPS *ops = v9x_hw16_tables[table_index].ops;
        unsigned int mode_index;

        for (mode_index = 0u; mode_index < ops->mode_count; ++mode_index) {
            const V9X_HW16_MODE *mode = &ops->modes[mode_index];
            /* Rounded up to a whole 8 pixels: the vm family's 1366 rows,
             * which QEMU's DISPI scans 1368 wide. Every other row's width
             * is already a multiple of 8. */
            unsigned long expected =
                ((unsigned long)(mode->width + 7u) & ~7ul) *
                (unsigned long)(mode->bits_per_pixel / 8u);

            HCHECK(ops->family_id, (mode->bits_per_pixel % 8u) == 0u);
            HCHECK(ops->family_id, (unsigned long)mode->pitch == expected);
            /* pitch is a 16-bit field; a mode whose scan line does not fit in
             * it would be silently truncated. */
            HCHECK(ops->family_id, expected <= 0xffffuL);
        }
    }
}

/*
 * modes[0] is the mode Enable falls back to when the registry names none, and
 * every family's boot path depends on it being the safest one there is.
 */
static void test_first_mode_is_the_fallback(void)
{
    unsigned int table_index;

    for (table_index = 0u; table_index < V9X_HW16_TABLE_COUNT; ++table_index) {
        const V9X_HW16_OPS *ops = v9x_hw16_tables[table_index].ops;

        HCHECK(ops->family_id, ops->mode_count != 0u);
        if (ops->mode_count == 0u) {
            continue;
        }
        HCHECK(ops->family_id, ops->modes[0].width == 640u);
        HCHECK(ops->family_id, ops->modes[0].height == 480u);
        HCHECK(ops->family_id, ops->modes[0].bits_per_pixel == 8u);
    }
}

/*
 * The two ways a family can survive a PCI scan that matched nothing are
 * alternatives, not layers.
 *
 * pci_match_optional says "proceed without knowing which card this is", and a
 * tier-0 family can afford that because it touches no chip register.
 * identify_without_pci says "find out another way", and a family with
 * chip-specific pokes needs that narrower answer instead. Setting both would
 * make the identification pointless - the tolerance would accept the card
 * whatever the hook concluded - which is a quiet way to lose a safety property
 * while appearing to add one.
 *
 * A hook with no devices to match against can never succeed, so that pairing is
 * refused too.
 */
static void test_pci_miss_strategies_are_exclusive(void)
{
    unsigned int table_index;

    for (table_index = 0u; table_index < V9X_HW16_TABLE_COUNT; ++table_index) {
        const V9X_HW16_OPS *ops = v9x_hw16_tables[table_index].ops;

        HCHECK(ops->family_id,
               !(ops->pci_match_optional != 0u &&
                 ops->identify_without_pci != 0));
        if (ops->identify_without_pci != 0) {
            HCHECK(ops->family_id, ops->device_count != 0u);
        }
    }
}

/*
 * The ati family's heap size: the X600 takes the whole 64 MiB its row maps
 * (its BAR0 window, rv380_hw16.c), as the Evergreen rows take theirs, and
 * the Carrizo takes its 128 MiB, past VBE's 48 (step 7b of docs\plans\
 * ati-carrizo-dx9-3dmark03.md); the 9250 answers 0, which keeps the VBE's
 * 16 MiB (enable16.c).
 */
static void test_ati_heap_follows_the_mapping(void)
{
    const unsigned long mapped = 0x04000000ul;
    const unsigned long reported = 0x01000000ul;

    v9x_test_active_device = &v9x_rv380_x600_device;
    HCHECK("ati",
           v9x_hw16_ati.measure_video_memory(mapped, reported) == mapped);
    v9x_test_active_device = &v9x_rv280_9250_device;
    HCHECK("ati", v9x_hw16_ati.measure_video_memory(mapped, reported) == 0ul);
    /* The X1200: what its registers allowed, or the VBE's figure when the
     * mapping stayed at the family's 16 MiB (rs690_memory.h). */
    v9x_test_active_device = &v9x_rs690_device;
    HCHECK("ati",
           v9x_hw16_ati.measure_video_memory(mapped, reported) == mapped);
    HCHECK("ati", v9x_hw16_ati.measure_video_memory(
                      0x02000000ul, reported) == 0x02000000ul);
    HCHECK("ati", v9x_hw16_ati.measure_video_memory(
                      0x01000000ul, 0x00800000ul) == 0ul);
    v9x_test_active_device = &v9x_si_oland_device;
    HCHECK("ati",
           v9x_hw16_ati.measure_video_memory(mapped, reported) == mapped);
    v9x_test_active_device = &v9x_vi_carrizo_device;
    HCHECK("ati",
           v9x_hw16_ati.measure_video_memory(mapped, reported) == mapped);
    /* Mullins, both ids. */
    v9x_test_active_device = &v9x_cik_mullins_device;
    HCHECK("ati",
           v9x_hw16_ati.measure_video_memory(mapped, reported) == mapped);
    v9x_test_active_device = &v9x_cik_mullins_9850_device;
    HCHECK("ati",
           v9x_hw16_ati.measure_video_memory(mapped, reported) == mapped);
    /* The full 192 MiB map: its top 64 MiB is the buffer span, not heap
     * (V9X_VI_VB_SPAN_BYTES), on every row whose HAL places buffers. */
    HCHECK("ati", v9x_hw16_ati.measure_video_memory(
                      0x0c000000ul, reported) == 0x08000000ul);
    v9x_test_active_device = &v9x_cik_mullins_device;
    HCHECK("ati", v9x_hw16_ati.measure_video_memory(
                      0x0c000000ul, reported) == 0x08000000ul);
    v9x_test_active_device = &v9x_vi_carrizo_device;
    HCHECK("ati", v9x_hw16_ati.measure_video_memory(
                      0x0c000000ul, reported) == 0x08000000ul);
    v9x_test_active_device = 0;
}

/*
 * Gamma is claimed only where the family's hook writes the table the device
 * scans out through. A family with load_gamma must say which devices those
 * are, and in the ati family only the Mach64-class rows (the Rage IIC and
 * the Mobility-M, and the aliases that share their descriptors) have the
 * DAC at 04C0h that its hook writes, and the AVIVO rows (the X1300 and the
 * RS690) the LUT its second writer loads, and Evergreen, Northern Islands
 * and GCN the one its third loads; the Rage 128, R200, R6xx and R7xx rows and
 * Cezanne do not (docs\issues\2026-11-09-ati-gamma-hook-writes-mach64-dac-
 * on-evergreen.md).
 */
static void test_gamma_only_where_the_hook_writes_the_dac(void)
{
    unsigned int table_index;
    unsigned int index;
    unsigned int claimed = 0u;

    for (table_index = 0u; table_index < V9X_HW16_TABLE_COUNT; ++table_index) {
        const V9X_HW16_OPS *ops = v9x_hw16_tables[table_index].ops;

        HCHECK(ops->family_id,
               (ops->load_gamma == 0) == (ops->gamma_device == 0));
    }

    /* No row of the nvidia family: the 9500 GT's VGA DAC takes a ramp and
     * gives it back, and the monitor does not follow it (GitHub 39,
     * docs\issues\2026-12-03-github-39-nvidia-no-gamma-ramp.md). */
    HCHECK("nvidia", v9x_hw16_nvidia.load_gamma == 0);

    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rage_mobility_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rage_iic_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_ati_4c52_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_ati_4755_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rage128_device) == 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_evergreen_cedar_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_evergreen_trinity_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_evergreen_turks_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_si_oland_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_si_oland_6611_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_si_tahiti_w9000_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_vi_carrizo_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_r600_rv630_device) == 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_r700_rv730_device) == 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rs690_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rv515_x1300_device) != 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rv280_9250_device) == 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_soc15_cezanne_device) == 0u);
    HCHECK("ati", v9x_hw16_ati.gamma_device(&v9x_rv380_x600_device) == 0u);

    /* Every row that claims it names a register window to write through. */
    for (index = 0u; index < v9x_hw16_ati.device_count; ++index) {
        const V9X_HW16_DEVICE *device = v9x_hw16_ati.devices[index];

        if (v9x_hw16_ati.gamma_device(device) != 0u) {
            HCHECK("ati", device->fill_engine_descriptor != 0);
            ++claimed;
        }
    }
    /* The Rage IIC, the Mobility-M and their 27 aliases; the X1300 and
     * the RS690; nine Evergreen and Northern Islands rows, five of GCN 1,
     * the two Mullins and Carrizo. */
    HCHECK("ati", claimed == 48u);
}

/*
 * nvidia_hw16.c takes the Tesla rows as one run of its device list. Every
 * row but the RIVA 128, the FX 5200, the GT 630 and the RTX 3080 is one, so
 * a row added outside the run, or a count left behind, fails here. The
 * GT 630's heap is its own, the 64 MiB of BAR1 that were read
 * (gf108_fb.h); the RTX 3080 keeps the 4F00h figure and is cut for its
 * channel.
 */
static void test_every_tesla_row_has_the_gt218_heap(void)
{
    unsigned int index;
    unsigned int gf108_rows = 0u;
    unsigned int ga102_rows = 0u;

    for (index = 0u; index < v9x_hw16_nvidia.device_count; ++index) {
        const V9X_HW16_DEVICE *device = v9x_hw16_nvidia.devices[index];
        unsigned long expected =
            device == &v9x_riva128_device || device == &v9x_nv34_device ||
            device == &v9x_ga102_device ?
                0ul :
            device == &v9x_gf108_device ? 0x04000000ul : 0x08000000ul;

        v9x_test_active_device = device;
        HCHECK("nvidia", v9x_hw16_nvidia.measure_video_memory(
                             0x08000000ul, 0x00e00000ul) == expected);
        /* The GT 630's heap is cut for its graphics engine. */
        if (device == &v9x_gf108_device) {
            HCHECK("nvidia", v9x_hw16_nvidia.reserve_video_memory(
                                 0x04000000ul, 0x00300000ul) ==
                             0x03e00000ul);
            ++gf108_rows;
        }
        if (device == &v9x_ga102_device) {
            HCHECK("nvidia", v9x_hw16_nvidia.reserve_video_memory(
                                 0x01000000ul, 0x00300000ul) ==
                             0x00e00000ul);
            ++ga102_rows;
        }
    }
    HCHECK("nvidia", gf108_rows == 1u);
    HCHECK("nvidia", ga102_rows == 1u);
    v9x_test_active_device = 0;
}

/*
 * The AVIVO writer's register sequence, as Linux's avivo_crtc_load_lut:
 * ten setup writes, 256 entries into DC_LUT_30_COLOR, then LUT_SEL with
 * only bit 0 cleared. The Mach64 rows never reach it.
 */
static void test_avivo_gamma_writes_lut_a(void)
{
    static unsigned char registers[0x10000];
    static unsigned char table[3][256];
    unsigned int index;
    unsigned int entries = 0u;

    for (index = 0u; index < 256u; ++index) {
        table[0][index] = (unsigned char)index;
        table[1][index] = (unsigned char)(255u - index);
        table[2][index] = 0x80u;
    }

    v9x_test_engine_count = 0u;
    HCHECK("ati", v9x_ati_load_gamma_leaf(registers, sizeof(registers),
                                          &table[0][0],
                                          &v9x_rage_mobility_device) == 1u);
    HCHECK("ati", v9x_test_engine_count == 0u);

    v9x_test_engine_count = 0u;
    HCHECK("ati", v9x_ati_load_gamma_leaf(registers, sizeof(registers),
                                          &table[0][0],
                                          &v9x_rv515_x1300_device) == 1u);
    HCHECK("ati", v9x_test_engine_count == 267u);
    if (v9x_test_engine_count != 267u) {
        return;
    }
    HCHECK("ati", v9x_test_engine_offsets[0] == 0x64c0u);
    HCHECK("ati", v9x_test_engine_values[4] == 0xfffful);
    HCHECK("ati", v9x_test_engine_offsets[9] == 0x649cu);
    HCHECK("ati", v9x_test_engine_values[9] == 0x3ful);
    for (index = 10u; index < 266u; ++index) {
        if (v9x_test_engine_offsets[index] == 0x6494u) {
            ++entries;
        }
    }
    HCHECK("ati", entries == 256u);
    /* Entry 0: red 0, green FFh, blue 80h. */
    HCHECK("ati", v9x_test_engine_values[10] == 0x000ffe02ul);
    HCHECK("ati", v9x_test_engine_offsets[266] == 0x6108u);
    HCHECK("ati", v9x_test_engine_values[266] == 0x00000100ul);
    HCHECK("ati", registers[0x6488u] == 0u);
}

/*
 * The DCE 4 to 11 writer, as Linux's dce4_crtc_load_lut: control, three
 * black and three white offsets, mode, write mask and first index, then 256
 * entries. Nothing is written while the first controller is not the one
 * scanning, or through a window too small to hold its registers.
 */
static void test_dce_gamma_writes_the_first_controllers_table(void)
{
    static const unsigned short setup[10] = {
        0x6a00u, 0x6a04u, 0x6a08u, 0x6a0cu, 0x6a10u, 0x6a14u, 0x6a18u,
        0x69e0u, 0x69f8u, 0x69e4u
    };
    static const unsigned long values[10] = {
        0ul, 0ul, 0ul, 0ul, 0xfffful, 0xfffful, 0xfffful, 0ul, 7ul, 0ul
    };
    const V9X_HW16_DEVICE *rows[2];
    static unsigned char registers[0x10000];
    static unsigned char table[3][256];
    unsigned int index;
    unsigned int row;

    rows[0] = &v9x_evergreen_cedar_device;
    rows[1] = &v9x_vi_carrizo_device;
    for (index = 0u; index < 256u; ++index) {
        table[0][index] = (unsigned char)index;
        table[1][index] = (unsigned char)(255u - index);
        table[2][index] = 0x80u;
    }
    for (row = 0u; row < 2u; ++row) {
        v9x_test_engine_count = 0u;
        HCHECK("ati", v9x_ati_load_gamma_leaf(registers, sizeof(registers),
                                              &table[0][0], rows[row]) == 1u);
        HCHECK("ati", v9x_test_engine_count == 266u);
        if (v9x_test_engine_count != 266u) {
            return;
        }
        for (index = 0u; index < 10u; ++index) {
            HCHECK("ati", v9x_test_engine_offsets[index] == setup[index]);
            HCHECK("ati", v9x_test_engine_values[index] == values[index]);
        }
        for (index = 10u; index < 266u; ++index) {
            HCHECK("ati", v9x_test_engine_offsets[index] == 0x69f0u);
        }
        /* Entry 0: red 0, green FFh, blue 80h. Entry 255 the other way. */
        HCHECK("ati", v9x_test_engine_values[10] == 0x000ffe02ul);
        HCHECK("ati", v9x_test_engine_values[265] == 0x3ff00202ul);
    }

    v9x_test_engine_count = 0u;
    v9x_test_dce_live = 0x10400310ul;
    HCHECK("ati", v9x_ati_load_gamma_leaf(registers, sizeof(registers),
                                          &table[0][0], rows[0]) == 0u);
    v9x_test_dce_live = 0x10410311ul;
    HCHECK("ati", v9x_ati_load_gamma_leaf(registers, 0x6e70ul,
                                          &table[0][0], rows[0]) == 0u);
    HCHECK("ati", v9x_test_engine_count == 0u);
}

/*
 * The 256-colour palette on the AVIVO rows goes into the table D1 scans
 * through, as Linux loads it, and not through the VGA ports
 * (docs\issues\2026-12-28-github-94-t5730-x1200-no-engine.md). TABLE is
 * GDI's RGBQUAD: blue, green, red, reserved. Other rows, and a refused
 * window, leave it to the ports with nothing written.
 */
static void test_avivo_palette_writes_lut_a(void)
{
    static unsigned char table[256][4];
    unsigned int index;

    for (index = 0u; index < 256u; ++index) {
        table[index][0] = 0x80u;                        /* blue */
        table[index][1] = (unsigned char)(255u - index);
        table[index][2] = (unsigned char)index;         /* red */
        table[index][3] = 0xeeu;
    }

    HCHECK("ati", v9x_hw16_ati.load_palette != 0);
    if (v9x_hw16_ati.load_palette == 0) {
        return;
    }

    v9x_test_engine_count = 0u;
    v9x_test_active_device = &v9x_rage_mobility_device;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 0u);
    v9x_test_active_device = &v9x_evergreen_cedar_device;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 0u);
    v9x_test_active_device = &v9x_rs690_device;
    v9x_test_avivo_refused = 1u;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 0u);
    v9x_test_avivo_refused = 0u;
    HCHECK("ati", v9x_test_engine_count == 0u);

    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 1u);
    HCHECK("ati", v9x_test_engine_count == 267u);
    HCHECK("ati", v9x_test_avivo_registers[0x6488u] == 0u);
    HCHECK("ati", v9x_test_engine_offsets[10] == 0x6494u);
    /* Entry 0: red 0, green FFh, blue 80h, as the gamma writer packs it. */
    HCHECK("ati", v9x_test_engine_values[10] == 0x000ffe02ul);
    HCHECK("ati", v9x_test_engine_offsets[266] == 0x6108u);

    /* Part of a palette: from its own index, and only its own entries. */
    v9x_test_engine_count = 0u;
    v9x_test_active_device = &v9x_rv515_x1300_device;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 255u, 1u) == 1u);
    HCHECK("ati", v9x_test_engine_count == 12u);
    HCHECK("ati", v9x_test_avivo_registers[0x6488u] == 255u);
    /* Entry 255: red FFh, green 0, blue 80h. */
    HCHECK("ati", v9x_test_engine_values[10] == 0x3ff00202ul);
    v9x_test_active_device = 0;
}

/*
 * A palette on a card whose 256-colour rows are carried: the plane goes from
 * 16 bpp to 8 bpp indexed under its update lock, its other bits kept, and
 * the entries into the controller's table. The next palette finds the plane
 * there. A card with 256 colours of its own is left to the VGA ports.
 */
static void test_carried_palette(void)
{
    static unsigned char table[256][4];
    V9X_HW16_MODE modes[5];
    struct v9x_mode_masks masks[5];
    unsigned char publication[5];
    unsigned int index;

    for (index = 0u; index < 256u; ++index) {
        table[index][0] = 0x80u;
        table[index][1] = (unsigned char)(255u - index);
        table[index][2] = (unsigned char)index;
        table[index][3] = 0xeeu;
    }
    v9x_test_active_device = &v9x_vi_carrizo_device;
    v9x_test_engine_count = 0u;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 0u);
    HCHECK("ati", v9x_test_engine_count == 0u);

    memset(modes, 0, sizeof(modes));
    modes[0].width = 640u;
    modes[0].height = 480u;
    modes[0].bits_per_pixel = 16u;
    modes[0].pitch = 1280u;
    modes[0].vbe_mode = 0x0111u;
    publication[0] = V9X_MODE_PUB_PUBLISHED;
    HCHECK("ati", v9x_ati_carried_rows(&v9x_r600_rv630_device, modes, masks,
                                       publication, 1u, 4u) == 1u);
    HCHECK("ati", v9x_ati_carried_rows(&v9x_soc15_cezanne_device, modes,
                                       masks, publication, 1u, 5u) == 5u);
    HCHECK("ati", v9x_ati_carried_rows(&v9x_vi_carrizo_device, modes, masks,
                                       publication, 1u, 4u) == 4u);

    v9x_test_dce_refused = 1u;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 0u);
    HCHECK("ati", v9x_test_engine_count == 0u);
    v9x_test_dce_refused = 0u;

    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 1u);
    HCHECK("ati", v9x_test_engine_count == 269u);
    HCHECK("ati", v9x_test_engine_offsets[0] == 0x6844u &&
                      v9x_test_engine_values[0] == 0x00010000ul);
    HCHECK("ati", v9x_test_engine_offsets[1] == 0x6804u &&
                      v9x_test_engine_values[1] == 0x0a108008ul);
    HCHECK("ati", v9x_test_engine_offsets[2] == 0x6844u &&
                      v9x_test_engine_values[2] == 0ul);
    HCHECK("ati", v9x_test_engine_offsets[13] == 0x69f0u &&
                      v9x_test_engine_values[13] == 0x000ffe02ul);

    v9x_test_dce_plane = 0x0a108008ul;
    v9x_test_engine_count = 0u;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 255u, 1u) == 1u);
    HCHECK("ati", v9x_test_engine_count == 11u);
    HCHECK("ati", v9x_test_engine_offsets[9] == 0x69e4u &&
                      v9x_test_engine_values[9] == 255ul);
    HCHECK("ati", v9x_test_engine_values[10] == 0x3ff00202ul);

    /* 320x200: the plane's line and corner under the same lock, and the
     * part of it the scaler stretches under the scaler's. */
    v9x_test_dce_plane = 0x0a10800aul;
    v9x_active_width = 320u;
    v9x_active_pitch = 320u;
    v9x_active_visible_bytes = 64000ul;
    v9x_test_engine_count = 0u;
    HCHECK("ati", v9x_hw16_ati.load_palette(&table[0][0], 0u, 256u) == 1u);
    HCHECK("ati", v9x_test_engine_count == 275u);
    for (index = 0u; index < 9u; ++index) {
        static const unsigned long small[9][2] = {
            { 0x6844ul, 0x10000ul }, { 0x6804ul, 0x0a108008ul },
            { 0x6818ul, 320ul }, { 0x6834ul, 320ul }, { 0x6838ul, 200ul },
            { 0x6844ul, 0ul }, { 0x6d44ul, 0x10000ul },
            { 0x6d74ul, 0x014000c8ul }, { 0x6d44ul, 0ul }
        };

        HCHECK("ati", v9x_test_engine_offsets[index] == small[index][0] &&
                          v9x_test_engine_values[index] == small[index][1]);
    }
    v9x_active_width = 0u;
    v9x_active_visible_bytes = 307200ul;
    v9x_test_active_device = 0;
}

unsigned int v9x_run_hw16_mode_tests(void)
{
    hw16_failures = 0u;
    test_every_tesla_row_has_the_gt218_heap();
    test_gamma_only_where_the_hook_writes_the_dac();
    test_ati_heap_follows_the_mapping();
    test_avivo_gamma_writes_lut_a();
    test_dce_gamma_writes_the_first_controllers_table();
    test_avivo_palette_writes_lut_a();
    test_carried_palette();
    test_mode_tables_match_manifests();
    test_device_lists_cover_every_manifest_id();
    test_mode_pitches_are_packed();
    test_first_mode_is_the_fallback();
    test_pci_miss_strategies_are_exclusive();
    return hw16_failures;
}
