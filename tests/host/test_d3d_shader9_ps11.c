/*
 * Step 2c of docs\plans\directx9c-shader-model-3.md: a PS 1.0/1.1 shader
 * through the DirectX 9 core (v9x_sm_parse, v9x_sm_run) must give what the
 * PS 1.1 path (v9x_ps11_parse, v9x_ps11_run) gives, pixel for pixel, kill
 * for kill, exactly. Called with each program of the PS 1.1 translators'
 * corpus (tests\host\test_vi_ps11.c's cases), so the new core is held to
 * every shader the four back ends are.
 */
#include <stdio.h>
#include <string.h>
#include "velocity9x/ps11.h"
#include "velocity9x/shader9.h"

/* What the adapting sampler hands on to: the PS 1.1 environment's empty
 * and cube stages, and the corpus's own sampler. */
typedef struct v9x_sm_ps11_adapter {
    const V9X_PS11_ENV *env;
    v9x_ps11_sample_fn sample;
} V9X_SM_PS11_ADAPTER;

static float v9x_sm_ps11_abs(float x)
{
    return x < 0.0f ? -x : x;
}

/*
 * A DirectX 9 core lookup as the PS 1.1 path makes it
 * (d3d_ps11_ref.c's v9x_ps11_ref_lookup): an empty stage reads (0, 0, 0,
 * 1) without a lookup; a cube's three coordinates go over their largest
 * magnitude first; two coordinates for a 2D lookup, three otherwise.
 */
static void v9x_sm_ps11_sample(void *user, const V9X_SM_TEXREQ *req,
                               float rgba[4])
{
    const V9X_SM_PS11_ADAPTER *a = (const V9X_SM_PS11_ADAPTER *)user;
    float coords[3];
    v9x_u32 count = req->type == 2ul ? 2ul : 3ul;

    if ((a->env->unbound & (1ul << req->sampler)) != 0ul) {
        rgba[0] = 0.0f;
        rgba[1] = 0.0f;
        rgba[2] = 0.0f;
        rgba[3] = 1.0f;
        return;
    }
    coords[0] = req->coord[0];
    coords[1] = req->coord[1];
    coords[2] = req->coord[2];
    if (req->type == 3ul) {
        float largest = v9x_sm_ps11_abs(coords[0]);

        if (v9x_sm_ps11_abs(coords[1]) > largest) {
            largest = v9x_sm_ps11_abs(coords[1]);
        }
        if (v9x_sm_ps11_abs(coords[2]) > largest) {
            largest = v9x_sm_ps11_abs(coords[2]);
        }
        coords[0] /= largest;
        coords[1] /= largest;
        coords[2] /= largest;
    }
    a->sample(0, req->sampler, count, coords, rgba);
}

/*
 * Run tokens both ways over pixels pixels (rounded down to whole quads),
 * pixel p's attribute a component c from attribute (a 0 and 1 the
 * colours, 2 to 5 coordinate sets 0 to 3). Prints each difference under
 * name; returns how many pixels differed (one for a parse either path
 * refuses).
 */
unsigned int v9x_sm_compare_ps11(const char *name, const v9x_u32 *tokens,
                                 v9x_u32 dwords, const V9X_PS11_ENV *env,
                                 v9x_u32 pixels,
                                 float (*attribute)(v9x_u32 p, v9x_u32 a,
                                                    v9x_u32 c),
                                 v9x_ps11_sample_fn sample)
{
    static V9X_SM_INST room[48];
    static V9X_PS11_PROGRAM old_program;
    V9X_SM_PROGRAM program;
    V9X_SM_CONSTANTS constants;
    V9X_SM_STAGES stages;
    V9X_SM_QUAD quad;
    V9X_SM_RESULT result;
    V9X_SM_PS11_ADAPTER adapter;
    v9x_u32 where;
    v9x_u32 base;
    v9x_u32 lane;
    v9x_u32 a;
    v9x_u32 c;
    unsigned int differ = 0u;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 48ul;
    if (v9x_ps11_parse(tokens, dwords, &old_program, &where) !=
            V9X_PS11_OK ||
        v9x_sm_parse(tokens, dwords, &program, &where) != V9X_SM_OK) {
        printf("FAIL %s: the DirectX 9 core does not parse it (token %lu)\n",
               name, (unsigned long)where);
        return 1u;
    }
    memset(&constants, 0, sizeof(constants));
    memset(&stages, 0, sizeof(stages));
    memcpy(stages.bump, env->bump, sizeof(env->bump));
    memcpy(stages.luminance, env->luminance, sizeof(env->luminance));
    stages.projected = env->projected;
    stages.cube = env->cube;
    constants.c = (const float (*)[4])env->c;
    constants.c_count = 8ul;
    constants.stages = &stages;
    constants.ps1x_max = 1.0f;
    adapter.env = env;
    adapter.sample = sample;

    for (base = 0ul; base + V9X_SM_LANES <= pixels; base += V9X_SM_LANES) {
        V9X_PS11_PIXEL pixel[V9X_SM_LANES];

        memset(&quad, 0, sizeof(quad));
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            for (a = 0ul; a < 6ul; ++a) {
                for (c = 0ul; c < 4ul; ++c) {
                    float value = attribute(base + lane, a, c);

                    if (a < 2ul) {
                        pixel[lane].v[a][c] = value;
                        quad.v[lane][a][c] = value;
                    } else {
                        pixel[lane].tc[a - 2ul][c] = value;
                        quad.t[lane][a - 2ul][c] = value;
                    }
                }
            }
        }
        if (v9x_sm_run(&program, &constants, &quad, v9x_sm_ps11_sample,
                       &adapter, &result) != V9X_SM_OK) {
            printf("FAIL %s: the DirectX 9 core does not run it\n", name);
            return differ + 1u;
        }
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            float out[4];
            int kept = v9x_ps11_run(&old_program, env, &pixel[lane], sample,
                                    0, out);
            int new_kept = (result.killed & (1ul << lane)) == 0ul;
            const float *got = result.oc[lane][0];

            if (kept != new_kept) {
                printf("FAIL %s: pixel %lu kill differs (PS 1.1 %s)\n", name,
                       (unsigned long)(base + lane),
                       kept ? "kept" : "killed");
                ++differ;
                continue;
            }
            if (!kept) {
                continue;
            }
            if (got[0] != out[0] || got[1] != out[1] || got[2] != out[2] ||
                got[3] != out[3]) {
                printf("FAIL %s: pixel %lu core (%f %f %f %f) PS 1.1 "
                       "(%f %f %f %f)\n", name, (unsigned long)(base + lane),
                       got[0], got[1], got[2], got[3], out[0], out[1],
                       out[2], out[3]);
                ++differ;
            }
        }
    }
    return differ;
}
